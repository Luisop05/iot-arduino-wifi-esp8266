// Genera el articulo IEEE de la entrega final (docx) a partir de datos/resultados.json
// Uso: node articulo.js  ->  EntregaFinal_Arduino_IEEE_Ortiz_Perea.docx
const fs = require("fs");
const path = require("path");
const {
  Document, Packer, Paragraph, TextRun, ImageRun, Table, TableRow, TableCell, AlignmentType,
  SectionType, WidthType, BorderStyle, LineRuleType, ExternalHyperlink,
} = require("docx");

const RAIZ = path.resolve(__dirname, "../..");
const RES = JSON.parse(fs.readFileSync(path.join(RAIZ, "datos/resultados.json")));
const R = RES.repeticiones, AG = RES.agregado, R1 = R.rep1;
const cfg = JSON.parse(fs.readFileSync(path.join(__dirname, "config.json")));
const FIG = (n) => path.join(RAIZ, "figuras", n);

// ---------------------------------------------------------------- formato
function num(x, d = 1) {
  let [e, f] = Number(x).toFixed(d).split(".");
  if (e.replace("-", "").length > 4) e = e.replace(/\B(?=(\d{3})+(?!\d))/g, " ");
  return e + (f ? "," + f : "");
}
const pct = (x, d = 1) => num(x, d) + " %";
const FUENTE = "Times New Roman", T = 20;
function runs(texto, base = {}) {             // *cursiva*, **negrita**, `mono`
  const out = []; const re = /(\*\*[^*]+\*\*|\*[^*]+\*|`[^`]+`)/g; let i = 0, m;
  while ((m = re.exec(texto))) {
    if (m.index > i) out.push(new TextRun({ text: texto.slice(i, m.index), font: FUENTE, size: T, ...base }));
    const t = m[0];
    if (t.startsWith("**")) out.push(new TextRun({ text: t.slice(2, -2), bold: true, font: FUENTE, size: T, ...base }));
    else if (t.startsWith("*")) out.push(new TextRun({ text: t.slice(1, -1), italics: true, font: FUENTE, size: T, ...base }));
    else out.push(new TextRun({ text: t.slice(1, -1), font: "Courier New", size: (base.size || T) - 2 }));
    i = m.index + t.length;
  }
  if (i < texto.length) out.push(new TextRun({ text: texto.slice(i), font: FUENTE, size: T, ...base }));
  return out;
}
const P = (texto, o = {}) => new Paragraph({
  children: runs(texto, o.run || {}), alignment: o.align || AlignmentType.JUSTIFIED,
  indent: o.noIndent ? undefined : { firstLine: 202 },
  spacing: { after: 0, line: 228, lineRule: LineRuleType.AUTO, ...(o.spacing || {}) }, keepNext: o.keepNext,
});
const H1 = (romano, texto) => new Paragraph({
  children: [...(romano ? [new TextRun({ text: `${romano}. `, font: FUENTE, size: T })] : []),
    new TextRun({ text: texto.toUpperCase(), font: FUENTE, size: 16 })],
  alignment: AlignmentType.CENTER, spacing: { before: 160, after: 80 }, keepNext: true,
});
const H2 = (letra, texto) => new Paragraph({
  children: [new TextRun({ text: `${letra}. ${texto}`, italics: true, font: FUENTE, size: T })],
  spacing: { before: 100, after: 40 }, keepNext: true,
});
const VINETA = (texto) => new Paragraph({
  children: [new TextRun({ text: "•  ", font: FUENTE, size: T }), ...runs(texto)],
  alignment: AlignmentType.JUSTIFIED, indent: { left: 200, hanging: 160 }, spacing: { after: 0, line: 228 },
});
const CODIGO = (lineas) => lineas.map((l, k) => new Paragraph({
  children: [new TextRun({ text: l.length ? l : " ", font: "Courier New", size: 13 })],
  spacing: { after: 0, line: 170, before: k === 0 ? 60 : 0 },
}));
function tamImg(archivo, ancho) {
  const b = fs.readFileSync(FIG(archivo));
  return [ancho, Math.round(ancho * b.readUInt32BE(20) / b.readUInt32BE(16))];
}
let nFig = 0; const figNum = {};
function FIGURA(archivo, pie, ancho = 330) {
  nFig++; figNum[archivo] = nFig;
  const [w, h] = tamImg(archivo, ancho);
  return [
    new Paragraph({ children: [new ImageRun({ type: "png", data: fs.readFileSync(FIG(archivo)), transformation: { width: w, height: h } })],
      alignment: AlignmentType.CENTER, spacing: { before: 80, after: 40 }, keepNext: true }),
    new Paragraph({ children: [new TextRun({ text: `Fig. ${nFig}. `, font: FUENTE, size: 16 }), ...runs(pie, { size: 16 })],
      alignment: AlignmentType.JUSTIFIED, spacing: { after: 120 } }),
  ];
}
let nTab = 0;
const ROM = ["I", "II", "III", "IV", "V", "VI", "VII", "VIII"];
function TABLA(titulo, cab, filas, anchos) {
  const borde = { style: BorderStyle.SINGLE, size: 4, color: "000000" };
  const nada = { style: BorderStyle.NONE, size: 0, color: "FFFFFF" };
  const celda = (t, i, esCab, ultima) => new TableCell({
    width: { size: anchos[i], type: WidthType.DXA },
    borders: { top: esCab ? borde : nada, bottom: esCab || ultima ? borde : nada, left: nada, right: nada },
    margins: { top: 15, bottom: 15, left: 45, right: 45 },
    children: [new Paragraph({ children: runs(t, { size: 15 }), spacing: { after: 0 } })],
  });
  nTab++;
  return [
    new Paragraph({ children: [new TextRun({ text: `TABLA ${ROM[nTab - 1]}`, font: FUENTE, size: 16 })], alignment: AlignmentType.CENTER, spacing: { before: 120, after: 0 }, keepNext: true }),
    new Paragraph({ children: [new TextRun({ text: titulo.toUpperCase(), font: FUENTE, size: 14 })], alignment: AlignmentType.CENTER, spacing: { after: 60 }, keepNext: true }),
    new Table({ width: { size: anchos.reduce((a, b) => a + b, 0), type: WidthType.DXA }, columnWidths: anchos,
      rows: [new TableRow({ children: cab.map((t, i) => celda(t, i, true, false)), tableHeader: true }),
        ...filas.map((f, k) => new TableRow({ children: f.map((t, i) => celda(t, i, false, k === filas.length - 1)), cantSplit: true }))] }),
    new Paragraph({ children: [], spacing: { after: 80 } }),
  ];
}
const link = (etiqueta, url) => new Paragraph({
  children: [new TextRun({ text: etiqueta, font: FUENTE, size: T }),
    new ExternalHyperlink({ link: url, children: [new TextRun({ text: url, style: "Hyperlink", font: FUENTE, size: 18 })] })],
  spacing: { after: 40 }, alignment: AlignmentType.LEFT,
});

// ---------------------------------------------------------------- datos
const reps = Object.values(R);
const media = (xs) => xs.reduce((a, b) => a + b, 0) / xs.length;
const rttE = AG.rtt_estado, rttA = AG.rtt_ambos;
const lentasE = reps.reduce((a, r) => a + r.F2.muestras_estado.filter((x) => x > 1000).length, 0);
const lentasA = reps.reduce((a, r) => a + r.F2.muestras_ambos.filter((x) => x > 1000).length, 0);
const desf = reps.flatMap((r) => [r.F2.desfase_verde_rojo_us.min, r.F2.desfase_verde_rojo_us.max]);
const desfMin = Math.min(...desf), desfMax = Math.max(...desf);
const nAmbos = reps.reduce((a, r) => a + r.F2.ordenes_ambos_con_dos_flancos, 0);
const f3 = R1.F3.map((q) => q.rtt_ms);
const boton = AG.latencia_boton_s;
const ledOff = reps.map((r) => (r.wifi.leds_apagados[0][0] - 100) * 1000);
const recup = AG.recuperacion_wifi_s;
const fallosWifi = reps.map((r) => r.wifi.fallos);
const tel = R1.telemetria;
const cpuIdle = (() => { const c = R1.cpu_uno.serie.slice(135, 148).sort((a, b) => a - b); return c[Math.floor(c.length / 2)]; })();
const cpuF2 = (() => { const c = R1.cpu_uno.serie.slice(30, 60).sort((a, b) => a - b); return c[Math.floor(c.length / 2)]; })();
const cpuWifi = (() => { const c = R1.cpu_uno.serie.slice(101, 113).sort((a, b) => a - b); return c[Math.floor(c.length / 2)]; })();
const ult = tel.ultima;
const okF1 = R1.F1.filter((f) => (f.codigo === 200) === !["/xyz", "/v/2"].includes(f.ruta)).length;
const pedidas = reps.reduce((a, r) => a + r.peticiones_totales, 0);
const host = AG.cpu_proceso, rss = AG.rss;
const ref = (...k) => `[${k.join("], [")}]`;

// ================================================================ TITULO
const titulo = [
  new Paragraph({ children: [new TextRun({ text: "Conectividad IP de un Arduino UNO con el módulo Wi-Fi ESP8266 (ESP-01): diseño, firmware no bloqueante y validación en simulación", font: FUENTE, size: 48 })],
    alignment: AlignmentType.CENTER, spacing: { after: 200, line: 276, lineRule: LineRuleType.AUTO } }),
  new Paragraph({ children: [new TextRun({ text: cfg.autor, font: FUENTE, size: 22 })], alignment: AlignmentType.CENTER, spacing: { after: 20 } }),
  new Paragraph({ children: [new TextRun({ text: cfg.modulo, italics: true, font: FUENTE, size: 20 })], alignment: AlignmentType.CENTER, spacing: { after: 20 } }),
  new Paragraph({ children: [new TextRun({ text: cfg.afiliacion, italics: true, font: FUENTE, size: 20 })], alignment: AlignmentType.CENTER, spacing: { after: 20 } }),
  new Paragraph({ children: [new TextRun({ text: cfg.tutor, font: FUENTE, size: 20 })], alignment: AlignmentType.CENTER, spacing: { after: 20 } }),
  new Paragraph({ children: [new TextRun({ text: cfg.correo, font: "Courier New", size: 18 })], alignment: AlignmentType.CENTER, spacing: { after: 240 } }),
];

const B = { noIndent: true, run: { bold: true, size: 18 } };
const resumen = [
  P(`**Resumen—**Este artículo documenta la entrega final del módulo: el diseño, la implementación, la configuración y la validación en simulación de un circuito en el que un Arduino UNO se conecta por Wi-Fi mediante el módulo ESP8266 ESP-01, cableado según el diagrama de la guía, y envía y recibe datos por IP. Se revisa el estado del arte de IEEE 802.11, del ESP8266 y de su firmware de comandos AT, y de los protocolos TCP, HTTP y JSON. El firmware configura el módulo con comandos AT desde una máquina de estados sin esperas activas, publica una API HTTP en el puerto 80 y envía telemetría a un servidor. Incluye una orden que enciende los dos LED y otra que los apaga, un modo seguro ante la pérdida de la red y la medición del uso real de CPU. La conectividad se verificó con un banco de pruebas en simavr unido a sockets TCP reales y en Wokwi con un chip personalizado que modela el ESP-01. En ${reps.length} repeticiones de 150 s, las ${rttE.n} consultas y ${rttA.n} órdenes medidas tuvieron un tiempo de ida y vuelta mediano de ${num(rttE.mediana, 0)} ms y ${num(rttA.mediana, 0)} ms, ninguna falló, cada orden de ambos LED cambió los dos pines con ${num(desfMin, 0)}–${num(desfMax, 0)} µs de diferencia, y tras una caída del punto de acceso los LED se apagaron en ${num(ledOff[0], 0)} ms y el servicio volvió solo.`, B),
  P(`**Palabras clave—**Arduino, ESP8266, ESP-01, Wi-Fi, comandos AT, TCP/IP, HTTP, simavr, Wokwi, internet de las cosas.`, { ...B, spacing: { before: 80 } }),
  P(`**Abstract—**This paper documents the final assignment of the course: the design, implementation, configuration and simulated validation of a circuit in which an Arduino UNO joins a Wi-Fi network through an ESP8266 ESP-01 module, wired as in the reference diagram, and exchanges data over IP. It reviews IEEE 802.11, the ESP8266 and its AT-command firmware, and the TCP, HTTP and JSON protocols. The firmware configures the module with AT commands from a non-blocking state machine, serves an HTTP API on port 80 and posts telemetry to a server; one command turns both LEDs on and another turns both off, a fail-safe mode reacts to network loss, and actual CPU utilization is measured. Connectivity was verified with a simavr testbench bridged to real TCP sockets and in Wokwi with a custom chip that models the ESP-01. Over ${reps.length} runs of 150 s, the median round-trip time was ${rttE.mediana.toFixed(0)} ms for ${rttE.n} status queries and ${rttA.mediana.toFixed(0)} ms for ${rttA.n} commands with no failures; every both-LED command switched the two pins ${desfMin.toFixed(0)}–${desfMax.toFixed(0)} µs apart, and after an access-point outage the LEDs went off within ${ledOff[0].toFixed(0)} ms and service recovered automatically.`, { ...B, spacing: { before: 80 } }),
  P(`**Index Terms—**Arduino, ESP8266, ESP-01, Wi-Fi, AT commands, TCP/IP, HTTP, simavr, Wokwi, Internet of Things.`, { ...B, spacing: { before: 80 } }),
];

// ================================================================ I. INTRODUCCION
const intro = [
  H1("I", "Introducción"),
  P(`En la entrega anterior un Arduino UNO recibió órdenes por Bluetooth con el módulo HC-05 ${ref(1)}. La entrega final da el paso a una red IP: la guía pide investigar el funcionamiento y el diseño de circuitos con conexión inalámbrica, diseñar, implementar y configurar un circuito con un Arduino y un módulo ESP8266 (la miniplaca Wi-Fi ESP-01), y enviar datos por IP. El entregable es este artículo, que describe el proceso seguido para garantizar la conectividad de los equipos en simulación.`),
  P(`El trabajo incorpora las observaciones de la entrega 2: (i) existe una sola orden que enciende los dos LED y otra que los apaga, y se demuestra con capturas de antes y después y con el registro de los pines, que prueban que el cambio lo produjo una única orden; (ii) ese apagado por orden es distinto del apagado de seguridad que se produce al perder la red, y ambos se muestran por separado; (iii) el formato corrige el tamaño del título, añade la ciudad y el país del autor y no numera las páginas. Se mantienen los criterios de las entregas previas: filtrado antirrebote con detección de cambios, distinción entre iteraciones de loop() por segundo y uso real de CPU, y la advertencia de no generalizar el costo de simular. El código, la configuración, los scripts, el banco de pruebas y los registros originales están publicados (Apéndice A). La actividad se realizó de forma individual: el autor reside en Madrid y la diferencia horaria con el grupo impidió coordinar el trabajo.`),
  P(`La sección II presenta el estado del arte; la III, el diseño y la implementación; la IV, la validación y sus resultados, y la V, las conclusiones.`),
];

// ================================================================ II. ESTADO DEL ARTE
const arte = [
  H1("II", "Estado del arte"),
  H2("A", "Wi-Fi en el internet de las cosas"),
  P(`El internet de las cosas conecta objetos físicos con sensores y actuadores a servicios en red; sus revisiones lo organizan en capas de percepción, red y aplicación, y destacan que la elección de la tecnología de comunicación condiciona el consumo, el alcance y la integración ${ref(2)}. Wi-Fi, definido por la norma IEEE 802.11 ${ref(3)}, ofrece algo que no tienen Bluetooth clásico ni IEEE 802.15.4: el dispositivo se une a la infraestructura que ya existe en hogares y empresas y habla IP de extremo a extremo, sin una pasarela intermedia. La norma especifica la capa física y el control de acceso al medio (MAC) de una red de área local inalámbrica; en la banda de 2,4 GHz las variantes 802.11b/g/n usan canales de 20 MHz y acceso al medio por CSMA/CA, y las enmiendas recientes como 802.11ax (Wi-Fi 6) añaden OFDMA y mejoras para escenarios densos y de bajo consumo ${ref(4)}.`),
  H2("B", "El ESP8266 y el módulo ESP-01"),
  P(`El ESP8266EX de Espressif integra en un solo chip un procesador Tensilica L106 de 32 bits a 80 MHz, la radio de 2,4 GHz compatible con 802.11b/g/n y una pila TCP/IP ${ref(5)}. El ESP-01 es su placa más pequeña: ocho pines (VCC, GND, CH_PD/EN, RST, TX, RX, GPIO0 y GPIO2), memoria flash externa y antena impresa. Trabaja a 3,3 V y sus picos de corriente al transmitir llegan al orden de 170 mA según la hoja de datos ${ref(5)}, una cifra muy superior a lo que entrega el pin de 3,3 V del Arduino UNO, que su documentación limita a 50 mA ${ref(22)}. Mesquita *et al.* caracterizaron el módulo para el IoT y concluyeron que es apto para aplicaciones con baterías si se aprovechan sus modos de bajo consumo, aunque Wi-Fi gasta más que otras radios ${ref(6)}.`),
  H2("C", "El firmware de comandos AT"),
  P(`Con el firmware AT de fábrica el ESP8266 actúa como un módem: otro microcontrolador le envía líneas de texto por UART y el módulo responde con OK, ERROR o mensajes propios ${ref(7, 8)}. Los comandos usados en este trabajo cubren todo el ciclo: AT+CWMODE (modo estación), AT+CWJAP (unirse a la red), AT+CIFSR (dirección IP), AT+CIPMUX=1 (varias conexiones), AT+CIPSERVER (servidor TCP), AT+CIPSTART (conexión cliente), AT+CIPSEND (envío, que el módulo acepta tras el aviso «>»), AT+CIPCLOSE y AT+CIPSTATUS. Los datos entrantes llegan de forma no solicitada como «+IPD». La documentación oficial describe además un modo de recepción pasiva, AT+CIPRECVMODE=1, en el que el módulo guarda los datos y solo avisa con «+IPD,enlace,longitud», y el anfitrión los pide con AT+CIPRECVDATA y consulta lo pendiente con AT+CIPRECVLEN? ${ref(7)}. Este modo resulta clave cuando el anfitrión no puede recibir en cualquier momento, como ocurre con un UART por software.`),
  H2("D", "TCP, HTTP y JSON en dispositivos restringidos"),
  P(`TCP ofrece un flujo de bytes fiable y ordenado sobre IP ${ref(9)}; HTTP define peticiones con método, ruta y cabeceras, y respuestas con un código de estado, como 200 o 404 ${ref(10)}; JSON es un formato de texto ligero para datos estructurados ${ref(11)}. Sobre esta base, una API sencilla (una ruta por orden y un cuerpo JSON con el estado) puede servirla incluso un microcontrolador de 2 KB de RAM. HTTP no es el protocolo más eficiente para el IoT: un estudio con NodeMCU midió que MQTT consume menos energía que HTTP en transmisiones frecuentes ${ref(12)}. Aquí se eligió HTTP porque cualquier navegador o *curl* sirve de cliente y porque la guía pide enviar datos por IP sin fijar el protocolo.`),
  H2("E", "Arduino y simulación"),
  P(`Las revisiones sobre prototipado con Arduino señalan su bajo costo y su ecosistema, y como limitaciones la poca memoria y la falta de multitarea ${ref(13)}. El ATmega328P del UNO tiene un único UART, ocupado por el USB ${ref(14)}, por lo que el ESP-01 se conecta con la biblioteca SoftwareSerial ${ref(15)}, que genera el UART por software y, según su código fuente, desactiva las interrupciones mientras transmite cada byte, de modo que no puede recibir a la vez. En simulación, simavr permite conectar modelos propios a los pines y periféricos del AVR ${ref(16)}. Wokwi no admite dos microcontroladores en un mismo proyecto ${ref(17)} y su lista de microcontroladores soportados no incluye el ESP8266 ${ref(18)}; en cambio, permite crear chips personalizados en C con UART propios ${ref(19)} y conectar su monitor serie a pines arbitrarios ${ref(21)}. Las dos herramientas se usan en este trabajo.`),
];

// ================================================================ III. DISEÑO
const tablaInit = TABLA("Configuración del ESP-01 al arrancar (máquina de estados)", ["Paso", "Comando AT", "Respuesta esperada"], [
  ["0", "`AT+UART_CUR=9600,8,1,0,0` (a 115 200 Bd) y `AT`", "OK"],
  ["1", "`ATE0` (sin eco)", "OK"],
  ["2", "`AT+CWMODE=1` (estación)", "OK"],
  ["3", "`AT+CWJAP=\"ssid\",\"clave\"`", "WIFI CONNECTED, WIFI GOT IP, OK"],
  ["4", "`AT+CIPMUX=1` (varios enlaces)", "OK"],
  ["5", "`AT+CIPRECVMODE=1` (recepción pasiva)", "OK"],
  ["6", "`AT+CIPSERVER=1,80`", "OK"],
  ["7", "`AT+CIFSR`", "+CIFSR:STAIP,\"…\", OK"],
], [600, 3000, 1440]);
const tablaApi = TABLA("Órdenes por HTTP y por el monitor serie", ["HTTP GET", "Serie", "Efecto"], [
  ["/v/1, /v/0", "V1, V0", "LED verde (D6) encendido / apagado"],
  ["/r/1, /r/0", "R1, R0", "LED rojo (D7) encendido / apagado"],
  ["**/ambos/1**", "**A1**", "**una sola orden enciende los dos LED**"],
  ["**/ambos/0**", "**A0**", "**una sola orden apaga los dos LED**"],
  ["/estado, /", "S", "estado en JSON, sin cambios"],
  ["otra ruta", "otra", "404 / «desconocida», sin cambios"],
], [1400, 900, 2740]);

const disenio = [
  H1("III", "Diseño e implementación"),
  H2("A", "Circuito"),
  P(`El circuito sigue la figura 3 de la guía: el ESP-01 se conecta al UNO por D2 (RX del UART por software, que recibe el TX del módulo) y D3 (TX por software, hacia el RX del módulo); VCC y CH_PD van a 3,3 V y GND a tierra. Se añadieron dos LED con resistencias de 220 Ω en D6 (verde) y D7 (rojo) y un pulsador en D4 con *pull-up* interno, para tener actuadores que controlar por la red y una entrada que reportar. La Fig. ${nFig + 1} es el esquema propuesto para un montaje físico, con dos cambios respecto a la guía justificados en la sección II-B: un regulador AMS1117 de 3,3 V alimentado desde 5 V, porque el pin de 3,3 V del UNO no da la corriente de transmisión del módulo, y un divisor de 1 kΩ y 2 kΩ en la línea D3→RX, que lleva los 5 V del AVR a unos 3,3 V. La línea TX→D2 no lo necesita: 3,3 V ya es un 1 lógico para el ATmega328P a 5 V ${ref(14)}. En Wokwi el montaje reproduce la guía tal cual, porque allí no hay corrientes ni tensiones que proteger.`),
  ...FIGURA("fig_esquema.png", "Esquema propuesto para el montaje físico: ESP-01 con regulador de 3,3 V y divisor en su RX, LED en D6 y D7 y pulsador en D4. El TX del módulo entra por D2 y el RX recibe por D3."),
  H2("B", "Firmware: configuración AT sin esperas"),
  P(`El firmware (Apéndice B) ocupa ${num(14812, 0)} B de flash (45,2 %) y ${num(1173, 0)} B de RAM (57,3 %). Toda la comunicación con el ESP-01 pasa por una máquina de estados: cada comando AT se envía y se espera su respuesta (OK, ERROR, «>» o SEND OK) con un plazo máximo, sin delay(), mientras loop() sigue atendiendo el pulsador y el monitor serie. La Tabla I muestra la secuencia de arranque. El firmware AT arranca a 115 200 Bd, demasiado para un UART por software, así que el primer paso envía a esa velocidad AT+UART_CUR=9600 y desde ahí ambos trabajan a 9600 Bd; si el módulo ya estaba a 9600, esa línea llega como basura, el módulo contesta ERROR y la respuesta se descarta. Un fallo de cualquier paso se reintenta a los 2 s y, tras tres fallos, la secuencia empieza de nuevo.`),
  ...tablaInit,
  P(`SoftwareSerial bloquea las interrupciones cerca de 1 ms por byte transmitido a 9600 Bd y no puede recibir mientras transmite. Si el módulo avisa de una petición justo cuando el UNO envía un comando, el aviso se pierde o llega corrupto. Se aplicaron cuatro medidas: (i) recepción pasiva, para que los datos de una petición queden guardados en el módulo hasta que el UNO los pida; (ii) un sondeo cada segundo con AT+CIPRECVLEN?, y cada 5 s con AT+CIPSTATUS, que recupera los avisos perdidos y detecta la falta de red; (iii) «escuchar antes de hablar»: el UNO solo empieza a transmitir si el módulo lleva 25 ms callado; (iv) reparación de líneas, que busca la palabra clave (+IPD, SEND OK, +CIPRECVLEN…) dentro de una línea con basura delante. Los datos largos se envían de 8 en 8 bytes por vuelta de loop().`),
  H2("C", "Firmware: API HTTP, telemetría y modo seguro"),
  P(`El servidor HTTP escucha en el puerto 80 del ESP-01 y admite hasta cuatro clientes a la vez (enlaces 0–3). Cada petición se lee con AT+CIPRECVDATA, se ejecuta la orden y se responde con un JSON con el estado: LED verde y rojo, pulsador, Wi-Fi, IP, tiempo, CPU, iteraciones de loop() por segundo y peticiones atendidas. Las mismas órdenes llegan por el monitor serie USB (Tabla II). La orden A1 asigna los dos LED y llama una sola vez a la función que escribe los pines, de modo que ambos cambian en la misma iteración. Cada 10 s, y al pulsar el botón, el UNO abre el enlace 4 con AT+CIPSTART, envía un POST con la telemetría en JSON y lee la línea de estado de la respuesta para contar las confirmaciones (código 200). Si el módulo informa WIFI DISCONNECT, o el sondeo devuelve STATUS:5, el UNO apaga los dos LED (modo seguro) y vuelve a AT+CWJAP; al recuperar la red los LED no se encienden solos. El pulsador se filtra con 30 ms de antirrebote ${ref(20)} y solo actúa en el flanco de pulsación.`),
  ...tablaApi,
  P(`La CPU duerme en modo *idle* entre eventos y el Timer1 mide el tiempo dormido; de ahí sale el uso real de CPU, que se informa junto a las iteraciones de loop() por segundo porque son magnitudes distintas.`),
  H2("D", "Banco de pruebas con conectividad IP real"),
  P(`El banco (Fig. ${nFig + 1}) ejecuta en simavr el firmware compilado (.elf) con el mismo código fuente que el de Wokwi; solo cambian, por opciones de compilación, el nombre de la red y la dirección del servidor de telemetría. Un programa en C modela el ESP-01 bit a bit en los pines D2 y D3 a 9600 Bd y responde a los comandos de la Tabla I con los tiempos típicos del módulo (1,5 s para asociarse y 1 s más para obtener IP). El modelo une los enlaces a sockets reales del computador: el puerto 80 del ESP-01 se publica en 127.0.0.1:8080, de modo que cualquier cliente HTTP llega al UNO simulado, y AT+CIPSTART abre una conexión TCP real hacia un servidor de telemetría en 127.0.0.1:9000. También puede simular la caída del punto de acceso y pulsar el botón con rebotes. Un script en Python lanza el banco, hace las peticiones y guarda todo: tráfico AT, pines, monitor serie, red, CPU del UNO y CPU del computador. El modelo se escribió a partir de la documentación oficial de comandos AT ${ref(7, 8)}; no es el firmware real del módulo.`),
  ...FIGURA("fig_banco.png", "Banco de pruebas: el firmware corre en simavr; un modelo del ESP-01 habla con él por un UART simulado bit a bit y une sus enlaces TCP a sockets reales del computador."),
  H2("E", "Proyecto en Wokwi con un chip ESP-01"),
  P(`Como Wokwi no ejecuta el ESP8266 junto a un UNO ${ref(17, 18)}, el proyecto público usa un chip personalizado escrito en C con la API de Wokwi ${ref(19)} que reproduce, en el UART D2/D3, el mismo subconjunto de comandos AT con recepción pasiva, el servidor del puerto 80 y el enlace cliente de telemetría. El chip también se interpone entre el monitor serie y el USB del UNO: una línea «GET /ruta» escrita en el monitor se convierte en la petición de un cliente de la red (192.168.1.100) hacia el ESP-01 (192.168.1.50); «WIFI OFF» y «WIFI ON» simulan la caída y el regreso del punto de acceso, y cualquier otra línea llega al UNO como orden local. El chip contesta HTTP 200 en nombre del servidor de telemetría. Wokwi no da red a los chips, así que en Wokwi la «red» es un modelo; la conectividad con sockets reales se verifica en el banco.`),
  H2("F", "Protocolo de pruebas"),
  P(`Cada repetición del banco dura 150 s y sigue el mismo guion: F1 (8 s), prueba funcional de cada orden con el estado antes y después; F2 (25 s), 40 consultas /estado y 20 órdenes /ambos alternadas, una a la vez; F3 (65 s), cuatro peticiones simultáneas; órdenes A1, A0 y S por el monitor serie (72, 75 y 78 s); pulsación con rebotes (85 s); y F4, que enciende los LED con /ambos/1 (95 s), corta el punto de acceso entre 100 y 114 s y consulta /estado cada segundo hasta 135 s. Se hicieron ${reps.length} repeticiones.`),
];

// ================================================================ IV. RESULTADOS
const tablaF1 = TABLA("Prueba funcional por HTTP (repetición 1)", ["Petición", "Código", "Antes (V,R)", "Después (V,R)"],
  R1.F1.map((f) => [`GET ${f.ruta}`, String(f.codigo), f.antes ? `${f.antes[0]}, ${f.antes[1]}` : "—", f.despues ? `${f.despues[0]}, ${f.despues[1]}` : "—"]),
  [1900, 800, 1170, 1170]);
const tablaRes = TABLA("Resumen de las tres repeticiones", ["Métrica", "Resultado"], [
  ["Peticiones HTTP enviadas", `${pedidas} (${reps[0].peticiones_totales} por repetición)`],
  ["RTT /estado: mediana, p95", `${num(rttE.mediana, 0)} ms, ${num(rttE.p95, 0)} ms (n = ${rttE.n})`],
  ["RTT /ambos: mediana", `${num(rttA.mediana, 0)} ms (n = ${rttA.n})`],
  ["Fallos fuera del corte de red", "0"],
  ["Órdenes /ambos con dos flancos", `${nAmbos} de ${rttA.n}; desfase ${num(desfMin, 0)}–${num(desfMax, 0)} µs`],
  ["4 peticiones simultáneas", `todas 200; ${f3.map((x) => num(x, 0)).join(", ")} ms`],
  ["Órdenes serie A1 / A0", `V=1 R=1 / V=0 R=0 en las ${reps.length} repeticiones`],
  ["Pulsador → telemetría", `${boton.map((x) => num(x * 1000, 0)).join(", ")} ms`],
  ["Telemetrías recibidas", `${AG.telemetrias.join(", ")} (secuencia completa)`],
  ["Caída del AP → LED apagados", `${ledOff.map((x) => num(x, 0)).join(", ")} ms`],
  ["Vuelta del AP → primera respuesta", `${recup.map((x) => num(x, 1)).join(", ")} s`],
  ["CPU del UNO: reposo / carga F2", `${pct(cpuIdle)} / ${pct(cpuF2)}`],
  ["CPU del simulador (1 núcleo)", `${pct(host.media)}; RSS ${num(rss.media, 1)} MB`],
], [2300, 2740]);

const resultados = [
  H1("IV", "Resultados"),
  H2("A", "Prueba funcional y orden única para los dos LED"),
  P(`La Tabla III recoge la prueba funcional de la repetición 1 con el estado de los LED antes y después de cada petición: las ${okF1} peticiones dieron el código esperado, las rutas inválidas devolvieron 404 sin cambiar nada y /ambos/1 pasó de (0,0) a (1,1) y /ambos/0 de (1,1) a (0,0). La prueba de que lo hizo una sola orden está en los pines: en las ${nAmbos} órdenes /ambos de las tres repeticiones los dos flancos aparecieron dentro de la misma petición y separados solo ${num(desfMin, 0)}–${num(desfMax, 0)} µs en tiempo simulado, lo que tardan dos escrituras consecutivas de pines. Las órdenes A1 y A0 por el monitor serie produjeron el mismo efecto (Tabla IV).`),
  ...tablaF1,
  P(`La Fig. ${nFig + 1} muestra la misma demostración en Wokwi. Entre cada captura y la anterior hay una única línea escrita en el monitor; el registro muestra la petición del cliente, el aviso +IPD, la lectura con AT+CIPRECVDATA, la línea [ORDEN] A1 -> V=1 R=1 y la respuesta HTTP 200 con el JSON del estado. Las peticiones 1, 2 y 3 del contador y los tiempos de 12,3 s, 14,7 s y 16,9 s del JSON confirman que las tres capturas son consecutivas.`),
];
const figWokwi = FIGURA("fig_wokwi.png", "Wokwi con el chip ESP-01: (a) estado inicial, (b) una sola petición GET /ambos/1 enciende los dos LED, (c) una sola petición GET /ambos/0 los apaga. A la derecha, el monitor serie con el diálogo AT completo de cada petición.", 690);
const resultados2 = [
  P(`La Fig. ${nFig + 1} reproduce el mismo intercambio desde una terminal real: el script del repositorio lanza el banco y envía las peticiones con *curl* a 127.0.0.1:8080; la respuesta JSON, la línea del monitor del UNO y los dos flancos de pines.csv coinciden.`),
  ...FIGURA("fig_terminal.png", "Salida real del script demo_curl.sh (renderizada como terminal): curl llega por TCP al UNO simulado y las órdenes /ambos/1 y /ambos/0 cambian los dos pines a la vez."),
  H2("B", "Latencia de una petición"),
  P(`El tiempo de ida y vuelta mediano fue de ${num(rttE.mediana, 0)} ms para /estado y ${num(rttA.mediana, 0)} ms para /ambos (Fig. ${nFig + 2}). La Fig. ${nFig + 1} descompone una petición: unos 90 ms para recibir y leer la petición, la orden ejecutada a los ~220 ms y, sobre todo, unos 210 ms para enviar la respuesta, porque a 9600 Bd cada byte ocupa ~1 ms del UART por software. La latencia la fija el enlace serie entre el UNO y el módulo, no la red. ${lentasE + lentasA} de las ${rttE.n + rttA.n} peticiones tardaron unos 1,25 s: coincidieron con una telemetría, que tiene prioridad sobre las peticiones nuevas para no aplazarse bajo carga continua.`),
  ...FIGURA("fig_secuencia.png", "Diagrama temporal de una petición GET /ambos/1 (repetición 1), construido con el tráfico AT registrado: aviso, lectura pasiva, cambio de los dos LED, respuesta y cierre."),
  ...FIGURA("fig_rtt.png", "(a) RTT de las peticiones de una en una en las tres repeticiones; las seis de cada grupo cercanas a 1,25 s coincidieron con una telemetría. (b) Cuatro peticiones simultáneas: se atienden en orden, unos 560 ms cada una."),
  H2("C", "Concurrencia, pulsador y telemetría"),
  P(`Las cuatro peticiones simultáneas obtuvieron 200 y se atendieron en serie (Fig. ${nFig}b): el módulo aceptó las cuatro conexiones y el UNO las leyó una tras otra. El pulsador, con rebotes simulados, produjo una sola pulsación y una telemetría inmediata ${num(boton[0] * 1000, 0)} ms después, con btn = 1 en el JSON. El servidor recibió las ${tel.recibidas} telemetrías de cada repetición con la secuencia completa: una cada 10 s, la del botón y ninguna durante el corte. La última de la repetición 1 informaba ${ult.peticiones} peticiones atendidas, ${ult.confirmadas} telemetrías confirmadas con 200, ${ult.recuperados} avisos recuperados por el sondeo y ${ult.reparadas} líneas reparadas, lo que indica que las colisiones del UART por software sí ocurren y el firmware las absorbe. En Wokwi la telemetría se ve igual (Fig. ${nFig + 3}).`),
  H2("D", "Caída de la red y modo seguro"),
  P(`Antes del corte los LED estaban encendidos por /ambos/1. Al caer el punto de acceso (100 s), el modelo envió WIFI DISCONNECT y los dos LED se apagaron ${num(ledOff[0], 0)} ms después en las tres repeticiones; las ${fallosWifi.join(", ")} consultas hechas durante el corte fallaron, como corresponde. Al volver la red (114 s), el firmware se reasoció solo y la primera consulta correcta llegó ${recup.map((x) => num(x, 1)).join(", ")} s después, con los LED apagados: el modo seguro no restaura el estado anterior. La Fig. ${nFig + 1} resume una repetición completa y la Fig. ${nFig + 2} muestra lo mismo en Wokwi con WIFI OFF y WIFI ON. Este apagado por seguridad es una función distinta de la orden /ambos/0, que lo hace a petición de un cliente con la red activa.`),
];
const figLinea = FIGURA("fig_linea_tiempo.png", "Repetición 1 completa: estado de los LED, peticiones HTTP (| correcta, × fallida), telemetrías recibidas, órdenes por el monitor serie y pulsación. En rojo, el corte del punto de acceso; los LED se apagan al empezar y no se encienden solos al terminar.", 690);
const figWifi = FIGURA("fig_wokwi_wifi.png", "Wokwi: (a) WIFI OFF con los LED encendidos por una orden previa: el módulo avisa WIFI DISCONNECT y el UNO los apaga (modo seguro); (b) WIFI ON: el UNO se reasocia y vuelve a responder, con los LED apagados.", 690);
const figTel = FIGURA("fig_wokwi_telemetria.png", "Wokwi: telemetría periódica. El UNO abre el enlace 4, envía el POST con el JSON y lee la respuesta HTTP 200 con AT+CIPRECVDATA antes de cerrar.", 690);
const resultados3 = [
  H2("E", "Uso de CPU y costo de simular"),
  P(`En reposo el firmware ejecutó unas ${ult.loops} iteraciones de loop() por segundo con un uso real de CPU del ${pct(cpuIdle)} (Fig. ${nFig + 1}a): la CPU duerme y despierta con el Timer0 y con cada byte. Durante F2 subió al ${pct(cpuF2)}, casi todo dentro de SoftwareSerial, que espera activamente cada bit; durante el corte bajó al ${pct(cpuWifi)}. Las iteraciones por segundo no miden la carga: con la CPU al ${pct(cpuIdle)} hubo cerca de mil iteraciones, y en Wokwi, que no detiene el núcleo con SLEEP, el mismo firmware informó un 97 % y entre unas 14 000 y 33 000 iteraciones por segundo sin hacer más trabajo. El proceso de simavr usó de media el ${pct(host.media)} de un núcleo del computador, pero su curva no sigue a la del UNO (Fig. ${nFig + 1}b), por lo que este costo vale para este firmware y este banco y no se generaliza.`),
  ...FIGURA("fig_cpu.png", "(a) Uso real de CPU del ATmega328P, medido por el simulador en ventanas de 1 s. (b) CPU del proceso de simulación en el computador. En rojo, el corte del punto de acceso."),
  ...tablaRes,
  H2("F", "Limitaciones"),
  VINETA(`El ESP-01 del banco y el de Wokwi son modelos escritos a partir de la documentación de comandos AT ${ref(7, 8)}, no el firmware real; versiones del firmware AT difieren en detalles como el formato de +CIPRECVDATA, que el firmware acepta en sus dos variantes.`),
  VINETA(`La red en Wokwi es un modelo dentro del chip; los sockets TCP reales solo se ejercitan en el banco simavr.`),
  VINETA(`Las tres repeticiones dieron resultados casi idénticos porque la simulación es determinista; la variación procede del planificador del computador, no de la radio, que no se simula.`),
  VINETA(`El montaje físico requiere el regulador y el divisor de la Fig. 1; no se probó con hardware real.`),
];

// ================================================================ V. CONCLUSIONES
const conclusiones = [
  H1("V", "Conclusiones"),
  P(`Se diseñó, implementó y configuró el circuito Arduino UNO + ESP-01 de la guía y se garantizó su conectividad en simulación: el UNO configura el módulo con comandos AT, se une a la red, sirve una API HTTP y envía telemetría a un servidor, y lo hace con el mismo código fuente contra sockets TCP reales en el banco y con un modelo del módulo en Wokwi. Una sola orden enciende los dos LED y otra los apaga, y se demostró con el estado antes y después, con los dos flancos separados 4–5 µs y con capturas consecutivas.`),
  P(`El cuello de botella no es Wi-Fi sino el UART por software a 9600 Bd: fija la latencia en torno a 0,6 s y obliga a usar recepción pasiva, sondeo y «escuchar antes de hablar» para no perder datos. Para una versión de producto convendría un microcontrolador con UART hardware libre, o el propio ESP8266 o un ESP32 como único procesador, y MQTT en lugar de HTTP si el consumo importa ${ref(12)}. El modo seguro funcionó y es independiente de las órdenes.`),
  P(`Wokwi no permite simular el ESP8266 junto al UNO; el chip personalizado cubre ese hueco para la demostración interactiva y el banco simavr aporta la medición con red real. Ambos recursos y todos los datos están publicados para que el resultado se pueda reproducir.`),
];

// ================================================================ APENDICES
const apA = [
  H1("", "Apéndice A: enlaces y reproducción"),
  link("Repositorio (código, scripts, banco, registros): ", cfg.github),
  link("Simulación en Wokwi: ", cfg.wokwi),
  P(`Para reproducir: compilar el firmware con «make -f Makefile.mk RED=banco» en firmware/, el banco con «make -f Makefile.mk» en testbench/, y ejecutar scripts/campana.sh (tres repeticiones), scripts/analisis.py y scripts/figuras.py. scripts/demo_curl.sh repite la demostración de la Fig. ${figNum["fig_terminal.png"] || 5}. En Wokwi basta con iniciar la simulación y escribir en el monitor serie GET /ambos/1, GET /ambos/0, WIFI OFF o WIFI ON.`, { noIndent: true }),
];
const sketch = fs.readFileSync(path.join(RAIZ, "firmware/wifi_esp01/wifi_esp01.ino"), "utf8").replace(/\t/g, "  ").split("\n");
const apB = [H1("", "Apéndice B: código completo del firmware (wifi_esp01.ino)"), ...CODIGO(sketch)];

// ================================================================ REFERENCIAS
const REFS = [
  `L. E. Ortiz Perea, "Recepción de órdenes por Bluetooth en un Arduino UNO con el módulo HC-05," Entrega 2, Módulo Uso práctico de Arduino, Politécnico Grancolombiano, 2026.`,
  `A. Al-Fuqaha, M. Guizani, M. Mohammadi, M. Aledhari y M. Ayyash, "Internet of Things: A survey on enabling technologies, protocols, and applications," IEEE Commun. Surveys Tuts., vol. 17, no. 4, pp. 2347–2376, 2015, doi: 10.1109/COMST.2015.2444095.`,
  `IEEE Standard for Information Technology—Telecommunications and Information Exchange between Systems—Local and Metropolitan Area Networks—Specific Requirements—Part 11: Wireless LAN Medium Access Control (MAC) and Physical Layer (PHY) Specifications, IEEE Std 802.11-2020, feb. 2021.`,
  `E. Khorov, A. Kiryanov, A. Lyakhov y G. Bianchi, "A tutorial on IEEE 802.11ax high efficiency WLANs," IEEE Commun. Surveys Tuts., vol. 21, no. 1, pp. 197–216, 2019, doi: 10.1109/COMST.2018.2871099.`,
  `Espressif Systems, ESP8266EX Datasheet. Shanghái, China. [En línea]. Disponible: https://www.espressif.com/sites/default/files/documentation/0a-esp8266ex_datasheet_en.pdf`,
  `J. Mesquita, D. Guimarães, C. Pereira, F. Santos y L. Almeida, "Assessing the ESP8266 WiFi module for the Internet of Things," en Proc. 23rd IEEE Int. Conf. Emerging Technologies and Factory Automation (ETFA), Turín, Italia, 2018, pp. 784–791, doi: 10.1109/ETFA.2018.8502562.`,
  `Espressif Systems, "TCP/IP AT Commands," ESP-AT User Guide (ESP8266, release v2.2.0.0). [En línea]. Disponible: https://docs.espressif.com/projects/esp-at/en/release-v2.2.0.0_esp8266/AT_Command_Set/TCP-IP_AT_Commands.html`,
  `Espressif Systems, ESP8266 Non-OS AT Instruction Set, v3.0.5, 2021. [En línea]. Disponible: https://www.espressif.com/sites/default/files/documentation/4a-esp8266_at_instruction_set_en.pdf`,
  `W. Eddy, Ed., "Transmission Control Protocol (TCP)," RFC 9293, IETF, ago. 2022, doi: 10.17487/RFC9293.`,
  `R. Fielding, M. Nottingham y J. Reschke, Eds., "HTTP Semantics," RFC 9110, IETF, jun. 2022, doi: 10.17487/RFC9110.`,
  `T. Bray, Ed., "The JavaScript Object Notation (JSON) Data Interchange Format," RFC 8259, IETF, dic. 2017, doi: 10.17487/RFC8259.`,
  `H. J. Jara Ochoa, R. Peña, Y. Ledo Mezquita, E. Gonzalez y S. Camacho-Leon, "Comparative analysis of power consumption between MQTT and HTTP protocols in an IoT platform designed and implemented for remote real-time monitoring of long-term cold chain transport operations," Sensors, vol. 23, no. 10, art. 4896, 2023, doi: 10.3390/s23104896.`,
  `H. K. Kondaveeti, N. K. Kumaravelu, S. D. Vanambathina, S. E. Mathe y S. Vappangi, "A systematic literature review on prototyping with Arduino: Applications, challenges, advantages, and limitations," Comput. Sci. Rev., vol. 40, art. 100364, 2021, doi: 10.1016/j.cosrev.2021.100364.`,
  `Microchip Technology, ATmega48A/PA/88A/PA/168A/PA/328/P Data Sheet. Chandler, AZ, EE. UU.: Microchip, 2020.`,
  `Arduino, "SoftwareSerial Library," Arduino Documentation. [En línea]. Disponible: https://docs.arduino.cc/learn/built-in-libraries/software-serial/`,
  `M. Pollet, "simavr: a lean, mean and hackable AVR simulator for Linux & OSX," GitHub. [En línea]. Disponible: https://github.com/buserror/simavr`,
  `Wokwi, "Frequently Asked Questions," Wokwi Documentation. [En línea]. Disponible: https://docs.wokwi.com/faq`,
  `Wokwi, "Supported Hardware," Wokwi Documentation. [En línea]. Disponible: https://docs.wokwi.com/getting-started/supported-hardware`,
  `Wokwi, "UART API," Wokwi Custom Chips Documentation. [En línea]. Disponible: https://docs.wokwi.com/chips-api/uart`,
  `J. G. Ganssle, "A guide to debouncing," The Ganssle Group, rev. 3, jun. 2008. [En línea]. Disponible: https://www.ganssle.com/debouncing.htm`,
  `Wokwi, "Serial Monitor," Wokwi Documentation. [En línea]. Disponible: https://docs.wokwi.com/guides/serial-monitor`,
  `Arduino, "UNO R3," Arduino Hardware Documentation (hoja de datos del producto A000066). [En línea]. Disponible: https://docs.arduino.cc/hardware/uno-rev3/`,
];
const refsP = [H1("", "Referencias"), ...REFS.map((r, i) => new Paragraph({
  children: [new TextRun({ text: `[${i + 1}]`, font: FUENTE, size: 16 }), new TextRun({ text: "\t" + r, font: FUENTE, size: 16 })],
  tabStops: [{ type: "left", position: 400 }], indent: { left: 400, hanging: 400 }, alignment: AlignmentType.LEFT, spacing: { after: 30 },
}))];

// ================================================================ DOCUMENTO
// Secciones continuas: titulo a una columna, cuerpo a dos, figuras anchas a una.
// Sin pies de pagina: ninguna pagina se numera (tampoco las del apendice).
const margen = { top: 1080, bottom: 1080, left: 900, right: 900 };
const pagina = { size: { width: 12240, height: 15840 }, margin: margen };
const dos = (children) => ({ properties: { type: SectionType.CONTINUOUS, page: pagina, column: { count: 2, space: 360 } }, children });
const una = (children) => ({ properties: { type: SectionType.CONTINUOUS, page: pagina, column: { count: 1 } }, children });
const doc = new Document({
  creator: cfg.autor, title: "Uso práctico de Arduino – Entrega final", description: "Artículo IEEE, entrega final",
  styles: { default: { document: { run: { font: FUENTE, size: T } } },
    characterStyles: [{ id: "Hyperlink", name: "Hyperlink", run: { color: "0563C1", underline: {} } }] },
  sections: [
    { properties: { page: pagina }, children: titulo },
    dos([...resumen, ...intro, ...arte, ...disenio, ...resultados]),
    una(figWokwi),
    dos([...resultados2]),
    una([...figLinea, ...figWifi, ...figTel]),
    dos([...resultados3, ...conclusiones, ...apA, ...refsP]),
    { properties: { type: SectionType.NEXT_PAGE, page: pagina, column: { count: 1 } }, children: apB },
  ],
});
Packer.toBuffer(doc).then((b) => {
  const out = path.join(__dirname, "EntregaFinal_Arduino_IEEE_Ortiz_Perea.docx");
  fs.writeFileSync(out, b); console.log("escrito", out, "figuras:", nFig, "tablas:", nTab);
});
