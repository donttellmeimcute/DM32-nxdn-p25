# IC-705 · XE1POC DV Lab

Para uso autónomo con micrófono y PTT del equipo, consulta [el puerto nativo sobre Open705](native/README.md). Requiere su pareja ARM y SHARC. DMR directo incluye control de amplitud. P25 Fase 2 incluye seguimiento troncal en recepción y prueba interna de TX sin RF. Las limitaciones de ICAP descritas abajo corresponden a las cuatro aplicaciones anteriores.

Port experimental de la capa de banda base del proyecto de lyra XE1POC para el IC‑705. Incluye cuatro aplicaciones para ICAP ABI 3 y el código C para ARM Cortex‑A9. **DVTX es un prototipo de solicitud de PTT por archivo. El paquete se entrega en diagnóstico y no se ha verificado RF.** DV705, DVBENCH y DVFILE siguen sin activar el PTT. Las aplicaciones no reproducen voz por la bocina. El paquete requiere el cargador ICAP y no reemplaza un DAT de Icom.

## Qué probar primero

1. En una computadora, descomprime `source.zip`. Dentro de `XE1POC-705`, ejecuta `make test` en Linux con GCC y Make. No necesitas radio, conexión a una red ni hardware SDR.
2. En un IC‑705 que **ya tenga** el [firmware de SQ6EMM compatible con ICAP](https://sq6emm.github.io/icom-custom-firmware/) y su paquete de aplicaciones de la misma versión y región, respalda la tarjeta y agrega el contenido de `IC-705/Apps/` a la carpeta homónima. Conserva los archivos existentes del entorno. No mezcles archivos de E y J.
3. Abre **MENU → SET → Apps → DVBENCH**. La prueba se ejecuta en memoria. Espera `RAM PASS / RF OFF`, con 40 bloques en DN y VW, 54 en DMR contando el silencio, 36 en N48, N96 y P1, y 18 ráfagas de subida simuladas en P2. STOP sale de la aplicación.

El objetivo de referencia es SQ6EMM 20261204v17. La imagen regional, el entorno ICAP y el firmware de Icom quedan fuera del paquete. No copies estos archivos en lugar de los BIN de BI1BIF. El firmware de fábrica no ofrece este cargador. La prueba de ARM usa servicios simulados. No comprueba la memoria disponible en el equipo, el ancho de banda de su audio FM ni la calidad de la señal recibida.

## DVTX · solicitud experimental de PTT en FM-D

**Límite de la versión actual.** El [cargador de SQ6EMM](https://sq6emm.github.io/icom-custom-firmware/) documenta USB-D y DATA MOD en WLAN para las balizas del IC‑705. La función APRS en FM tiene su propia integración. No conocemos una versión pública que conceda a DVTX una salida de FM-D plana y calibrada. Es previsible que el cargador actual rechace la solicitud. En USB-D las muestras de desviación no generan la modulación prevista.

DVTX.APP registra el modo DVTX con la opción KEEP. Lee el VFO, el permiso del cargador en `@TX` y el modo en `@RADIO`. Puedes consultar el diagnóstico desde Apps con DVTX.CFG de fábrica. Si aparece `ICAP TX gate 7`, el cargador rechaza la configuración del radio. `Need FM-D on MAIN` exige FM con DATA. `TDMA needs timed PA control` indica que se requiere temporización y control de envolvente. Ninguno de estos mensajes confirma una transmisión.

El siguiente procedimiento es para desarrollo en un equipo de banco con **carga ficticia**, instrumentación y un cargador que acepte FM-D para aplicaciones, manteniendo los bloqueos del radio. Antes de considerar una antena, comprueba la desviación y el espectro de salida. La aplicación conserva la frecuencia, potencia y límites establecidos en el radio.

1. Prepara un mensaje propio en `DVSEND.PCM` para VW o P1, o `DVSEND.AMB` para DN, N48 o N96. Los formatos son los de DVFILE. Se genera el mensaje entero en memoria antes de solicitar PTT. El límite de dos segundos incluye preámbulo y cierre. No toma audio en vivo, no reproduce DVOUT.BB y no usa la asignación simulada de DVFILE.
2. En DVTX.CFG configura el modo, tus identificadores o indicativo y la frecuencia de prueba en `tx_hz`. En `counts_per_khz` se necesita el valor **medido** de unidades PCM por kHz de desviación del transmisor. Ambos campos empiezan en cero. El valor del simulador no sirve como calibración de hardware.
3. Si el equipo informa FM-D, canal libre, reloj sincronizado y permiso del cargador, selecciona DVTX en MODE. Debe comenzar desarmado. Tras preparar el mensaje, la aplicación espera hasta 30 segundos a que el operador habilite la baliza con una pulsación larga en la ficha DVTX. El botón de micrófono cancela la transmisión de la aplicación según el [SDK de ICAP](https://github.com/sq6emm/icap-sdk). No se modifica la función del PTT físico.
4. Al aceptar la solicitud, el cargador establece el momento de inicio. La aplicación envía audio una sola vez y llama a `icap_tx_end` también ante errores o cancelación. `Audio queued / check RF` indica que el cargador aceptó las muestras. Desarma la ficha y sal de la aplicación. La medición en el conector de antena queda pendiente.

DMR y P25 Fase 2 siguen limitados a DVFILE y DVBENCH. ICAP ABI 3 carece de un servicio para programar las rampas de potencia y los intervalos sin portadora de cada ráfaga. En P25 también se requiere una asignación válida y el reloj de la estación. Dejar el PTT fijo y escribir ceros mantendría portadora en los intervalos de silencio.

Para reproducir la prueba sin radio, ejecuta `make test` y luego `python3 tools/check_ptt.py --dsd /ruta/a/dsd-neo`. Con `--bench /ruta/a/bench` se usan las muestras que recibió el servicio de audio simulado al ejecutar el binario ARM. Los casos de permiso en FM-D son simulaciones. Verifican el código de la aplicación, incluidas negativas y cancelaciones. No demuestran que un cargador publicado lo permita.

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
| DN, DMR, N48, N96, P2 | `DVIN.AMB` con bloques AMBE+2 de 9 bytes en orden de aire DMR, 20 ms cada uno, ya codificados y con FEC. |

Para preparar voz desde un WAV con FFmpeg usa `ffmpeg -i voz.wav -ac 1 -ar 8000 -f s16le DVIN.PCM`. Usa un archivo corto. El límite de la prueba es de 30 000 bloques. Ajusta el indicativo y los identificadores del archivo de configuración para tu banco. Los identificadores incluidos son de ejemplo.

Abre **DVFILE**. Produce `DVOUT.BB` con pares little-endian a 8 kHz. Cada par contiene desviación instantánea en cuartos de Hz (int16) y envolvente de amplitud (uint16 de 0 a 65535). El resultado son datos para instrumentación. No es audio de micrófono, un archivo para flashear ni una entrada calibrada para el transmisor. Retira el resultado antes de repetir. Si se interrumpe la prueba descarta el archivo parcial. La envolvente DMR representa las guardas de un modelo de laboratorio.

En DMR se envían dos ráfagas de silencio AMBE+2 para que el receptor confirme el código de color. La última supertrama se completa hasta F antes del terminador. Este silencio ocupa tiempo adicional. En NXDN48 y NXDN96 se repite la cabecera VCALL completa sin repetir el preámbulo ni reiniciar el modulador.

Al seleccionar `mode=P2` en DVFILE, usa `DVIN.AMB`, elige `slot=0` o `slot=1` y conserva los campos de ejemplo de DVFILE.CFG para el banco. El archivo de salida comienza en la ranura física cero. Incluye los tiempos sin emisión, las rampas, señalización y voz H-CPM de subida. El reloj, la asignación y los acuses de la estación son simulados y solo existen en el generador de archivos. La prueba en RAM sigue verificando los rechazos por reloj vencido, sintonía incorrecta y concesión cifrada. No hay afiliación a una red real.

## Validación con DSD-neo

En Linux, con GCC, Make, Python 3, NumPy y SciPy, ejecuta desde la raíz del código extraído de source.zip lo siguiente.

```sh
make -j2 test build/p2-relay
python3 tools/interop.py --dsd /ruta/a/dsd-neo
```

Con el paquete de Actions puedes añadir `--bb /ruta/a/bench` para probar las salidas de DVFILE.APP ejecutado por QEMU. La prueba sin `--dsd` comprueba la forma de onda de subida en memoria. Los registros y WAV se escriben en `build/interop`. Cada ejecución usa seis longitudes de 1, 12, 18, 60, 73 y 180 bloques. La de 60 repite el patrón inicial. Las demás usan una secuencia distinta de parámetros de voz sintéticos. Se comprueban los bloques de usuario y el silencio de relleno por separado. La prueba mide datos, sin medir inteligibilidad.

| Caso | Opciones ensayadas en DSD-neo 2.14.1, revisión 6d2f612 |
| --- | --- |
| DMR directo | `-fr -l` |
| NXDN48 | `-fi -l` |
| NXDN96 | `-fn -m4 -l` activa la búsqueda de temporización. También funciona `-fa -l`. Con `-fn -l` sin búsqueda el vector de control no sincronizó. |
| P25 Fase 2 | `-f2 -X BEE003A5293 -mc -l` para el discriminador de prueba |

- **Bajada P2**. Se conserva intacto el vector de 8 kHz. Al convertir a 48 kHz se suaviza el WAV con el filtro simétrico [1, 0, 2, 0, 1] / 4. La comparación de los 80 bloques de la llamada del grupo 1234 se hace también sin ese filtro. Se registran por separado los bloques que DSD-neo genera después de MAC_END_PTT en el slot 1 al llegar al final del archivo.
- **Subida P2**. Se conserva el intento directo y se registra su resultado incluso cuando DSD-neo no sincroniza. El verificador local recupera los símbolos de las muestras de frecuencia con temporización conocida, comprueba la envolvente, los pilotos, DUID, CRC, paridad de señalización, identificadores y los bloques AMBE+2 completos. Comparte rutinas de protocolo con el proyecto. La segunda prueba entrega únicamente los símbolos recuperados a un simulador de sitio que genera una bajada digital con ISCH. DSD-neo recibe esa bajada. Los archivos `direct` y `relay` son pruebas distintas. La segunda es indirecta y no certifica la recepción de H-CPM por una estación real.
- **Actions**. Compara los archivos BB generados en la computadora y en ARM emulado, y prueba la subida local. DSD-neo se ejecuta por separado. El ejecutable del decodificador se obtiene del [proyecto original](https://github.com/arancormonk/dsd-neo).

## Compilación y límites

- `make test` comprueba el recorrido completo de banda base con ganancia fija y automática, la recuperación de voz, la captura sintética de P2 y los servicios simulados de las aplicaciones.
- `make arm` usa GNU Arm Embedded, las cabeceras de newlib y Python 3. `make emulate` requiere, además, arm-linux-gnueabihf-gcc, libc de ARM y qemu-arm. La prueba carga cada APP compilada con sus reubicaciones y usa una tabla ICAP simulada. No simula el DSP de Icom.
- `make build/arm/libdv.a` compila las interfaces de `include/dv.h`. Usa memoria estática o del llamador. Para DMR, el campo slot de generación solo desplaza el comienzo de la ráfaga local. La salida H-CPM de P2 usa reloj absoluto y tiene su propia envolvente. Ninguna de las dos salidas TDMA debe enviarse a un DAC de audio como sustituto del control del amplificador.
- Para completar la integración nativa se necesita una entrada de micrófono, voz AMBE+2 compatible, salida al altavoz, un punto de modulación FM con ganancia y respuesta medidas, y control temporizado de RX/TX, rampas y PTT con las protecciones del radio. La interfaz pública ICAP para balizas y QSO en USB-D no proporciona ese control. No se han medido desviación, espectro, latencia ni interoperabilidad en un IC‑705. La rama no modifica el cargador, la calibración ni los límites de transmisión del equipo.

## Fuentes y créditos

Port de [DM32-nxdn-p25](https://github.com/donttellmeimcute/DM32-nxdn-p25) de lyra XE1POC, variante Phase 2 preparada en diciembre de 2026, con los módems de `src/ysf` y `src/nxdn`. La instantánea de integración de [RadioFoundry](https://github.com/RadioFoundry/RadioFoundry/tree/e89121e97a314f0ddd0475f848713ba10710d7db) incluye los cambios de XE1POC. Se conservaron los avisos de autoría, AUTHORS, CONTRIBUTORS, los créditos de mbelib y las licencias originales. El vector sintético P2 proviene de la prueba de la variante de XE1POC. El [SDK ICAP de Dawid SQ6EMM](https://github.com/sq6emm/icap-sdk) aporta la interfaz, el arranque y el empaquetador bajo MIT. El conjunto se distribuye bajo GPL-3.0-or-later. Proyecto independiente de Icom.
