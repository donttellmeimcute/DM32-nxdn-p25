# IC-705 · XE1POC DV Lab

Port experimental de la capa de banda base del proyecto de lyra XE1POC para el IC‑705. Incluye tres aplicaciones para ICAP ABI 3 y el código C para ARM Cortex‑A9. **No es una actualización DAT. Ninguna aplicación activa el PTT, transmite RF ni reproduce voz en la bocina.**

## Qué probar primero

1. En una computadora, descomprime `source.zip`. Dentro de `XE1POC-705`, ejecuta `make test` en Linux con GCC y Make. No necesitas radio, conexión a una red ni hardware SDR.
2. En un IC‑705 que **ya tenga** el [firmware de SQ6EMM compatible con ICAP](https://sq6emm.github.io/icom-custom-firmware/) y su paquete de aplicaciones de la misma versión y región, respalda la tarjeta y agrega el contenido de `IC-705/Apps/` a la carpeta homónima. Conserva los archivos existentes del entorno. No mezcles archivos de E y J.
3. Abre **MENU → SET → Apps → DVBENCH**. La prueba se ejecuta en memoria. Espera `RAM PASS / RF OFF`, con 40 bloques en DN y VW, 36 en DMR, N48, N96 y P1, y 18 ráfagas de subida simuladas en P2. STOP sale de la aplicación.

El objetivo de referencia es SQ6EMM 20261204v17. La imagen regional, el entorno ICAP y el firmware de Icom quedan fuera del paquete. No copies estos archivos en lugar de los BIN de BI1BIF. El firmware de fábrica no ofrece este cargador. La prueba de ARM usa servicios simulados. No comprueba la memoria disponible en el equipo, el ancho de banda de su audio FM ni la calidad de la señal recibida.

## DV705 · monitor de recepción

Selecciona FM y sintoniza manualmente. El monitor lee las muestras de audio que el cargador expone a 8 kHz. Muestra bloques de voz y metadatos cuando hay sincronía. El valor de eventos cuenta avisos del decodificador, que varían por protocolo. El monitor no guarda audio. Si la señal llega filtrada como audio de altavoz puede no sincronizar, en especial en Fase 2. No controla el VFO ni sigue cambios de frecuencia.

Edita `DV705.CFG` fuera del radio y vuelve a abrir la aplicación. Usa una opción por línea, sin espacios, en decimal o con prefijo `0x`. Elige un modo por vez.

| mode | Qué procesa | Campos |
| --- | --- | --- |
| DN o VW | YSF C4FM. El FICH identifica el tipo de voz recibido | dgid de 0 a 127, narrow 0 o 1 |
| DMR | Sincronía de estación móvil en directo, LC, color y ráfagas de voz | cc de 0 a 15, group |
| N48 o N96 | NXDN convencional, voz EHR | ran de 0 a 63, group |
| P1 | P25 Fase 1 convencional | nac de 0 a 0xFFF, 0xF7E escucha cualquier NAC |
| P2 | Portadora de tráfico TDMA sintonizada manualmente | wacn, sysid, nac, slot lógico 0 o 1, group |

`group=0` acepta cualquier destino en recepción. Los valores predeterminados de P2 son de ejemplo y requieren los identificadores correctos de la red de prueba. DMR usa sincronía MS y necesita una cabecera válida. No implementa repetidor, DCDM ni Tier III. NXDN96 usa EHR. No se incluye un vocoder AMBE+2 ni se presupone acceso al AMBE de D‑STAR.

## DVFILE · generación de la señal de TX en la tarjeta

Esta aplicación permite verificar un mensaje propio. Haz la prueba con la tarjeta respaldada y espacio disponible. Coloca **uno** de estos archivos en `IC-705/Apps/`, junto a `DVFILE.CFG`, y selecciona ahí el modo deseado.

| Modo | Entrada |
| --- | --- |
| P1, VW | `DVIN.PCM` de voz mono a 8 kHz, entero de 16 bits con signo, little-endian, sin cabecera. El codificador IMBE se ejecuta dentro de la aplicación. |
| DN, DMR, N48, N96 | `DVIN.AMB` con bloques AMBE+2 de 9 bytes en orden de aire DMR, 20 ms cada uno, ya codificados y con FEC. |

Para preparar voz desde un WAV con FFmpeg usa `ffmpeg -i voz.wav -ac 1 -ar 8000 -f s16le DVIN.PCM`. Usa un archivo corto. El límite de la prueba es de 30 000 bloques. Ajusta el indicativo y los identificadores del archivo de configuración para tu banco. Los identificadores incluidos son de ejemplo.

Abre **DVFILE**. Produce `DVOUT.BB` con pares little-endian a 8 kHz. Cada par contiene desviación instantánea en cuartos de Hz (int16) y envolvente de amplitud (uint16 de 0 a 65535). El resultado son datos para instrumentación. No es audio de micrófono, un archivo para flashear ni una entrada calibrada para el transmisor. Retira el resultado antes de repetir. Si se interrumpe la prueba descarta el archivo parcial. La envolvente DMR representa las guardas de un modelo de laboratorio.

P2 no se genera desde un archivo sin temporización. `src/phase2.c` integra la sesión del proyecto DM32 con la concesión de canal, el destino, la identidad y el reloj de ranura. La prueba en RAM proporciona estado sintético de una asignación, evalúa ambos canales, verifica las guardas y comprueba que una concesión cifrada, una sintonía incorrecta o un reloj vencido no produzcan salida. No hay registro ni afiliación a redes reales.

## Compilación y límites

- `make test` comprueba el recorrido completo de banda base con ganancia fija y automática, la recuperación de voz, la captura sintética de P2 y los servicios simulados de las aplicaciones.
- `make arm` usa GNU Arm Embedded, las cabeceras de newlib y Python 3. `make emulate` requiere, además, arm-linux-gnueabihf-gcc, libc de ARM y qemu-arm. La prueba carga cada APP compilada con sus reubicaciones y usa una tabla ICAP simulada. No simula el DSP de Icom.
- `make build/arm/libdv.a` compila las interfaces de `include/dv.h`. Usa memoria estática o del llamador. Para DMR, el campo slot de generación solo desplaza el comienzo de la ráfaga local. La salida H-CPM de P2 usa reloj absoluto y tiene su propia envolvente. Ninguna de las dos salidas TDMA debe enviarse a un DAC de audio como sustituto del control del amplificador.
- Para completar la integración nativa se necesita una entrada de micrófono, voz AMBE+2 compatible, salida al altavoz, un punto de modulación FM con ganancia y respuesta medidas, y control temporizado de RX/TX, rampas y PTT con las protecciones del radio. La interfaz pública ICAP para balizas y QSO en USB-D no proporciona ese control. No se han medido desviación, espectro, latencia ni interoperabilidad en un IC‑705. La rama no modifica el cargador, la calibración ni los límites de transmisión del equipo.

## Fuentes y créditos

Port de [DM32-nxdn-p25](https://github.com/donttellmeimcute/DM32-nxdn-p25) de lyra XE1POC, variante Phase 2 preparada en diciembre de 2026, con los módems de `src/ysf` y `src/nxdn`. La instantánea de integración de [RadioFoundry](https://github.com/RadioFoundry/RadioFoundry/tree/e89121e97a314f0ddd0475f848713ba10710d7db) incluye los cambios de XE1POC. Se conservaron los avisos de autoría, AUTHORS, CONTRIBUTORS, los créditos de mbelib y las licencias originales. El vector sintético P2 proviene de la prueba de la variante de XE1POC. El [SDK ICAP de Dawid SQ6EMM](https://github.com/sq6emm/icap-sdk) aporta la interfaz, el arranque y el empaquetador bajo MIT. El conjunto se distribuye bajo GPL-3.0-or-later. Proyecto independiente de Icom.
