# Signal Tools para Baofeng DM-32UV

Variante experimental de [mjwgeek, PR #560](https://github.com/donttellmeimcute/DM32-nxdn-p25/pull/560), integrada sobre el firmware de Lyra XE1POC. La versión del radio termina en `-sig`.

**Si necesitas TETRA, conserva la imagen TETRA de tu modelo.** Esta variante ocupa el lugar del firmware anterior al instalarla. Solo sirve para DM-32UV. Conserva el CPS por cable, los modos de voz de Full y el escáner. Para que quepan los búferes de audio e imagen, deja fuera el hotspot MMDVM, PPP y la pasarela IP de DMR. El inventario admite hasta 20 registros TLE. Antes de cambiar de variante, respalda el codeplug y los datos de satélites. Las otras imágenes admiten menos registros.

## Uso

- En FM o AM, mantén **#** en la pantalla inicial para mostrar u ocultar la cascada de audio. La opción se guarda y viene desactivada. También está en **Menu → Tools → Signal tools → Home waterfall**. Para verla a pantalla completa, elige **Audio waterfall**.
- La cascada representa el audio demodulado. Durante el barrido desaparece y puede volver al detenerse sobre una señal o al pausar la exploración. Cede la captura al pulsar PTT. Se mantienen las restricciones de transmisión y los canales de solo recepción.
- **SSTV** reconoce Robot 36, Martin 1/2, Scottie 1/2/DX y Wraase SC2-180 por VIS. Muestra una vista previa en el radio.
- En **RTTY** o **PSK** usa izquierda y derecha para elegir un ajuste. En RTTY, PSK y Morse, **\*** abre el teclado en pantalla y **#** abre el editor T9. En recepción de datos, la primera pulsación de PTT sale de la herramienta. Usa **SEND** para enviar texto en un canal FM que permita transmitir.
- En DMR, P25 o NXDN mantén **0** en la pantalla inicial para marcar un grupo. Confirma con **OK**. En DMR, **#** conserva la selección del destino de llamada.

## Compilación y pruebas

Desde la raíz del repositorio con el compilador C-SKY y las dependencias de la compilación habitual instaladas, ejecuta

```sh
python3 tools/build_current.py --signal-tools
bash tools/check_signal_tools.sh
python3 tools/package_signal_tools.py
```

El alias `--modem-free` sigue disponible. El árbol generado es `build/current-modem-free`. El paquete independiente queda en `build/signal-tools-dist`. La imagen excluye el códec de fábrica. Usa el procedimiento habitual del proyecto para preservarlo.

Las pruebas de audio enlazan el modulador generado con los receptores de RTTY y PSK en memoria. La cobertura incluye los cinco ajustes de cada modo, PTT, bloqueo de TX, temporizador de transmisión, cambios de pantalla y reanudación del escaneo. La sensibilidad y la calidad de la señal en antena requieren mediciones con hardware.

Los ensayos SSB y de captura I/Q están separados del firmware. Esta imagen carece de recepción SSB y FT8/FT4/FT2.
