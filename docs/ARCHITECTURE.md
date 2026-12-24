# Arquitectura de DJ Desktop

La decisión desktop reemplaza por completo el planteamiento Android. Un único producto, monolito modular offline, sin backend ni cuenta; C++20, JUCE y CMake. Ver AGENTS.md para las reglas de código y calidad vigentes. No se ha implementado aún el motor ni validado hardware.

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
  DSP --> REC["Bounded recording queue"]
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
7. Prefer wired/USB output; Bluetooth latency is not suitable as a reference. PFL stereo + master stereo requires real 4-channel output; split mono optional.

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
