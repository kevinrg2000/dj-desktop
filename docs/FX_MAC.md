# Efectos de tiempo y plugins en Mac

## Objetivo y plan de prueba

1. Reverb debe responder a la duración elegida, conservar el ataque y ofrecer una cola más audible. Echo debe mantener la señal hasta que llegue la primera repetición, cambiar de tiempo sin leer huecos y apagarse sin cortar las repeticiones. Ambos deben dejar caer la cola al cerrar fader o crossfader, sin enviar sonidos nuevos del canal cerrado. Comparar impulso, potencia, continuidad, silencio y preescucha independiente con la versión anterior.
2. Cargar manualmente un efecto estéreo de confianza, Audio Unit instalado o VST3 local. Un proceso auxiliar recibe solo el deck elegido tras sus faders, con retorno paralelo antes del volumen del máster y REC. La señal directa no espera al efecto. El auxiliar no constituye un entorno de seguridad para código desconocido.
3. Verificar con un Audio Unit de Apple y un VST3 de prueba local, sin instalar plugins. Comprobar bypass, interrupciones, reinicio, envíos privados, plazos del retorno, saturación y muestras inválidas. Auditar por separado audio y regresiones en Mac sin reproducción audible ni intervención en una sesión abierta.

## Uso en Cabina

**Reverb** conserva el golpe original y suma una sala estéreo. El selector de tiempos controla la caída de la sala según el tempo del deck. A 120 BPM, prueba un tiempo y 40 % para empezar, y sube a 70–80 % para que la cola sea más evidente. El valor en tiempos controla el decaimiento, no la duración exacta hasta el silencio.

**Echo** mantiene la pista directa mientras reúne el primer intervalo. A 100 % la señal retardada sustituye a la directa cuando está disponible. Al soltar se cierra el envío y se dejan caer las repeticiones. Con intervalos largos se conserva al menos la primera.

En los dos efectos puedes bajar el fader o sacar la pista con el crossfader y escuchar la cola del sonido que ya pasó. El audio posterior al cierre sigue disponible en PFL. Pausar, saltar a otra posición o sustituir la pista reinicia las memorias de tiempo.

## Efecto externo en Mac

En esta versión la selección se hace al arrancar desde Terminal. La apertura normal desde Finder mantiene apagados los plugins. Elige un único efecto estéreo compatible con la arquitectura de la app. Se admiten Audio Units v2 de tipo efecto y paquetes VST3 con un único efecto elegible. No hay escaneo de carpetas, instalación ni restauración automática. El precio y la licencia de los plugins no se pueden inferir del formato. Usa solo componentes de confianza. No se distribuyen plugins comerciales.

Termina la sesión anterior cuando decidas cambiar de versión. Guarda primero una salida válida en DJ Desktop. Desde la raíz del repositorio usa **una** de las siguientes opciones.

Para usar la reverberación Matrix Reverb de Apple en el deck A con retorno del 20 % ejecuta

```sh
"build/package/FxStudio/DJ Desktop.app/Contents/MacOS/DJ Desktop" \
  --fx-a=AudioUnit:Effects/aufx,mrev,appl --fx-return=20
```

Para usar AUDelay de Apple en B ejecuta

```sh
"build/package/FxStudio/DJ Desktop.app/Contents/MacOS/DJ Desktop" \
  --fx-b=AudioUnit:Effects/aufx,dely,appl --fx-return=20
```

Para un VST3 local sustituye la ruta por la ruta absoluta del paquete instalado. Conserva las comillas para nombres con espacios.

```sh
"build/package/FxStudio/DJ Desktop.app/Contents/MacOS/DJ Desktop" \
  "--fx-a=/Library/Audio/Plug-Ins/VST3/Mi efecto.vst3" --fx-return=15
```

El primer argumento elige A o B. El segundo fija el nivel del retorno entre 0 y 100. La selección es temporal y no modifica el archivo de la pista. El efecto externo es independiente de Wet/Dry, las memorias y los botones de FX nativos. Para cambiar de plugin o quitarlo, cierra la app y vuelve a abrirla con la opción deseada o sin argumentos. Si se reinicia el dispositivo de audio se desactiva el envío.

### Qué escuchar

El auxiliar recibe el canal seleccionado tras los efectos nativos y los faders. El retorno se suma antes del volumen del máster, por lo que llega a REC si lo activas y a los audífonos al mezclar Máster en Cue Mix. No se envía la preescucha privada. Si el efecto se bloquea o llega tarde, el audio directo sigue saliendo.

Hay 2048 muestras adicionales **solo en el retorno**, unos 42,67 ms a 48 kHz y 46,44 ms a 44,1 kHz, más el retardo del plugin. Conviene usar efectos de espacio que entreguen solo la señal procesada. AUDelay, Matrix Reverb y Reverb2 de Apple se configuran a 100 % de efecto. Otros plugins arrancan con sus parámetros de fábrica y podrían duplicar la señal directa. Este envío paralelo no compensa la latencia de un inserto de ecualización o dinámica.

El proceso independiente limita el impacto de un fallo, pero el plugin se ejecuta con los permisos normales del usuario. No cargues paquetes desconocidos ni omitas avisos del sistema. El audio se comparte en memoria sin escribir pistas en disco. La ventana de selección y edición desde Memorias FX se dejó para una entrega posterior.

### Pruebas reproducibles sin altavoces

```sh
cmake --preset release
cmake --build --preset release --target DjDesktop dj_tests dj_plugin_check -j 2
build/release/dj_tests '[time-fx],[reverb],[plugin]' -r compact
ctest --test-dir build/release -R '^dj_plugin_check$' -V
```

El VST3 de ganancia se construye para la prueba dentro de build y no se instala. El test carga ese paquete, AUDelay y Matrix Reverb de Apple. Comprueba 44,1 y 48 kHz, estéreo, rechazo de solicitudes inválidas, cierre y ausencia de duplicación del ataque en los dos Audio Units. No mide la latencia física del dispositivo.
