# 1. Visión y alcance
Crear una cabina DJ completa de escritorio que permita importar archivos locales autorizados, prepararlos, mezclarlos en vivo con precisión, grabar la sesión y conservar su biblioteca. La aspiración es alcanzar las capacidades centrales de VirtualDJ y evolucionar hacia una experiencia profesional optimizada para escritorio, teclado y hardware MIDI, sin replicar su interfaz ni usar su marca o recursos.

**Principio:** local-first y offline-by-default. No login, API, base de datos remota, suscripción, streaming ni dependencia de Internet en la primera versión. El producto trabaja exclusivamente sobre archivos que el usuario selecciona y tiene autorización de usar. Las integraciones futuras se aíslan y no son necesarias para mezclar.

**Target:** macOS y Windows, escritorio y portátil, ventana redimensionable, teclado/ratón y controlador MIDI opcional. Cabina inicial 1280×800 y 1920×1080; no requiere hardware adicional.

# 2. Mapa funcional completo por familias de VirtualDJ

Benchmark basado en [la descripción de funcionalidades](https://virtualdj.com/products/virtualdj/features.html) y [el índice del manual](https://virtualdj.com/manuals/virtualdj.html) de VirtualDJ 2026. Se mapean las familias principales y sus controles, no cada parámetro, plugin o modelo de hardware existente. 
Fases: **MVP** = primer MVP desktop funcional; **P1** = DJ avanzado; **P2** = profesional; **P3** = ecosistema opcional.

## A. Cabina y mezcla en vivo
| Área | Funcionalidades propuestas | Fase |
|---|---|---|
| Decks | Deck A/B simultáneos, carga/eject, título, portada, duración, elapsed/remaining, posición, play/pause, cue, seek, estado de carga, fin de pista | MVP |
| Transporte preciso | Jog wheel táctil, pitch bend, nudging, brake/start-stop, reverse/censor, vinyl/CD mode, slip mode, protección de deck en reproducción | MVP/P1 |
| Mezclador | Gain/trim, fader por canal, crossfader de curva configurable, EQ 3 bandas high/mid/low, kill, filtro LP/HP, master volume, VU meters, indicador clipping, limiter | MVP |
| Tempo y sincronía | BPM manual/automático, tap tempo, rango pitch, tempo master, sync de BPM y fase, quantize, visualización de beats, reset | MVP/P1 |
| Master tempo | Mantener tonalidad al variar BPM, ajustar semitonos, key match, reset tonalidad y transposición | P1 (spike técnico MVP) |
| Forma de onda | Vista global de canción, forma ampliable y scroll, playhead, overlays de cues/loops, dos decks alineados, lectura por frecuencias, zoom, grid editable y marcador de compás | MVP/P1 |
| Cues y loops | Cue temporal, hot cues con nombre/color, saltos cuantizados, loop manual in/out, loop automático por beats, duplicar/reducir tamaño, reloop, guardar loop, loop roll, beat jump | MVP/P1 |
| Pads | Ocho pads por deck, páginas hot cues, loops y rolls, sampler, beat jump, slicer, scratchbank y stems; modo shift, asignar colores e iconos | MVP/P1/P2 |
| FX | Filtro, echo/delay sincronizado a beat, reverb, flanger, phaser, gate, roll, efectos de transición; dry/wet y parámetros, FX por deck, master, cadena y presets | MVP/P1/P2 |
| Sampler | Importación de muestras locales autorizadas, bancos, pads simultáneos, trigger puntual o loop, ganancia, volumen, grupos, detener; grabación desde fuentes autorizadas y edición no destructiva | P1 |
| Performance avanzada | 4 decks, clonación, pads personalizados, scratch táctil y rutinas programadas, curvas avanzadas, efectos por stem, preescucha sandbox | P2 |

## B. Biblioteca, preparación y automatización
| Área | Funcionalidades propuestas | Fase |
|---|---|---|
| Archivos | Selección de pistas/carpetas con selector de archivos/carpetas y filesystem nativos, importación en lote, MP3, WAV PCM, AAC/M4A y FLAC verificados; escuchar preview, SD/USB compatibles, archivos no disponibles/relink | MVP |
| Biblioteca | Búsqueda por título/artista/álbum, género, BPM, key, duración, fecha, rating; filtros combinados, orden, metadatos, favoritas, tags, listas, carpetas y smart playlists | MVP/P1 |
| Análisis | Análisis batch en segundo plano, BPM, downbeats, beatgrid, key, energía/loudness, forma de onda multirresolución, caché, prioridad para pistas cargadas, progreso y cancelación | MVP/P1 |
| Preparación | Editor de beatgrid con BPM y primer beat manual, tempo variable, cue points/POI, editor tags, corregir análisis, historial de cambios, reclasificar sin alterar archivo original | MVP/P1 |
| Sesiones | Setlists, cola próxima/sidelist, historial por sesión y fecha, preparar sets, favoritos, export CSV/M3U, backup/restore de base y preferencias, restaurar decks con confirmación | MVP/P1 |
| Automix | Queue, auto-transición por fundido/duración, mezcla siguiente, orden/loop/shuffle, anticipación del fin, transiciones y puntos de entrada/salida editables, omitir pista, control manual inmediato | P1/P2 |
| Descubrimiento local | Sugerencias de siguiente pista por BPM, tonalidad y tags/energía; selección explicable, nunca depende de IA generativa ni red | P1 |
| Edición | Marcadores y ajustes no destructivos, versiones de preparación, recortar secciones autorizadas, sample editor, editor de secuencias/pads, editor de puntos de automix | P2 |
| Automatización | Scheduler de eventos locales temporizados, ejecución de acciones configurables, preset de sesión, cambios programados; reglas con previsualización | P2 |
| Interoperabilidad | Import/export M3U y CSV, backup portable; formatos de equipos CDJ/OneLibrary y otras bibliotecas únicamente con especificaciones, compatibilidad y derechos de uso verificados | P1/P2 |

## C. Audio profesional y hardware
| Área | Funcionalidades propuestas | Fase |
|---|---|---|
| Salidas | Master estéreo, selección de salida, diagnóstico sample rate/buffer, preescucha PFL, cue mix/master, volumen auriculares; split mono opcional y salida USB 4 canales validada | MVP/P1 |
| Grabación | Grabar master post-mixer local en WAV; start/stop, contador y espacio libre; historial, export con nombre, tracklist y AAC opcional; recuperación de sesión interrumpida | MVP/P1 |
| Entradas | Micrófono/line-in si hardware y permisos lo permiten, ganancia, mute, talkover, loopback explícito, protección contra feedback y meter | P2 |
| Controladores | MIDI USB y BLE MIDI donde compatible, detección/desconexión, MIDI learn, perfiles de mapeo, feedback LED, soporte de knobs, faders, pads y jogs | P1/P2 |
| Equipos avanzados | Mezclador externo multicanal, HID propietario mediante adaptadores certificados, DVS/timecode con hardware compatible, red Link (licencia), sincronización con iluminación DMX/OS2L | P2/P3 |
| Motor y fiabilidad | Medición de latencia, xruns, prevención clipping, selección buffers, ahorro térmico, manejo de suspensión, cambios de dispositivo y salida desconectada, calibración/dispositivos soportados | MVP/P1 |

## D. Diferenciadores y ecosistema
| Área | Funcionalidades propuestas | Fase |
|---|---|---|
| Stems IA | Separar voz, instrumentos, bajo, percusión y, si el modelo lo permite, subdivisiones; mute/solo, volumen por stem, stems EQ, stems FX, preparación offline y caché; modo en vivo solo en equipos que lo soporten | P2 |
| IA de preparación | Sugerencias de cue/transición, secciones y grids; búsqueda en lenguaje natural local si hay modelo viable, recomendación sobre biblioteca seleccionada | P2 |
| Experiencia visual | Temas, layouts básico/pro/scratch, visualizaciones de espectro y ritmo, texto/overlays; diseño adaptable, presets de UI, accesibilidad | MVP/P1/P2 |
| Video DJ | Reproducción y mezcla de videos locales autorizados, crossfader de video, preview/master, transiciones, visualizaciones, proyector externo si equipo lo permite | P2/P3 |
| Karaoke | Archivos locales de karaoke compatibles, letra sincronizada si existe en archivo autorizado, cola de participantes, tono, pantalla secundaria, música de transición | P3 |
| Ecosistema online | Catálogos con licencias específicas, sincronización/backup nube, charts, recomendaciones sociales, solicitudes de audiencia, propinas, broadcast radio/video/podcast, colaboración remota | P3, fuera de alcance offline |
| Control remoto | Modo controlador desde otra tablet/teléfono por red LAN, código de emparejamiento y permisos, separación del master; no requiere necesariamente servidor público | P3 |
| Extensiones | Presets y perfiles de mapeo declarativos primero; plugins/DSP y scripting restringidos después, con análisis de seguridad y licencias; evaluar VST/AU y licencias por plataforma | P2/P3 |

Referencias funcionales específicas: [stems](https://virtualdj.com/stems/), [pads](https://virtualdj.com/manuals/virtualdj/interface/decks/decksadvanced/pads.html), [forma de onda](https://virtualdj.com/manuals/virtualdj/interface/topsection/rhythmwave.html), [editor BPM](https://virtualdj.com/manuals/virtualdj/editors/bpmeditor.html), [automix](https://virtualdj.com/manuals/virtualdj/interface/browser/sideview/automix.html), [OneLibrary](https://virtualdj.com/manuals/virtualdj/interface/database/cdjexport.html), [AI Prompt](https://virtualdj.com/manuals/virtualdj/interface/database/aiprompt.html).
