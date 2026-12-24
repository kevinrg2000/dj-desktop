# 3. ¿Cuál lenguaje y stack conviene?

| Tecnología | Evaluación |
|---|---|
| Kotlin + Compose + C++/Oboe | **Elegida.** Android nativo, acceso directo a APIs del dispositivo, UI moderna independiente del DSP y control del procesamiento en tiempo real. |
| Kotlin/Java puro | Bien para biblioteca y UI; no elegirlo como motor principal por el control de latencia/memoria necesario. |
| Flutter + C++ FFI | Viable, especialmente para iOS futuro, pero agrega runtime/UI y requiere el mismo motor nativo de todas maneras. |
| React Native + C++/JSI | Viable como UI, pero JavaScript no debe ser el reloj de audio ni procesar cada bloque. Más capas de integración. |
| Web/PWA/Capacitor | No recomendado para una cabina profesional Android: control menos directo de audio, rutas y hardware. |
| Todo C++ con JUCE | Interesante para un producto multiplataforma/DSP complejo; más esfuerzo de UI y evaluación de licencias. No es mi primera opción Android-only. |

**Stack aprobado como propuesta técnica**
- Kotlin, Jetpack Compose, Material 3 como base de accesibilidad (controles DJ personalizados), coroutines, StateFlow, ViewModel, Navigation.
- Motor C++17/20 con Android NDK, CMake y Oboe. JNI mínimo y estable. Un solo motor y reloj maestro compartido por todos los decks.
- Android MediaExtractor/MediaCodec para decodificar formatos de origen compatibles; transferencia PCM mediante buffers preasignados en workers. No usar Media3/ExoPlayer independientes como motor de sincronía.
- Room/SQLite y FTS para biblioteca; DataStore para preferencias; caché binaria por pista para waveforms y análisis pesado.
- SAF/ContentResolver y URI persistentes; sin permiso de acceso indiscriminado al disco. [Android SAF](https://developer.android.com/training/data-storage/shared/documents-files).
- Procesamiento analítico nativo separado; librería de time stretch a seleccionar con prueba A/B: [SoundTouch](https://soundtouch.surina.net/) LGPL, Rubber Band GPL/licencia comercial, alternativas permisivas o SDK comercial. No adoptar copyleft sin revisar impacto de distribución. Oboe tiene [Apache 2.0](https://github.com/google/oboe/blob/main/LICENSE).
- Android Studio, Gradle Kotlin DSL, catálogo de versiones, build reproducible, CI GitHub Actions. No Firebase, Supabase ni Node backend.
- minSdk 28 propuesto para reducir dispersión inicial; elegir compile/targetSdk vigente; arm64-v8a para dispositivos reales y x86_64 para emulador/CI. Compatibilidad de 16 KB desde inicio, con AGP/NDK y dependencias que la cumplan. [Documentación Android 16 KB](https://developer.android.com/guide/practices/page-sizes).

# 4. Arquitectura de software

El sistema es un monolito modular en el dispositivo. La interfaz representa y envía intenciones; el motor nativo determina la posición y el estado de audio. Ni las recomposiciones ni el ciclo de vida de una pantalla deben detener el mix.

```mermaid
flowchart TD
  UI["UI Android: Compose / multitouch"] --> VM["ViewModels / estado UI"]
  VM --> UC["Casos de uso + validación"]
  UC --> ENGINE["Audio Engine API Kotlin"]
  UC --> DB["Room / FTS + DataStore"]
  UC --> LIB["Biblioteca / SAF"]
  LIB --> DEC["Workers de decodificación"]
  DEC --> BUF["Buffers PCM preparados"]
  BUF --> DSP["Motor C++: reloj + Decks + DSP"]
  ENGINE --> JNI["JNI: comandos y snapshots"]
  JNI --> DSP
  DSP --> OBOE["Oboe / salida Android"]
  DSP --> REC["Buffer de grabación"]
  REC --> FILE["Worker escritor local"]
  LIB --> ANA["Worker de análisis BPM / grid / waveform"]
  ANA --> DB
  ANA --> CACHE["Caché local de análisis"]
  CACHE --> UI
  MIDI["USB/BLE MIDI"] --> UC
```

## Flujo de audio
1. El DJ selecciona una pista local con permisos persistentes. El worker valida contenedor y decodifica a PCM; prepara suficientes datos antes de permitir Play.
2. El deck usa posición de muestras de 64 bits y el reloj de salida común. El motor realiza interpolación/resampling, tempo y keylock (cuando disponible), loops y saltos sin depender de timers de Kotlin.
3. Por deck: PCM → transporte/tempo → ganancia → EQ → filtro → FX → fader. La toma de señal de cue se hace según configuración PFL, antes de fader/crossfader para preescucha.
4. Bus master: canales + sampler → crossfader/mix → headroom → limiter → master y medidores. El bus cue es independiente conceptualmente del master; solo se enruta a canales realmente disponibles. Grabador recibe el master digital, no requiere micrófono.
5. Oboe pide el modo de baja latencia y salida nativa de dispositivo; 48 kHz suele ser una opción común, pero se negocia el sample rate real. Si no hay modo exclusivo o salida adecuada, degradar a compartido de forma explícita.

[Guía Android de audio de alto rendimiento](https://developer.android.com/ndk/guides/audio/) y [baja latencia Oboe](https://developer.android.com/games/sdk/oboe/low-latency-audio).

## Contrato real-time
- Callback nativo de audio aislado: nunca bloquear, abrir archivos, hacer red, logging, JNI, allocation/free, esperar mutex ni lanzar inferencia IA dentro del callback.
- Colas acotadas de comandos y ring buffers preasignados; coalescer cambios continuos de knobs y no perder acciones críticas. Acciones cuantizadas calendarizadas en frames del motor.
- Snapshots atómicos a ~30–60 Hz para UI, dibujo de waveform y medidores; el UI extrapola visualmente usando timestamps, no controla el audio. Medir costo del callback y detectar xruns.
- Decodificación, búsqueda, análisis y escritura del mix en workers; priorizar buffer de audio sobre análisis. Archivos largos no se cargan enteros en RAM; caché/bloques de lectura adelantada con seek indexado. Scratching/seek arbitrario necesita ventanas de PCM preparadas.
- Rampas de parámetros/volumen y transiciones para evitar clics no deseados. Sanitizar NaN/Inf, silencios y formatos corruptos; respetar silencio cuando falten datos. Si no hay pista preparada, estado visible, sin reconstruir material.
- El motor posee sus recursos y estado. Proteger cambios de ruta de audio, cancelación de carga, apagado, pérdida de audio focus y retorno. Mantener sesión activa mediante servicio foreground de tipo mediaPlayback si el usuario eligió seguir mezclando con pantalla apagada. [Audio focus](https://developer.android.com/media/optimize/audio-focus).

# 5. Organización propuesta del repositorio

```text
dj-android/
  app/                         Entry point, navigation and DI
  core/
    model/                     TrackId, DeckId, session, commands
    design-system/             Tokens, controles y accesibilidad
    audio-api/                 Interfaz Engine + snapshots
    database/                  Room, migraciones, FTS
    files/                     SAF, MediaStore, cache
    testing/                   Test doubles y fixtures autorizados
  feature/
    mixer/                     Cabina y decks
    library/                   Importar, buscar, playlists
    preparation/               Beatgrid, cues, análisis
    performance/               Pads, loops y FX
    recording/                 Exportaciones/recordings
    settings/                  Audio, layouts, hardware
  native/
    engine/                    CMake / JNI glue
    dsp/                       Deck, scheduler, mixer, resampler
    decoding/                  Adaptadores y ring buffers
    analysis/                  BPM, onda, key, loudness
    routing/                   Oboe y capacidades de salida
    recording/                 Writer, export y recuperación
    tests/                     Pruebas nativas / benchmarks
  docs/
    PRODUCT.md                 Inventario y roadmap
    ARCHITECTURE.md            Diagrama y fronteras
    ADR/                       Decisiones por escrito
    TEST_PLAN.md               Matriz Android y audio
  gradle/libs.versions.toml
  .github/workflows/
```
No crear 30 módulos Gradle vacíos desde el día 1. Comenzar con app, core y native, dividir features a medida que tengan comportamiento real. El motor DSP debe poder ejecutarse en pruebas host sin Android ni Compose.

## Contratos
- Engine: initialize/release, load/unload, play/pause, seek, setTempo, setKeyLock, setGain/EQ/filter/crossfader, setCue/triggerCue, setLoop, syncToMaster, setEffect, start/stopRecording, setOutput, snapshot.
- LibraryRepository: importar archivos explícitamente elegidos, buscar/filtrar, playlists, persistir metadato/análisis y resolver archivos perdidos.
- Analyzer: job de análisis cancelable, progreso, resultado versionado; nunca sobrescribe puntos manuales sin confirmar.
- ControllerMapper: convierte controles físicos y multitouch en los mismos comandos del motor, sin duplicar reglas.
- Estado de deck: EMPTY → LOADING → READY → PLAYING/PAUSED; ERROR recuperable/terminal. Cada carga tiene identificador de generación para descartar resultados viejos.
- Estado de grabación: IDLE → RECORDING → FINALIZING → SAVED/FAILED. El archivo temporal se conserva si finaliza mal y puede recuperarse.

# 6. Modelo de datos y UI

## Entidades locales
| Entidad | Campos y propósito |
|---|---|
| Track | ID interno, URI persistente, nombre, artista, álbum, género, duración, formato, tamaño, fingerprint, fecha; estado disponibilidad |
| TrackAnalysis | TrackId, BPM, beats/downbeats, key/confianza, loudness, versión de algoritmo; referencias a caché de waveform |
| CuePoint | TrackId, índice, nombre/color, posición de origen en muestras o tiempo, tipo |
| SavedLoop | TrackId, inicio/fin, tamaño, modo de quantización |
| Playlist/PlaylistItem | ID, nombre/tipo, reglas de filtro; orden y relación a pistas |
| Session/HistoryItem | Hora, tracks reproducidos, duración, sesión, transiciones y fecha |
| Recording | URI del archivo exportado, estado, formato, duración, tamaño y tracklist |
| DeviceProfile/MidiMapping | Identificación, capacidades verificadas, preferencias de salida, acciones de mapeo |
| Settings/Preset | Tema, configuración de pads, crossfader, buffer, modo de orientación y FX |

Persistir ediciones sin alterar archivos originales; migraciones no destructivas y export/restore de datos. Datos pesados de onda/stems fuera de SQLite. La sesión puede reabrirse pausada, nunca comenzar a emitir sonido sin acción clara.

## Pantallas
- **Mixer principal landscape:** arriba dos waveforms en paralelo con beatgrid y duración; centro A/B con jog wheels y controles; centro mixer EQ, faders, crossfader y VU; pads accesibles; biblioteca expandible sin frenar audio.
- **Vertical:** biblioteca y preparación rápidas, mini mixer/estado de ambos decks, controles mínimos y acceso claro a landscape.
- **Tablet:** 2/4 decks según capacidad, biblioteca lateral/inferior, FX y pads visibles al mismo tiempo.
- Biblioteca, playlists, búsqueda, detalle y análisis de pista; editor de cue/beatgrid; sampler, editor/bancos; automix; grabaciones; hardware/audio; ajustes; ayuda/onboarding; diagnóstico.

La estética debe ser propia: cabina nocturna de alto contraste, colores de identidad por deck, tipografía legible y paneles sólidos. Nada de degradados decorativos o imitar el aspecto exacto de VirtualDJ. Controles táctiles suficientemente grandes, feedback de selección por color y forma, sensibilidad ajustable, modo de rendimiento que evita animaciones costosas y double-tap accidental. Usar Canvas de Compose con geometría de waveform cacheada y lectura de estado en fase de dibujo; considerar OpenGL solo tras perfilar.

# 7. IA, conectividad y seguridad

**IA no hace falta para mezclar dos pistas.** El primer uso inteligente es análisis determinístico local: BPM, grid, tonalidad, energía, compatibilidad y sugerencias. Para stems: preparar pistas en segundo plano; caché con fingerprint, versión, calidad y tamaño. Posteriormente probar modelos mobile con LiteRT u ONNX Runtime, licencia de pesos y pruebas en dispositivos concretos. Separación en tiempo real solo tras demostrar rendimiento sostenido, y desactivarla automáticamente si no cumple el presupuesto térmico. No usar IA/generación como sustituto del motor de mezcla. No generar material musical ni descargar música externa protegida: permitir únicamente procesamiento de los archivos locales autorizados del usuario.

La exportación y la grabación son explícitas; el APK no incluye música de terceros, copia de marca, fuentes protegidas, catálogos obtenidos sin permiso ni claves secretas. Verificar licencias de código, pesos ML, SDK y formatos antes de distribuir. Cada función online se decide aparte; Android App nunca dependerá de ella para abrir pistas locales, operar decks o grabar. Si se quiere incorporar un catálogo, se requiere integración oficial autorizada, catálogo/licencia para uso DJ y análisis de qué edición/grabación/export permite. Sin scraping ni elusión de DRM.

Audio focus, permisos por uso (micrófono únicamente para entradas, BLE/USB hardware únicamente cuando se conecta), notificación visible de reproducción de fondo y grabación indicadora. No acceso indiscriminado a archivos, ni datos del usuario enviados a terceros. Check de saldo de almacenamiento previo a grabar. Para audio, evitar Bluetooth como salida de referencia de DJing por latencia; validar cable/USB.
