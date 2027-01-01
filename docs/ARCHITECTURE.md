# Arquitectura de DJ Desktop

La decisión desktop reemplaza por completo el planteamiento Android. Un único producto, monolito modular offline, sin backend ni cuenta; C++20, JUCE y CMake. Ver AGENTS.md para las reglas de código y calidad vigentes. El motor de dos decks está implementado localmente. Ver [estado de validación por plataforma](../CHECKPOINT.md) y [contrato de audio y carga](adr/0001-native-baseline.md).

## Stack y restricciones
- JUCE UI y adaptadores de audio; motor DSP C++20 independiente. CoreAudio en Mac, WASAPI en Windows. ASIO opcional, sujeto a licencia y hardware. Elegir versiones fijadas y resolver licencia JUCE antes de distribuir.
- SQLite/FTS para biblioteca y prefs locales, std::filesystem y selector nativo. Metadatos y formatos evaluados por decodificadores autorizados; no asumir que todos los formatos están disponibles en ambos sistemas.
- CMake targets, CTest/Catch2, clang-format/clang-tidy; Xcode/Apple Clang y MSVC/Visual Studio Community. Apple Silicon y Windows x64 primero; otros targets solo tras pruebas.
- Evaluar time-stretch/keylock con pruebas y licencias antes de elegir; no incorporar dependencias comerciales sin aprobación. Offline por defecto.
- Distribución .app/.dmg y .exe/MSI. Firma/notarización para distribución cuando proceda; uso personal local sin compra adicional.

## Dependencias y ejecución

```mermaid
flowchart TD
  UI["JUCE UI, keyboard, MIDI"] --> APP["Use cases / commands"]
  APP --> ENGINE["Engine port"]
  APP --> LIB["Library repository / SQLite"]
  APP --> DEV["Device adapter"]
  LIB --> DEC["Decode workers"]
  DEC --> BUF["Preallocated PCM buffers"]
  BUF --> DSP["Single sample clock / decks / DSP / mixer"]
  ENGINE --> DSP
  DSP --> OUT["CoreAudio / WASAPI"]
  DSP --> REC["Preallocated bounded capture"]
  REC --> FILE["File writer worker"]
  LIB --> ANA["Analysis workers / versioned cache"]
  ANA --> LIB
  DSP --> SNAP["Snapshots"]
  SNAP --> UI
```

## Audio contract
1. User selects local authorized tracks; workers validate/decode PCM and prepare bounded buffers ahead of playback.
2. One sample clock, 64-bit sample indices for deck transport, quantized actions and sync. UI timers are cosmetic, never master clocks.
3. Per-deck transport/resampling, tempo/keylock when verified, trim, EQ, filter, FX and channel fader; cue tap follows PFL configuration.
4. Master mix/crossfader/headroom/limiter, meters, independent cue bus where physical channels exist. Master recording uses bounded queue to worker.
5. Negotiate actual sample rate, device channels and buffer; safely stop/mute on disconnect or invalid routes. Never auto-resume unexpectedly.
6. No allocation/free, locks, I/O, logs, exceptions, UI, ML or unbounded operations in callback. Preallocate, coalesce knob commands, use bounded queues and snapshots, separate decoding/analyzing/recording.
7. Prefer wired/USB output; Bluetooth latency is not suitable as a reference. PFL stereo uses channels 3–4 of the master interface or an explicitly selected stereo pair on a separate output. JUCE packs the enabled pair into two callback buffers. Verify the negotiated mask before starting cue.

## Code organization
See AGENTS.md for directory layout and size thresholds. Domain types and DSP are framework-independent wherever possible; application orchestrates, infrastructure implements IO. App entry point composes explicitly. One implementation for shared behavior; adapters isolate OS differences. No empty module scaffolding or design-only controls falsely labeled functional.

## Interfaces and state
- Engine: initialize/release, load/unload, play/pause, seek, setTempo, setKeyLock, setGain/EQ/filter/crossfader, cue, loop, sync, effect, start/stopRecording, output, snapshot.
- LibraryRepository: import explicitly selected paths, search/filter, playlists, metadata and availability/relink.
- Analyzer: cancelable versioned jobs, confidence, progress, preserves manual corrections.
- ControllerMapper: GUI, keyboard and MIDI emit identical validated commands.
- Deck EMPTY → LOADING → READY → PLAYING/PAUSED → ERROR; per-load generation ID prevents stale worker results. Recording IDLE → RECORDING → FINALIZING → SAVED/FAILED, preserve recovery file safely.
- Every interface begins only with scope of the active vertical; evolve it using ADRs, not all prospective methods on day one.

## Local data
Track (id, selected canonical path, metadata, availability, fingerprint); TrackAnalysis (BPM, beats, downbeats, key/confidence, loudness, cache version); CuePoint, SavedLoop, Playlist/PlaylistItem, Session/HistoryItem, Recording, DeviceProfile/MidiMapping, Settings/Preset. SQLite migrations and transactions; waveform/stems caches separate. Do not modify originals automatically. Reopen sessions paused; no unexpected output.

## UX
Original professional DJ UI, designed for desktop, 2 decks and mixer above library, with waveform overview, pads, FX, cues, jogs, medidores, searchable tracks. Adaptive sizing, focus, keyboard, DPI and dark-theme contrast. Design agent uses Impeccable on independent visual prototypes and defines JUCE-compatible tokens/components; do not claim web lint proves native UI. QA compares actual native screenshots and interactions. No decorative mock buttons presented as working.

## Advanced capabilities
Stems separation only on user-authorized source material, local ML evaluated for license/quality/resource footprint; no musical generation. Video/karaoke only authorized files. Network integrations isolated and individually approved. No DRM circumvention, copying competitor branding or protected audio.

Official references: [JUCE](https://github.com/juce-framework/JUCE), [audio device abstraction](https://juce.com/tutorials/tutorial_audio_device_manager/), [JUCE license](https://juce.com/get-juce/), [CMake](https://cmake.org/cmake/help/latest/guide/user-interaction/).


## Cabina nativa y controlador en Mac

El [corte de controles y ondas](NUMARK_LIVE.md) mantiene un productor de órdenes en el hilo de control. El callback MIDI deposita paquetes de tres bytes en una FIFO acotada. La interfaz consume paquetes, aplica perfil y captura suave, y envía los mismos comandos que los controles de pantalla. La desconexión y la saturación liberan gestos momentáneos. La adquisición automática solo se aplica a entradas compatibles con el nombre de la Mixtrack Pro FX.

El transporte mantiene 32 órdenes ordinarias y publica además una parada por deck. El retorno a Cue detiene y reposiciona en una sola frontera. Una secuencia distingue las órdenes aceptadas del último bloque renderizado. La UI usa el estado solicitado para resolver pulsaciones consecutivas y el confirmado para dibujar. Las cargas se identifican por generación, incluido el historial por deck.

Los trabajadores producen PCM y envolventes jerárquicas. La vista de detalle consume extremos por intervalo y el resumen se almacena como imagen local. La cola del máster recoge extremos tras la mezcla final a 200 puntos por segundo y admite 64 puntos. Una discontinuidad de secuencia borra el historial visual. PFL toma la señal antes de los faders y admite el segundo par del mismo reloj o una segunda salida. El [puente de preescucha](../src/audio/devices/CueBridge.cpp) adapta exclusivamente la segunda salida mediante una cola SPSC con etiquetas de generación, FIR de 48 coeficientes y 512 fases. El callback del máster produce la señal una sola vez. La lectura corrige la deriva según el nivel de la cola, con un ajuste limitado a ±0,2 %. Ante subdesbordamiento o exceso de cola se vuelve a precargar en silencio. [Contrato y pruebas](PLAN_AUDIFONOS_USB.md). La biblioteca por carpeta mantiene referencias en memoria y los mapas MIDI se guardan por selección explícita.

## Catálogo y sesiones en Mac

La extensión aprobada se describe en [el plan](PLAN_BIBLIOTECA.md). `TrackBrowser` mantiene el escaneo temporal y delega las acciones persistentes en `Library`. Un solo `CatalogWorker` crea, usa y cierra la conexión SQLite. Procesa cambios explícitos en una cola de 32, conserva la consulta más reciente y cede entre lotes de 64. Antes del commit comprueba si el usuario canceló. En la tabla persistente, `Query::continuous` pide todos los resultados filtrados en una sola transacción de lectura. Los índices de la tabla son globales. La selección usa el identificador de aparición de la lista, cola o historial, o el de pista en el catálogo. La tabla construye los textos al dibujar o consultar accesibilidad. El coste de memoria de la lectura y de los modelos de fila crece con el número de coincidencias. La consulta interna predeterminada conserva bloques de 100 filas para usos como el ranking cancelable. La previsualización temporal mantiene su propio límite. El buscador de catálogo usa el tokenizador Unicode de FTS5 para comparar fragmentos en cualquier posición de una palabra. La función SQLite se ejecuta en el trabajador sobre las filas del origen. El coste de buscar crece con el texto examinado. El índice de prefijos se conserva para compatibilidad con versiones anteriores. Las apariciones repetidas tienen identificadores independientes.

El guardado parte de un snapshot confirmado. `DeckLoader` compara identidad, tamaño y fecha del original antes y después de decodificarlo. Al recuperar, el comando de carga lleva la posición inicial en frames de origen y la generación de sesión. El motor publica en su snapshot la generación aplicada y la posición en pausa en el mismo bloque. Esto evita un segundo comando de desplazamiento tardío. En ausencia de acuse o si cambia el archivo, la UI informa del fallo. El motor nunca consulta la base.

Las cuatro migraciones se ejecutan con claves foráneas y reserva previa de escritura. Antes de actualizar un catálogo existente, se copia la base coherente desde una segunda conexión de lectura de corta duración en el mismo trabajador. La copia se conserva ante fallo y se retira tras verificar la reapertura. Se usa el diario transaccional predeterminado de SQLite con una conexión operativa. El ensayo inicial de WAL en Python fue una evaluación independiente.

## Compases en la cabina

[Capture](../src/audio/engine/Capture.h) retiene una toma a la vez en memoria preasignada. El reloj de muestras define los límites de la captura y el progreso. Los canales se toman antes del fader con su procesamiento y sampler. El máster se toma después de la mezcla y los efectos, sin PFL. Una interrupción invalida la toma. La ruta y la tasa negociada se conservan.

[ClipStudio](../src/app/ClipStudio.cpp) coordina el panel y los encargos de [ClipJobs](../src/app/ClipJobs.cpp). Serializa las ediciones y solo actualiza el montaje visible tras guardar. Cada trabajo abre el almacén local fuera de audio. [ClipStore](../src/infrastructure/ClipStore.cpp) guarda los proyectos en SQLite y [ClipFiles](../src/infrastructure/ClipFiles.cpp) publica cada toma WAV con un identificador único sin sobrescritura. La sesión de biblioteca sigue siendo independiente.

[Arrangement](../src/domain/Arrangement.h) expresa las posiciones como cuartos de tiempo. [ArrangementRender](../src/audio/engine/ArrangementRender.cpp) prepara el intervalo solicitado con sus huecos, mezcla los dos carriles y crea PCM independiente. El análisis conserva el tempo del proyecto. [ClipTransport](../src/app/ClipTransport.cpp) comprueba la actividad del destino y el acuse de carga. El montaje permanece en memoria en el deck hasta su sustitución. El banco y la edición se conservan tras el cierre.

## Grabación continua del máster

[MasterRecorder](../src/audio/engine/MasterRecorder.h) recibe el máster estéreo después de la mezcla y excluye PFL. Una cola SPSC de memoria preasignada entrega bloques con identidad de sesión y posición al escritor. El callback no realiza operaciones de disco. Ante saturación o discontinuidad, la captura se detiene de forma controlada.

[MasterRun](../src/app/MasterRun.cpp) coordina la apertura, el inicio explícito y el cierre. Un trabajador escribe y confirma periódicamente el prefijo íntegro. [MasterWriter](../src/infrastructure/MasterWriter.h) segmenta el WAV antes de 2 GiB y publica sin sobrescribir archivos existentes. El inicio comprueba espacio para 60 segundos y la cabecera. La recuperación manual verifica el registro y copia el prefijo confirmado a un destino nuevo; conserva el original. La salida y el micrófono del sistema quedan fuera del alcance.


## Rejilla de tempo en Mac

[GridStudio](../src/app/GridStudio.cpp) coordina el borrador por deck y generación de carga. El primer tiempo se expresa en frames de origen y el BPM en centésimas. La visualización calcula marcas desde esa referencia fuera del callback. La corrección catalogada se escribe mediante el trabajador de biblioteca con un acuse por deck que sobrevive a las búsquedas y comprueba la revisión del archivo. Las pistas temporales mantienen el ajuste mientras sigan cargadas. La captura de Compases conserva su marca manual y Sync solo iguala el tempo de forma puntual.

## Cabina acoplada

La cabina JUCE mantiene la biblioteca en el panel inferior y comparte el estado de transporte con ondas, decks y mezclador. El arrastre de una fila comprueba identidad y revisión antes de cargar. La ampliación es explícita y se restaura desde Cabina. Las luces MIDI de la Mixtrack se actualizan fuera del callback de audio y se deduplican por mensaje. El retorno usa los números físicos fijos del modelo y un puerto de salida identificado de forma inequívoca.

## Rejilla automática y carpeta temporal

La carpeta temporal usa FolderAnalysis. La interfaz retiene referencias y resultados en memoria y un trabajador decodifica una pista por vez, comprueba la identidad, libera el PCM y publica solo metadatos. Al cambiar de carpeta se invalida la generación. El catálogo persistente conserva prioridad. La versión 3 verifica el periodo y su fase antes de asignar el primer tiempo mediante ataques o cambios de distribución tonal. La onda y SQLite usan frames de origen.

## Remembered output

On startup Session reads the per-user DJ Desktop/Settings/output-v1.json before opening audio. OutputPreferences atomically replaces this bounded file on the message thread after a successful explicit choice, including a confirmed disconnect. A missing file retains first-run default selection. A malformed file or unavailable master never selects the system default. Cue may degrade to master only without rewriting the choice. Device names must match uniquely and channel labels must match the selected pairs. Identical replacements with the same name and labels are indistinguishable. No mixer state, user media or transport commands are persisted here. Schema 2 stores the external cue pair offset at the existing path. Schema 1 retains external pair 1–2. Injected sessions use a test file or disable persistence.

## Mezcla adaptativa y memoria de pista

La preparación v4 guarda tres recortes opcionales por revisión desde el esquema 7. El worker mide ambas señales antes de ganancia automática. El motor recibe las raíces de ganancia calculadas con el PCM y un modo global atómico por bloque. La estimación compara las medianas de energía por banda con un preset conservador de 70 %, 23 % y 7 %. Un exceso superior a 1,5 dB se reduce al 35 % de la diferencia con tope de 2 dB. Es una preferencia de mezcla, sin promesa de exactitud perceptual.

PhaseSync valida una petición con generación y secuencia en la frontera del bloque. Solo puede mover al seguidor y tiene en cuenta la rampa de velocidad pendiente. La guía de pantalla por BPM queda en WaveRhythm. WheelMotion usa una ventana corta de paquetes MIDI con hora de recepción para la velocidad angular del lanzamiento.

MarkQueue procesa hasta 64 solicitudes pendientes en orden, reserva una respuesta por solicitud y drena al cerrar. SQLite se abre en ese trabajador. Una máscara limita cada edición a los campos cambiados y evita que un pad pulsado durante la primera lectura destruya un cue preexistente. La interfaz solo aplica la respuesta vigente. Los fallos dejan los cambios en memoria y muestran un aviso. Los resultados de reanálisis se proyectan a la página visible por ID y revisión desde CatalogWorker.

## Tempo y selección de la siguiente pista

El ajuste fino usa la misma salida de Sync y el mismo control de velocidad que el fader, sin cuantizar el movimiento fino al centro. El motor conserva el reloj. Para sugerir, la aplicación captura la referencia musical una vez y envía una petición numerada al trabajador del catálogo. La política de puntuación es pura. La consulta recorre páginas acotadas, verifica cancelación entre filas y sitúa la candidata en la tabla completa sin cambiar los filtros. El resultado pierde vigencia al sustituir la pista, buscar de nuevo o cambiar de selección. Ninguna sugerencia manda órdenes de audio.

El ajuste relativo prueba el tempo del otro deck y sus equivalentes a la mitad y al doble. La posición calculada respeta los extremos decimales y conserva el rango activo si alcanza. Solo para la orden de fase se divide por dos el tempo de la rejilla rápida, conservando el ancla. El indicador valida las posiciones con la misma escala. Al cambiar el tempo con Tap, las guías de la cabina usan la nueva estimación y descartan el primer tiempo si ya no corresponde al periodo. La rejilla guardada permanece intacta.

Para la miniatura, Waveform acumula la energía de ambos canales en un máximo de 8193 sumas prefijas durante la lectura normal de los picos. El RMS de cada columna usa la fracción de bloque en sus límites. Esta aproximación solo interviene en el dibujo de la miniatura. El dibujo se almacena hasta cambiar el archivo, la rejilla o las dimensiones.

Reanalizar una pista guardada usa la cola de escrituras y el decodificador del catálogo. Valida la revisión y procesa una candidata explícita sin consultar otro lote. Una pista exclusivamente temporal pertenece al trabajador de la carpeta y sus resultados se invalidan al cambiar de ubicación. Las acciones de menú vuelven a comprobar la selección antes de operar.

## Roll y recorridos de sugerencias

Roll comparte la cola de Beat Jump. Cada entrada lleva la generación, el mapa y los extremos de loop. El productor retira el mapa después de la confirmación del bloque. La liberación se publica por una vía reservada. La voz mantiene el cursor del transporte y recorre el intervalo audible con un cursor independiente. El estado confirmado alimenta el rótulo, los pads y las luces MIDI. El máster, la grabación y la preescucha reciben el audio del mismo deck.

El trabajador del catálogo vuelve a consultar las tres candidatas al pedir una sugerencia. Compara sus identificadores de aparición con el último resultado y solo avanza cuando siguen vigentes la solicitud, la referencia y las opciones. Seleccionar una candidata cambia el foco de la tabla sin modificar la lista ni iniciar reproducción.
