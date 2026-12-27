# Benchmark de cabina y preparación en Mac

[Comparación original de 21 tareas](benchmark-mezcla.html) · [Seguimiento de la mezcla](SEGUIMIENTO_MEZCLA.md) · [Propuesta de saltos y cola](design/saltos-cola.md)

Esta actualización del 27 de diciembre de 2026 contrasta el código y las pruebas locales con las tareas de la comparación original. La tabla histórica de abajo corresponde a versiones anteriores. Las referencias externas no se han vuelto a evaluar.

| Tarea | Estado en Mac | Siguiente comprobación o mejora |
|---|---|---|
| Ecualización | Clásico y Adaptativo con tres bandas y corrección por pista | Comparar percepción a igual nivel |
| Sync y fase | Sync puntual con pulsos medidos y ajuste al tempo más cercano a mitad, igual o doble | Seguimiento continuo y control de deriva |
| Hot Cues y loops | Ocho marcas y un loop guardado por pista. Auto Loop respeta los pulsos medidos y el punto de entrada | Varios loops nombrados |
| Rejilla y primer golpe | Pulsos de tempo variable, rejilla manual y recuperación de mapas dañados | Correcciones por secciones y referencia musical anotada |
| Próxima canción | Una sugerencia por BPM y tonalidad dentro del filtro | Ordenar varias alternativas y valorar energía |
| Grabar por compases | Captura con inicio manual en A, B o máster | Capturar a partir del siguiente «1» confirmado |
| Montar y escuchar | Cuatro carriles, edición, PFL, secuencia, WAV y envío en pausa | Verificar desconexión y ausencia de fugas con dispositivos reales |
| Ondas | Selección de decks y canales, zoom, pulso, compás, cues y loop activo | Color por bandas y loop guardado inactivo |
| Pads y saltos | Ocho pads por modo. Motor de Beat Jump probado, pendiente el selector | Validar acceso a saltos y añadir Roll |
| Mezcla armónica | Tonalidad, sugerencias y [bloqueo de tono con protección de golpes aislados](#medición-de-key-lock) | Revisar los golpes dentro de loops, las rampas de velocidad y la transposición |
| Sampler | Ocho pads por deck mientras se mantienen pulsados | Bancos persistentes, nivel por muestra y tomas de Compases |
| Efectos | Selección de efecto, duración y Wet/Dry | Encadenamiento y memorias. Escucha de Echo y Reverb |
| Crossfader | Mezcla y cortes momentáneos por pads | Curvas configurables |
| Cola e historial | Persistencia y reordenación de cola probadas en SQLite, acceso visual pendiente | Integración en Biblioteca e historial de sesión |
| Automix | Pendiente | Transición manualmente interrumpible y sin arranque involuntario |
| Listas inteligentes | Listas manuales, favoritas, orden y búsqueda | Guardar condiciones dinámicas |
| Stems | Pendiente | Evaluar calidad, coste y licencia sin descargar modelos |
| Copias y traslado | Copia previa a la actualización y [copia y recuperación del catálogo](BIBLIOTECA.md) en una carpeta nueva | Preferencias, marcas y proyectos por separado |
| Audio y preescucha | Rutas de máster y PFL separadas, memoria del dispositivo y par | Verificar con salidas físicas y desconexión |
| Cabina y Numark | MIDI inyectado y pruebas del estado de la cabina | Validación física de cada control al final |
| Grabación y estabilidad | WAV, cancelación, recuperación y medidas offline | Sesión sostenida con hardware, Windows y CI |

## Preparar una pista desde el navegador

Consulta de manuales públicos el 25 de diciembre de 2026. Elaborada por el orquestador. Los manuales web pueden cambiar y no especifican el algoritmo empleado. No se ejecutaron VirtualDJ ni Serato. La comparación toma como referencia la entrega local Navegación para Mac y separa los cambios de [Análisis](PLAN_ANALISIS.md) de [Preparación](PLAN_PREPARACION.md) y lo pendiente.

## Qué ocurre al elegir un archivo

[VirtualDJ, análisis de archivos](https://virtualdj.com/manuals/virtualdj/interface/database/analyze.html) distingue la información de etiquetas de los datos obtenidos al analizar una pista. El navegador admite analizar una selección o carpeta, incluir subcarpetas y localizar pistas pendientes. [El editor de BPM](https://virtualdj.com/manuals/virtualdj/editors/bpmeditor.html) permite revisar el tempo, el primer tiempo y los cambios de ritmo. [El mezclador](https://virtualdj.com/manuals/virtualdj/interface/mixer/audio.html) puede ajustar la ganancia al cargar según la configuración. La detección de tonalidad, el marcado de compás y el ajuste de volumen son operaciones distintas.

[Serato DJ Pro, preparación de pistas](https://support.serato.com/hc/en-us/articles/202538540-Preparing-and-Analyzing-Your-Files) describe una vista general de la onda, detección de archivos dañados y opciones de análisis. Su [guía de rejillas](https://support.serato.com/hc/en-us/articles/202856014-Beatgrids-in-Serato-DJ-Pro) distingue la referencia de inicio de los ajustes posteriores. DJ Desktop mantiene los originales intactos y guarda las correcciones de biblioteca en SQLite.

## Matriz de decisiones

| Prioridad y acción | Referencia y utilidad | DJ Desktop en Mac | Criterio reproducible y dependencia |
|---|---|---|---|
| P0 · Cargar la selección | [Manual Mixtrack Pro FX](https://cdn.inmusicbrands.com/Numark/vAC9uYWEnT/mtprfx/MixTrackProFX-UserGuide-v1.2.pdf#page=3). Preparar el deck elegido sin perder la mezcla | Browse y Load ya disponibles. Este corte recupera Load en mapas parciales de fábrica y explica bloqueos | Probar nota 2 y 3 en canal 16, pulsación y liberación, selección del mismo lote, archivo exacto, posición cero, deck protegido y mapa personalizado. Falta la unidad física |
| P0 · Ver onda y BPM | VirtualDJ y Serato. Poder preparar la entrada sin dar Play | Onda estéreo y estimación de BPM en segundo plano al cargar. Cuando falta el tempo, dos análisis de graves deben coincidir en tempo y fase para recuperar el pulso. El analizador v2 también compara períodos y acentos en tres secciones para recuperar BPM sin exigir fase. Se conserva el tempo aportado por Compases | Pistas a 44,1 y 48 kHz, cambios rápidos de pista, cancelación y preservación de la generación. No publicar el resultado de un deck sustituido |
| P0 · Situar pulso y primer tiempo | Editor BPM de VirtualDJ. Evitar corregir toda pista desde cero | Nuevo pulso con rejilla fija y primer tiempo estimado si hay acento periódico 4/4. El editor conserva prioridad y permite quitar la marca | Error máximo de 10 ms en patrones de referencia. Sin numeración con acentos iguales o alternantes. Verificar manualmente pistas etiquetadas antes de estimar precisión musical |
| P1 · Preparar carpeta y reutilizar | Análisis colectivo de VirtualDJ. Reducir la espera al cargar | Importación recursiva, cola cancelable y análisis persistente por revisión del archivo y versión del analizador | Reabrir sin recalcular, invalidar solo pistas modificadas y tolerar archivos ausentes |
| P1 · Tonalidad | Ambos manuales de preparación. Buscar mezclas compatibles | Estimación mayor o menor con una segunda pasada por ventanas y abstención por evidencia insuficiente. Key Lock es una función diferente | Necesita validación con material autorizado etiquetado, casos sin tonalidad y medición de errores antes de ofrecer filtros |
| P1 · Nivel | Mezclador de VirtualDJ y preparación Serato. Evitar saltos de nivel | Compensación automática previa a la ganancia manual, con límites por nivel y pico de muestra | Auditar silencio, clipping y transiciones. Validar en hardware y comparar percepción de nivel |
| P2 · Cambios de tempo | Editores de rejilla. Mantener alineación en música de tempo variable | Un BPM por pista, sin anclas múltiples. Compases conserva su propio reloj | Contrato de segmentos, persistencia y edición. Probar continuidad en los límites sin mover el transporte |

Las direcciones de Load se contrastaron con la [tabla pública de interoperabilidad de Mixxx 2.5.0](https://sources.debian.org/src/mixxx/2.5.0%2Bdfsg-3/res/controllers/Numark%20Mixtrack%20Pro%20FX.midi.xml). Se comprobaron por inyección, sin asumir que la unidad de Kevin use el mismo perfil. Véanse los casos en `tests/ui/FolderNavigationChecks.cpp`, `tests/ui/MidiChecks.cpp`, `tests/infrastructure/WaveformTests.cpp` y `tests/ui/GridChecks.cpp`. El recuento de estimaciones en archivos autorizados mide disponibilidad. Para medir acierto se necesita una referencia anotada.

Sin licencias ni dependencias nuevas para este corte. Las funciones pendientes requieren revisar coste, licencias y diseño cuando corresponda. No se importa una base de datos de terceros. Para repetir la comparación, registrar producto y versión, plataforma, fuentes con fecha, evidencia directa, impacto sobre mezcla y datos, desviación, prioridad y una prueba de aceptación por fila. El agente del proyecto se llama `feature_benchmark`.

## Medición de Key Lock

Antes de ampliar la mezcla armónica, contrastar el bloqueo de tono de `b5dfc69` con la lectura a velocidad nativa a la misma tasa de salida. Usar en memoria firmas numéricas de 97, 191 y 421 muestras, un impulso aislado y silencio, sin escribir ni reproducir audio. Probar fuentes de 32, 44,1 y 48 kHz hacia 44,1 y 48 kHz a 0,84×, 1× y 1,16×, en ambos sentidos. La firma de 421 supera la anchura de búsqueda de coincidencias del algoritmo actual.

Medir el periodo cerca del esperado con un control sin bloqueo, variación de nivel RMS en ventanas de 20 ms, diferencia máxima entre muestras contiguas y desaparición o duplicación de impulsos. Separar los bordes del interior. Exigir muestras finitas, silencio exacto, canales opuestos, repetibilidad tras reinicio e identidad a velocidad nativa dentro de 0,00001. Comparar reversa contra el espejo dentro de 0,000001. Documentar los valores de caracterización antes de fijar umbrales perceptivos. Una prueba numérica no determina cómo suena una mezcla.

Repetir en Release, Debug y con sanitizadores, validar formato y lint y contrastar las mediciones con QA independiente. Cualquier corrección de procesamiento tendrá su propia revisión.

### Contrato de corrección de ataques

La prueba independiente con 127 posiciones por caso reveló dos respuestas a un único impulso en 1.298 de 1.524 casos a 0,84× y 480 de 1.524 a 1,16×. Se contabilizaron grupos superiores a 0,1 de amplitud separados más de 0,5 ms. Con el tempo original no se observó ninguna duplicación.

Con un solo impulso interior a igual tasa se busca una respuesta, un pico de al menos 0,95 y un error de posición de hasta 4 ms al barrer 80 fases entre 100 y 120 ms en 32, 44,1 y 48 kHz a 0,84×, 0,92×, 1×, 1,08× y 1,16×. Para tasas distintas comparar con la lectura interpolada. Verificar también el caso con dos ataques, fondo bajo, reversa, cambios de nivel y límites de loop. Mantener la imagen estéreo y el comportamiento de señal sostenida. La detección debe tener coste acotado y prescindir de recursos externos.

Comparar p95, p99 y máximo del render de dos decks con Key activo a 0,84× y 1,16×. Usar datos de diagnóstico irregulares sin música y salida en memoria a 44,1 y 48 kHz con bloques de 128, 256 y 512 muestras. El objetivo para p99 es menos de la mitad del tiempo disponible por bloque.

### Ataques fuera de loops

El motor mide el contraste de los dos canales en ocho zonas de una ventana de hasta 8.192 muestras. Si el pico supera cinco veces el RMS local y queda concentrado en pocas zonas, los dos fragmentos usan una referencia común para colocar el ataque. Una señal sostenida conserva la búsqueda original. El detector se omite en loops, en la entrada a un loop, a velocidad nativa y si la ventana excede el presupuesto de muestras.

| Prueba numérica en Mac arm64 | Antes | Después |
|---|---:|---:|
| Impulsos interiores con dos respuestas, a 0,84× | 1.298 de 1.524 | 0 de 1.524 |
| Impulsos interiores con dos respuestas, a 1,16× | 480 de 1.524 | 0 de 1.524 |
| Impulso aislado a igual tasa, en ambos sentidos, dentro de nivel, recuento y tiempo | 674 de 2.400 | 2.400 de 2.400 |
| Pares con recuento incorrecto en 2, 5 y 8 ms, incluyendo variaciones de nivel y polaridad | 8.142 de 15.840 | 0 de 15.840 |
| Duplicaciones durante un cambio de velocidad en 5 ms | 482 de 640 | 309 de 640 |

El peor error temporal del impulso a igual tasa fue 0,0151 ms y el pico mínimo fue 1. Para pares, el máximo fue 1,539 ms. Se conservaron los resultados anteriores de las firmas repetidas. El mayor error de periodo estimado con bloqueo fue de 0,531 cents. La correlación mínima de la firma de 421 muestras fue 0,689, por lo que conservar el periodo no garantiza conservar la forma de onda. La prueba de velocidad cambiante cubrió incrementos de 0,02, 0,08, 0,16 y 0,32 desde 0,84×.

Para repetir las mediciones usa [la guía de compilación](BUILD.md). El informe CSV del caso `[key-quality]` contabiliza hasta las respuestas pequeñas en una única posición. La regresión `[key-attack]` barre 80 posiciones con un umbral de 0,1 y agrupa los picos contiguos. Las comparaciones ampliadas de QA se documentan en el registro de pruebas.

En dos pasadas de QA alternando la base y la candidata, el peor p99 con la corrección ocupó un 2,274 % del tiempo disponible. El máximo aislado fue 35,174 %. En una pasada bajo carga compartida, un bloque de 256 muestras a 48 kHz con grabación en memoria tardó 8,75 ms frente a los 5,33 ms disponibles. No se repitió en las dos pasadas posteriores. Son tiempos de procesamiento fuera de línea. Falta comprobarlos con dispositivos físicos.
