# Roadmap desktop: de núcleo funcional a cabina profesional

Estas estimaciones son orientativas; ninguna fase está implementada. Los gates incorporan ejecución real en macOS y Windows, CI y QA independiente.

| Fase | Entrega | Gate |
|---|---|---|
| 0 — base nativa | C++20/JUCE/CMake, lint y tests, dos archivos locales autorizados, master estéreo, transporte/play/pause/seek, faders y crossfader | .app / .exe ejecutan mezcla real; reproducible en cada OS; medir callback y underruns |
| 1 — MVP | Biblioteca/metadata, waveform, BPM/grid, cues, loops, sync, EQ/filter y grabación WAV | Flujo de importar → mezclar → guardar, offline, en ambos OS |
| 2 — DJ avanzado | Keylock, pads, FX, beat jump, sampler, playlists inteligentes, automix, MIDI, PFL | Pruebas reproducibles, calidad de DSP y matriz de hardware |
| 3 — Pro | 4 decks, stems offline, mezcla armónica, sandbox preescucha, DVS/HID evaluados | Benchmarks y licencias adecuados; hardware real |
| 4 — Ecosistema | Video/karaoke, export interoperable, catálogos oficiales y otras integraciones opt-in | Compatibilidad, licencia y privacidad; core sigue offline |

## Primera vertical
- Configurar proyecto mínimo CMake, estándares y CI Mac/Windows; validar ambos toolchains antes de crecer.
- Definir interfaz Engine/Deck y una salida. Importar dos archivos explícitos, cargar PCM con workers, play/pause/seek independiente, master estéreo, faders/crossfader.
- Seleccionar dispositivos, buffer/rate negociados, estado visible y errores de carga. Diseño UX paralelo en prototipo; cambios UI tras aprobación visual.
- Probar en ambos sistemas, registrar SHA, dispositivos, buffer/tasa, p99 de callback, underruns y latencia física cuando disponible. Si falta dispositivo, reportar BLOCKED; no certificar desde CI.
- Empaquetar y lanzar .app en Mac y .exe en Windows. No llamar MVP a una maqueta.

## Gates de QA
| Prueba | Resultado esperado |
|---|---|
| Dos decks ≥30 min | Cero underruns en equipo de referencia; reportar CPU/RAM y estabilidad; extender a 60 min antes de release |
| Latencia | Objetivo inicial p99 callback <50% de presupuesto; medir latencia input-to-output real, no confundir con buffer |
| Transporte | Play/pause/seek deterministas; sync/loops/cues cuando se implementen, drift medible |
| Mezcla | Curvas y ganancia correctas, no NaN/Inf, clipping controlado |
| Dispositivos | CoreAudio y WASAPI, cambio de sample rate/buffer, desconexión y reanudación segura |
| Datos | Rutas Unicode, archivo ausente/corrupto, disco lleno, 10.000 metadatos de prueba sin congelar audio |
| Offline | Importar, reproducir, mezclar y exportar sin red ni cuenta |
| UI | 1280×800, 1920×1080, DPI, keyboard y focus; estados reales y sin controles falsos |
| Grabación | WAV master coherente, excluye PFL, recuperación al interrumpir |
| PFL/MIDI | Master y cue usan canales realmente disponibles; MIDI no transporta audio |
| Builds | Debug y Release, CI y tests ejecutados; packaging y apertura real |

Cumplir Definition of Done de AGENTS.md. No usar canciones de terceros fuera de material local autorizado. Para release público, gates de firma, licencias y seguridad. No publicar ni comprar nada sin autorización.
