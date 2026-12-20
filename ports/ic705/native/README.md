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
| P25 | P25 Group, P25 TX en P2 TRACK, RIT apagado | Seguimiento de asignaciones de grupo y recepción de voz clara en Fase 2. PTT y RF de subida inhibidos |
| DV / M17 | My Call Sign | Rutas originales de Open705 sin cambios de protocolo. Sin validación propia de estos dos modos |

En P2 LAB el PTT se intercepta antes de activar el transmisor. P2 TEST indica que se inició la prueba. P2 IF indica que volvió una marca de energía del modulador SHARC. Esto no prueba una llamada. Se cortan las dos componentes de salida hacia la FPGA y la prueba termina al soltar el PTT y vaciar la cola o al llegar a 15 segundos. Usa identificadores, reloj y respuesta de sitio locales. No se envían solicitudes a una red. El modo de laboratorio sigue separado de la red.

### P2 LAB con reloj del SHARC

En P2 LAB el ARM envía bloques de 240 muestras, con un instante de inicio y una suma de comprobación. El reloj del DSP avanza a 48 kHz. El DSP espera a tener la ráfaga completa y compensa las 48 muestras de retardo del interpolador. Cada intervalo ocupa 1440 pulsos del reloj, aunque la cola de audio entregue los datos con adelantos diferentes. Si llega una orden tarde, falla la comprobación o se interrumpe el contador, se descarta la cola. P2 LATE indica el fallo. Suelta el PTT antes de repetir la prueba. El bucle interno mantiene en cero la salida I/Q hacia la FPGA.

La consola registra el tiempo que tardan las funciones de preparación de TX y RX durante transmisiones normales. Esos valores miden las rutinas del controlador, sin incluir la respuesta analógica de la antena, la salida del amplificador o la recuperación de la sensibilidad.

## P2 TRACK en el propio radio

Sintoniza el canal de control de tu red de pruebas, selecciona P25, desactiva RIT y configura el grupo en My Station. Elige **P2 TRACK** en P25 TX. Una sintonización manual establece otro canal de control. La opción es pasiva. El PTT local y las solicitudes de TX remoto quedan inhibidos. Para probar el audio de subida sin emitir usa P2 LAB A o B.

| Pantalla | Interpretación |
|---|---|
| P2 FIND / P2 TDMA | Búsqueda del control FDMA y después del control TDMA si no se detecta FDMA |
| P2 CC / P2 LCCH | Control adquirido. Se probaron la detección de identidad, la tabla de canales y la asignación de voz con señales sintéticas FDMA y LCCH |
| P2 TUNE | El programa solicitó el cambio de frecuencia y espera confirmación del VFO. Descarta el audio anterior y espera 30 ms tras el cambio. Falta medir ese margen |
| P2 A / P2 B | Se asignó un canal lógico de voz. El receptor busca el reloj de la portadora de tráfico |
| LOCK A / LOCK B | Sincronía ISCH reciente para el canal indicado. La marca por sí sola no da permiso de transmisión |
| P2 LOSS | Pérdida de muestras o discontinuidad de reloj. Se descarta la sincronía hasta readquirirla |
| P2 OFF | Revisa el grupo, el modo y el RIT |

El SHARC inserta la marca 0x16 tras cada bloque de 24 muestras de discriminador. El contador avanza a 48 kHz e incluye los saltos de DMA que notifica el DSP. El ARM valida el intervalo entre marcas, reduce de 24 a 8 kHz y compensa el retardo del FIR de 37 coeficientes. El origen local se restablece tras cada sintonización. No se usa la hora de llegada a la tarea para deducir la fase de una ranura. El control FDMA se procesa como TSDU, con comprobaciones de NID, CRC, NAC, identificación de red, plan de canales y grupo. El receptor vuelve al control tras el fin de la llamada o la pérdida de voz. No admite asignaciones multibloque ni voz FDMA en P2 TRACK.

### Qué queda para transmitir

El puerto temporal de xe_trunk.h procesa registro, afiliación, solicitud de voz y concesión propia con control FDMA. Solo el banco de software implementa ese puerto. En el radio, el argumento del puerto es nulo. El firmware no envía solicitudes de acceso al sitio. No hay acceso de subida LCCH. P2 LAB tampoco utiliza una concesión de red.

En esta revisión de Open705, tx_on y tx_off en src/drivers/radio.c incluyen esperas fijas mínimas de 51 ms y 9 ms respectivamente en VHF/UHF. El código de src/dsp/main.c suspende la recepción digital durante TX. No se puede alternar la cadena actual en el intervalo libre ordinario de 30 ms. Son tiempos de software, sin medir el hardware. Para conectar el puerto hacen falta control de acceso real, transmisión con instante de inicio y cancelación en el reloj de muestras, y una forma verificada de recibir la señalización durante la llamada. La prueba física debe medir conmutación, retardo completo ADC a RF, rampas y fuga entre intervalos en carga artificial. No se han acortado esperas del amplificador.

### Pruebas reproducibles

En un árbol ya preparado con native/build.sh, ejecuta desde ports/ic705 las siguientes órdenes.

```sh
bash native/check.sh build/native/Open705
make -s build/p2-relay
python3 native/verify_if.py --dsd /ruta/a/dsd-neo
```

La prueba de native/trunk_test.c genera control C4FM, atraviesa las marcas del SHARC, la sintonización simulada y la entrada del módem. En recepción recuperó 80 palabras AMBE+2 del grupo de referencia. En el banco activo cada canal completó registro, afiliación, solicitud, asignación, voz y cierre. En cada prueba se programaron 15 ráfagas en memoria y se recuperaron las 36 palabras originales. El ensayo slot_test.c repite esas ráfagas en el código C del SHARC con entregas de duración variable y desbordamiento del contador. Se comprueban todas las posiciones y se recuperan las palabras desde la IF. Las tramas incompletas, alteradas y fuera de tiempo se rechazan. La prueba comprueba también CRC incorrecto, NAC y grupo ajenos, llamadas protegidas, PTT liberado antes y después de una asignación, sintonización tardía, pérdida de reloj, conflicto de interlocutor y rechazo de la cola. El reloj y la señal de control se simulan. DSD-neo validó 36 de 36 tramas por canal en la bajada regenerada por el simulador. El banco no mide la etapa de RF.

## Integración y validación

El codificador AMBE+2 o IMBE de Open705 recibe audio de 8 kHz. El núcleo de XE1POC produce desviación y amplitud. El enlace SSIF0/DCR_PLAY usa bits 31..16 para la desviación a escala de 6000 Hz, bits 15..14 para distinguir transmisión continua, DMR y bucle privado, y bits 13..8 para la rampa. El SHARC interpola a 48 kHz y aplica la envolvente a I y Q antes de SPORT2A. En DMR la etapa final permanece configurada en TX mientras la IF se anula entre ráfagas. Es necesario medir la fuga real de portadora.

Con GCC para ARM bare metal, gcc-multilib, git, gperf, flex, bison, texinfo, gawk, libfl-dev y Python con SciPy, desde ports/ic705 ejecuta `bash native/build.sh` en un árbol limpio. El script obtiene la revisión fijada de Open705, aplica el parche, compila ambas arquitecturas y genera build/native/package. La integración continua ejecuta pruebas del control del PTT con dispositivos simulados y del procesado C de la IF. Los dos archivos de fuente incluyen el proyecto de XE1POC y las fuentes de Open705 modificadas con sus dependencias.

Para repetir la prueba externa ejecuta `python3 native/verify_if.py --dsd /ruta/a/dsd-neo` tras compilar. Se usan tonos generados para la entrada de micrófono. Se compara cada palabra útil con la entrada codificada. Con DSD-neo 2.14.1, 150 de 150 coincidieron en DN, VW, DMR, ambos NXDN y P1. P1 marcó una cabecera y cero irrecuperables. El mismo contador aparece en el control con ocho terminadores limpios al adquirir NAC 293. En P2 se recuperan las palabras desde I/Q y se validan pilotos, CRC y control de llamada. DSD-neo lee la bajada regenerada por una estación simulada. No sincroniza directamente con la subida H-CPM.

Adaptación de Lyra XE1POC con código de DM32 y RadioFoundry. Créditos a VA3BPF y colaboradores de Open705. Consulta las licencias y avisos incluidos. Sin afiliación ni aval de Icom.
