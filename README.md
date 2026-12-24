# DM32-nxdn-p25 — NXDN-P25-DM32 multimodo para el Baofeng DM-32UV

**[TETRA RX · DM-32UV y DM-1801 Pro](docs/tetra-rx.md)** · Perfil experimental TMO/DMO, solo recepción. Incluye TMO y DMO en el VFO, canales de memoria, CPS y voz en claro con las tablas de ETSI que añade el usuario en el flasher.

[![Regálame un radio en Throne](https://img.shields.io/badge/Throne-Reg%C3%A1lame%20un%20radio-ff69b4?style=for-the-badge)](https://throne.com/lyraarsgoetia) [![Apóyame en Ko-fi](https://img.shields.io/badge/Ko--fi-Ap%C3%B3yame-ff5e5b?style=for-the-badge&logo=ko-fi&logoColor=white)](https://ko-fi.com/lyraarsgoetia)

**¿Quieres firmware para tu radio?** Regálamelo desde mi lista de deseos y lo porto: **<https://throne.com/lyraarsgoetia>** · *Want firmware for your radio? Gift it from my wishlist and I'll port it.*

Unete a mi grupo de telegram <https://t.me/+fGNVb8mR-eliYmMx>

Firmware abierto para el **Baofeng DM-32UV** con **DMR, P25, NXDN48, NXDN96, M17, YSF y D-STAR**.
El VFO recibe **FM comercial** desde 87.5 MHz hasta antes de 108 MHz. Para escuchar **105.7 MHz**,
teclea **1 0 5 7** y pulsa **OK**. Funciona con **RX past bands** desactivado. A 108 MHz comienza la recepción AM.
De **65 MHz hasta antes de 87.5 MHz** se puede recibir FM analógica con ancho de 12.5 o 25 kHz en VFO y canales guardados. Para escuchar **WFM OIRT de 65.8 a 74 MHz** en el VFO, cambia el ancho de banda en el menú rápido hasta ver **WFM**. La siguiente pulsación vuelve a 12.5 kHz. Este ajuste se conserva por VFO durante la sesión. Su sensibilidad requiere pruebas en el DM-32UV.

En la pantalla principal de un solo VFO con texto normal, **RDS** muestra el PI, el nombre de la estación (PS) y RadioText cuando los transmite la emisora. Por ahora se muestran los caracteres ASCII imprimibles.
Para probar la recepción pasiva de **iDAS Type D**, usa NXDN48 convencional en la frecuencia de salida del repetidor, activa DMon y selecciona RAN de recepción 0. La recepción se limita a esa frecuencia. La validación se hizo con tramas simuladas.

Desde el 17 de noviembre de 2026 se compila sobre
[RadioFoundry](https://github.com/RadioFoundry/RadioFoundry) actual (commit `e89121e9`), que ya trae P25 y NXDN, más
los cambios de esta rama en [`integration/current/base.patch`](integration/current/base.patch). Deriva de
[Open25-DM32](https://github.com/tylerwatt12/Open25-DM32) (tylerwatt12). La mantiene **lyra XE1POC**.

> Firmware experimental. Úsalo bajo tu responsabilidad, solo en frecuencias en las que tengas licencia y con un respaldo de tu radio.
>
> **Sobre AES-256:** solo para sistemas comerciales / Part 90 autorizados para cifrar. No lo uses en bandas de radioaficionado: el servicio de aficionados es en claro, aun con licencia.

## Motorola Capacity Plus · experimental

El editor reutiliza la ficha de **DMR Tier III** para guardar un sistema **Capacity Plus** de un solo sitio. Cada sistema conserva su propia configuración. Esta opción sigue llamadas de grupo y permite probar el PTT en redes propias o autorizadas. La interoperabilidad por radio sigue pendiente de una prueba con repetidor real.

1. Crea un sistema nuevo y activa **Motorola Capacity Plus** en la sección de radio. Desactiva la marcación ETSI de grupos. No uses itinerancia ni registro de Tier III.
2. Añade una fila por repetidor con su LCN físico (1–8), frecuencia de recepción y código de color. Marca al menos una fila como control. El radio busca el canal de reposo en las frecuencias programadas y sigue sus cambios.
3. Asocia el canal al sistema, selecciona un contacto de grupo (1–255) y configura la lista de grupos de recepción. Prueba primero en solo recepción.
4. Para probar transmisión, programa el ID asignado por el administrador (1–65535) y la frecuencia TX de cada repetidor. Habilita TX en el sistema y el canal, además de **Permitir PTT de grupo en Capacity Plus**. Espera un anuncio reciente del canal de reposo libre. Si ya hay una llamada, suelta el PTT y espera otro anuncio.

Se han probado tramas sintéticas, audio simulado, selección del slot y bloqueo de PTT. Quedan fuera de esta versión Linked Capacity Plus, acceso restringido RAS, llamadas privadas, datos, emergencia y entrada por PTT a una llamada en curso. Conserva una copia del codeplug y usa un firmware y un editor compatibles.


## Fijar un grupo en P25T

En la pantalla principal, mantén pulsado **9** mientras escuchas una llamada de grupo P25T.
Verás **HOLD TG** y el número del grupo. El escaneo de zona se pausa y la radio sigue las respuestas
del grupo aunque el sistema le asigne otra frecuencia de voz. Funciona también sin escaneo de zona.

Mantén pulsado **9** de nuevo, incluso entre llamadas, para soltar el grupo y reanudar el escaneo si
estaba activo. Cambiar de canal también borra la selección. Es un ajuste temporal de recepción.
El destino del PTT, la afiliación y el codeplug se mantienen. **Sin TG activo** indica que necesitas
esperar a una llamada de grupo para fijarla.

## Recepción P25 en redes simulcast

La compensación experimental de ecos viene activada en el receptor P25 Fase 1, tanto en canales convencionales como en el canal de control y la voz FDMA de sistemas troncales. No requiere editar el codeplug. El módem estima el efecto de los símbolos vecinos durante la sincronización y solo aplica la corrección si reduce el error. Al perder la sincronización o cambiar de frecuencia descarta esos coeficientes.

Se probó con audio de discriminador a 8 kHz y ecos simulados. La entrada del módem carece de muestras I/Q, así que esta mejora tiene límites frente a distorsión LSM intensa. Falta validarla en redes reales. La transmisión no cambia.

En la imagen experimental `-p25p2`, el receptor de voz TDMA también puede sincronizarse desde cualquiera de las dos cabeceras de una pareja fuerte. Sigue verificando la ranura, el grupo y el estado de cifrado antes de abrir el audio.

Si el receptor no sincroniza, consulta [cómo comparar el canal de control con el VFO](docs/p25-phase2.md#when-a-control-channel-does-not-lock).

## Corregir el nombre de un contacto

En **Contactos**, selecciona el contacto, pulsa **#** y elige **Renombrar**.
Corrige el nombre y confirma con **OK**. Se conserva el número de contacto,
el ID, el tipo y la ranura. Las listas RX siguen apuntando al mismo registro.
Para borrar contactos o cambiar la composición de una lista RX, usa el CPS.

## Modos digitales

| Modo | Disponible en la compilación oficial |
|---|---|
| DMR | Tier II convencional y Tier III troncal con RX y TX |
| P25 | Fase 1 convencional y troncal con RX y TX |
| NXDN48 | 4 800 bit/s, canal de 6.25 kHz, convencional y troncal Type-C |
| dPMR | Recepción de voz convencional AMBE+2 de 6.25 kHz en memorias. Experimental, requiere una variante con NXDN |
| NXDN96 | 9 600 bit/s, canal de 12.5 kHz, convencional y troncal Type-C |
| M17 | Voz con Codec 2, selección de CAN y destino. Experimental |
| YSF | System Fusion V/D-1, DN y VW |
| D-STAR | DV simplex en el VFO y en memorias. Guardado verificado en software, con pruebas de RF pendientes |

## Continuidad de audio FM

El DM-32UV confirma la pérdida de señal durante dos lecturas antes de cerrar el audio FM, incluso en el cierre
rápido. Esto evita que un pico aislado de ruido interrumpa la voz. La doble escucha también conserva una respuesta
FM que empieza justo antes de comprobar el otro canal. Las regresiones se reproducen y verifican en software;
la confirmación en el radio sigue pendiente. [Detalles y prueba de recepción](docs/fm-rx-continuity.md).

## Talk Around y acceso directo al VFO

En **Ajustes → Teclas**, puedes asignar **Modo directo (Talk Around)** a la pulsación corta
o larga de una tecla programable. En un canal convencional FM o DMR con desplazamiento,
transmite en la frecuencia de recepción. Pulsa la tecla otra vez para recuperar el desplazamiento.

Mantén pulsado **Back** para ir al VFO que ya tienes configurado en el radio.
La pulsación corta sigue retrocediendo en los menús.

### Radio FM y frecuencias dPMR446

En **Ajustes → Teclas**, elige **FM comercial** (Broadcast FM) para una pulsación corta o larga. Desde la
pantalla principal, usa la tecla para escuchar, gira la perilla para sintonizar y vuelve a usar la tecla para
regresar al canal o VFO anterior. Empieza en 88.1 MHz y recuerda la estación hasta apagar el radio.

En **RX** escribe **446003125**, pulsa **OK**, selecciona **dPMR** y mantén pulsado **OK** para guardar.
Las memorias dPMR y AUTO y el editor de esta versión conservan los seis decimales. En el VFO usa **AUTO**
para recibir dPMR. El controlador del FD6818 usa pasos de 10 Hz. Sin corrección de referencia, programa 446.003130 MHz para ese centro nominal.

**English.** Assign **Broadcast FM** in **Settings → Keys** to a press or hold. Use the same shortcut to return.
Type **446003125** in the RX field for dPMR446 channel 1, select **dPMR** and hold **OK** to save.
Use **AUTO** in the VFO. Reception only.

## Editar zonas desde el radio

En **Zonas**, pulsa **OK** para activar una zona o **#** para ver y editar sus canales.
En **Añadir canal** mantén **OK** para abrir la selección múltiple. Puedes buscar con los dígitos.
Cada fila muestra entre corchetes la posición del canal dentro de la zona. Pulsa **OK** para quitarlo
o agregarlo al final. El asterisco indica cambios pendientes. Mantén **OK** para guardar todo junto
o pulsa **Atrás** para descartar los cambios una vez borrado el filtro. Las memorias y las demás
zonas se conservan. Para mover un canal individual, pulsa **#** sobre él y elige subir o bajar.

## Editor de codeplug DM-32UV y DM-36

En el DM-36, abre el BIN del codeplug o su respaldo ZIP de firmware abierto. Comprueba el tipo de canal y el NAC antes de escribir. Para verificar el resultado, vuelve a leer el radio y revisa el canal de control si usas P25 troncal.

Descarga [dm32-codeplug-editor.zip](https://github.com/donttellmeimcute/DM32-nxdn-p25/releases/latest/download/dm32-codeplug-editor.zip) de la misma versión que el firmware. Descomprime el ZIP, abre una terminal en esa carpeta y ejecuta `py -m http.server 8000 --bind 127.0.0.1` en Windows o `python3 -m http.server 8000 --bind 127.0.0.1` en Linux o macOS. Abre <http://localhost:8000/codeplug/> en Chrome o Edge. Enciende el radio normalmente, conecta el cable de programación de dos pines, cierra cualquier flasher o programa que use el puerto y selecciona el puerto serie del cable.

**English.** Extract the editor ZIP from the matching release. Run the command above from the extracted folder, then open <http://localhost:8000/en/codeplug/> in Chrome or Edge. Start the radio normally, connect its two-pin programming cable, close the flasher and select the cable's serial port in the editor.

- **P25 troncal.** Cada lista RX admite hasta 64 talkgroups. Los primeros 32 también se guardan en el formato compartido con otros modos.
- **P25 en hotspot.** Si el SDR mide la portadora P25 500 Hz arriba de la frecuencia programada, selecciona `P25 TX offset` y prueba −500 Hz. El ajuste inicial es 0 Hz y solo afecta al transmisor P25.
- **DMR.** El ajuste de canal `CRC rejects` tiene tres estados. `Unchecked` admite cabeceras de llamada de voz y entradas tardías con un CRC incorrecto.
- **Protección de claves.** El PIN de lectura del CPS omite las claves de tráfico y los índices Basic. Para revisar o editar tus claves, concede acceso en `Settings → My radio → Unlock or relock programming` y vuelve a leer el radio. Al devolver un respaldo protegido al mismo equipo, el firmware conserva las claves instaladas.
- **Respaldo de privacidad.** Después de una lectura completa, selecciona **Guardar .bin con índices BP y .rfcps protegido** e introduce una contraseña. Permite ambas descargas. El BIN contiene los índices Basic de los canales activos, así que trátalo como información privada. Las claves ARC4 van en el archivo protegido. Para restaurar el par, abre primero el BIN y luego el RFCPS. El editor verifica su correspondencia y bloquea la escritura si faltan referencias o hay conflictos de claves.
- **Lectura restringida.** Si aparece **Protegido / no leído**, puedes editar otros campos. Desbloquea la programación en el radio antes de escribir. El editor vuelve a leer el destino para conservar las asignaciones ocultas. Para quitar la privacidad de un canal de forma explícita, elige **Off**.
- **NRFB 01.050.** La base detecta la variante RF-B y el flasher reconoce su códec. Esta versión incorpora además las correcciones de RadioFoundry para AM en RF-B y para la ruta de audio APRS.

**Nivel de recepción digital.** Abre **Settings → Sound → Digital RX level → Auto level**
para compensar voces fuertes y débiles en DMR, P25, NXDN, YSF, M17 y D-STAR. El ajuste inicial es **Off (0 dB)**.

### Audio de transmisión en M17 y D-STAR

En el DM32-UV, activa **Settings → Talk & listen → Mic AGC** para que el radio ajuste el nivel del micrófono
al hablar y limite los picos antes de codificar. M17 también realza las consonantes mediante preénfasis.
D-STAR conserva el tono seleccionado. El ajuste se comparte con DMR y se aplica al iniciar la siguiente
transmisión. Si ya estaba activo, se usará también en M17 y D-STAR. Apágalo para volver a la ganancia manual.

**English.** Enable **Settings → Talk & listen → Mic AGC** to level M17 and D-STAR transmit audio and limit peaks.
M17 adds pre-emphasis. D-STAR keeps your selected tone. The switch is shared with DMR and takes effect
at the next PTT. If it was already on, it now covers both modes. Turn it off to restore manual gain.
See [audio tests and limitations](docs/voice-agc.md).

### Tono de transmisión D-STAR y tema negro/naranja

En **Settings → Talk & listen → D-STAR TX tone**, **Treble (Agudos)** reduce los graves profundos y
realza la voz. Es el nuevo ajuste inicial. Si antes tenías **Normal**, selecciona **Normal** de nuevo
para desactivar la ecualización. **Low cut** y **Bright** conservan su ajuste. El cambio se guarda y
se aplica en la siguiente pulsación de PTT.

Adaptación del [audio D-STAR de Jeff Gustafson (jeffgus)](https://github.com/jeffgus/DM32-nxdn-p25/releases/tag/v2026.12.13-b50da3a8).
Con **Mic AGC** apagado, D-STAR usa el preamplificador de +30 dB con limitador de picos y el ajuste **Mic gain**.
El codificador realza los armónicos de la voz cuando distingue el habla del ruido de fondo.
La calidad de este cambio queda pendiente de escucha en un receptor físico.

En **Settings → Display → Theme → Night Shift Green** (en español, **Noche (verde)**),
el texto y los indicadores aparecen en verde sobre negro. Al cambiar de tema se recuperan
los colores personalizados.

En **Settings → Display → Theme → Black/orange**, la pantalla usa fondo negro y texto y números
naranja, incluidos los menús. El tema funciona con los estilos de pantalla existentes y conserva
los colores personalizados para cuando selecciones otro tema.

**English.** **Settings → Talk & listen → D-STAR TX tone** defaults to **Treble**. Select **Normal**
again after updating to bypass the tone filter. **Low cut** and **Bright** keep their previous responses.
With **Mic AGC** off, all four settings use the fixed D-STAR preamp and block peak limiter. Select **Settings → Display → Theme → Black/orange** for orange
text and numbers on a black background across Home and the menus.

### Copiar ajustes entre dos DM-32UV

Con ambos radios encendidos en modo normal, usa su cable de programación y cierra el CPS antes de abrir el puerto. El perfil incluye VOX, escaneo, tonos de teclado, temporizadores, bloqueo de transmisión y ahorro de batería. Cada equipo conserva su identidad y su calibración. Para copiar canales, contactos y zonas, usa el editor de codeplug.

Desde la copia del repositorio, instala pyserial y ejecuta lo siguiente. Cambia los puertos por los de tus equipos. Descarga [rfoundry_debug.py](https://raw.githubusercontent.com/RadioFoundry/RadioFoundry/e89121e9/tools/rfoundry_debug.py) y guárdalo junto a `tools/clone_settings.py`. También puedes usar `--client-dir RUTA` si ya lo tienes en otra carpeta.

```sh
python -m pip install pyserial
python tools/clone_settings.py export ajustes.json --port COM4
python tools/clone_settings.py import ajustes.json --port COM5
```

La importación relee los ajustes al terminar. Si se interrumpe el cable, repite la importación para completar los valores pendientes.

### Registrar una falla de recepción en el DM-32UV

Usa el mismo cable y cliente `rfoundry_debug.py` de la sección anterior. Selecciona el canal afectado en el radio, inicia la captura y reproduce el fallo como de costumbre. Para DMR simplex o por repetidor, ejecuta lo siguiente.

```sh
python tools/capture_rx.py dmr recepcion.jsonl --port COM4
```

Para C4FM o FM, cambia `dmr` por `ysf` o `fm`. El archivo conserva la revisión RF cuando el firmware la informa, las frecuencias y los contadores antes, durante y después del fallo. Una captura DMR permite distinguir señal sin llamadas decodificadas de llamadas descartadas por CC o TS. La captura YSF incluye las interrupciones en la entrega de símbolos de transmisión. Puedes adjuntar el archivo a la issue y anotar el instante del fallo.

### Codeplugs grandes en el DM-32UV

El editor web puede repartir los ajustes RFKV entre dos sectores de 4 KiB. El segundo almacena únicamente etiquetas de modo por canal. Los sistemas y las claves permanecen en el sector principal. La capacidad útil combinada llega a 8,160 bytes, según el tamaño de los registros.

Antes de programar, guarda un respaldo completo. Usa el firmware y el editor con soporte de continuación y acceso completo por cable. Los archivos grandes se pueden guardar y abrir sin conexión. Un firmware que no indique compatibilidad no podrá recibirlos desde el editor. Para cambiar las etiquetas de canal de un archivo ampliado, usa el editor. Una vez ampliado, reduce el archivo a un sector antes de volver a una versión anterior.

El primer sector adicional está en `0xF000`. Para cambiar sus registros, el editor alterna con `0xD000` y se detiene si el espacio contiene datos ajenos. Comprueba el bloque nuevo antes de cambiar el enlace del sector principal `0xE000`. La recuperación ante desconexiones protege los ajustes RFKV. El resto del codeplug se programa por bloques independientes.

## Programación con CHIRP

La comunidad comparte un controlador beta para [PocketCHIRP](https://pocketchirp.com)
y [CHIRP de escritorio](https://chirpmyradio.com).

- **Driver más reciente (6 de diciembre de 2026):** [`pc_dm32uv_multimode.py`](https://github.com/user-attachments/files/35927113/pc_dm32uv_multimode.py), publicado por @mjwgeek en el [issue #152](https://github.com/donttellmeimcute/DM32-nxdn-p25/issues/269). Corrige la lectura de los bytes del codeplug con el API actual de CHIRP de escritorio. La actualización de PocketCHIRP está pendiente de publicación por su autor.
- **Versión anterior:** [driver con la corrección de nombres](https://github.com/donttellmeimcute/DM32-nxdn-p25/issues/116#issuecomment-7207860534), preparado con el firmware `8ec4a85d`.

En CHIRP de escritorio, habilita el modo de desarrollador (Help → Developer Mode) y carga el archivo Python con File → Load Module. Busca el modelo **PC-DM-32UV Multimode**. Se verificó la lectura de bytes del driver con CHIRP de escritorio 6d04bd6. La prueba no incluyó lectura ni escritura en una radio física. Conserva una copia del codeplug y prueba primero la lectura, antes de escribir en la radio.

## Seguimiento de satélites

En el DM-32UV, instala **Full** con `SATELLITE_TLE` o **P25 + NXDN + YSF + Satellite**.
La segunda variante omite M17 y D-STAR. Las imágenes Full anteriores y P25 Phase 2 no incluyen
el servicio TLE. Si aparece `command 0x26: status 4`, comprueba la versión en el
[flasher](https://donttellmeimcute.github.io/dm32-web-cps-flasher/flash/).

Enciende el radio normalmente, cierra el CPS y usa el
[actualizador TLE](https://donttellmeimcute.github.io/dm32-web-cps-flasher/satellite/).
El envío reemplaza todos los satélites y perfiles instalados. Al terminar, abre
**Herramientas → Satélite**. El cálculo usa la posición y la hora UTC del GPS o una posición fija y una
referencia de hora válida.

## Gráfica RSSI

Abre **Menú → Herramientas → Gráfica RSSI** para ver la intensidad en dBm de la frecuencia sintonizada,
incluso con el squelch cerrado. **Arriba/Abajo** cambia la ventana entre 2, 5, 10, 20 y 30 segundos.
**OK** alterna entre escala fija (−150 a −30 dBm) y automática. La escala fija conserva la referencia
al girar una antena direccional. Los huecos indican que faltó una lectura del receptor.

## Signal Tools para DM-32UV

La [variante opcional Signal Tools](experiments/signal-tools/RX-FOCUS.md) de
[mjwgeek](https://github.com/mjwgeek) añade cascada de audio, SSTV, RTTY, PSK y
teclado en pantalla. Se compila con `python3 tools/build_current.py --signal-tools`.
Para TETRA, conserva la imagen TETRA de tu modelo. Los perfiles usan binarios independientes.

## Frequency Scan y Morse incluidos

El escaneo VFO recorre todas las bandas RX activas. Con **RX past bands**
en **On** y sin límites guardados, la tabla del DM-32UV cubre **16–1120 MHz**.
El ajuste viene activado por defecto; se conserva una elección explícita de
**Off** al actualizar. Mantén **OK** sobre **Scan low** o **Scan high** para
borrar un límite anterior. El barrido conserva el modo seleccionado al salir
de AM o FM comercial. La sensibilidad y el enganche por encima de 740 MHz
siguen pendientes de medición física; el rango ampliado es experimental.

**Frequency Scan / Escaneo cercano** ofrece **Band → All RX bands**, usa el RSSI para decidir
cuándo probar los decodificadores y mantiene la radio en solo recepción.
Puedes detenerte en un resultado, escucharlo y guardar la frecuencia
como canal RX Only. Desde el VFO, abre el menú rápido y pulsa **#** para
abrir **Señales → Escaneo cercano**. Selecciona **Digital** para buscar DMR,
NXDN, YSF y los demás modos digitales habilitados en la compilación.

La herramienta Morse decodifica tonos sobre una portadora FM continua con
**RX source → FM audio** (**Entrada RX → Audio FM**), la fuente predeterminada.
Acepta tonos de **400 a 1000 Hz**; ajusta **Speed** (**Velocidad**) al transmisor,
entre **5 y 40 WPM**. La velocidad no se detecta automáticamente. Elige
**RF envelope** (**Envolvente RF**) para una portadora que se encienda y apague
con los puntos y rayas. También permite practicar en el altavoz con texto,
CQ, el indicativo y 73, además del envío explícito de tonos Morse por FM.
**Full, Multimode y DMR + FM incluyen ambas
herramientas**, accesibles desde **Herramientas** y **Rápido → Señales**.
También aparecen al buscarlas por nombre en la pantalla de inicio.
Los perfiles de combinación de modos digitales incluyen ambas; Custom Modes
conserva los controles para omitir cada una. Las pruebas en placa siguen pendientes.

Frequency Scan busca por pasos y por intensidad RSSI, mantiene una señal
para escucharla y permite guardarla. La frecuencia mostrada es la sintonía
del receptor: no es un contador instantáneo de banda ancha ni un medidor de
distancia. Una banda estrecha reduce el tiempo para volver a cada frecuencia.
La fuente de audio y la de envolvente se seleccionan de forma explícita.
La corrección no se ha probado en un DM-32UV físico. Consulta el
[procedimiento para recibir Morse](docs/cw-envelope.md) y la
[configuración, validación y límites de RF](docs/monitor-scan-cw.md).

Menús generados por el simulador del firmware:

![Frequency Scan](docs/ui/frequency-scan.png) ![Morse](docs/ui/morse.png)

## Estado (24 de noviembre de 2026)

La release instalable más reciente está en [Releases](../../releases); el flasher sincroniza la imagen publicada por CI. Las pruebas host no sustituyen una medición acústica o de RF.

| Función | Estado |
|---|---|
| Base | RadioFoundry `e89121e9`, instalada y arrancando en la radio del autor, más `integration/current/base.patch`. Trae la desviación de TX de P25/NXDN medida en el HR_C7000 (RadioFoundry #644) |
| Selectores digitales rápidos | En **Menú rápido**, **Code** edita NAC/RAN/DG-ID; **TG** introduce el grupo de P25/NXDN y **Dest** edita el destino YSF. Son cambios temporales hasta guardar el canal |
| Escaneo de zona | **Herramientas › Escaneo › Zone Scan Speed › Empty-channel dwell** permite elegir **20 ms**. El DM32 avanza cuando confirma dos lecturas sin señal con el sintetizador enganchado. DMR dedica al menos 50 ms a comprobar las ráfagas. Una señal activa conserva el tiempo de adquisición de su protocolo |
| Nivel de voz P25/VW | Entrada PCM del codificador IMBE calibrada a ×4 (12 dB) con saturación, no overflow; prueba host de ganancia y límites. Pendiente comparación acústica en el aire |
| Dual watch | La tercera fila DMR elige una representación que conserve el color code completo junto al indicador PTT; port de RadioFoundry #856 y su follow-up, con `uiSim --layout` en 0 problemas |
| DMon en dual watch NXDN | Cada canal conserva su propio monitor digital al alternar; press y release de Monitor actúan sobre el slot seleccionado aunque el dwell cambie al otro, y cambiar de canal/VFO limpia el latch. Regresión host con dos NXDN96, 500 alternancias y salto B→A entre press/release. El ruido de [#65](../../issues/65) sigue pendiente de prueba acústica en radio |
| YSF | V/D-1, DN y VW, DG-ID, destino Group/CQ y metadatos de callsign. RX selecciona AMBE o IMBE según el `DT` recibido, aunque TX esté configurado en otro modo, y restaura el path de TX al terminar; regresión host cruzada con frames PCM y PTT. Falta confirmación con Pi-Star/radio en [#64](../../issues/64) |
| ARC4 DMR | Motorola Enhanced Privacy (ALG `0x21`, clave de 5 bytes) en TX/RX y late entry. Pruebas host y [reporte de interoperabilidad de un usuario](../../issues/28#issuecomment-7068964195) |
| NXDN96 en el aire | DSD+ sincroniza y decodifica llamadas NXDN96 de este firmware (18 nov, 13:45: TG 91, RID 321, RAN 22, tramas de voz fluyendo) |
| NXDN48/NXDN96 troncal (Type-C) | **Nuevo** (`nxdn-trunking.patch`). Un canal NXDN con *Troncal* (o el VFO NXDN) acampa en el canal de control (su frecuencia de RX), decodifica el CAC y sigue las asignaciones `VCALL_ASSGN` de su grupo, las llamadas a todos y las de su ID de unidad (o todos los grupos). **Con TX**: se registra (`REG_REQ`) y con PTT pide canal de voz (`VCALL_REQ`, Long CAC por la frecuencia de TX del canal); al asignarse transmite en RTCH en la frecuencia de entrada del canal de voz. Frecuencias por DFA (`SITE_INFO`, OFN/IFN) o por un plan lineal base + número × separación. **Radio**: fila *Troncal* (Off/Grupo/Todos los grupos) en el editor de canal y mosaico 9 *Tronc* en el menú rápido del VFO NXDN (`?` sin registro, `*` en canal de voz). **CPS web**: Troncal, Todos los grupos, base y separación del plan. Pruebas host (CAC y Long CAC, registro, petición, cola, rechazo, concesión, flujos de UI). Codificación del CAC idéntica a DSD-FME; Long CAC y mensajes según SDRTrunk. **Sin probar contra un sitio NEXEDGE/Type-C real**: úsalo solo en un sistema autorizado. Detalles en `docs/spec/nxdn-trunking.md` del parche |
| NXDN TX | El monitor de servicio de KN4SWB midió FSK error 19,3 % y desviación de símbolo 993 Hz (nominal 1050 Hz) en 441,1125 MHz. **All-call portado:** un canal sin talkgroup ya transmite destino all-call (`e6c105f`, `fix_dst()` en el engine NXDN, con test host). **40 Hz no portable:** el fix candidato (`d30230a`, `.flat_tx_hpf_hz = 40` en el tap de audio plano de la serie vieja) no tiene equivalente en este build — el TX NXDN va por el engine 4FSK nativo del HR_C7000 y la TX RAM lleva símbolos, no audio, así que no hay high-pass que pre-compensar (`3e83541`, documentado en `docs/spec/nxdn.md`). No se toca el gain ni la desviación. Re-medición de KN4SWB pendiente |
| Modo por canal | Fila **Modo** en cada canal con FM, AM, DMR, P25, NXDN 4800, NXDN 9600, YSF, M17 y D-STAR. |
| AM | Tipo de canal AM propio, solo RX, en cualquier frecuencia que sintonice el receptor (p. ej. banda aérea) |
| Recepción ampliada | Activada por defecto. Solo RX fuera de las bandas de TX |
| Monitor digital (DMon) | En P25 y NXDN: oye llamadas de cualquier grupo, NAC o RAN del canal. El popup sigue el estado publicado por radio; `uiFlowTest` ejercita el orden real radio→UI |
| AES-256 DMR | Formato Motorola (FID `0x10`, ALG `0x25`, ID de clave 1–255). Compatible en ambos sentidos con la DM‑32UV de fábrica en llamadas de grupo, en simplex y por repetidor, según las [pruebas en el aire de `01da5d26`](https://github.com/donttellmeimcute/DM32-nxdn-p25/issues/40#issuecomment-7021512953) |
| AES-256 P25 | Formato TIA-102.AAAD-A (ALGID `0x84`, KID de 16 bits). El keystream coincide con el de OP25 para una clave y un MI de referencia. **Sin probar contra un Motorola u otra marca** |
| AES-256 NXDN | Formato del estándar NXDN TS 1-D (cipher 3, KID 0-63, VCALL_IV). Coincide bit a bit con los 32 vectores de prueba del estándar. Entrada tardía: descifra desde la sesión siguiente (hasta 1,3 s). **Sin probar contra Icom o Kenwood** |
| DMR Tier III | Estación móvil, activada por defecto (`CONFIG_DMR_TRUNK`, `CONFIG_DMR_TRUNK_TX`): canal de control, registro, llamadas de grupo y privadas, datos cortos (RadioFoundry). Sin probar en un sistema real |
| P25 troncal | Fase 1, activado por defecto (`CONFIG_P25_TRUNK`): canal de control, seguimiento de llamadas y **TX troncal** (registro, afiliación, petición de canal de voz con PTT) cuando el canal permite TX, tiene ID de unidad y TG y el sistema no es *solo escucha* (RadioFoundry). Sin probar en un sistema real |
| Tonos de permiso estilo Motorola | DMR: el chirp de MOTOTRBO (cuatro notas rápidas). P25 y NXDN: el permiso de ASTRO 25 (tres bips de 910 Hz) antes de transmitir. Se apagan en Ajustes › Sonido › Tono de permiso. El primer PTT DMR tras NXDN, FM o P25 ya no sale sin voz: la voz retoma en su primer bloque la ruta del altavoz que el tono de permiso dejaba encendida (el fix 0043 se había perdido al cambiar de base; `3f1c173`, cubierto por `ambeVoiceTest` en host). **Pendiente confirmación en el aire** de ese primer PTT |
| APRS, GPS, hotspot | KISS TNC usa el cable de programación a 115200 baudios con **Herramientas → APRS → KISS por USB** (en inglés, **KISS on USB**). Para recibir AX.25, sintoniza en FM la frecuencia APRS configurada. El TX AFSK separa el micrófono analógico de los tonos y RX libera el audio antes de salir del canal APRS. Validado en software. Falta la prueba física de esta compilación. |

## Cambio de base: qué se pierde y qué hacer

La versión anterior (`ce281744`) era una serie de parches sobre un RadioFoundry más viejo. Esta la reemplaza. Se
pierde, por ahora:

| Antes | Ahora |
|---|---|
| Cuatro claves AES en EEPROM (`0x7C00`) y la clave por canal en el byte `0x32` | Las claves van en el llavero del codeplug (CPS web, pestaña Radio). **Vuelve a cargar tus claves** después de actualizar y revisa los canales que tenían AES |
| P25 fase 2 (TDMA) | [Compilación experimental para canales P25T](docs/p25-phase2.md). Incluye TX a baja potencia con la calibración de fábrica del DM‑32UV RF‑B. |
| RX de datos (fase 2) | [ACARS, VDL2 beta y POCSAG](docs/data-rx.md) en Herramientas → RX de datos. Solo recepción. Pruebas de señal simulada, pendientes de validación en radio. |
| Barcos (AIS) | [Barcos oídos](docs/ais.md) en 161,975 y 162,025 MHz, con distancia y rumbo, en Herramientas → AIS. Solo recepción, en la compilación normal. Probado en un DM-32UV con señal de prueba en carga; falta probarlo con barcos reales. |
| AES-256 en DMR por canal (byte `0x32`) | Selección por canal en el editor y en la radio. **Predeterminado de la radio** usa el ajuste general de privacidad |
| Tema «Rosa», mensajes DMR de texto libre | El tema Rosa volvió como capa Kawaii (`CONFIG_UI_KAWAII`, `7c972f0`): tema rosa claro en toda la UI y foto de arranque. Los mensajes DMR de texto libre de la serie vieja siguen fuera; lo que trae esta base es DMR SMS/TMS de RadioFoundry |

En la radio del autor, actualizar desde la versión anterior conservó canales y calibración. Haz siempre el respaldo
que ofrece el flasher. La serie de parches anterior queda en `integration/radiofoundry/` y `docs/` como historia; ya no se compila.

## Hotspots, repetidores y otras radios

El NAC/RAN de **TX** debe coincidir con el del otro equipo; Pi-Star usa NAC 293 y RAN 1. NXDN 4800 es el «VN» de Icom
(6,25 kHz). Si el hotspot necesita un offset de cientos de Hz, corrige la radio en **Ajustes › Avanzado › Ajuste frec**.

La radio también funciona como hotspot M17 para un MMDVMHost con M17 y M17Gateway: el host codifica las tramas y la
radio solo las transmite y devuelve lo que recibe. Un DM-32UV con el interruptor de encendido defectuoso o sin
altavoz sirve como hotspot dedicado DMR o M17: ver [docs/radio-as-hotspot.md](docs/radio-as-hotspot.md) (puente
entre los pads **BAT** y **SW** de la placa principal).

Para cambiar el grupo sin editar el codeplug, abre **Menú rápido › TG** en el canal P25 o NXDN e introduce el ID con el teclado o las flechas; en YSF, **Menú rápido › Dest** edita el callsign de destino. **Menú rápido › Code** cambia NAC, RAN o DG-ID según el modo. Estos valores son temporales; usa **Guardar canal** si quieres conservarlos.

### Pantalla de actualización

Al entrar en **PC Loader** desde el firmware, la foto del gato aparece en todos
los temas junto con el estado de conexión y la indicación para salir. La pantalla
la dibuja la versión instalada, así que el cambio se verá al volver a entrar en
PC Loader después de instalar esta versión. El cargador de fábrica queda intacto.

### FM fuera de banda nominal en la imagen experimental

Para transmitir en **todos los modos disponibles** en 200–350 MHz, usa
`python3 tools/build_current.py --extended-tx`. La imagen **-xtx** permite FM, DMR, P25, NXDN,
YSF, M17 y D-STAR en el VFO y en memorias con TX autorizado. Conserva los límites de
excitación del amplificador durante las ráfagas digitales. Los canales de solo recepción,
AM y AUTO siguen sin transmitir. Esta opción es experimental y requiere validación de RF en banco.

La opción `python3 tools/build_current.py --extended-fm` genera una imagen separada con el sufijo
`-xfm`. Habilita 200–350 MHz para recepción y PTT manual en FM estrecha (12,5 kHz), incluso con
**RX past bands** desactivado. Elige FM en el VFO o una memoria autorizada para TX. Se conservan los bloqueos
de los canales de solo recepción, de los modos digitales y del hotspot en ese intervalo. La compilación
normal conserva sus límites anteriores.

El equipo requiere datos de calibración válidos y limita la excitación del amplificador. La potencia indicada
en pantalla no es una medida de salida en este intervalo. La sensibilidad, la potencia y las emisiones
espurias están pendientes de medición. Verifica el equipo en banco con carga de 50 Ω y analizador antes
de usar una antena. Transmite únicamente en las frecuencias y condiciones autorizadas.

### WIRES-X desde el DM-32UV

En un canal o VFO YSF, abre **Menú rápido › 9 WX**. **Buscar nodo** consulta qué nodo responde y muestra la sala
enlazada. Para cambiarla, selecciona **Conectar por ID**, teclea los cinco dígitos y pulsa **OK**. **Desconectar**
solicita cerrar el enlace. Espera el estado que confirma el nodo antes de hablar con PTT.

**Guardar una sala por canal.** En una memoria YSF, usa **Conectar por ID** y, cuando responda el nodo,
vuelve a la pantalla principal y mantén pulsado **OK**. Se guardarán la sala y los demás cambios temporales
del canal. También puedes escribir los cinco dígitos en **Sala WIRES-X** en el editor del canal o en el CPS,
sin transmitir. Para quitar la sala, deja ese campo vacío y guarda. En CSV usa la columna `YSF Room ID`
y conserva los ceros iniciales, por ejemplo `00014`.

**Conectar desde memoria.** Selecciona el canal y mantén pulsado **9** en la pantalla principal. Espera
la confirmación del nodo. Cambiar de canal o escanear no transmite. **Conectar por ID** también muestra
la sala guardada y permite escribir otra. **Desconectar** conserva la memoria. Si habías puesto el número
en **Destino**, pásalo a **Sala WIRES-X**. **Destino** es el indicativo de voz y **DG-ID** controla el grupo de radio.

**Salas** pide al nodo una página de hasta 20 salas. **Buscar salas** permite escribir hasta 16 caracteres
del nombre. Usa **Página siguiente** o **Página anterior** para recorrer los resultados. Al pulsar **OK**
sobre una sala, el radio solicita la conexión. Espera a que aparezca **Conectado** antes de usar el PTT.

**Buscar nodo** admite las respuestas WIRES-X de distintos modelos y las que incluyen la posición del nodo.
Los estados `3` y `5` requieren un ID de sala válido. Gracias a jeffgus (#547) y ea1nk (#554) por las correcciones.
Si el nodo responde en un formato desconocido y no llega otra respuesta válida antes de que termine la espera,
el radio muestra **Formato de respuesta no compatible**. Las listas incompletas o con suma de verificación
incorrecta se descartan. Gracias a **9V1BF** por los cambios de compatibilidad, las capturas SDR y las pruebas
por radio de la versión aportada, y a **Jeff Gustafson** por la implementación de referencia del directorio.

**Conectar** y **Desconectar** aceptan el prefijo `5D 41 5F` con cualquier cuarto byte.
Si la respuesta pasa la suma de verificación y no confirma lo solicitado, baja hasta **Motivo**,
**Bytes de resp.** y **Sec/Est/ETX** en **9 WX**. La secuencia y el estado se muestran en hexadecimal
y la posición de ETX en decimal. `--` indica que faltaba el estado. Si ves **Sin confirmar**,
**Sala incorrecta** indica que el nodo informó otra sala y **Sigue conectado** indica que el enlace
seguía activo tras pedir la desconexión.
El radio puede consultar el estado una vez antes de mostrar el diagnóstico, sin repetir la orden.

Si el radio indica **RX** y después aparece **Sin respuesta**, revisa la fila **RX**.
**Data FR 1/4** indica que llegó en orden el primer fragmento de los cuatro esperados.
Con **4/4**, aún se exige que la respuesta corresponda a la consulta y pase la suma de verificación.
**DG-ID** indica que el filtro rechazó tráfico. **DN**, **VW** o **V/D-1** indican un modo de voz.
El receptor vuelve a decodificar los bloques dañados usando el nivel de cada símbolo y conserva
las comprobaciones de CRC. Esta segunda pasada se realiza en recepción, sin volver a transmitir.

El equipo envía la orden de conectar o desconectar una vez. Acepta el acuse del nodo o un informe
de estado que confirme la sala solicitada o la desconexión. Si a los seis segundos de terminar la transmisión
falta la confirmación y el equipo sigue libre en la misma frecuencia, envía una sola consulta **Buscar nodo**.
**Sin confirmar** significa que el nodo pudo aplicar la orden, pero el equipo no recibió una confirmación válida.
**Sin respuesta** queda reservado para una consulta manual sin respuesta válida.

Si aparece **Desconectado** junto con el
nombre del nodo, la consulta tuvo éxito y el nodo está libre. Si aparece **Sin respuesta**, verifica el indicativo
YSF, las frecuencias y la desviación del nodo. El DG-ID de recepción 00 acepta respuestas de cualquier DG-ID.

Para un hotspot WPSD o Pi-Star con YSFGateway, usa las frecuencias del hotspot, el indicativo YSF del radio y
el modo **YSF DN**, destino **ALL** y **DG-ID 00** para la primera prueba. En un canal guardado, ajusta **Desviación baja** según MMDVMHost. Usa **Off** si el hotspot tiene <code>LowDeviation=0</code> y **On** si tiene <code>LowDeviation=1</code>. El VFO usa desviación normal. Para enlazar un repetidor de la red Yaesu, el nodo local tiene que ofrecer WIRES-X por radio.
Consulta el ID de cinco dígitos en la lista del gateway o de la red que estés usando. Esta implementación cubre
detección, conexión directa y desconexión. La interoperabilidad por RF queda pendiente de prueba con radio físico.

### DMR AES-256 con el firmware de fábrica

1. En el CPS de Baofeng, abre **Digital Encrypt Systems** y consulta la clave **AES256** de 32 bytes y su número en la columna **Encryption ID**. Usa el valor completo de 64 caracteres hexadecimales del editor de la clave. La cuadrícula puede ocultar los primeros ocho.
2. En el CPS web, abre **Radio → Claves AES-256**, registra el mismo valor para **DMR** con ese **ID de clave** y selecciónalo en cada canal que lo use. Por ejemplo, una clave en la fila **No. 1** con **Encryption ID 4** debe quedar como **ID 4**.
3. Guarda el codeplug y comprueba una llamada en cada sentido con el mismo grupo, CC y ranura. Para este procedimiento ambos radios deben usar AES-256. Para AES-128, selecciona el tipo **DMR AES-128** y una clave de 32 dígitos hexadecimales en ambos radios ([#47](../../issues/47)). **ARC4** usa una clave DMR Motorola de 5 bytes ([#28](../../issues/28)).

El importador de respaldos de fábrica requiere volver a cargar y asignar las claves manualmente. La ubicación de **Encryption ID** en el archivo `.data` sigue por confirmar. [Reporte de interoperabilidad y formato del respaldo](../../issues/42)

En DMR, AES protege la voz. Los SMS/TMS y los datos LRRP se transmiten en claro. Los identificadores de origen y destino, incluido el grupo de conversación, y la posición enviada como GPS Info siguen visibles en la señalización. [Seguimiento del cifrado de datos](../../issues/70).

## Instalar

**Seleccionar una clave AES-256 por canal.** Carga las claves en **Radio → Claves AES-256** del
CPS web. Abre un canal DMR, P25 o NXDN convencional y selecciona el ID en su campo AES-256.
También puedes elegirlo con las flechas en **Canales → Editar canal → Clave AES-256** en la DM32
y mantener **OK** para guardar. Cada modo muestra los IDs de su llave. DMR permite **Predeterminado
de la radio**, que usa la configuración general de privacidad. P25 y NXDN permiten **Desactivado**.

1. Usa el **web flasher**: <https://donttellmeimcute.github.io/dm32-web-cps-flasher/> (Chrome o Edge de escritorio, Web Serial), o descarga la imagen `.bin` sin códec de la última [release](../../releases). El flasher recibe la versión publicada por CI; si todavía muestra la anterior, espera a su sincronización o baja el `.bin` directamente de GitHub.
2. Pon la radio en modo actualización: apagada, mantén **PTT + SK1** al encenderla (LED verde).
3. El flasher hace un respaldo, toma el códec AMBE de tu propia radio (o del archivo de firmware de fábrica que elijas) y lo instala junto al firmware.

**Sobre el AMBE:** el códec AMBE+2 (voz DMR y NXDN) es de DVSI y Baofeng. **No se distribuye aquí**: ni la release ni el repositorio lo contienen. Solo pasa entre tu radio, tus archivos y tu navegador. Sin él funcionan FM, AM y P25 (IMBE libre); DMR y NXDN necesitan el códec de tu radio.

Si necesitas el archivo original, Baofeng ofrece el [firmware oficial DM-32UV v1.01.048 (ZIP)](https://baofeng.s3.amazonaws.com/Baofeng_DM-32UV_Firmware_v1.01.048.zip), enlazado desde su [página de descargas](https://www.baofengradio.com/pages/download). El flasher reconoce ese ZIP en el selector de firmware original. No hay una descarga independiente de AMBE alojada en este proyecto. La [licencia pública de DVSI, sección 2.3](https://www.dvsinc.com/papers/DVSI%20End%20User%20Product%20Liceanse%20Agreement.pdf), exige consentimiento escrito para distribuir su software a terceros; no contamos con ese permiso.

## D-STAR DV experimental

El DM‑32UV RF‑A usa el nuevo perfil de transmisión GMSK de ±2100 cuentas del archivo de prueba.
El perfil RF‑B conserva su nivel de ±1900 cuentas. Las dos revisiones se detectan al arrancar.

Selecciona **D-STAR** en **Canales → Editar canal → Modo** y mantén **OK** para guardar.
En el VFO se puede elegir en **Menú rápido → Modo**. En el [CPS web](https://donttellmeimcute.github.io/dm32-web-cps-flasher/codeplug/),
abre un canal, elige **D-STAR** en **Modo** y escribe el codeplug. Para NXDN, la opción **Velocidad** del editor permite
elegir 4800 o 9600 bit/s.

Configura tu indicativo en **Ajustes → Mi radio → Nombre de radio**. Para un hotspot externo,
configura `RPT1` y `RPT2` en el canal D-STAR del CPS. Si es simplex, pon la misma frecuencia en RX y TX.
Consulta [cómo configurar D-STAR y probar el eco](docs/dstar-experimental.md#external-hotspot).

## Compilar

Linux (o WSL) con el toolchain C-SKY (`tools/bootstrap_toolchain.sh` y `tools/bootstrap_newlib.sh`, ver [docs/build.md](docs/build.md)):

```sh
python3 tools/build_current.py      # build/current: RadioFoundry e89121e9 + integration/current/*.patch
make -C build/current/tests/host voiceCipherTest nxdnEngineTestAes p25EngineTestAes
```

La imagen queda en `build/current/build/dm32/rfoundry_dm32.bin`. Detalle del cifrado: `docs/spec/air-encryption.md` dentro del árbol `build/current`.

**Burbujas rosa** es el estilo visual predeterminado. En **Ajustes › Pantalla › Estilo visual** hay nueve
paletas de burbujas más y se pueden elegir los diseños anteriores. RadioFoundry y Factory Classic usan rosa
con el tema predeterminado. Noche, Alto contraste y Negro/naranja siguen disponibles como temas de pantalla.
P25 Fase 2 usa las mismas paletas con una variante compacta que reutiliza los menús y la doble escucha existentes.

El flasher ofrece **Completa**, **Multimodo** (FM, DMR, P25, NXDN y YSF) y **DMR + FM**. Las tres conservan APRS.
Para compilar una de ellas, usa `--variant full`, `--variant multimode` o `--variant dmr-fm`. Las variantes reducidas
quedan en `build/current/build/dm32-<variante>/rfoundry_dm32.bin`.

Para una combinación propia, repite `--without` con los módulos que quieras omitir. Por ejemplo,
`python3 tools/build_current.py --without m17 --without dstar`. Los módulos disponibles aparecen con `--help`.
Si omites P25, también se omite D-STAR. Si omites P25, NXDN y YSF, también se omite M17.
MDC-1200 usa el modulador AFSK de APRS y se omite cuando desactivas APRS.
Instala la imagen con **Usar mi propia compilación del firmware** en el flasher.

El radio arranca en inglés por defecto; el idioma se cambia en **Ajustes → Pantalla → Idioma**. Para incluir otras
interfaces en la imagen, usa `--lang` con uno o varios códigos (`es`, `it`, `fr`, `zh`; `en` siempre está incluido),
separados por comas o espacios, o repite la opción: `python3 tools/build_current.py --lang zh`,
`--lang zh,fr` o `--lang zh fr`. `--lang` selecciona exactamente esas interfaces (las demás se omiten para no gastar
flash). Para arrancar en otro idioma, añade `--default-lang zh` (u otro código); su catálogo se compila aunque no
aparezca en `--lang`. Sin `--default-lang`, el idioma inicial es inglés; sin `--lang` se mantienen los catálogos
predeterminados del árbol.

La compilación predeterminada del DM-32UV desactiva el servidor de estado HTTP y el repetidor DMR SFR para recuperar RAM.

Las versiones que ofrece el flasher incluyen TX de banco de 220 a 230 MHz mediante PTT manual en FM estrecha.
El firmware limita la excitación y comprueba el enganche del PLL. Usa una carga ficticia de 50 Ω para medir la
salida RF. La opción local `--bench-tx-1p25m` genera una imagen con nombre de banco en
`build/current/build/dm32-bench-1p25m/rfoundry_dm32.bin`.
El PA está fuera de su rango calibrado de fábrica en esta banda. En México, el CNAF atribuye 220 a 225 MHz
al servicio de aficionados y, desde 225 MHz, al fijo y móvil. [Cuadro Nacional de Atribución de Frecuencias](https://www.ift.org.mx/sites/default/files/c-erro-06-cnaf_06-22_version_accesible.pdf)

Si usas `--tree`, elige un directorio dedicado y vacío la primera vez. Al volver a compilar en ese directorio,
la herramienta restablece el commit base y elimina los archivos sin seguimiento fuera de `build/`.

**Compilación y release automáticas:** cada commit a `main` pasa las pruebas host y publica las variantes sin
códec, sus manifiestos y `SHA256SUMS` en la misma release. Después solicita la sincronización del flasher si
`FLASHER_TOKEN` está configurado. El workflow usa código fuente y la toolchain C-SKY.

## Apoya el proyecto

¿Quieres soporte para otro radio? Si me regalas uno desde mi lista de deseos, puedo hacer firmware para él:
**<https://throne.com/lyraarsgoetia>**

También puedes apoyar el desarrollo del firmware y del flasher en Ko-fi: **<https://ko-fi.com/lyraarsgoetia>**

Apoyar en Ko-fi o regalar un radio es apoyar mi tiempo de desarrollo. El firmware es gratuito y libre (GPL-3.0-or-later): apoyar no compra el firmware, ni acceso anticipado, ni el códec AMBE. El AMBE no se distribuye aquí y sigue saliendo de tu propia radio.

## Créditos y licencia

- **Open25-DM32** original: tylerwatt12 (KD8ZMM). Puedes apoyar su trabajo en [GitHub Sponsors](https://github.com/sponsors/tylerwatt12?metadata_project=open25-dm32) o [Ko-fi](https://ko-fi.com/kd8zmm).
- **RadioFoundry**: The RadioFoundry Authors (MIT; avisos conservados en el parche).
- Fila de modo con AM, recepción ampliada, DMon en P25/NXDN, AES-256 en DMR/P25/NXDN, tonos de permiso estilo Motorola y la
  serie anterior: **lyra XE1POC**.
- **[ea1nk](https://github.com/ea1nk)**: filtro de recepción RRC de 31 coeficientes y compensación inversa sinc para mejorar la sensibilidad de NXDN48, NXDN96 y dPMR ([PR #551](https://github.com/donttellmeimcute/DM32-nxdn-p25/pull/551)); incluye mediciones de banco y simulaciones. La mejora en sensibilidad RF depende del equipo y queda pendiente de validar en la revisión integrada.
- **[pyopower/M17Forge](https://github.com/pyopower/M17Forge)** y los autores de **RadioFoundry** aportaron el control automático de ganancia y el limitador de picos para M17 y D-STAR. Se conservan los [avisos MIT](LICENSES/M17Forge/LICENSE) y la adaptación del tono D-STAR de **Jeff Gustafson (jeffgus)**.
- **9V1BF** ayudó a mejorar D-STAR con capturas de RF y pruebas de interoperabilidad con el IC-705.
- **Jim Ancona (N1ADJ)** y el **M17 Project**: suite de conformidad y vectores usados en la [prueba local de CRC‑16 de M17](docs/m17-crc-conformance.md).

El proyecto se distribuye bajo [GPL-3.0-or-later](LICENSE) salvo que un archivo indique otra cosa (el código de RadioFoundry es MIT). Procedencia de cada fuente: [docs/licenses.md](docs/licenses.md).

---

## English summary

**Optional DMR log.** Build the standard DM-32 profile with
`python3 tools/build_current.py --dmr-log`. Open **Tools → DMR log** to inspect
recent receive events, including slot, color code, source and destination.
The log is held in RAM. It is omitted from default and specialized builds.
This adapts the community contribution in [issue 569](../../issues/569).

**P25T talkgroup hold.** On Home, hold **9** during a group call. **HOLD TG** and the group ID appear.
The radio pauses zone scanning and follows replies even when the system assigns another voice frequency.
Hold **9** again to release the group and resume an active scan. This also works between calls.
Changing channels clears the hold. It affects reception only and leaves PTT and affiliation unchanged.

**YSF directory.** Under **Quick → 9 WX**, select **Rooms** to browse the node's directory or
**Search rooms** to enter a name. Press **OK** on a room to connect. The radio verifies the entire
page before displaying it. **Find node** also recognizes the 127-byte linked-room response with
subcode `1` and state `5`. An unknown but checksum-valid DX reply leaves the request open for a
supported response until timeout.

**YSF room memory.** On a stored YSF channel, use **Quick → 9 WX → Connect by ID**. Enter the five digits,
press **OK** and wait for the node to reply. Return to Home and **hold OK** to save the room and any other
temporary channel changes. Next time, select that channel and **hold 9** to link. Wait for **Connected**
before speaking. Tuning and scanning alone never send a link request.

The radio accepts a matching node status report as confirmation. After six seconds without a match,
an idle radio on the same frequency can send one Find Node inquiry. It never repeats the room change.
A timeout leaves the result unknown. The optional `--extended-fm` image enables experimental manual
narrow FM on 200–350 MHz. Verify RF output into a dummy load before use.

To program a room without transmitting, edit **WIRES-X room** on the radio or in the codeplug editor and save.
Use the **YSF Room ID** column in CSV. Keep leading zeros such as `00014`. A blank field clears the preset.
If you entered the room number in **Destination**, move it to **WIRES-X room** and use your usual voice
destination (typically **ALL**) and DG-ID.

Open firmware for the Baofeng DM-32UV with DMR (Tier II and Tier III), P25 Phase 1, NXDN48/NXDN96,
M17, YSF (V/D-1, DN and VW), D-STAR DV simplex, FM and AM receive. D-STAR is available in the VFO and stored
channels. M17 and D-STAR are experimental. The build includes AES-256 voice on DMR (Motorola layout, verified with stock DM-32UV firmware), P25
(TIA-102.AAAD-A layout, matches OP25's keystream) and NXDN (matches the NXDN TS 1-D test vectors), plus Motorola ARC4 on DMR. Since 2026-11-17 it builds on [RadioFoundry](https://github.com/RadioFoundry/RadioFoundry)
(`e89121e9`) plus `integration/current/*.patch`; the old patch series no longer builds. Quick Code/TG/Dest selectors cover P25, NXDN and YSF. YSF RX follows the received VW/AMBE data type and restores the configured TX voice path (host-tested); Pi-Star and on-radio confirmation remain open in #64. The dual-watch DMR row keeps the complete color code beside the PTT pill (RadioFoundry #856). Motorola-style talk permit tones. DMR PCM recovery after NXDN/FM/P25 is host-tested (`3f1c173`); hotspot wake-up and on-air confirmation remain open in #62. DSD+ decodes NXDN96 calls from this firmware (18 Nov: TG 91, RID 321, RAN 22). A talkgroup-less NXDN channel now transmits all-call (`e6c105f`). The 40 Hz NXDN TX pre-compensation (`d30230a`) has no equivalent in this build — NXDN TX goes through the HR_C7000 native 4FSK slot engine, not an audio path — so it was documented as not portable (`3e83541`), not ported. The current build supports P25 Phase 1 trunking TX. Reload AES keys when migrating from the older patch series. The pink theme is back as the Kawaii layer (`7c972f0`). Releases ship the image **without** the proprietary AMBE
codec; the [web flasher](https://donttellmeimcute.github.io/dm32-web-cps-flasher/) takes it from your own radio.
DMR AES-256 group calls were verified over the air in both directions with stock Baofeng DM-32UV firmware, on simplex and through a repeater. In Baofeng CPS, **Encryption ID** is the on-air key ID. Use that ID and the same full 32-byte key when entering the key manually in the web CPS. [Interoperability report](../../issues/42)

DMR AES protects the voice payload. SMS/TMS and LRRP data are transmitted in the clear. Source and destination IDs, including the talkgroup, and location sent as GPS Info remain visible in DMR signaling. [Packet data encryption tracking](../../issues/70).

GPL-3.0-or-later, RadioFoundry code MIT.

**MDC-1200 ID on FM channels:** an FM channel can send its 4-digit hex unit ID when a transmission starts,
ends or both, and can decode the IDs it receives (shown under the signal meter, then as the last ID heard). The settings
are per channel (ID type, Send ID, Own ID, Decode IDs on the radio; the web CPS and CSV carry the same fields). It is
three patches on top of the others, `integration/current/mdc1200-ptt-id.patch`, `mdc1200-decode.patch` and
`mdc1200-editor.patch` (firmware only for the first two; the third changes only `site/`), and off unless built with
`CONFIG_MDC1200=y`. `tools/build_current.py` builds it in by default; `python3 tools/build_current.py --no-mdc1200` leaves it
out. Tested on a DM-32UV against Motorola and Kenwood radios.

**Support:** want firmware for another radio? Gift one from my wishlist and I can port it:
<https://throne.com/lyraarsgoetia> · Support development on Ko-fi: <https://ko-fi.com/lyraarsgoetia>
Donations support development time. The firmware is free (GPL-3.0-or-later): supporting does not buy the firmware, early access, or the AMBE codec, which is not distributed here and still comes from your own radio.

### PIN opcionales en la DM-32UV

En **Ajustes → Mi radio** puedes activar cada protección por separado. Ambas vienen desactivadas.

- **PIN de encendido.** Elige cuatro dígitos. La radio los pide antes de iniciar su funcionamiento normal. Si ya usabas un PIN de seis dígitos, sigue funcionando después de actualizar. Al cambiarlo, el nuevo será de cuatro dígitos.
- **PIN de lectura CPS.** Elige seis dígitos. Cuando pulses **Leer de la radio** en el editor web compatible, introdúcelos en la computadora. Para cambiar o quitar este PIN se pide el actual en la radio. Para escribir o usar un CPS antiguo con la protección activa, desbloquea la programación desde la radio.

## AUTO digital reception

Select **AUTO** in the VFO mode tile or the memory channel editor, then tune to a digital voice or control frequency. AUTO probes the decoders included in the installed build. In **Tools → Frequency Scan**, the held signal shows the detected mode, signaling identifiers and the control or voice frequency when available. **Save RX Only** stores the frequency as an AUTO memory. Add that memory through the zone editor.

AUTO uses the radio's receive-only interlock. The DMR Tier III follower can use a matching programmed control channel and its logical channel table. It can also follow an absolute frequency grant. P25 Phase 1 uses its identifier tables. NXDN Type-C uses site broadcasts where frequency assignments are available. An unresolved grant stays on the control frequency. A saved AUTO memory reacquires the system when selected. PTT and subscriber access are disabled while AUTO owns the receiver.

The host simulator exercises invalid control CRCs, an unlisted talkgroup, a missing mapping, an absolute grant on another frequency, PTT during a call, loss of signal, and return to the original VFO. Phase 2 TDMA voice is unavailable in this decoder. Field checks are still needed for acquisition time, weak signals, audio and grant following on each board and modem revision. A single receiver probes modes sequentially and may miss short transmissions.

### Entering a missing grant channel

Open **Tools → Frequency Scan** while AUTO is receiving a control channel, then select **Missing channel**. In **Map channel**, press OK, enter the voice frequency in MHz and press OK again. The radio stores up to eight receive mappings per control frequency, keyed by protocol and by the complete grant channel number. Selecting the same control frequency in the VFO or a saved AUTO memory uses the same entries. Existing programmed plans and broadcast identifiers still work. P25 overrides are for Phase 1 FDMA. An advertised TDMA grant remains unsupported.

### Recepción, identificación y avisos

- **DMR**. En **Settings → Talk & listen → DMR alias format** elige ASCII de 7 bits, ISO de 8 bits (predeterminado), UTF-8 o UTF-16BE. Activa el envío de texto en el slot correspondiente del canal. El nombre del radio sigue siendo la fuente del alias.
- **D-STAR**. El indicativo MY sale del nombre general del codeplug. Si ese campo no contiene un indicativo válido, se consulta el nombre guardado en el radio. Se admiten espacios iniciales, SSID de APRS y sufijos /P o /M. Comprueba el indicativo antes de transmitir.
- **FM**. Con el tono de permiso activado, Default reproduce el chirrido antes de transmitir. Al soltar PTT durante el aviso se cancela la transmisión. Las preferencias de silencio del canal se respetan.
- **Barras y LED**. Las barras apagadas usan el fondo del tema. La actividad digital con señal suficiente y poco ruido puede encender el LED verde antes de decodificar voz. Las mediciones de la gráfica RSSI se conservan.
- **PL y DCS**. El audio se silencia tras cuatro lecturas consecutivas sin el tono configurado. Si el chip mantiene la detección durante un cambio de fase, todavía puede escucharse el cierre.
- **700–900 MHz**. La ruta experimental puede aplicar la ganancia máxima de recepción también en la revisión A con señal débil. Revierte al perder el enganche del sintetizador. La ganancia adicional puede elevar el ruido. Falta medir la sensibilidad con un generador de RF.
- **CPS compartido**. En sistemas Tier III del DM36 con el firmware compatible, activa **Marcación ETSI de grupos (DM36)** solo para redes que usen esta numeración, como dmrtc. Los sistemas existentes conservan los identificadores directos.

### Opciones para compilaciones personalizadas del DM32

El perfil habitual conserva sus modos y sus idiomas. La opción `--lto` de `tools/build_current.py` solicita optimización durante el enlazado. La selección de idiomas es opcional. La tecla Monitor permite escuchar APRS aunque el altavoz esté silenciado, sin abrir la transmisión durante el escaneo. La modulación AFSK compensa la diferencia de nivel entre tonos en el DM32.

Usa `--extension NOMBRE` para probar funciones adicionales. Dentro de cada grupo puedes repetir la opción. Los tres grupos modifican archivos comunes y se compilan por separado.

- `p25-gps`, `p25-alias`, `dstar-gps`, `ysf-gps` y `m17-gps` muestran información recibida de la estación. El envío de Soft ID en P25 requiere activar Talker alias en el canal convencional.
- `caller-details` añade **Herramientas → Datos del llamante**: la última estación escuchada en cualquier modo, con lo que las opciones anteriores elegidas leen de ella.
- `networks` y `repeaters` permiten definir redes y buscar repetidores. La acción Link puede iniciar una transmisión breve. Comprueba el destino y la autorización de tu canal antes de usarla.
- `units` permite seleccionar unidades métricas o imperiales.

La opción `--extension saver` amplía los intervalos de ahorro de batería en FM. No cambia el valor guardado. Las funciones adicionales requieren espacio en flash y RAM. Si una combinación excede la capacidad, la compilación falla sin retirar otros modos automáticamente. Las pruebas de estos extras son de simulación y faltan pruebas en el equipo.

Gracias a jeffgus, na7q, Arielfoever y ea1nk por sus contribuciones.
