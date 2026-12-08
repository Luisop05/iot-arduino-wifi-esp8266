# Uso práctico de Arduino – Entrega final: Wi-Fi con ESP8266 (ESP-01)

**Módulo Internet de las cosas — Politécnico Grancolombiano**
Luis Eduardo Ortiz Perea · leduortiz@poligran.edu.co · Tutor: Jesús Antonio Figueroa Guerrero

Un Arduino UNO se conecta por Wi-Fi mediante un módulo ESP8266 ESP-01 (firmware de comandos AT), cableado según la Fig. 3 de la guía, y envía y recibe datos por IP: sirve una API HTTP en el puerto 80 y envía telemetría JSON a un servidor. Una sola orden enciende los dos LED (`/ambos/1` o `A1`) y otra los apaga (`/ambos/0` o `A0`); si se pierde la red, los LED se apagan (modo seguro, distinto de la orden).

- **Artículo (IEEE):** [`docs/articulo/EntregaFinal_Arduino_IEEE_Ortiz_Perea.pdf`](docs/articulo/EntregaFinal_Arduino_IEEE_Ortiz_Perea.pdf)
- **Simulación en Wokwi:** https://wokwi.com/projects/482845480137684993 (archivos en [`wokwi/`](wokwi/))

## Circuito

| ESP-01 | Arduino UNO | Nota |
|---|---|---|
| TX | D2 (RX de SoftwareSerial) | directo (3,3 V es "1" para el UNO) |
| RX | D3 (TX de SoftwareSerial) | en montaje físico, **divisor 1 kΩ / 2 kΩ** (5 V → 3,3 V) |
| VCC, CH_PD | 3,3 V | en montaje físico, **regulador de 3,3 V** (el pin 3,3 V del UNO da ~50 mA) |
| GND | GND | |

LED verde en D6 y LED rojo en D7 (220 Ω a GND); pulsador en D4 a GND (pull-up interno). Wokwi reproduce el circuito de la guía tal cual.

![Esquema](figuras/fig_esquema.png)

## Órdenes

| HTTP GET | Monitor serie | Efecto |
|---|---|---|
| `/v/1`, `/v/0` | `V1`, `V0` | LED verde on/off |
| `/r/1`, `/r/0` | `R1`, `R0` | LED rojo on/off |
| **`/ambos/1`** | **`A1`** | **una sola orden enciende los dos LED** |
| **`/ambos/0`** | **`A0`** | **una sola orden apaga los dos LED** |
| `/estado` | `S` | estado en JSON |

Respuesta: `{"ok":true,"orden":"A1","v":1,"r":1,"btn":0,"wifi":1,"ip":"192.168.1.50","t_ms":..,"cpu":..,"loops":..,"peticiones":..}`.
Telemetría: `POST` JSON cada 10 s y al pulsar el botón.

## Probarlo en Wokwi

Pulse ▶, espere a `[WIFI] servidor HTTP listo` y escriba en el monitor serie:

```
GET /ambos/1      un cliente de la red pide http://192.168.1.50/ambos/1
GET /ambos/0
GET /estado
WIFI OFF          cae el punto de acceso (los LED se apagan: modo seguro)
WIFI ON           vuelve el punto de acceso
A1 / A0 / S       órdenes directas al UNO por USB
```

Wokwi no ejecuta el ESP8266 junto a un UNO (no admite dos microcontroladores en un proyecto), así que el ESP-01 es un **chip personalizado** (`wokwi/esp01-at.chip.c`) que responde a los mismos comandos AT que usa el firmware y que hace de "red" desde el monitor serie. No hay red real en Wokwi: la conectividad con sockets TCP reales se verifica en el banco simavr.

## Estructura

```
firmware/
  wifi_esp01/wifi_esp01.ino    firmware (máquina de estados AT, servidor HTTP, telemetría, modo seguro, medición de CPU)
  Makefile.mk                  compila con avr-gcc y el núcleo oficial ArduinoCore-avr (RED=banco: red del banco de pruebas)
testbench/
  tb_esp01.c                   banco en simavr: modelo del ESP-01 bit a bit en D2/D3, unido a sockets TCP reales
  simavr-uart-paridad.patch    corrección del UART de simavr 1.6 (ver entrega 2)
wokwi/
  sketch.ino, diagram.json     proyecto Wokwi (sketch idéntico a firmware/)
  esp01-at.chip.c/.json        chip personalizado: ESP-01 con comandos AT
scripts/
  prueba_ip.py                 una ejecución de 150 s: servidor de telemetría + clientes HTTP + caída del Wi-Fi
  campana.sh                   tres repeticiones -> datos/rep1..rep3
  demo_curl.sh                 demostración con curl -> datos/demo_curl
  analisis.py                  -> datos/resultados.json
  figuras.py, esquema.py, fig_wokwi.py, fig_terminal.py   figuras del artículo
datos/rep<k>/                  registros originales
  trafico_at.csv               cada línea AT entre UNO y ESP-01
  monitor_serie.csv            todo lo que el UNO escribió por USB
  pines.csv                    cambios de los LED y del pulsador (tiempo simulado y real)
  red.csv                      conexiones TCP, datos y eventos (caída, botón, órdenes serie)
  peticiones.json              cada petición HTTP: fase, ruta, código, JSON, RTT
  telemetria_recibida.json     lo que recibió el servidor de telemetría
  cpu_referencia.csv           CPU real del ATmega328P por segundo (ciclos activos/dormidos de simavr)
  host.csv                     CPU y memoria del proceso de simulación (psutil)
capturas/                      capturas de Wokwi
figuras/                       figuras del artículo
docs/articulo/                 generador (articulo.js), .docx y .pdf
```

## Reproducir

```sh
# firmware (necesita avr-gcc y ArduinoCore-avr en ../../ArduinoCore-avr, o CORE=...)
make -C firmware -f Makefile.mk RED=banco
# banco (simavr 1.6 con el parche; SIMAVR_SRC=...)
make -C testbench -f Makefile.mk
./scripts/campana.sh && python3 scripts/analisis.py && python3 scripts/figuras.py
./scripts/demo_curl.sh
```

## Resultados (3 repeticiones de 150 s)

- RTT mediano: 585 ms (`/estado`, n = 120) y 587 ms (`/ambos`, n = 60); ningún fallo fuera del corte de red.
- Las 60 órdenes `/ambos` cambiaron los dos LED con 4–5 µs de diferencia (dos escrituras consecutivas).
- 4 peticiones simultáneas: todas 200, atendidas en serie.
- Pulsador → telemetría en 480 ms; 13/13 telemetrías por repetición, con respuesta 200.
- Caída del punto de acceso → LED apagados en 17 ms; servicio recuperado solo 6–8 s después de volver la red.
- CPU del UNO: 8 % en reposo, 86 % con carga continua (SoftwareSerial).
