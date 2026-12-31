# Roadmap desktop: de núcleo funcional a cabina profesional

La Fase 0 está en validación local. Consulta el [registro de pruebas y pendientes](../CHECKPOINT.md). Los gates incorporan ejecución real en macOS y Windows, CI y QA independiente.

| Fase | Entrega | Gate |
|---|---|---|
| 0 — base nativa | C++20/JUCE/CMake, lint y tests, dos archivos locales autorizados, master estéreo, transporte/play/pause/seek, faders y crossfader | .app / .exe ejecutan mezcla real; reproducible en cada OS; medir callback y underruns |
| 1 — MVP | Biblioteca/metadata, waveform, BPM/grid, cues, loops, sync, EQ/filter y grabación WAV | Flujo de importar → mezclar → guardar, offline, en ambos OS |
| 2 — DJ avanzado | Keylock, pads, FX, beat jump, sampler, playlists inteligentes, automix, MIDI, PFL | Pruebas reproducibles, calidad de DSP y matriz de hardware |
| 3 — Pro | 4 decks, stems offline, mezcla armónica, sandbox preescucha, DVS/HID evaluados | Benchmarks y licencias adecuados; hardware real |
| 4 — Ecosistema | Video/karaoke, export interoperable, catálogos oficiales y otras integraciones opt-in | Compatibilidad, licencia y privacidad; core sigue offline |

## Prioridad de Kevin para las fases 1 y 2

[Círculo de quintas y piano por carril](PLAN_QUINTAS_PIANO.md). Propuestas interactivas de [Biblioteca](design/quintas.html) y [Compases](design/piano-carril.html). Kevin aprobó ambas vistas. Consulta el [uso de Quintas](USO.md#ubicar-canciones-en-el-círculo-de-quintas), el [piano](COMPASES.md#editar-notas-en-un-carril) y el [estado de validación](../CHECKPOINT.md).

**Cuatro etapas aprobadas para Mac.** [Estudio de Compases](PLAN_ESTUDIO_COMPASES.md) amplía la edición actual con creación y recorte de sonidos, Pintar, preescucha privada, cuatro carriles, variaciones, secuencia y salida a deck o WAV. La [mesa interactiva](design/estudio-compases.html) muestra el flujo sin audio. Consulta la [guía del Estudio de Compases](COMPASES.md) para utilizar la aplicación nativa.

El [adelanto local de Mac](NUMARK_LIVE.md) incluye ondas con zoom, ventana de máster, lista de archivos, aprendizaje MIDI, mezcla, PFL y controles de ambos decks. Se mantienen pendientes los gates de la fase 0, la correspondencia física de mandos y canales, y el resto del MVP. Kevin aprobó adelantar en Mac la [biblioteca persistente](BIBLIOTECA.md), las listas y la restauración en pausa. Explorar por carpeta sigue siendo temporal hasta confirmar el guardado.

Kevin aprobó [Compases](COMPASES.md) en Mac con captura de A, B y máster, montaje de dos carriles y envío en pausa. La configuración de la Numark física se reserva para el final. El aprendizaje MIDI y los controles en la aplicación se prueban mientras tanto con eventos simulados. Kevin aprobó la [grabación continua del máster](GRABACION_MASTER.md) en Mac, con destino explícito y recuperación manual. Kevin aprobó la [rejilla de tempo](REJILLA.md) en Mac para ajustar BPM y primer tiempo por pista. Consulta CHECKPOINT para la evidencia de cada entrega. Quedan pendientes la validación Windows y las pruebas físicas de la Numark.

Usar la [maqueta separada de la Mixtrack Pro FX](design/mixtrack.html) y su [matriz de interacción](design/mixtrack.md). Validar con Kevin el detalle sincronizado de las dos pistas y el reflejo de cada control observable de la consola, incluido el estado de modos, palancas, efectos y preescucha. El movimiento de un knob físico y el valor aplicado deben distinguirse hasta que coincidan. Un mando que no envíe datos mostrará una indicación de control físico. Para la onda de la mezcla final, analizar la señal después de efectos y crossfader mediante una cola acotada independiente. Descartar datos visuales si se llena y mantener intacta la salida de audio. Verificar aparte los audífonos USB con reloj independiente.

El paquete local [MezclaAdaptativa](PLAN_MEZCLA_ADAPTATIVA.md) adelanta la EQ global con perfil por canción, Sync puntual de pulso, Hot Cues y último loop por revisión, guías provisionales, seguimiento de giro por tiempo MIDI y progreso del reanálisis. Permanecen pendientes la calibración física, CI y Windows.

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

## Cabina integrada en Mac

El [diseño de cabina](PLAN_CABINA_DJ.md) mantiene las ondas, los decks y la biblioteca a la vista. La [respuesta de la Mixtrack](PLAN_MIXTRACK_RESPUESTA.md) cubre el retorno provisional de luces, Scratch y la longitud de loop. Quedan pendientes las pruebas físicas de la consola, Windows y los gates de CI.

En la validación local de Mac, TempoFino incorpora ajuste manual de precisión y selección armónica bajo demanda en la biblioteca filtrada. Siguen pendientes la evaluación musical y la comprobación de la resolución real de la Mixtrack. Los gates de la fase base se mantienen.
