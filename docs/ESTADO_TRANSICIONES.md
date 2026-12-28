# Preparar la siguiente mezcla en Mac

Revisión del 28 de diciembre de 2026 sobre la base `a3c5e27` y los cambios locales del [plan aprobado](design/siguiente-preparacion.md). De las [21 tareas comparadas](BENCHMARK.md), **19 tienen soporte al menos parcial**. Quedan pendientes la mezcla automática y la separación de instrumentos y voces. El recuento indica qué puedes hacer en cada flujo, sin medir equivalencia con otra aplicación.

## Cuatro cambios para preparar una transición a mano

| En la cabina | Qué esperar y cómo comprobarlo |
|---|---|
| Elegir **Color → Por bandas** | El [color de la onda](../src/features/waveform/WaveBands.cpp) muestra qué frecuencias dominan. Una voz puede ocupar varias bandas. Cambiar zoom, canales y vista debe conservar la posición y el sonido. [Pruebas de bandas](../tests/infrastructure/WaveBandTests.cpp) |
| Consultar los loops guardados | Los [corchetes](../src/ui/WaveReferences.cpp) ubican memorias sin activarlas. El verde identifica el loop en uso. Al salir deben reaparecer las memorias coincidentes. [Pruebas de superposición](../tests/ui/WaveReferenceChecks.cpp) |
| Hacer clic derecho en la miniatura o usar **Mayús + F10** con foco | El [menú](../src/ui/TransitionMenu.cpp) permite marcar entrada y salida por pista sin saltar a ese punto. Comprobar que se puede quitar solo una, reabrir y recuperar la otra. [Menú](../tests/ui/TransitionMenuChecks.cpp) y [persistencia](../tests/infrastructure/TrackMemoryTests.cpp) |
| Pedir tres sugerencias desde A o B | Entre candidatas empatadas en tempo y tono se prioriza la actividad rítmica más parecida. Si falta una medición en el empate se respeta el orden anterior. No necesitas reanalizar para seguir usando la biblioteca. [Selección](../src/infrastructure/catalog/CatalogSuggestion.cpp) y [pruebas](../tests/infrastructure/SuggestionTests.cpp) |

Los enlaces llevan al código y a sus pruebas. Para saber qué se ejecutó y en qué revisión, consultar el [registro de verificaciones](../CHECKPOINT.md). Queda por contrastar la utilidad musical de la estimación con una selección autorizada. Los casos sintéticos solo comprueban las reglas.

## Qué priorizar entre las 21 tareas

**P0** mejora la preparación inmediata. **P1** afina el control de la mezcla. **P2** amplía el alcance. Las comprobaciones son propuestas, sujetas al [flujo de revisión](AGENT_WORKFLOW.md). Las pruebas físicas y Windows quedan para el final.

| Tarea | Lo disponible y la siguiente comprobación |
|---|---|
| Ecualización | Clásico y Adaptativo. P1 comparar los dos a igual nivel tras medir la [respuesta por banda](../tests/audio/engine/EqualizerTests.cpp). |
| Sync | Ajuste puntual a mitad, igual o doble. P1 medir la [deriva de fase](../tests/audio/engine/PhaseSyncTests.cpp) tras 64 compases y al variar el tempo. |
| Hot Cues y loops | Ocho cues y cuatro loops con nombre, además del último. P0 reabrir y cotejar posiciones y solapamientos sin activar un loop. |
| Rejilla | Pulsos variables y ajuste manual. P0 medir el error en milisegundos y los falsos primeros tiempos frente a [referencias conocidas](../tests/infrastructure/BarGridTests.cpp). |
| Próxima canción | Tres opciones y desempate por energía. Una pasada por los resultados filtrados. Prueba local con 10.000 registros. |
| Captura por compases | Inicio manual en A, B o máster. P0 evaluar el siguiente primer tiempo confirmado para evitar recortar a mano. |
| Montaje | Cuatro carriles, escucha y envío a deck o pad. P1 verificar que cambiar la ruta detiene la [escucha](../tests/audio/engine/ClipPreviewTests.cpp) sin filtrarse a REC. |
| Ondas | Color, memorias y marcas. P0 cotejar el mismo punto a 1 y 32 segundos en las tres vistas, también a doble escala. |
| Pads y saltos | Beat Jump y Roll. P1 verificar la [posición al soltar](../tests/audio/engine/RollTests.cpp) en ambos decks con acciones simultáneas. |
| Mezcla armónica | Bloqueo de tono. P1 medir [error de afinación y ataques](../tests/audio/engine/KeyLockQualityTests.cpp) antes de valorar transposición. |
| Sampler | Ocho pads por deck con [montajes persistentes](../tests/audio/engine/StoredPadTests.cpp). P2 evaluar bancos y nivel individual sin perder asignaciones. |
| Efectos | Parámetros compartidos y activación por deck. P1 comparar el nivel al activar Echo y [Reverb](../tests/audio/engine/ReverbTests.cpp), incluyendo el primer bloque. |
| Crossfader | [Tres curvas](../tests/audio/engine/CrossfaderTests.cpp). Final comprobar extremos, centro y retorno tras soltar un corte físico. |
| Cola e historial | Cola manual y [registro opcional](../tests/audio/engine/PlayHistoryTests.cpp) a los 10 s de máster. P1 verificar que escuchar solo por PFL nunca suma tiempo. |
| Automix | Las banderas sirven de referencia manual. P2 definir cómo cancelar una transición y exigir cero arranques al reabrir. |
| Listas inteligentes | Filtros guardados y [medición de escala](../tests/infrastructure/SmartBenchmark.cpp). P1 cotejar recuentos con archivos ausentes y recuperados. |
| Stems | Pendiente. P2 evaluar licencia, memoria y aislamiento antes de incorporar modelos. |
| Copias | Catálogo, ajustes y [marcas](../tests/infrastructure/SettingsCopyTests.cpp). P1 comprobar recuperación desde la versión anterior. Copiar audio de Compases requiere autorización. |
| Máster y PFL | Rutas y pares guardados. Final desconectar audífonos y comprobar que la [preescucha](../tests/audio/devices/CueBridgeTests.cpp) nunca sale al público. |
| Numark | Pruebas con MIDI inyectado. Final contrastar cada toque, liberación y luz con el estado real de ambos decks. |
| Grabación | WAV y [recuperación](../tests/audio/engine/MasterTests.cpp). Final medir 30 minutos, interrupciones y percentil 99 del tiempo por bloque en el equipo. |

## Tiempo de las sugerencias

Las sugerencias conservan los dos órdenes posibles durante una sola lectura del catálogo. Una candidata sin energía en la última página todavía puede restablecer el orden de su grupo. Las [pruebas](../tests/infrastructure/SuggestionTests.cpp) cubren cancelación y datos incompletos. Para una consulta de cada modo ejecuta `build/release/dj_tests '[.suggestion-scale]'`.

En Mac arm64, con 10.000 referencias sintéticas y otras compilaciones en curso, se alternaron 20 consultas por modo tras dos de calentamiento. Con idéntica función de disponibilidad se comprobaron seis archivos por consulta y las tres respuestas en orden. Sin energía la mediana fue de 658 ms y el percentil 95 de 743 ms. Con energía fueron 671 y 737 ms. Son tiempos del catálogo en memoria con disponibilidad simulada. Una unidad externa puede tardar más.

## Próximo paso sin consola

**Proponer una toma al siguiente «1» en Compases.** Conservar el inicio manual y ofrecer espera opcional en A o B cuando haya un primer tiempo confirmado. El [motor de captura](../src/audio/engine/Capture.cpp) ya admite esperar y recortar dentro de un bloque. Falta convertir la posición del deck al reloj de salida. Con silencio y contadores de muestras, exigir un error máximo de una muestra a 44,1 y 48 kHz en bloques de 128, 256 y 512. Cancelar si cambia la pista, el tempo o la posición durante la espera. Mantener el máster manual. Esta propuesta necesita diseño y aprobación.

## Alcance de la referencia

El manual público de VirtualDJ consultado el 28 de diciembre de 2026 describe [ondas con color](https://virtualdj.com/manuals/virtualdj/interface/topsection/appcontrols/layout/waveform.html), [loops y puntos de mezcla](https://virtualdj.com/manuals/virtualdj/editors/poieditor.html) y [reproducción automática de una lista](https://virtualdj.com/manuals/virtualdj/interface/browser/sideview/automix.html). Las páginas consultadas carecen de una versión de compilación específica para Mac. La comparación es documental. No se ejecutó VirtualDJ ni se atribuye a su analizador el cálculo de energía de DJ Desktop.
