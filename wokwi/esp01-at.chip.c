// Chip personalizado de Wokwi: modelo del ESP-01 (ESP8266) con firmware AT.
// Entrega final - Uso practico de Arduino (IoT) - Luis Eduardo Ortiz Perea
//
// Wokwi no ejecuta el ESP8266 junto a un UNO, asi que este chip reproduce lo
// que el UNO ve del modulo por su UART: los comandos AT que usa el firmware
// (mismo subconjunto que el banco de pruebas simavr), con recepcion pasiva,
// servidor TCP en el puerto 80 y un enlace cliente (id 4) para la telemetria.
//
// La "red" se maneja desde el monitor serie de Wokwi, que pasa por el chip:
//   GET /ruta    un cliente de la red (192.168.1.100) pide http://192.168.1.50/ruta
//   WIFI OFF     cae el punto de acceso (el modulo avisa WIFI DISCONNECT)
//   WIFI ON      vuelve el punto de acceso
//   otra linea   se reenvia al UNO por su USB (ordenes A1, A0, V1, R0, S...)
// Todo lo que el UNO escribe por USB se muestra en el monitor. La telemetria
// que el UNO envia por el enlace 4 se muestra y el chip contesta HTTP 200 en
// nombre del servidor. No hay red real: Wokwi no da red a los chips.
//
// Pines: TX -> D2 del UNO, RX <- D3 del UNO (9600 baudios, como un modulo
// configurado con AT+UART_DEF=9600), VCC, CH_PD, GND; U_TX -> D0 y U_RX <- D1
// (USB del UNO, 115200); M_TX/M_RX al monitor serie (115200).
#include "wokwi-api.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>

#define NENL 5
#define TAMR 1024
#define TAMC 4096

typedef struct {
  uart_dev_t dev;
  uint8_t buf[TAMC];
  uint32_t ini, fin;
  uint8_t trozo[64];
  bool ocupado;
} cola_t;

typedef struct { uint64_t t; int tipo; int arg; } evento_t;
enum { EV_CONECTADO = 1, EV_IP, EV_IPD4, EV_PETICION, EV_FALLO_CWJAP };

typedef struct {
  cola_t esp, usb, mon;
  char linea[600]; int nlinea;            // comando AT en curso
  char lmon[200]; int nlmon;              // linea escrita en el monitor
  char lusb[300]; int nlusb;              // linea que escribe el UNO por USB
  bool eco, wifi, ip, servidor, pasivo, ap;   // ap: punto de acceso encendido
  bool abierto[NENL];
  char rbuf[NENL][TAMR]; int rlen[NENL];  // datos recibidos (recepcion pasiva)
  char peticion[NENL][160];               // peticion pendiente de avisar
  int datos_enl, datos_restan, ndatos;    // AT+CIPSEND en curso
  char datos[TAMR];
  char destino[80];                       // host:puerto del enlace 4
  evento_t ev[16]; int nev;
  timer_t reloj;
} chip_t;

// ------------------------------------------------------------------ colas TX
static void cola_arrancar(cola_t *c) {
  if (c->ocupado || c->ini == c->fin) return;
  uint32_t n = 0;
  while (c->ini != c->fin && n < sizeof c->trozo) { c->trozo[n++] = c->buf[c->ini]; c->ini = (c->ini + 1) % TAMC; }
  c->ocupado = true;
  if (!uart_write(c->dev, c->trozo, n)) c->ocupado = false;
}
static void cola_poner(cola_t *c, const char *s, int n) {
  for (int i = 0; i < n; i++) {
    uint32_t sig = (c->fin + 1) % TAMC;
    if (sig == c->ini) break;                              // llena: se descarta
    c->buf[c->fin] = (uint8_t)s[i]; c->fin = sig;
  }
  cola_arrancar(c);
}
static void cola_txt(cola_t *c, const char *s) { cola_poner(c, s, (int)strlen(s)); }
static void fin_esp(void *u) { chip_t *k = u; k->esp.ocupado = false; cola_arrancar(&k->esp); }
static void fin_usb(void *u) { chip_t *k = u; k->usb.ocupado = false; cola_arrancar(&k->usb); }
static void fin_mon(void *u) { chip_t *k = u; k->mon.ocupado = false; cola_arrancar(&k->mon); }

static void al_uno(chip_t *k, const char *s) { cola_txt(&k->esp, s); }
static void al_monitor(chip_t *k, const char *s) { cola_txt(&k->mon, s); }

// ------------------------------------------------------------------ eventos
static uint64_t ahora(void) { return get_sim_nanos(); }
static void programar(chip_t *k, uint32_t ms, int tipo, int arg) {
  if (k->nev < 16) k->ev[k->nev++] = (evento_t){ ahora() + (uint64_t)ms * 1000000ULL, tipo, arg };
}

static int enlace_libre(chip_t *k) {
  for (int i = 0; i < 4; i++) if (!k->abierto[i]) return i;
  return -1;
}

static void cerrar_enlace(chip_t *k, int id, bool avisar) {
  if (id < 0 || id >= NENL || !k->abierto[id]) return;
  k->abierto[id] = false; k->rlen[id] = 0;
  if (avisar) { char b[24]; snprintf(b, sizeof b, "%d,CLOSED\r\n", id); al_uno(k, b); }
}

// Resume una respuesta HTTP: linea de estado y cuerpo
static void resumir_http(const char *d, char *out, int tam) {
  const char *fin1 = strstr(d, "\r\n");
  const char *cuerpo = strstr(d, "\r\n\r\n");
  int n1 = fin1 ? (int)(fin1 - d) : (int)strlen(d);
  if (n1 > 40) n1 = 40;
  snprintf(out, tam, "%.*s  %s", n1, d, cuerpo ? cuerpo + 4 : "");
}

static void datos_enviados(chip_t *k) {
  int id = k->datos_enl;
  k->datos[k->ndatos] = 0;
  char b[40]; snprintf(b, sizeof b, "\r\nRecv %d bytes\r\n\r\nSEND OK\r\n", k->ndatos); al_uno(k, b);
  char r[TAMR + 120];
  if (id == 4) {                                          // telemetria hacia el servidor
    const char *cuerpo = strstr(k->datos, "\r\n\r\n");
    const char *fin1 = strstr(k->datos, "\r\n");
    int n1 = fin1 ? (int)(fin1 - k->datos) : 30; if (n1 > 40) n1 = 40;
    snprintf(r, sizeof r, "[RED] UNO -> %s: %.*s %s\r\n[RED] servidor -> UNO: HTTP/1.1 200 OK\r\n",
             k->destino, n1, k->datos, cuerpo ? cuerpo + 4 : "");
    al_monitor(k, r);
    programar(k, 60, EV_IPD4, 0);
  } else {                                                // respuesta del servidor HTTP del UNO
    char s[TAMR + 60]; resumir_http(k->datos, s, sizeof s);
    snprintf(r, sizeof r, "[RED] UNO -> cliente: %s\r\n", s);
    al_monitor(k, r);
  }
}

// ------------------------------------------------------------------ comandos AT
static void responder(chip_t *k, const char *s) { al_uno(k, s); }

static void comando(chip_t *k, char *c) {
  char b[200];
  if (k->eco) { al_uno(k, c); al_uno(k, "\r\n"); }
  if (!strcmp(c, "AT")) responder(k, "\r\nOK\r\n");
  else if (!strcmp(c, "ATE0")) { k->eco = false; responder(k, "\r\nOK\r\n"); }
  else if (!strcmp(c, "ATE1")) { k->eco = true; responder(k, "\r\nOK\r\n"); }
  else if (!strncmp(c, "AT+UART_CUR=", 12) || !strncmp(c, "AT+CWMODE=", 10) || !strcmp(c, "AT+CIPMUX=1"))
    responder(k, "\r\nOK\r\n");
  else if (!strncmp(c, "AT+CIPRECVMODE=", 15)) { k->pasivo = atoi(c + 15) == 1; responder(k, "\r\nOK\r\n"); }
  else if (!strncmp(c, "AT+CWJAP=", 9)) {
    if (k->ip) { responder(k, "\r\nOK\r\n"); return; }   // ya conectado
    al_monitor(k, "[RED] ESP-01 buscando el punto de acceso...\r\n");
    if (k->ap) programar(k, 1500, EV_CONECTADO, 1);       // CONNECTED, GOT IP y OK
    else programar(k, 5000, EV_FALLO_CWJAP, 0);           // no hay red: +CWJAP:3 y FAIL
  }
  else if (!strcmp(c, "AT+CIPSTATUS")) {
    bool hay = false; for (int i = 0; i < NENL; i++) hay |= k->abierto[i];
    responder(k, !k->ip ? "STATUS:5\r\n\r\nOK\r\n" : hay ? "STATUS:3\r\n\r\nOK\r\n" : "STATUS:2\r\n\r\nOK\r\n");
  }
  else if (!strncmp(c, "AT+CIPSERVER=", 13)) {
    k->servidor = atoi(c + 13) == 1; responder(k, "\r\nOK\r\n");
    if (k->servidor) al_monitor(k, "[RED] servidor TCP del ESP-01 escuchando en 192.168.1.50:80. Escriba: GET /ambos/1\r\n");
  }
  else if (!strcmp(c, "AT+CIFSR")) {
    responder(k, k->ip ? "+CIFSR:STAIP,\"192.168.1.50\"\r\n+CIFSR:STAMAC,\"5c:cf:7f:00:00:50\"\r\n\r\nOK\r\n"
                       : "+CIFSR:STAIP,\"0.0.0.0\"\r\n\r\nOK\r\n");
  }
  else if (!strcmp(c, "AT+CIPRECVLEN?")) {
    snprintf(b, sizeof b, "+CIPRECVLEN:%d,%d,%d,%d,%d\r\n\r\nOK\r\n", k->rlen[0], k->rlen[1], k->rlen[2], k->rlen[3], k->rlen[4]);
    responder(k, b);
  }
  else if (!strncmp(c, "AT+CIPRECVDATA=", 15)) {
    int id = atoi(c + 15); char *coma = strchr(c + 15, ','); int n = coma ? atoi(coma + 1) : 0;
    if (id < 0 || id >= NENL || k->rlen[id] == 0 || n <= 0) { responder(k, "\r\nERROR\r\n"); return; }
    if (n > k->rlen[id]) n = k->rlen[id];
    snprintf(b, sizeof b, "+CIPRECVDATA,%d:", n); al_uno(k, b);
    cola_poner(&k->esp, k->rbuf[id], n); al_uno(k, "\r\nOK\r\n");
    memmove(k->rbuf[id], k->rbuf[id] + n, k->rlen[id] - n); k->rlen[id] -= n;
  }
  else if (!strncmp(c, "AT+CIPSTART=", 12)) {
    int id = atoi(c + 12);
    if (!k->ip || id < 0 || id >= NENL || k->abierto[id]) { responder(k, "\r\nERROR\r\nCLOSED\r\n"); return; }
    // AT+CIPSTART=4,"TCP","host",puerto
    char *q1 = strchr(c, '"'); q1 = q1 ? strchr(q1 + 1, '"') : NULL; q1 = q1 ? strchr(q1 + 1, '"') : NULL;
    char *q2 = q1 ? strchr(q1 + 1, '"') : NULL;
    if (q1 && q2) snprintf(k->destino, sizeof k->destino, "%.*s:%d", (int)(q2 - q1 - 1), q1 + 1, q2[1] == ',' ? atoi(q2 + 2) : 80);
    k->abierto[id] = true; k->rlen[id] = 0;
    snprintf(b, sizeof b, "%d,CONNECT\r\n\r\nOK\r\n", id); responder(k, b);
  }
  else if (!strncmp(c, "AT+CIPSEND=", 11)) {
    int id = atoi(c + 11); char *coma = strchr(c + 11, ','); int n = coma ? atoi(coma + 1) : 0;
    if (id < 0 || id >= NENL || !k->abierto[id] || n <= 0 || n >= TAMR) { responder(k, "\r\nERROR\r\n"); return; }
    k->datos_enl = id; k->datos_restan = n; k->ndatos = 0;
    responder(k, "\r\nOK\r\n> ");
  }
  else if (!strncmp(c, "AT+CIPCLOSE=", 12)) {
    int id = atoi(c + 12);
    cerrar_enlace(k, id, true); responder(k, "\r\nOK\r\n");
  }
  else responder(k, "\r\nERROR\r\n");
}

static void byte_del_uno(void *u, uint8_t c) {            // UART D3 -> RX del ESP-01
  chip_t *k = u;
  if (k->datos_restan > 0) {                              // datos tras '>'
    k->datos[k->ndatos++] = (char)c;
    if (--k->datos_restan == 0) datos_enviados(k);
    return;
  }
  if (c == '\n') {
    if (k->nlinea && k->linea[k->nlinea - 1] == '\r') k->nlinea--;
    k->linea[k->nlinea] = 0;
    if (k->nlinea) comando(k, k->linea);
    k->nlinea = 0;
  } else if (k->nlinea < (int)sizeof k->linea - 1) k->linea[k->nlinea++] = (char)c;
}

// ------------------------------------------------------------------ red (monitor)
static void peticion_de_red(chip_t *k, const char *ruta) {
  char r[240];
  if (!k->ip || !k->servidor) { al_monitor(k, "[RED] sin respuesta: el ESP-01 aun no tiene IP o el servidor no esta activo\r\n"); return; }
  int id = enlace_libre(k);
  if (id < 0) { al_monitor(k, "[RED] rechazada: los 4 enlaces del servidor estan ocupados\r\n"); return; }
  k->abierto[id] = true;
  snprintf(k->peticion[id], sizeof k->peticion[id], "GET %s HTTP/1.1\r\nHost: 192.168.1.50\r\nConnection: close\r\n\r\n", ruta);
  snprintf(r, sizeof r, "[RED] cliente 192.168.1.100 -> http://192.168.1.50%s (enlace %d)\r\n", ruta, id);
  al_monitor(k, r);
  char b[24]; snprintf(b, sizeof b, "%d,CONNECT\r\n", id); al_uno(k, b);
  programar(k, 5, EV_PETICION, id);
}

static void linea_monitor(chip_t *k, char *s) {
  while (*s == ' ') s++;
  if (!strncmp(s, "GET ", 4) || !strncmp(s, "get ", 4)) {
    char *ruta = s + 4; while (*ruta == ' ') ruta++;
    if (*ruta != '/') { al_monitor(k, "[RED] formato: GET /ruta  (ej. GET /ambos/1)\r\n"); return; }
    peticion_de_red(k, ruta);
  } else if (!strcmp(s, "WIFI OFF")) {
    k->ap = false; k->wifi = k->ip = false;
    if (k->datos_restan > 0) { k->datos_restan = 0; al_uno(k, "\r\nSEND FAIL\r\n"); }  // envio cortado
    for (int i = 0; i < NENL; i++) cerrar_enlace(k, i, true);
    al_monitor(k, "[RED] punto de acceso apagado\r\n");
    al_uno(k, "WIFI DISCONNECT\r\n");
  } else if (!strcmp(s, "WIFI ON")) {
    al_monitor(k, "[RED] punto de acceso encendido\r\n");
    k->ap = true;
  } else {                                                 // orden para el UNO por USB
    cola_txt(&k->usb, s); cola_txt(&k->usb, "\n");
  }
}

static void byte_del_monitor(void *u, uint8_t c) {
  chip_t *k = u;
  if (c == '\r' || c == '\n') {
    k->lmon[k->nlmon] = 0;
    if (k->nlmon) linea_monitor(k, k->lmon);
    k->nlmon = 0;
  } else if (c >= ' ' && c < 0x7F && k->nlmon < (int)sizeof k->lmon - 1) k->lmon[k->nlmon++] = (char)c;
}

static void byte_del_usb(void *u, uint8_t c) {            // el UNO escribe por USB
  chip_t *k = u;
  if (k->nlusb < (int)sizeof k->lusb - 2) k->lusb[k->nlusb++] = (char)c;
  if (c == '\n' || k->nlusb >= (int)sizeof k->lusb - 2) {  // lineas completas: no se mezclan
    cola_poner(&k->mon, k->lusb, k->nlusb); k->nlusb = 0;
  }
}

// ------------------------------------------------------------------ reloj
static void tic(void *u) {
  chip_t *k = u;
  uint64_t t = ahora();
  for (int i = 0; i < k->nev; ) {
    evento_t e = k->ev[i];
    if (e.t > t) { i++; continue; }
    k->ev[i] = k->ev[--k->nev];
    char b[300];
    switch (e.tipo) {
      case EV_FALLO_CWJAP:
        al_uno(k, "+CWJAP:3\r\n\r\nFAIL\r\n");
        al_monitor(k, "[RED] ESP-01 no encuentra el punto de acceso\r\n");
        break;
      case EV_CONECTADO:
        if (!k->ap) { al_uno(k, "+CWJAP:3\r\n\r\nFAIL\r\n"); break; }
        k->wifi = true; al_uno(k, "WIFI CONNECTED\r\n");
        programar(k, 1000, EV_IP, e.arg);
        break;
      case EV_IP:
        k->ip = true; al_uno(k, "WIFI GOT IP\r\n");
        if (e.arg) al_uno(k, "\r\nOK\r\n");                // respuesta final de AT+CWJAP
        al_monitor(k, "[RED] ESP-01 conectado, IP 192.168.1.50\r\n");
        break;
      case EV_PETICION: {
        int id = e.arg; int n = (int)strlen(k->peticion[id]);
        if (!k->abierto[id]) break;
        memcpy(k->rbuf[id], k->peticion[id], n); k->rlen[id] = n;
        snprintf(b, sizeof b, k->pasivo ? "+IPD,%d,%d\r\n" : "\r\n+IPD,%d,%d:", id, n); al_uno(k, b);
        if (!k->pasivo) { cola_poner(&k->esp, k->peticion[id], n); k->rlen[id] = 0; }
        break;
      }
      case EV_IPD4: {
        const char *resp = "HTTP/1.1 200 OK\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
        int n = (int)strlen(resp);
        if (!k->abierto[4]) break;
        memcpy(k->rbuf[4], resp, n); k->rlen[4] = n;
        snprintf(b, sizeof b, "+IPD,4,%d\r\n", n); al_uno(k, b);
        break;
      }
    }
  }
}

void chip_init(void) {
  chip_t *k = calloc(1, sizeof(chip_t));
  k->eco = true; k->ap = true; k->datos_enl = -1;
  pin_init("VCC", INPUT); pin_init("GND", INPUT); pin_init("CH_PD", INPUT);
  const uart_config_t esp = { .tx = pin_init("TX", INPUT_PULLUP), .rx = pin_init("RX", INPUT),
    .baud_rate = 9600, .rx_data = byte_del_uno, .write_done = fin_esp, .user_data = k };
  const uart_config_t usb = { .tx = pin_init("U_TX", INPUT_PULLUP), .rx = pin_init("U_RX", INPUT),
    .baud_rate = 115200, .rx_data = byte_del_usb, .write_done = fin_usb, .user_data = k };
  const uart_config_t mon = { .tx = pin_init("M_TX", INPUT_PULLUP), .rx = pin_init("M_RX", INPUT),
    .baud_rate = 115200, .rx_data = byte_del_monitor, .write_done = fin_mon, .user_data = k };
  k->esp.dev = uart_init(&esp);
  k->usb.dev = uart_init(&usb);
  k->mon.dev = uart_init(&mon);
  const timer_config_t reloj = { .callback = tic, .user_data = k };
  k->reloj = timer_init(&reloj);
  timer_start(k->reloj, 1000, true);                       // 1 ms
  al_monitor(k, "[RED] chip ESP-01 (modelo AT) listo. Ordenes: GET /ruta, WIFI OFF, WIFI ON; el resto va al UNO.\r\n");
}
