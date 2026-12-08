/*
 * Entrega final - Uso practico de Arduino (Internet de las cosas)
 * Politecnico Grancolombiano - Luis Eduardo Ortiz Perea
 *
 * Arduino UNO + modulo Wi-Fi ESP8266 (ESP-01) con el firmware AT de Espressif.
 * El UNO controla dos LED y un pulsador, y se comunica por IP en los dos
 * sentidos:
 *   - Servidor HTTP en el puerto 80 del ESP-01: cualquier equipo de la red
 *     puede consultar el estado o dar ordenes con una peticion GET.
 *   - Cliente TCP: cada PERIODO_TELEMETRIA ms (y al pulsar el boton) envia un
 *     POST con la telemetria en JSON a un servidor de la red.
 *
 * Conexiones (segun la Fig. 3 de la guia, mas los LED y el pulsador):
 *   ESP-01 TX     -> D2 (RX por software del UNO)
 *   ESP-01 RX     <- D3 (TX por software) a traves de un divisor 1 k / 2 k
 *   ESP-01 VCC, CH_PD -> 3,3 V   (en montaje fisico: regulador externo de
 *                                  3,3 V; el pin 3,3 V del UNO da solo ~50 mA)
 *   ESP-01 GND    -> GND
 *   LED verde D6, LED rojo D7 (220 ohm a GND), pulsador D4 a GND (pull-up)
 *   USB (D0/D1)   -> monitor serie del PC: registro y ordenes locales
 *
 * El firmware AT arranca a 115200 baudios, demasiado para la UART por software
 * del UNO; al iniciar, el UNO le envia AT+UART_CUR=9600,8,1,0,0 a 115200 y a
 * partir de ahi ambos trabajan a 9600 (si el modulo ya estaba a 9600, esa
 * orden llega como basura y se ignora).
 *
 * Ordenes (las mismas por HTTP y por el monitor serie):
 *   HTTP GET            Serie   Accion
 *   /v/1   /v/0         V1 V0   LED verde encendido / apagado
 *   /r/1   /r/0         R1 R0   LED rojo encendido / apagado
 *   /ambos/1            A1      ENCIENDE LOS DOS LED con una sola orden
 *   /ambos/0            A0      APAGA LOS DOS LED con una sola orden
 *   /estado             S       estado en JSON
 * Respuesta HTTP: JSON con el estado tras ejecutar la orden.
 *
 * Seguridad: si el ESP-01 informa "WIFI DISCONNECT" los LED se apagan (modo
 * seguro, distinto de la orden A0) y el firmware intenta reconectar.
 *
 * Sin esperas activas: los comandos AT se envian desde una maquina de estados
 * que espera cada respuesta (OK, ERROR, '>', SEND OK) con un plazo maximo, sin
 * delay(). Los datos largos se envian de 8 en 8 bytes por vuelta de loop(),
 * porque SoftwareSerial bloquea ~1 ms por byte y no puede recibir mientras
 * transmite. Por eso el ESP-01 trabaja en recepcion pasiva
 * (AT+CIPRECVMODE=1): guarda las peticiones entrantes y el UNO las pide con
 * AT+CIPRECVDATA cuando no esta transmitiendo; un sondeo cada segundo
 * (AT+CIPRECVLEN?, y AT+CIPSTATUS cada 5 s) recupera los avisos perdidos.
 * Ademas el UNO solo empieza a transmitir cuando el ESP-01 lleva 25 ms callado
 * ("escuchar antes de hablar") y repara las lineas que llegan con basura
 * delante buscando la palabra clave dentro de la linea.
 * La CPU duerme en modo idle entre eventos y se mide su uso real (Timer1),
 * igual que en la entrega 2.
 *
 * Wokwi no ejecuta el ESP8266 junto a un UNO (no admite dos microcontroladores
 * en un proyecto), asi que alli el ESP-01 es un chip personalizado
 * (esp01-at.chip.c) que responde a estos mismos comandos AT; desde el monitor
 * serie se simulan clientes de la red (GET /ambos/1) y la caida del Wi-Fi. La
 * conectividad con sockets TCP/IP reales se verifica en la co-simulacion simavr
 * del repositorio.
 */
#include <SoftwareSerial.h>
#include <avr/sleep.h>

// Red y servidor de telemetria (se cambian aqui o con -D al compilar). Por
// defecto, una red de laboratorio y el servidor HTTP publico de pruebas
// httpbin.org, que contesta 200 y devuelve el JSON recibido. El banco de
// pruebas simavr compila con RED=banco (ver Makefile.mk).
#ifndef WIFI_SSID
#define WIFI_SSID "IoT-Lab"
#endif
#ifndef WIFI_CLAVE
#define WIFI_CLAVE "poligran2026"
#endif
#ifndef SERVIDOR_IP
#define SERVIDOR_IP "httpbin.org"
#endif
#ifndef SERVIDOR_PUERTO
#define SERVIDOR_PUERTO 80
#endif
#ifndef SERVIDOR_RUTA
#define SERVIDOR_RUTA "/post"
#endif
#ifndef PERIODO_TELEMETRIA
#define PERIODO_TELEMETRIA 10000UL
#endif

const uint8_t PIN_ESP_RX = 2, PIN_ESP_TX = 3;
const uint8_t PIN_BOTON = 4, PIN_LED_VERDE = 6, PIN_LED_ROJO = 7;
const unsigned long ANTIRREBOTE_MS = 30;

SoftwareSerial esp(PIN_ESP_RX, PIN_ESP_TX);

// ------------------------------------------------------------------ estado
bool ledVerde = false, ledRojo = false, wifi = false, servidorListo = false;
char ip[16] = "-";
uint16_t peticiones = 0, telemetriasOk = 0, telemetriasFallidas = 0, reconexiones = 0;
uint16_t seqTelemetria = 0;
uint16_t lineasReparadas = 0, avisosRecuperados = 0, telemetriasConfirmadas = 0;
int16_t ipd4Pendiente = 0;              // bytes de respuesta del servidor aun sin leer
bool telemetriaPendiente = false;
unsigned long tUltimaTelemetria = 0;

// Tipos declarados antes de la primera funcion (el IDE de Arduino inserta ahi
// los prototipos automaticos).
enum Fase : uint8_t { F_INICIO, F_ESPERA_OK, F_ESPERA_PROMPT, F_ENVIANDO, F_ESPERA_ENVIADO, F_ESPERA_IPD4, F_LIBRE };
enum Tarea : uint8_t { T_NINGUNA, T_INICIO, T_ABRIR, T_ENVIAR, T_CERRAR, T_RECIBIR, T_SONDEO, T_RESPUESTA };
struct EntradaFiltrada { uint8_t pin; bool crudo, estable; unsigned long tCambio; };
EntradaFiltrada boton = {PIN_BOTON, true, true, 0};

volatile uint32_t ticksDormido = 0;
uint32_t loops = 0, loopsPorSeg = 0;
uint16_t cpuX10 = 0;
unsigned long tVentana = 0;

void ponerLeds() {
  digitalWrite(PIN_LED_VERDE, ledVerde);
  digitalWrite(PIN_LED_ROJO, ledRojo);
}

// Ejecuta una orden ("V1", "A0", ...). Devuelve false si no la reconoce.
bool ejecutarOrden(const char *o) {
  char c = toupper(o[0]);
  if (c == 'S' && o[1] == '\0') return true;                  // solo consulta
  if (c == '\0' || o[1] == '\0' || o[2] != '\0') return false;
  char v = o[1];
  if (v != '0' && v != '1') return false;
  bool on = v == '1';
  if (c == 'V') ledVerde = on;
  else if (c == 'R') ledRojo = on;
  else if (c == 'A') { ledVerde = on; ledRojo = on; }   // una sola orden, dos LED
  else return false;
  ponerLeds();
  Serial.print(F("[ORDEN] ")); Serial.print(o);
  Serial.print(F(" -> V=")); Serial.print(ledVerde); Serial.print(F(" R=")); Serial.println(ledRojo);
  return true;
}

// Traduce la ruta HTTP a una orden: /v/1 -> V1, /ambos/0 -> A0, /estado -> S
bool rutaAOrden(const char *ruta, char *orden) {
  if (!strcmp(ruta, "/estado") || !strcmp(ruta, "/")) { strcpy(orden, "S"); return true; }
  const char *p = ruta + 1, *b = strchr(p, '/');
  if (!b || ruta[0] != '/' || b[1] == '\0' || b[2] != '\0') return false;
  size_t n = b - p;
  if (n == 1 && (p[0] == 'v' || p[0] == 'r')) orden[0] = toupper(p[0]);
  else if (n == 5 && !strncmp(p, "ambos", 5)) orden[0] = 'A';
  else return false;
  orden[1] = b[1]; orden[2] = '\0';
  return true;
}

// JSON de estado (sin CR/LF)
int jsonEstado(char *buf, int tam, const char *orden, bool ok) {
  return snprintf_P(buf, tam,
    PSTR("{\"ok\":%s,\"orden\":\"%s\",\"v\":%d,\"r\":%d,\"btn\":%d,\"wifi\":%d,\"ip\":\"%s\","
         "\"t_ms\":%lu,\"cpu\":%u.%u,\"loops\":%lu,\"peticiones\":%u}"),
    ok ? "true" : "false", orden, ledVerde, ledRojo, !boton.estable, wifi, ip,
    millis(), cpuX10 / 10, cpuX10 % 10, loopsPorSeg, peticiones);
}

// ------------------------------------------------------- maquina de estados AT
Fase fase = F_INICIO;
uint8_t pasoInicio = 0, reintentos = 0;
unsigned long tLimite = 0, tReintento = 0;

// Transaccion en curso: enviar 'cuerpo' por el enlace 'enlace'
Tarea tarea = T_NINGUNA;
int8_t enlace = -1;
bool esTelemetria = false;
char cuerpo[300];

// Recepcion pasiva: el ESP-01 guarda los datos TCP entrantes y avisa con
// "+IPD,<enlace>,<n>"; el UNO los pide con AT+CIPRECVDATA cuando no esta
// transmitiendo (SoftwareSerial no puede recibir mientras transmite). Si un
// aviso se pierde, el sondeo AT+CIPRECVLEN? lo recupera.
uint16_t porLeer[4] = {0, 0, 0, 0};
unsigned long tSondeo = 0;
uint8_t sondeos = 0, erroresSeguidos = 0;

// Cola de respuestas HTTP pendientes (enlace + orden ya ejecutada)
struct Pendiente { int8_t enlace; char orden[4]; bool ok; };
Pendiente cola[4]; uint8_t nCola = 0;

#ifdef SONDEO_VISIBLE
const bool silencioPermitido = false;
#else
const bool silencioPermitido = true;
#endif
bool silencio = false;   // el sondeo periodico no se muestra en el monitor
void enviarAT(const __FlashStringHelper *cmd, Fase espera, unsigned long plazo) {
  esp.print(cmd); esp.print(F("\r\n"));
  if (!silencio) { Serial.print(F("[AT>] ")); Serial.println(cmd); }
  fase = espera; tLimite = millis() + plazo;
}
void enviarATbuf(const char *cmd, Fase espera, unsigned long plazo) {
  esp.print(cmd); esp.print(F("\r\n"));
  Serial.print(F("[AT>] ")); Serial.println(cmd);
  fase = espera; tLimite = millis() + plazo;
}

void siguientePasoInicio() {
  char b[64];
  switch (pasoInicio) {
    case 0:
      esp.begin(115200); esp.print(F("AT+UART_CUR=9600,8,1,0,0\r\n"));
      esp.end(); esp.begin(9600);
      // Unica espera bloqueante (solo al arrancar): un fin de linea a 9600 cierra
      // cualquier linea de basura pendiente y se descarta lo que conteste el modulo.
      delay(20); esp.print(F("\r\n")); delay(100);
      while (esp.available()) esp.read();
      Serial.println(F("[AT>] AT+UART_CUR=9600,8,1,0,0 (a 115200 baudios)"));
      enviarAT(F("AT"), F_ESPERA_OK, 2000); break;
    case 1: enviarAT(F("ATE0"), F_ESPERA_OK, 2000); break;            // sin eco
    case 2: enviarAT(F("AT+CWMODE=1"), F_ESPERA_OK, 2000); break;     // estacion
    case 3:
      snprintf_P(b, sizeof b, PSTR("AT+CWJAP=\"%s\",\"%s\""), WIFI_SSID, WIFI_CLAVE);
      enviarATbuf(b, F_ESPERA_OK, 20000); break;
    case 4: enviarAT(F("AT+CIPMUX=1"), F_ESPERA_OK, 2000); break;     // varias conexiones
    case 5: enviarAT(F("AT+CIPRECVMODE=1"), F_ESPERA_OK, 2000); break; // recepcion pasiva
    case 6: enviarAT(F("AT+CIPSERVER=1,80"), F_ESPERA_OK, 2000); break;
    case 7: enviarAT(F("AT+CIFSR"), F_ESPERA_OK, 2000); break;        // IP asignada
    default:
      servidorListo = true; tarea = T_NINGUNA; fase = F_LIBRE;
      Serial.print(F("[WIFI] servidor HTTP listo en http://")); Serial.print(ip); Serial.println(F("/"));
      return;
  }
  tarea = T_INICIO;
}

void reiniciarConexion(uint8_t desde) {
  servidorListo = false; pasoInicio = desde; reintentos = 0;
  tarea = T_INICIO; fase = F_INICIO; tReintento = millis() + 2000;
}

void empezarRespuesta() {          // saca la primera respuesta de la cola
  Pendiente p = cola[0];
  for (uint8_t i = 1; i < nCola; i++) cola[i - 1] = cola[i];
  nCola--;
  char json[200];
  jsonEstado(json, sizeof json, p.orden, p.ok);
  snprintf_P(cuerpo, sizeof cuerpo,
    PSTR("HTTP/1.1 %S\r\nContent-Type: application/json\r\nConnection: close\r\n\r\n%s\r\n"),
    p.ok ? PSTR("200 OK") : PSTR("404 Not Found"), json);
  enlace = p.enlace; esTelemetria = false;
  char b[32];
  snprintf_P(b, sizeof b, PSTR("AT+CIPSEND=%d,%d"), enlace, (int)strlen(cuerpo));
  tarea = T_ENVIAR; enviarATbuf(b, F_ESPERA_PROMPT, 3000);
}

void empezarTelemetria() {
  char json[200];
  seqTelemetria++; ipd4Pendiente = 0;
  snprintf_P(json, sizeof json,
    PSTR("{\"dispositivo\":\"uno-esp01\",\"seq\":%u,\"t_ms\":%lu,\"v\":%d,\"r\":%d,\"btn\":%d,"
         "\"cpu\":%u.%u,\"loops\":%lu,\"peticiones\":%u,\"recuperados\":%u,\"reparadas\":%u,\"reconexiones\":%u,\"confirmadas\":%u}"),
    seqTelemetria, millis(), ledVerde, ledRojo, !boton.estable, cpuX10 / 10, cpuX10 % 10, loopsPorSeg, peticiones,
    avisosRecuperados, lineasReparadas, reconexiones, telemetriasConfirmadas);
  snprintf_P(cuerpo, sizeof cuerpo,
    PSTR("POST %s HTTP/1.1\r\nHost: %s\r\nContent-Type: application/json\r\n"
         "Content-Length: %d\r\nConnection: close\r\n\r\n%s"), SERVIDOR_RUTA, SERVIDOR_IP, (int)strlen(json), json);
  enlace = 4; esTelemetria = true;   // con CIPMUX=1 el enlace 4 queda para el cliente
  char b[64];
  snprintf_P(b, sizeof b, PSTR("AT+CIPSTART=4,\"TCP\",\"%s\",%d"), SERVIDOR_IP, SERVIDOR_PUERTO);
  tarea = T_ABRIR; enviarATbuf(b, F_ESPERA_OK, 6000);
}

void terminarTransaccion(bool ok) {
  if (esTelemetria) { if (ok) telemetriasOk++; else telemetriasFallidas++; }
  tarea = T_NINGUNA; fase = F_LIBRE; enlace = -1;
}

// Respuesta "buena" a lo que se esperaba
void exito() {
  switch (tarea) {
    case T_INICIO: reintentos = 0; pasoInicio++; siguientePasoInicio(); break;
    case T_ABRIR: {
      char b[32];
      snprintf_P(b, sizeof b, PSTR("AT+CIPSEND=%d,%d"), enlace, (int)strlen(cuerpo));
      tarea = T_ENVIAR; enviarATbuf(b, F_ESPERA_PROMPT, 3000); break;
    }
    case T_ENVIAR: break;   // se maneja en '>' y SEND OK
    case T_CERRAR: terminarTransaccion(true); break;
    case T_RESPUESTA: {
      char b[24]; snprintf_P(b, sizeof b, PSTR("AT+CIPCLOSE=%d"), enlace);
      tarea = T_CERRAR; enviarATbuf(b, F_ESPERA_OK, 3000); break;
    }
    case T_RECIBIR: case T_SONDEO: erroresSeguidos = 0; silencio = false; tarea = T_NINGUNA; fase = F_LIBRE; enlace = -1; break;
    default: fase = F_LIBRE;
  }
}

void fallo(const __FlashStringHelper *motivo) {
  Serial.print(F("[AT!] fallo: ")); Serial.println(motivo);
  if (tarea == T_INICIO) {
    if (++reintentos >= 3) { reintentos = 0; pasoInicio = 0; }
    fase = F_INICIO; tReintento = millis() + 2000;
  } else if (tarea == T_RECIBIR || tarea == T_SONDEO) {
    tarea = T_NINGUNA; fase = F_LIBRE; silencio = false;
    if (++erroresSeguidos >= 3) { erroresSeguidos = 0; reiniciarConexion(0); }
  } else {
    if (enlace >= 0 && !esTelemetria) { char b[24]; snprintf_P(b, sizeof b, PSTR("AT+CIPCLOSE=%d"), enlace); esp.print(b); esp.print(F("\r\n")); }
    terminarTransaccion(false);
  }
}

// ------------------------------------------------------ lectura del ESP-01
char linea[80]; uint8_t nLinea = 0;
unsigned long tUltimoByteEsp = 0;   // "escuchar antes de hablar"
uint16_t posEnvio = 0;
// Datos de +IPD
int16_t ipdRestan = -1; int8_t ipdEnlace = -1;
char peticion[48]; uint8_t nPeticion = 0; bool peticionCompleta = false;

void leerRespuestaServidor() {          // basta la linea de estado HTTP
  char b[32]; int n = ipd4Pendiente; if (n > 64) n = 64;
  ipd4Pendiente = 0;
  snprintf_P(b, sizeof b, PSTR("AT+CIPRECVDATA=4,%d"), n);
  tarea = T_RESPUESTA; enviarATbuf(b, F_ESPERA_OK, 3000);
}

void procesarPeticion() {
  if (ipdEnlace == 4) {                                   // respuesta del servidor de telemetria
    Serial.print(F("[TELEMETRIA] respuesta del servidor: ")); Serial.println(peticion);
    if (!strncmp(peticion, "HTTP/1.", 7) && !strncmp(peticion + 9, "200", 3)) telemetriasConfirmadas++;
    return;
  }
  // "GET /ruta HTTP/1.1"
  char orden[4] = "?";
  bool ok = false;
  if (!strncmp(peticion, "GET ", 4)) {
    char *ruta = peticion + 4, *sp = strchr(ruta, ' ');
    if (sp) *sp = '\0';
    char *q = strchr(ruta, '?'); if (q) *q = '\0';
    if (rutaAOrden(ruta, orden)) ok = ejecutarOrden(orden);
  }
  peticiones++;
  Serial.print(F("[HTTP] enlace ")); Serial.print(ipdEnlace); Serial.print(F(" ")); Serial.print(peticion);
  Serial.print(F(" -> ")); Serial.println(ok ? F("200") : F("404"));
  if (nCola < 4) { cola[nCola].enlace = ipdEnlace; strncpy(cola[nCola].orden, orden, 3); cola[nCola].orden[3] = 0; cola[nCola].ok = ok; nCola++; }
}

void procesarLinea() {
  linea[nLinea] = '\0';
  if (nLinea == 0) return;
  // Si un aviso del ESP-01 choco con una transmision del UNO, la linea puede
  // traer basura delante: se busca la palabra clave dentro de la linea.
  static const char *const claves[] = {"+CIPRECVLEN:", "+CIPRECVDATA,", "+IPD,", "+CIFSR:", "STATUS:",
                                       "WIFI DISCONNECT", "WIFI GOT IP", "SEND OK", "SEND FAIL", "ERROR", "FAIL", "OK"};
  const uint8_t nClaves = sizeof claves / sizeof claves[0];
  bool limpia = (linea[0] >= '0' && linea[0] <= '9' && linea[1] == ',');   // "0,CONNECT", "0,CLOSED"
  for (uint8_t i = 0; i < nClaves && !limpia; i++) limpia = !strncmp(linea, claves[i], strlen(claves[i]));
  for (uint8_t i = 0; i < nClaves && !limpia; i++) {
    char *p = strstr(linea + 1, claves[i]);
    if (p) { lineasReparadas++; memmove(linea, p, strlen(p) + 1); break; }
  }
  bool rutina = silencioPermitido && tarea == T_SONDEO && (!strcmp(linea, "OK") || !strncmp(linea, "+CIPRECVLEN:", 12) ||
                                      !strncmp(linea, "STATUS:", 7) || !strncmp(linea, "+CIPSTATUS:", 11));
  if (!rutina) { Serial.print(F("[ESP] ")); Serial.println(linea); }
  if (!strcmp(linea, "WIFI DISCONNECT")) {
    wifi = false; ledVerde = ledRojo = false; ponerLeds();         // modo seguro
    Serial.println(F("[WIFI] enlace perdido: LED apagados (modo seguro)"));
    reconexiones++; reiniciarConexion(3);
    return;
  }
  if (!strcmp(linea, "WIFI GOT IP")) { wifi = true; return; }
  if (!strncmp(linea, "+IPD,", 5)) {                     // aviso: hay datos guardados
    int id = atoi(linea + 5); char *k = strchr(linea + 5, ',');
    if (id >= 0 && id < 4 && k) porLeer[id] += atoi(k + 1);
    if (id == 4 && k && esTelemetria) {                   // respuesta del servidor de telemetria
      ipd4Pendiente += atoi(k + 1);                       // puede llegar antes que SEND OK
      if (fase == F_ESPERA_IPD4) leerRespuestaServidor();
    }
    return;
  }
  if (!strncmp(linea, "+CIPRECVLEN:", 12)) {             // respuesta al sondeo
    char *p = linea + 12;
    for (uint8_t i = 0; i < 4 && p; i++) {
      uint16_t n = atoi(p);
      if (n > porLeer[i]) { porLeer[i] = n; avisosRecuperados++; }
      p = strchr(p, ','); if (p) p++;
    }
    return;
  }
  if (!strncmp(linea, "STATUS:", 7)) {                   // 5 = sin red Wi-Fi
    if (linea[7] == '5' && wifi) {
      wifi = false; ledVerde = ledRojo = false; ponerLeds();
      Serial.println(F("[WIFI] sin red (CIPSTATUS): LED apagados (modo seguro)"));
      reconexiones++; reiniciarConexion(3);
    }
    return;
  }
  { int id = atoi(linea);                               // "<id>,CLOSED"
    char *k = strchr(linea, ',');
    if (k && !strcmp(k, ",CLOSED") && id >= 0 && id < 4) porLeer[id] = 0; }
  if (!strncmp(linea, "+CIFSR:STAIP,\"", 14)) {
    char *f = strchr(linea + 14, '"'); if (f) *f = '\0';
    strncpy(ip, linea + 14, sizeof ip - 1); return;
  }
  if (!strcmp(linea, "OK") || !strcmp(linea, "ALREADY CONNECTED")) {
    if (fase == F_ESPERA_OK) exito(); return;
  }
  if (!strcmp(linea, "SEND OK")) {
    if (fase == F_ESPERA_ENVIADO && esTelemetria) {     // espera la respuesta del servidor
      fase = F_ESPERA_IPD4; tLimite = millis() + 5000;
      if (ipd4Pendiente > 0) leerRespuestaServidor();   // ya llego antes que SEND OK
      return;
    }
    if (fase == F_ESPERA_ENVIADO) {
      char b[24]; snprintf_P(b, sizeof b, PSTR("AT+CIPCLOSE=%d"), enlace);
      tarea = T_CERRAR; enviarATbuf(b, F_ESPERA_OK, 3000);
    }
    return;
  }
  if (!strcmp(linea, "ERROR") || !strcmp(linea, "FAIL") || !strcmp(linea, "SEND FAIL")) {
    if (fase != F_LIBRE && fase != F_INICIO) fallo(F("respuesta de error"));
    return;
  }
  // "0,CONNECT", "0,CLOSED", "busy p..." y otras se registran y se ignoran
}

void leerEsp() {
  while (esp.available()) {
    char c = esp.read();
    tUltimoByteEsp = millis();
    if (ipdRestan > 0) {                      // datos de una peticion entrante
      if (!peticionCompleta) {
        if (c == '\r' || c == '\n' || nPeticion >= sizeof peticion - 1) peticionCompleta = true;
        else peticion[nPeticion++] = c;
      }
      if (--ipdRestan == 0) { peticion[nPeticion] = '\0'; procesarPeticion(); ipdRestan = -1; }
      continue;
    }
    if (c == '>' && nLinea == 0 && fase == F_ESPERA_PROMPT) {   // listo para recibir datos
      Serial.print(F("[AT>] (")); Serial.print(strlen(cuerpo)); Serial.println(F(" bytes de datos)"));
      posEnvio = 0; fase = F_ENVIANDO;                        // se envian por trozos en loop()
      continue;
    }
    if ((c == ':' && !strncmp(linea, "+CIPRECVDATA,", 13)) ||   // AT 1.7: +CIPRECVDATA,<n>:<datos>
        (c == ',' && !strncmp(linea, "+CIPRECVDATA:", 13))) {  // AT 2.x: +CIPRECVDATA:<n>,<datos>
      linea[nLinea] = '\0';
      ipdEnlace = enlace;
      ipdRestan = atoi(linea + 13);
      nPeticion = 0; peticionCompleta = false; nLinea = 0;
      if (ipdRestan <= 0) ipdRestan = -1;
      continue;
    }
    if (c == '\n') { procesarLinea(); nLinea = 0; }
    else if (c != '\r' && nLinea < sizeof linea - 1) linea[nLinea++] = c;
  }
}

// ------------------------------------------------------------ monitor serie
char ordenSerie[8]; uint8_t nOrdenSerie = 0;
void leerSerie() {
  static uint8_t escape = 0;            // descarta secuencias ESC [ ... (p. ej. las que
  while (Serial.available()) {          // envia un terminal al recibir el foco)
    char c = Serial.read();
    if (c == 0x1B) { escape = 1; continue; }
    if (escape == 1) { escape = (c == '[') ? 2 : 0; continue; }
    if (escape == 2) { if (c >= 0x40 && c <= 0x7E) escape = 0; continue; }
    if (c == ' ' || c == '\t') continue;
    if (c == '\n' || c == '\r') {
      if (nOrdenSerie) {
        ordenSerie[nOrdenSerie] = 0;
        for (uint8_t i = 0; i < nOrdenSerie; i++) ordenSerie[i] = toupper(ordenSerie[i]);
        if (!ejecutarOrden(ordenSerie)) { Serial.print(F("[ORDEN] desconocida: ")); Serial.println(ordenSerie); }
        else if (ordenSerie[0] == 'S') { char j[200]; jsonEstado(j, sizeof j, "S", true); Serial.print(F("[ESTADO] ")); Serial.println(j); }
      }
      nOrdenSerie = 0;
    } else if (c > ' ' && c < 0x7F && nOrdenSerie < sizeof ordenSerie - 1) ordenSerie[nOrdenSerie++] = c;
  }
}

bool actualizar(EntradaFiltrada &e, unsigned long ahora) {
  bool v = digitalRead(e.pin);
  if (v != e.crudo) { e.crudo = v; e.tCambio = ahora; }
  else if (v != e.estable && ahora - e.tCambio >= ANTIRREBOTE_MS) { e.estable = v; return true; }
  return false;
}

void dormir() {
  cli();
  if (!esp.available() && !Serial.available()) {
    uint16_t t0 = TCNT1;
    sleep_enable(); sei(); sleep_cpu(); sleep_disable();
    ticksDormido += (uint16_t)(TCNT1 - t0);
  }
  sei();
}

void setup() {
  pinMode(PIN_LED_VERDE, OUTPUT); pinMode(PIN_LED_ROJO, OUTPUT);
  pinMode(PIN_BOTON, INPUT_PULLUP);
  ponerLeds();
  TCCR1A = 0; TCCR1B = _BV(CS11);       // Timer1 a 2 MHz para medir el sueno
  set_sleep_mode(SLEEP_MODE_IDLE);
  Serial.begin(115200);
  esp.begin(9600);
  Serial.println(F("UNO + ESP-01 iniciando. Ordenes serie: V1 V0 R1 R0 A1 A0 S"));
  tVentana = millis();
  reiniciarConexion(0);
  tReintento = millis() + 500;          // deja arrancar al ESP-01
}

void loop() {
  unsigned long ahora = millis();
  loops++;

  leerEsp();
  leerSerie();

  if (actualizar(boton, ahora) && !boton.estable) {            // pulsacion
    ledRojo = !ledRojo; ponerLeds();
    Serial.println(F("[BOTON] pulsado: LED rojo conmutado, telemetria inmediata"));
    telemetriaPendiente = true;
  }

  // Datos tras '>': 8 bytes por vuelta. SoftwareSerial bloquea ~1 ms por byte,
  // asi loop() sigue atendiendo el pulsador y el monitor entre trozos.
  if (fase == F_ENVIANDO) {
    for (uint8_t k = 0; k < 8 && cuerpo[posEnvio]; k++) esp.write(cuerpo[posEnvio++]);
    if (!cuerpo[posEnvio]) { fase = F_ESPERA_ENVIADO; tLimite = ahora + 5000; }
  }

  // Plazos y reintentos de la maquina AT
  if (fase == F_INICIO && (long)(ahora - tReintento) >= 0) siguientePasoInicio();
  else if (fase == F_ESPERA_IPD4 && (long)(ahora - tLimite) >= 0) {   // el servidor no contesto
    char b[24]; snprintf_P(b, sizeof b, PSTR("AT+CIPCLOSE=%d"), enlace);
    Serial.println(F("[TELEMETRIA] sin respuesta del servidor"));
    tarea = T_CERRAR; enviarATbuf(b, F_ESPERA_OK, 3000);
  }
  else if ((fase == F_ESPERA_OK || fase == F_ESPERA_PROMPT || fase == F_ESPERA_ENVIADO) && (long)(ahora - tLimite) >= 0)
    fallo(F("tiempo agotado"));

  // Trabajo pendiente cuando el ESP-01 esta libre
  // Solo se empieza a transmitir si el ESP-01 lleva 25 ms callado: asi sus
  // avisos (CONNECT, +IPD) casi nunca chocan con una orden del UNO.
  if (servidorListo && fase == F_LIBRE && ipdRestan < 0 && millis() - tUltimoByteEsp >= 25) {
    int8_t conDatos = -1;
    for (uint8_t i = 0; i < 4; i++) if (porLeer[i]) { conDatos = i; break; }
    bool tocaTelemetria = telemetriaPendiente || ahora - tUltimaTelemetria >= PERIODO_TELEMETRIA;
    if (nCola > 0) empezarRespuesta();
    else if (tocaTelemetria) {           // antes que las peticiones nuevas: con carga continua
      telemetriaPendiente = false;       // de peticiones la telemetria no se aplaza
      tUltimaTelemetria = ahora; empezarTelemetria();
    }
    else if (conDatos >= 0) {                              // leer la peticion guardada
      char b[32];
      uint16_t n = porLeer[conDatos]; porLeer[conDatos] = 0;
      snprintf_P(b, sizeof b, PSTR("AT+CIPRECVDATA=%d,%u"), conDatos, n);
      enlace = conDatos; tarea = T_RECIBIR; enviarATbuf(b, F_ESPERA_OK, 3000);
    }
    else if (ahora - tSondeo >= 1000) {                    // sondeo: avisos perdidos y estado Wi-Fi
      tSondeo = ahora; tarea = T_SONDEO; silencio = silencioPermitido;
      if (++sondeos % 5 == 0) enviarAT(F("AT+CIPSTATUS"), F_ESPERA_OK, 2000);
      else enviarAT(F("AT+CIPRECVLEN?"), F_ESPERA_OK, 2000);
    }
  }

  if (ahora - tVentana >= 1000) {
    uint32_t ventanaUs = (ahora - tVentana) * 1000UL;
    cli(); uint32_t dormidoUs = ticksDormido / 2; ticksDormido = 0; sei();
    cpuX10 = (dormidoUs >= ventanaUs) ? 0 : (uint16_t)(1000UL - dormidoUs * 1000ULL / ventanaUs);
    loopsPorSeg = loops; loops = 0; tVentana = ahora;
  }

  dormir();
}
