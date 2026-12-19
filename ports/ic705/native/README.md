# IC-705 · XE1POC sobre Open705

**Prototipo para banco. Sin pruebas físicas de RF.** Está destinado a un IC-705 que ya arranca [Open705](https://github.com/va3bpf/Open705/tree/a9b80a5eb22f65484c6c4268a530a56f22c5bbda) desde la SD. No es un DAT de Icom ni una aplicación ICAP. La operación prevista usa el micrófono, la pantalla y el PTT del propio radio. No requiere una PC conectada al operar.

## Compatibilidad

No instales este paquete desde la opción de actualización del firmware original. No contiene el instalador, firmware de Icom ni FPGA.BIN. El arranque inicial de Open705 requiere preparar el equipo por separado y modificar el cargador. Si aún usas el firmware de fábrica, verifica la versión y sigue primero la [documentación del proyecto base](https://github.com/va3bpf/Open705/blob/a9b80a5eb22f65484c6c4268a530a56f22c5bbda/docs/install.md). Conserva respaldos de la flash y ambas EEPROM. Un fallo al modificar el arranque puede dejar el equipo sin iniciar.

En un equipo que ya inicia Open705, conserva la SD funcional y prepara otra copia para las pruebas. Con el radio apagado, conserva su FPGA compatible y sustituye en la carpeta IC-705 de la copia los tres BIN del paquete juntos. Comprueba SHA256SUMS antes de usarlos. APP.BIN comprueba tamaño y CRC del DSPPROG.BIN al cargarlo. Si no coincide, no se habilita el puerto digital. Para volver a la versión anterior usa tu SD original.

## Prueba local

Antes de pulsar el PTT, utiliza carga artificial de 50 Ω de potencia adecuada y potencia mínima. Verifica con un receptor independiente los niveles, la desviación, el espectro y la supresión entre intervalos. Limita cualquier emisión a frecuencias y usos autorizados. La compilación no ha verificado potencia, pureza espectral, recepción por un segundo radio, tiempos del PA o latencia física del DSP.

En MENU → SET → My Station, las filas numéricas abren el teclado. Toca YSF TX o P25 TX para cambiar de opción. Los grupos vacíos inhiben el PTT en el protocolo correspondiente. Selecciona después el modo en la segunda página de MODE.

| Modo | Ajustes de transmisión | Alcance |
|---|---|---|
| DMR | DMR ID, DMR Group, DMR Color Code (predeterminado 1) | Móvil directo simplex. Una ráfaga por periodo. Sin repetidor sincronizado ni Tier III |
| NXDN-N / NXDN | NXDN ID, NXDN Group, NXDN RAN (predeterminado 1) | Convencional 4800 / 9600 |
| YSF | My Call Sign, YSF TX en DN o VW | C4FM de grupo, DG-ID 0. VW se aplica a TX |
| P25 | P25 Unit ID, P25 Group, P25 TX en P1 RF | Fase 1 convencional con NAC 293 hexadecimal. Al inicio P25 TX está en OFF |
| P25 | P25 TX en P2 LAB A o P2 LAB B | Prueba interna por PTT de cada canal lógico. Sin salida RF |
| DV / M17 | My Call Sign | Rutas originales de Open705 sin cambios de protocolo. Sin validación propia de estos dos modos |

En P2 LAB el PTT se intercepta antes de activar el transmisor. P2 TEST indica que se inició la prueba. P2 IF indica que volvió una marca de energía del modulador SHARC. Esto no prueba una llamada. Se cortan las dos componentes de salida hacia la FPGA y la prueba termina al soltar el PTT y vaciar la cola o al llegar a 15 segundos. Usa identificadores, reloj y respuesta de sitio locales. No se envían solicitudes a una red. Para Fase 2 por antena faltan la integración del acceso troncal, asignaciones reales, reloj ISCH con marcas de tiempo del ADC, conmutación RX/TX medida y seguimiento de órdenes de la estación durante la llamada. El DSP del proyecto base suspende la recepción durante TX digital. No hay un modo simplex de Fase 2 en este paquete.

## Integración y validación

El codificador AMBE+2 o IMBE de Open705 recibe audio de 8 kHz. El núcleo de XE1POC produce desviación y amplitud. El enlace SSIF0/DCR_PLAY usa bits 31..16 para la desviación a escala de 6000 Hz, bits 15..14 para distinguir transmisión continua, DMR y bucle privado, y bits 13..8 para la rampa. El SHARC interpola a 48 kHz y aplica la envolvente a I y Q antes de SPORT2A. En DMR la etapa final permanece configurada en TX mientras la IF se anula entre ráfagas. Es necesario medir la fuga real de portadora.

Con GCC para ARM bare metal, gcc-multilib, git, gperf, flex, bison, texinfo, gawk, libfl-dev y Python con SciPy, desde ports/ic705 ejecuta `bash native/build.sh` en un árbol limpio. El script obtiene la revisión fijada de Open705, aplica el parche, compila ambas arquitecturas y genera build/native/package. La integración continua ejecuta pruebas del control del PTT con dispositivos simulados y del procesado C de la IF. Los dos archivos de fuente incluyen el proyecto de XE1POC y las fuentes de Open705 modificadas con sus dependencias.

Para repetir la prueba externa ejecuta `python3 native/verify_if.py --dsd /ruta/a/dsd-neo` tras compilar. Se usan tonos generados para la entrada de micrófono. Se compara cada palabra útil con la entrada codificada. Con DSD-neo 2.14.1, 150 de 150 coincidieron en DN, VW, DMR, ambos NXDN y P1. P1 marcó una cabecera y cero irrecuperables. El mismo contador aparece en el control con ocho terminadores limpios al adquirir NAC 293. En P2 se recuperan las palabras desde I/Q y se validan pilotos, CRC y control de llamada. DSD-neo lee la bajada regenerada por una estación simulada. No sincroniza directamente con la subida H-CPM.

Adaptación de Lyra XE1POC con código de DM32 y RadioFoundry. Créditos a VA3BPF y colaboradores de Open705. Consulta las licencias y avisos incluidos. Sin afiliación ni aval de Icom.
