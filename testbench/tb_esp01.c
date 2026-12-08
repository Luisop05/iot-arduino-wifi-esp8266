/*
 * Banco de pruebas en simavr - Entrega final (Arduino UNO + ESP8266 ESP-01).
 *
 * Carga el ELF del firmware en un ATmega328P a 16 MHz y le conecta:
 *  - Un modelo del ESP-01 con el firmware AT de Espressif, unido al UNO por la
 *    UART por software de D2 (RX del UNO) y D3 (TX del UNO) a 9600 baudios. La
 *    trama se genera y se decodifica bit a bit en los pines, igual que la ve
 *    la biblioteca SoftwareSerial.
 *  - Una red IP REAL: el "puerto 80 del ESP-01" es un socket TCP que escucha en
 *    el anfitrion (por defecto 127.0.0.1:8080), y AT+CIPSTART abre una conexion
 *    TCP real hacia el servidor de telemetria (por defecto 127.0.0.1:9000). Asi
 *    cualquier cliente HTTP del anfitrion (curl, Python, un navegador) habla con
 *    el Arduino simulado y el Arduino envia datos a un servidor real.
 *  - El monitor serie USB (UART0, 115200 baudios), un pulsador en D4 y el
 *    registro de los LED (D6, D7) y del tiempo que la CPU pasa dormida.
 *
 * La radio Wi-Fi no se simula: la "red" es la pila TCP/IP del anfitrion.
 *
 * Uso: tb_esp01 fw.elf dir_salida [--dur s] [--http puerto] [--telem puerto]
 *        [--caida t_ini,t_fin] [--pulsar t] [--serie t:orden] ...
 *   Los tiempos son segundos simulados. simavr se sincroniza con el reloj real
 *   mientras el AVR duerme, de modo que el tiempo simulado sigue al real.
 */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <fcntl.h>
#include <time.h>
#include <unistd.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/socket.h>
#include <simavr/sim_avr.h>
#include <simavr/sim_elf.h>
#include <simavr/avr_uart.h>
#include <simavr/avr_ioport.h>
#include <simavr/avr_extint.h>

#define F_CPU 16000000ULL
#define US(c) ((double)(c) * 1e6 / F_CPU)
#define MS(c) ((double)(c) * 1e3 / F_CPU)
#define CYC_MS(ms) ((avr_cycle_count_t)((ms) * (F_CPU / 1000.0)))
#define BAUD_ESP 9600

static avr_t *avr;
static avr_irq_t *irq_d2, *irq_boton;
static FILE *f_pc, *f_at, *f_pin, *f_cpu, *f_red;
static double t0_real;
static double reloj(void) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return ts.tv_sec + ts.tv_nsec * 1e-9; }
static double treal(void) { return reloj() - t0_real; }

/* ===================== pines externos (D2 = RX del UNO, D4 = boton) ===================== */
static int nivel_d2 = 1, nivel_boton = 1;
static void fijar_externos(void) {
	avr_ioport_external_t e = { .name = 'D', .mask = (1 << 2) | (1 << 4), .value = (nivel_d2 << 2) | (nivel_boton << 4) };
	avr_ioctl(avr, AVR_IOCTL_IOPORT_SET_EXTERNAL('D'), &e);
}
static void poner_d2(int v) { nivel_d2 = v; fijar_externos(); avr_raise_irq(irq_d2, v); }
static void poner_boton(int v) { nivel_boton = v; fijar_externos(); avr_raise_irq(irq_boton, v); }

/* ===================== ESP -> UNO: generador de tramas en D2 ===================== */
static const double ciclos_bit = (double)F_CPU / BAUD_ESP;
#define QN 65536
static uint8_t txq[QN]; static unsigned txh = 0, txt = 0;
static int tx_bit = -1; static uint8_t tx_byte; static double tx_t;   /* -1 = libre */
static uint64_t bytes_esp_a_uno = 0;

static avr_cycle_count_t gen_bit(avr_t *a, avr_cycle_count_t when, void *p) {
	if (tx_bit < 0) {
		if (txh == txt) return 0;
		tx_byte = txq[txh]; txh = (txh + 1) % QN;
		tx_bit = 0; tx_t = when;
		poner_d2(0);                                   /* bit de inicio */
	} else if (tx_bit < 8) {
		poner_d2((tx_byte >> tx_bit) & 1); tx_bit++;
	} else {
		poner_d2(1); tx_bit = -1; bytes_esp_a_uno++;   /* bit de parada */
	}
	tx_t += ciclos_bit;
	return (avr_cycle_count_t)tx_t > when ? (avr_cycle_count_t)tx_t : when + 1;
}
static char linea_log_tx[512]; static int n_log_tx = 0;
static void log_linea(char *buf, int *n, uint8_t c, const char *dir) {
	if (c == '\n' || *n >= 500) {
		buf[*n] = 0;
		if (*n) fprintf(f_at, "%.3f,%.3f,%s,\"%s\"\n", MS(avr->cycle), treal() * 1e3, dir, buf);
		*n = 0;
	} else if (c != '\r') buf[(*n)++] = (c >= 32 && c < 127 && c != '"') ? c : '.';
}
static void esp_envia(const void *d, int n) {
	const uint8_t *b = d;
	int vacia = (txh == txt) && tx_bit < 0;
	for (int i = 0; i < n; i++) { txq[txt] = b[i]; txt = (txt + 1) % QN; log_linea(linea_log_tx, &n_log_tx, b[i], "ESP>UNO"); }
	if (vacia && n) avr_cycle_timer_register(avr, 1, gen_bit, NULL);
}
static void esp_envia_s(const char *s) { esp_envia(s, strlen(s)); }

/* ===================== UNO -> ESP: decodificador de tramas en D3 ===================== */
static int nivel_d3 = 1, rx_bit = -1; static uint8_t rx_byte; static double rx_t;
static uint64_t bytes_uno_a_esp = 0, errores_trama = 0;
static void esp_recibe(uint8_t c);
static avr_cycle_count_t muestrear(avr_t *a, avr_cycle_count_t when, void *p) {
	if (rx_bit < 8) { if (nivel_d3) rx_byte |= 1 << rx_bit; rx_bit++; }
	else {                                             /* bit de parada */
		if (!nivel_d3) errores_trama++;
		rx_bit = -1; bytes_uno_a_esp++; esp_recibe(rx_byte); return 0;
	}
	rx_t += ciclos_bit;
	return (avr_cycle_count_t)rx_t;
}
static void d3_cambia(struct avr_irq_t *irq, uint32_t v, void *p) {
	int ant = nivel_d3; nivel_d3 = v ? 1 : 0;
	if (ant == 1 && nivel_d3 == 0 && rx_bit < 0) {     /* flanco de inicio */
		rx_bit = 0; rx_byte = 0; rx_t = avr->cycle + 1.5 * ciclos_bit;
		avr_cycle_timer_register(avr, (avr_cycle_count_t)(1.5 * ciclos_bit), muestrear, NULL);
	}
}

/* ===================== modelo del firmware AT del ESP-01 ===================== */
#define NENL 5
static int puerto_http = 8080, puerto_telem = 9000;
static int sock_srv = -1, sock_enl[NENL] = {-1, -1, -1, -1, -1};
static int eco = 1, modo_mux = 0, servidor_on = 0, wifi = 0, ap_disponible = 1, pasivo = 0;
/* Recepcion pasiva (AT+CIPRECVMODE=1): datos TCP guardados por enlace */
#define TAMB 8192
static char rbuf[NENL][TAMB]; static int rlen[NENL];
static char cmd[512]; static int n_cmd = 0;
static int datos_restan = 0, datos_enl = -1; static char datos_buf[2048]; static int n_datos = 0;
static char linea_log_rx[512]; static int n_log_rx = 0;
static int conexiones_http = 0, envios_ok = 0, conexiones_cliente = 0, cliente_fallos = 0;

/* Respuestas diferidas: el ESP real tarda algo en contestar */
typedef struct { avr_cycle_count_t cuando; char txt[256]; int accion; int arg; char *bin; int nbin; } diferida_t;
#define ND 64
static diferida_t dif[ND]; static int n_dif = 0;
enum { A_NADA, A_WIFI_ON, A_CERRAR, A_SEND_DATOS };
static void programar(double ms, const char *txt, int accion, int arg) {
	if (n_dif >= ND) return;
	avr_cycle_count_t base = avr->cycle;
	for (int i = 0; i < n_dif; i++) if (dif[i].cuando > base) base = dif[i].cuando;  /* en orden */
	dif[n_dif].cuando = base + CYC_MS(ms);
	snprintf(dif[n_dif].txt, sizeof dif[n_dif].txt, "%s", txt);
	dif[n_dif].accion = accion; dif[n_dif].arg = arg; dif[n_dif].bin = NULL; n_dif++;
}
static void programar_bin(double ms, const char *d, int n) {
	programar(ms, "", 0, 0);
	if (n_dif && dif[n_dif - 1].txt[0] == 0) { dif[n_dif - 1].bin = malloc(n); memcpy(dif[n_dif - 1].bin, d, n); dif[n_dif - 1].nbin = n; }
}
static void cerrar_enlace(int id, int avisar) {
	if (id < 0 || id >= NENL || sock_enl[id] < 0) return;
	close(sock_enl[id]); sock_enl[id] = -1; rlen[id] = 0;
	fprintf(f_red, "%.3f,%.3f,cierre,%d\n", MS(avr->cycle), treal() * 1e3, id);
	if (avisar) { char b[32]; snprintf(b, sizeof b, "%d,CLOSED\r\n", id); esp_envia_s(b); }
}
static void ejecutar_diferidas(void) {
	while (n_dif && dif[0].cuando <= avr->cycle) {
		diferida_t d = dif[0];
		memmove(dif, dif + 1, (n_dif - 1) * sizeof dif[0]); n_dif--;
		if (d.accion == A_WIFI_ON) wifi = 1;
		if (d.accion == A_CERRAR) cerrar_enlace(d.arg, 0);
		if (d.bin) { esp_envia(d.bin, d.nbin); free(d.bin); } else esp_envia_s(d.txt);
	}
}

static int conectar_telemetria(void) {
	int s = socket(AF_INET, SOCK_STREAM, 0);
	struct sockaddr_in a = { .sin_family = AF_INET, .sin_port = htons(puerto_telem) };
	inet_pton(AF_INET, "127.0.0.1", &a.sin_addr);
	if (connect(s, (struct sockaddr *)&a, sizeof a) < 0) { close(s); return -1; }
	fcntl(s, F_SETFL, O_NONBLOCK);
	int uno = 1; setsockopt(s, IPPROTO_TCP, TCP_NODELAY, &uno, sizeof uno);
	return s;
}

static void procesar_comando(char *c) {
	char b[256];
	if (!strcmp(c, "AT")) programar(2, "\r\nOK\r\n", 0, 0);
	else if (!strcmp(c, "ATE0")) { eco = 0; programar(2, "\r\nOK\r\n", 0, 0); }
	else if (!strcmp(c, "ATE1")) { eco = 1; programar(2, "\r\nOK\r\n", 0, 0); }
	else if (!strncmp(c, "AT+CWMODE=", 10)) programar(2, "\r\nOK\r\n", 0, 0);
	else if (!strncmp(c, "AT+CWJAP=", 9)) {
		if (ap_disponible) {
			programar(1500, "WIFI CONNECTED\r\n", 0, 0);
			programar(1000, "WIFI GOT IP\r\n", A_WIFI_ON, 0);
			programar(5, "\r\nOK\r\n", 0, 0);
		} else programar(3000, "+CWJAP:3\r\n\r\nFAIL\r\n", 0, 0);
	}
	else if (!strncmp(c, "AT+CIPMUX=", 10)) { modo_mux = atoi(c + 10); programar(2, "\r\nOK\r\n", 0, 0); }
	else if (!strncmp(c, "AT+CIPRECVMODE=", 15)) { pasivo = atoi(c + 15); programar(2, "\r\nOK\r\n", 0, 0); }
	else if (!strcmp(c, "AT+CIPRECVLEN?")) {
		snprintf(b, sizeof b, "+CIPRECVLEN:%d,%d,%d,%d,%d\r\n\r\nOK\r\n", rlen[0], rlen[1], rlen[2], rlen[3], rlen[4]);
		programar(2, b, 0, 0);
	}
	else if (!strncmp(c, "AT+CIPRECVDATA=", 15)) {
		int id = atoi(c + 15); char *k = strchr(c + 15, ','); int n = k ? atoi(k + 1) : 0;
		if (id < 0 || id >= NENL || rlen[id] == 0 || n <= 0) programar(2, "\r\nERROR\r\n", 0, 0);
		else {
			if (n > rlen[id]) n = rlen[id];
			static char gran[TAMB + 64];
			int h = snprintf(gran, sizeof gran, "+CIPRECVDATA,%d:", n);
			memcpy(gran + h, rbuf[id], n); memcpy(gran + h + n, "\r\nOK\r\n", 6);
			memmove(rbuf[id], rbuf[id] + n, rlen[id] - n); rlen[id] -= n;
			fprintf(f_red, "%.3f,%.3f,lectura_pasiva,%d,%d\n", MS(avr->cycle), treal() * 1e3, id, n);
			programar_bin(3, gran, h + n + 6);
		}
	}
	else if (!strcmp(c, "AT+CIPSTATUS")) programar(3, wifi ? "STATUS:3\r\n\r\nOK\r\n" : "STATUS:5\r\n\r\nOK\r\n", 0, 0);
	else if (!strncmp(c, "AT+CIPSERVER=", 13)) { servidor_on = atoi(c + 13); programar(3, "\r\nOK\r\n", 0, 0); }
	else if (!strcmp(c, "AT+CIFSR")) {
		if (wifi) programar(5, "+CIFSR:STAIP,\"192.168.1.50\"\r\n+CIFSR:STAMAC,\"5c:cf:7f:00:00:50\"\r\n\r\nOK\r\n", 0, 0);
		else programar(5, "+CIFSR:STAIP,\"0.0.0.0\"\r\n\r\nOK\r\n", 0, 0);
	}
	else if (!strncmp(c, "AT+CIPSTART=", 12)) {
		int id = atoi(c + 12);
		conexiones_cliente++;
		if (!wifi || id < 0 || id >= NENL || sock_enl[id] >= 0 || (sock_enl[id] = conectar_telemetria()) < 0) {
			cliente_fallos++; programar(20, "\r\nERROR\r\nCLOSED\r\n", 0, 0);
		} else {
			fprintf(f_red, "%.3f,%.3f,conexion_saliente,%d\n", MS(avr->cycle), treal() * 1e3, id);
			snprintf(b, sizeof b, "%d,CONNECT\r\n\r\nOK\r\n", id); programar(15, b, 0, 0);
		}
	}
	else if (!strncmp(c, "AT+CIPSEND=", 11)) {
		int id = atoi(c + 11); char *k = strchr(c + 11, ','); int n = k ? atoi(k + 1) : 0;
		if (id < 0 || id >= NENL || sock_enl[id] < 0 || n <= 0 || n > 2048) programar(2, "\r\nERROR\r\n", 0, 0);
		else { datos_enl = id; datos_restan = n; n_datos = 0; programar(2, "\r\nOK\r\n> ", 0, 0); }
	}
	else if (!strncmp(c, "AT+CIPCLOSE=", 12)) {
		int id = atoi(c + 12);
		snprintf(b, sizeof b, "%d,CLOSED\r\n\r\nOK\r\n", id); programar(5, b, A_CERRAR, id);
	}
	else programar(2, "\r\nERROR\r\n", 0, 0);
}

static void esp_recibe(uint8_t c) {
	log_linea(linea_log_rx, &n_log_rx, c, "UNO>ESP");
	if (datos_restan > 0) {                         /* datos tras '>' */
		datos_buf[n_datos++] = c;
		if (--datos_restan == 0) {
			int id = datos_enl, ok = sock_enl[id] >= 0 && send(sock_enl[id], datos_buf, n_datos, MSG_NOSIGNAL) == n_datos;
			char b[64];
			if (ok) { envios_ok++; snprintf(b, sizeof b, "\r\nRecv %d bytes\r\n\r\nSEND OK\r\n", n_datos); }
			else snprintf(b, sizeof b, "\r\nRecv %d bytes\r\n\r\nSEND FAIL\r\n", n_datos);
			fprintf(f_red, "%.3f,%.3f,envio_%s,%d,%d\n", MS(avr->cycle), treal() * 1e3, ok ? "ok" : "fallo", id, n_datos);
			programar(5, b, 0, 0);
		}
		return;
	}
	if (eco) { uint8_t e = c; esp_envia(&e, 1); }
	if (c == '\n') {
		if (n_cmd && cmd[n_cmd - 1] == '\r') n_cmd--;
		cmd[n_cmd] = 0; if (n_cmd) procesar_comando(cmd); n_cmd = 0;
	} else if (n_cmd < (int)sizeof cmd - 1) cmd[n_cmd++] = c;
}

/* Red: se consulta cada milisegundo simulado */
static int abrir_servidor(void) {
	int s = socket(AF_INET, SOCK_STREAM, 0), uno = 1;
	setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &uno, sizeof uno);
	struct sockaddr_in a = { .sin_family = AF_INET, .sin_port = htons(puerto_http) };
	inet_pton(AF_INET, "127.0.0.1", &a.sin_addr);
	if (bind(s, (struct sockaddr *)&a, sizeof a) < 0 || listen(s, 8) < 0) { perror("servidor"); exit(1); }
	fcntl(s, F_SETFL, O_NONBLOCK);
	return s;
}
static avr_cycle_count_t sondear_red(avr_t *a, avr_cycle_count_t when, void *p) {
	ejecutar_diferidas();
	int c;
	while ((c = accept(sock_srv, NULL, NULL)) >= 0) {
		int id = -1;
		if (wifi && servidor_on && modo_mux) for (int i = 0; i < 4; i++) if (sock_enl[i] < 0) { id = i; break; }
		if (id < 0) { close(c); fprintf(f_red, "%.3f,%.3f,rechazo,-1\n", MS(when), treal() * 1e3); continue; }
		fcntl(c, F_SETFL, O_NONBLOCK);
		int uno = 1; setsockopt(c, IPPROTO_TCP, TCP_NODELAY, &uno, sizeof uno);
		sock_enl[id] = c; conexiones_http++;
		fprintf(f_red, "%.3f,%.3f,conexion_entrante,%d\n", MS(when), treal() * 1e3, id);
		char b[32]; snprintf(b, sizeof b, "%d,CONNECT\r\n", id); esp_envia_s(b);
	}
	for (int id = 0; id < NENL; id++) {
		if (sock_enl[id] < 0) continue;
		char buf[1024]; int n = recv(sock_enl[id], buf, sizeof buf, 0);
		if (n > 0) {
			char h[48];
			fprintf(f_red, "%.3f,%.3f,datos_entrantes,%d,%d\n", MS(when), treal() * 1e3, id, n);
			if (pasivo) {                    /* se guardan; solo se avisa */
				if (rlen[id] + n > TAMB) n = TAMB - rlen[id];
				memcpy(rbuf[id] + rlen[id], buf, n); rlen[id] += n;
				snprintf(h, sizeof h, "+IPD,%d,%d\r\n", id, n); esp_envia_s(h);
			} else {
				snprintf(h, sizeof h, "\r\n+IPD,%d,%d:", id, n); esp_envia_s(h); esp_envia(buf, n);
			}
		} else if (n == 0) {
			/* el cliente cerro: en modo pasivo se conservan los datos ya guardados
			   hasta que el UNO cierre el enlace (como el firmware AT real) */
			if (pasivo && rlen[id]) { shutdown(sock_enl[id], SHUT_RD); continue; }
			cerrar_enlace(id, 1);
		}
	}
	return when + CYC_MS(1);
}

/* Caida y retorno del punto de acceso */
static void caida_wifi(void) {
	ap_disponible = 0; wifi = 0;
	for (int i = 0; i < NENL; i++) cerrar_enlace(i, 1);
	esp_envia_s("WIFI DISCONNECT\r\n");
	fprintf(f_red, "%.3f,%.3f,ap_caido,-1\n", MS(avr->cycle), treal() * 1e3);
}

/* ===================== monitor serie USB y LED ===================== */
static char lin_pc[512]; static int n_pc = 0;
static avr_irq_t *uart0_in;
static void uart0_sale(struct avr_irq_t *irq, uint32_t v, void *p) {
	if (v == '\r') return;
	if (v == '\n' || n_pc > 500) { lin_pc[n_pc] = 0; fprintf(f_pc, "%.3f,%.3f,\"%s\"\n", MS(avr->cycle), treal() * 1e3, lin_pc); fflush(f_pc); n_pc = 0; return; }
	lin_pc[n_pc++] = (v == '"') ? '\'' : v;
}
static void pin_cambia(struct avr_irq_t *irq, uint32_t v, void *p) {
	fprintf(f_pin, "%.3f,%.3f,%s,%u\n", MS(avr->cycle), treal() * 1e3, (const char *)p, v); fflush(f_pin);
}

/* ===================== guion de eventos ===================== */
enum { E_CAIDA, E_RETORNO, E_PULSAR, E_SOLTAR, E_SERIE };
typedef struct { double ms; int tipo; char txt[16]; } evento_t;
static evento_t ev[64]; static int n_ev = 0, i_ev = 0;
static char serie_q[256]; static int serie_h = 0, serie_n = 0;
static avr_cycle_count_t serie_byte(avr_t *a, avr_cycle_count_t when, void *p) {
	if (serie_h >= serie_n) { serie_h = serie_n = 0; return 0; }
	avr_raise_irq(uart0_in, (uint8_t)serie_q[serie_h++]);
	return when + CYC_MS(0.1);
}
static avr_cycle_count_t despachar(avr_t *a, avr_cycle_count_t when, void *p) {
	while (i_ev < n_ev && CYC_MS(ev[i_ev].ms) <= when) {
		evento_t *e = &ev[i_ev++];
		fprintf(f_red, "%.3f,%.3f,evento_%d,%s\n", MS(when), treal() * 1e3, e->tipo, e->txt);
		switch (e->tipo) {
		case E_CAIDA: caida_wifi(); break;
		case E_RETORNO: ap_disponible = 1; break;
		case E_PULSAR: poner_boton(0); break;
		case E_SOLTAR: poner_boton(1); break;
		case E_SERIE: {
			int vacia = serie_h >= serie_n;
			serie_n += snprintf(serie_q + serie_n, sizeof serie_q - serie_n, "%s\n", e->txt);
			if (vacia) avr_cycle_timer_register(avr, 1, serie_byte, NULL);
			break;
		}
		}
	}
	return i_ev < n_ev ? CYC_MS(ev[i_ev].ms) : 0;
}
static int cmp_ev(const void *a, const void *b) { double x = ((evento_t *)a)->ms, y = ((evento_t *)b)->ms; return (x > y) - (x < y); }

int main(int argc, char **argv) {
	if (argc < 3) { fprintf(stderr, "uso: %s fw.elf dir [opciones]\n", argv[0]); return 1; }
	const char *dir = argv[2]; double dur = 120;
	for (int i = 3; i < argc; i++) {
		if (!strcmp(argv[i], "--dur")) dur = atof(argv[++i]);
		else if (!strcmp(argv[i], "--http")) puerto_http = atoi(argv[++i]);
		else if (!strcmp(argv[i], "--telem")) puerto_telem = atoi(argv[++i]);
		else if (!strcmp(argv[i], "--caida")) {
			double a, b; sscanf(argv[++i], "%lf,%lf", &a, &b);
			ev[n_ev++] = (evento_t){a * 1000, E_CAIDA, "caida"}; ev[n_ev++] = (evento_t){b * 1000, E_RETORNO, "retorno"};
		} else if (!strcmp(argv[i], "--pulsar")) {
			double t = atof(argv[++i]);
			/* rebotes de contacto: 7 cambios en 3,6 ms (termina pulsado), luego 300 ms pulsado */
			static const double d[] = {0, 0.3, 0.8, 1.4, 2.2, 3.0, 3.6};
			for (int k = 0; k < 7; k++) ev[n_ev++] = (evento_t){t * 1000 + d[k], k % 2 ? E_SOLTAR : E_PULSAR, "boton"};
			ev[n_ev++] = (evento_t){t * 1000 + 300, E_SOLTAR, "boton"};
		} else if (!strcmp(argv[i], "--serie")) {
			double t; char o[16]; sscanf(argv[++i], "%lf:%15s", &t, o);
			ev[n_ev] = (evento_t){t * 1000, E_SERIE, ""}; snprintf(ev[n_ev].txt, 16, "%s", o); n_ev++;
		}
	}
	qsort(ev, n_ev, sizeof ev[0], cmp_ev);

	elf_firmware_t fw; memset(&fw, 0, sizeof fw);
	if (elf_read_firmware(argv[1], &fw)) { fprintf(stderr, "no se pudo leer %s\n", argv[1]); return 1; }
	avr = avr_make_mcu_by_name("atmega328p"); avr_init(avr);
	avr->frequency = F_CPU; avr_load_firmware(avr, &fw); avr->log = LOG_ERROR;

	char ruta[512];
#define ABRE(f, n, cab) snprintf(ruta, sizeof ruta, "%s/%s", dir, n); f = fopen(ruta, "w"); fprintf(f, cab); setvbuf(f, NULL, _IOLBF, 0)
	ABRE(f_pc, "monitor_serie.csv", "t_sim_ms,t_real_ms,linea\n");
	ABRE(f_at, "trafico_at.csv", "t_sim_ms,t_real_ms,sentido,linea\n");
	ABRE(f_pin, "pines.csv", "t_sim_ms,t_real_ms,pin,valor\n");
	ABRE(f_cpu, "cpu_referencia.csv", "t_s,cpu_pct,t_real_s\n");
	ABRE(f_red, "red.csv", "t_sim_ms,t_real_ms,evento,enlace,bytes\n");

	uint32_t flags = 0; avr_ioctl(avr, AVR_IOCTL_UART_SET_FLAGS('0'), &flags);
	uart0_in = avr_io_getirq(avr, AVR_IOCTL_UART_GETIRQ('0'), UART_IRQ_INPUT);
	avr_irq_register_notify(avr_io_getirq(avr, AVR_IOCTL_UART_GETIRQ('0'), UART_IRQ_OUTPUT), uart0_sale, NULL);
	irq_d2 = avr_io_getirq(avr, AVR_IOCTL_IOPORT_GETIRQ('D'), 2);
	irq_boton = avr_io_getirq(avr, AVR_IOCTL_IOPORT_GETIRQ('D'), 4);
	avr_irq_register_notify(avr_io_getirq(avr, AVR_IOCTL_IOPORT_GETIRQ('D'), 3), d3_cambia, NULL);
	avr_irq_register_notify(avr_io_getirq(avr, AVR_IOCTL_IOPORT_GETIRQ('D'), 6), pin_cambia, "LED_VERDE");
	avr_irq_register_notify(avr_io_getirq(avr, AVR_IOCTL_IOPORT_GETIRQ('D'), 7), pin_cambia, "LED_ROJO");
	/* D2 es INT0: sin esto simavr sondea la interrupcion por nivel en cada ciclo */
	avr_extint_set_strict_lvl_trig(avr, 0, 0); avr_extint_set_strict_lvl_trig(avr, 1, 0);
	fijar_externos(); avr_raise_irq(irq_d2, 1); avr_raise_irq(irq_boton, 1);

	sock_srv = abrir_servidor();
	avr_cycle_timer_register(avr, CYC_MS(1), sondear_red, NULL);
	if (n_ev) avr_cycle_timer_register(avr, CYC_MS(ev[0].ms) + 1, despachar, NULL);
	printf("ESP-01 simulado: http://127.0.0.1:%d/  telemetria -> 127.0.0.1:%d\n", puerto_http, puerto_telem); fflush(stdout);

	avr_cycle_count_t fin = (avr_cycle_count_t)(dur * F_CPU), dormido = 0, dormido_ant = 0, ciclo_ant = 0, sig = F_CPU;
	t0_real = reloj();
	int estado = cpu_Running;
	while (avr->cycle < fin && estado != cpu_Done && estado != cpu_Crashed) {
		avr_cycle_count_t c0 = avr->cycle; int antes = avr->state;
		estado = avr_run(avr);
		if (antes == cpu_Sleeping) dormido += avr->cycle - c0;
		if (avr->cycle >= sig) {
			avr_cycle_count_t tot = avr->cycle - ciclo_ant, dor = dormido - dormido_ant;
			fprintf(f_cpu, "%.3f,%.2f,%.3f\n", avr->cycle / (double)F_CPU, 100.0 * (tot - dor) / tot, treal());
			ciclo_ant = avr->cycle; dormido_ant = dormido; sig += F_CPU;
		}
	}
	double tr = treal();
	snprintf(ruta, sizeof ruta, "%s/resumen.json", dir);
	FILE *fr = fopen(ruta, "w");
	fprintf(fr, "{\n \"t_simulado_s\": %.3f,\n \"t_real_s\": %.3f,\n \"cpu_activa_pct_global\": %.3f,\n"
	        " \"bytes_uno_a_esp\": %llu,\n \"bytes_esp_a_uno\": %llu,\n \"errores_trama\": %llu,\n"
	        " \"conexiones_http\": %d,\n \"envios_ok\": %d,\n \"conexiones_cliente\": %d,\n \"cliente_fallos\": %d\n}\n",
	        avr->cycle / (double)F_CPU, tr, 100.0 * (avr->cycle - dormido) / avr->cycle,
	        (unsigned long long)bytes_uno_a_esp, (unsigned long long)bytes_esp_a_uno, (unsigned long long)errores_trama,
	        conexiones_http, envios_ok, conexiones_cliente, cliente_fallos);
	fclose(fr);
	printf("fin: %.1f s simulados en %.1f s reales\n", avr->cycle / (double)F_CPU, tr);
	return 0;
}
