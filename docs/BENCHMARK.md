# Benchmark de cabina y preparación en Mac

[Comparación original de 21 tareas](benchmark-mezcla.html) · [Seguimiento de la mezcla](SEGUIMIENTO_MEZCLA.md) · [Propuesta de saltos y cola](design/saltos-cola.md)

El [estado de las 21 tareas](ESTADO_TRANSICIONES.md) incluye las mejoras de preparación manual. Esta actualización del 29 de diciembre de 2026 contrasta el código y las pruebas locales con las tareas de la comparación original. La tabla histórica de abajo corresponde a versiones anteriores. Las referencias externas no se han vuelto a evaluar.

| Tarea | Estado en Mac | Siguiente comprobación o mejora |
|---|---|---|
| Ecualización | Clásico y Adaptativo con tres bandas y corrección por pista | Comparar percepción a igual nivel |
| Sync y fase | Sync puntual y [seguimiento voluntario](USO.md#seguir-el-tempo) a mitad, igual o doble | [Deriva](#sync-tras-mover-el-tempo) y verificación con hardware |
| Hot Cues y loops | Ocho marcas, último loop y [cuatro loops con nombre](USO.md#mis-loops) por pista. Auto Loop respeta los pulsos medidos y el punto de entrada | Revisar la recuperación con el controlador físico |
| Rejilla y primer golpe | Pulsos de tempo variable, rejilla manual y recuperación de mapas dañados | Correcciones por secciones y referencia musical anotada |
| Próxima canción | [Tres opciones por tempo y tonalidad](BIBLIOTECA.md#sugerir-la-siguiente-pista) en el filtro actual con desempate por energía | Contrastar la actividad estimada con material autorizado |
| Montar y escuchar | Cuatro carriles, grupos, Play por PFL o máster, secuencia, WAV y envío a deck o pad | Verificar desconexión y ausencia de fugas con dispositivos reales |
| Ondas | [Altura automática por pista](USO.md#navegar-y-cargar-pistas), decks, canales, zoom, pulso, compás, cues, bandas, entrada, salida y loops activos o guardados | Revisar legibilidad durante una mezcla real |
| Pads y saltos | Beat Jump de ±1, 2, 4 y 8 tiempos y [Roll momentáneo de 1/32 a 4](USO.md#hacer-un-roll-sin-perder-el-tiempo) | Comprobar pulsaciones simultáneas en la consola |
| Mezcla armónica | Tonalidad, sugerencias y [bloqueo de tono con protección de golpes aislados](#medición-de-key-lock) | Comprobar la calidad percibida y evaluar la transposición |
| Grabación por compases | [Toma de A/B entre dos primeros tiempos](COMPASES.md#grabar-una-toma), duración original en el Banco y [filtrado al acelerar](#calidad-de-la-toma-al-acelerar) y conservación de tono opcional por toma | Mejorar los ataques muy próximos al estirar |
| Sampler | [Cuatro bancos de ocho pads por deck y nivel individual](USO.md#bancos-del-sampler). [Envío desde Compases](COMPASES.md#guardar-un-montaje-en-sampler) [Renombrado y recorte en Compases](COMPASES.md#editar-clips-y-nombres). | Escucha y uso simultáneo con el controlador físico |
| Efectos | [Tres vistas](USO.md#cambiar-la-vista-de-los-decks) con selección compartida de efecto, duración y Wet/Dry. Activación por deck y [cuatro memorias FX compartidas](USO.md#memorias-fx) | Encadenamiento y escucha de Echo y Reverb |
| Crossfader | [Lineal, Potencia constante y Corte](USO.md#curva-del-crossfader), además de cortes por pads | Probar con la consola física |
| Cola e historial | [A continuación](BIBLIOTECA.md#la-cola-a-continuación) y [registro opcional tras diez segundos en máster](BIBLIOTECA.md#historial-de-sesión) | Verificar con dos salidas físicas |
| Automix | Pendiente | Transición manualmente interrumpible y sin arranque involuntario |
| Listas inteligentes | [Reglas persistentes](BIBLIOTECA.md#listas-inteligentes) por BPM, tono, género, favoritas y disponibilidad | [Recuentos con 50.000 pistas](#recuento-de-listas-inteligentes). Probar sesiones reales con almacenamiento externo |
| Stems | [Comparativa y ensayo de cuatro carriles](EVALUACION_STEMS.md). La separación de fuentes está pendiente | Confirmar pesos, licencias y operación local antes de evaluar calidad |
| Copias y traslado | Copia previa a la actualización, [catálogo](BIBLIOTECA.md#copiar-la-biblioteca-o-recuperar-una-copia) y [ajustes y marcas](BIBLIOTECA.md#copiar-ajustes-y-marcas) en carpetas nuevas | Proyectos de Compases y muestras con autorización expresa |
| Audio y preescucha | Rutas de máster y PFL separadas, memoria del dispositivo y par | Verificar con salidas físicas y desconexión |
| Cabina y Numark | MIDI inyectado y pruebas del estado de la cabina | Validación física de cada control al final |
| Grabación y estabilidad | WAV, cancelación, recuperación y medidas offline | Sesión sostenida con hardware, Windows y CI |

## Calidad de la toma al acelerar

El [renderizador de Compases](../src/audio/engine/ArrangementRender.cpp) filtra una toma de Rejilla antes de reducir su número de muestras. El mismo recorte, a la misma tasa y sin cambios de normalización, debe coincidir al dividirlo o exportar un rango. Se conserva el cambio de altura que acompaña a la velocidad. La [propuesta para conservar el tono](design/seguir-tempo.md) describe una opción independiente.

En la prueba digital a 48 kHz y 60→200 BPM, una señal técnica de 8.640 Hz reaparecía a 19.200 Hz. El nivel relativo en el interior de la toma pasó de −0,81 a −85,08 dB. Contando también los extremos del recorte quedó en −52,14 dB. Las [regresiones](../tests/domain/SequenceTests.cpp) cubren los canales, duración, ganancia, muestras extremas y recortes. Es una medición digital, con datos de prueba en memoria. El coste adicional se paga al preparar el montaje fuera del callback.

Al **ralentizar** una toma de 150 a 100 BPM a 48 kHz, la componente técnica que pasa de 18 a 12 kHz perdía 3,77 dB. El filtro de interpolación dejó la diferencia por debajo de 0,001 dB en esta prueba. Se midieron otras 35 combinaciones de tempo, frecuencia y tasa de salida. Se repite el valor de la última muestra cuando el cursor cae entre ella y el final del recorte. La normalización de picos actúa sobre el intervalo exportado entero.

## Seguimiento y ondas en SyncTono

En [0201eab](https://github.com/kevinrg2000/dj-desktop/commit/0201eabb0b6d456f539a08da273a7aa0f4552ebc), el ajuste puntual y el seguimiento se eligen por separado. En el ensayo de 24 combinaciones, con dos tasas de salida y bloques de 128, 256 y 512, el seguimiento redujo una diferencia de ±32 ms a un máximo de 0,998 ms tras cinco segundos. En las nueve activaciones con distinta intercalación de órdenes de control y bloques, el error inicial fue como máximo de 0,003 ms. Se usaron referencias conocidas. La precisión de una rejilla estimada requiere otra evaluación.

La altura automática de las ondas se mantiene fija durante el desplazamiento y se calcula con el percentil 95 de los bloques activos de cada canción. A igual pico, la energía distingue pasajes suaves e intensos. Con dos señales a distinto nivel, la lectura de salida y las posiciones de transporte fueron idénticas con y sin cálculo de la visualización.

Conservar tono mantuvo el máximo espectral en las 88 combinaciones de pruebas a 30, 40, 55 y 73 Hz. Los 135 recortes de un paso conservaron el impulso final. Persisten las pérdidas y repeticiones de ataques a intervalos cortos y una atenuación de hasta 0,533 dB a 6.023 Hz al convertir de 44,1 a 48 kHz. Véanse la [auditoría digital](../build/benchmark/seguimiento/audio/report.md) y la [revisión de QA](../build/benchmark/seguimiento/qa/report.md) en la máquina de pruebas.

## Duración y ancho de los loops

[Prueba de cuatro pulsos](../tests/ui/WaveReferenceChecks.cpp) con ambos decks a 48 kHz y bloques de 128 muestras. La prueba activa Auto Loop en la cabina simulada y compara dos vueltas con el reloj del motor. A 145 BPM espera 1,655 s. Al ajustar una pista de 82,51 a 80 BPM espera 3 s. La tolerancia es de dos bloques. El marcado usa 1,655 y 2,909 s de la fuente sobre una ventana de 8 s, con tolerancia de dos puntos lógicos a 960, 1280 y 1920 puntos y con escalas de 1× y 2×. Se comprueba la salida y el cambio de altura. Es un caso de tempo fijo con silencio.

## Sync tras mover el tempo

Se evaluó el ajuste puntual en 36 casos con silencio, dos sentidos de seguimiento, fuentes de 44,1 y 48 kHz, ambas tasas de salida, bloques de 128, 256 y 512 y parejas de 120/120, 80/158 y 80/160 BPM. Tras el ajuste, la deriva acumulada máxima del reloj fue de 0,113 muestras en 64 compases sin cambios de velocidad. Al acelerar un 2 % la referencia durante ocho pulsos sin repetir Sync, la otra pista quedó unos 0,157 pulsos comunes por detrás. El valor coincide con los dos tempos y la rampa de velocidad. La prueba usó anclas conocidas y no mide la detección de golpes de una canción. [Diseño del seguimiento voluntario](design/seguir-tempo.md).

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

En la versión Ataques, el motor mide el contraste de los dos canales en ocho zonas de una ventana de hasta 8.192 muestras. Si el pico supera cinco veces el RMS local y queda concentrado en pocas zonas, los dos fragmentos usan una referencia común para colocar el ataque. Una señal sostenida conserva la búsqueda original. En la entrega Ataques el detector se omitía dentro del loop. La entrega KeyLoop amplía la detección a las vueltas completas del loop. El procesamiento previo se conserva antes de entrar, a velocidad nativa estable y si la ventana excede el máximo de muestras.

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

### Contrato para Key dentro del loop y al mover el tempo

Sobre `10bbbd6`, verificar en ambos sentidos ocho vueltas completas tras 100 ms de calentamiento. Para cada ataque, contar las respuestas desde medio periodo antes de la posición prevista hasta medio periodo después. Probar 12,5 y 100 ms, inicio, centro y última muestra, además de pares en 100 ms. Exigir una respuesta por ataque, diferencia de hasta 4 ms, canales coherentes y aislamiento exacto frente a valores distintos a ambos lados del intervalo. En bucles de 1 y 17 muestras comprobar la lectura exclusiva del interior sin contar vueltas por umbral. Fuera del loop, mover el tempo de 0,84× a 0,86×, 0,92×, 1× y 1,16× en 5 ms sobre un ataque. Cada barrido debe dar una única respuesta. Tras detectar desfases en la primera implementación, exigimos que el ataque quede a 4 ms o menos del momento en que el transporte atraviesa la muestra de origen.

Conservar el procesamiento de señal sostenida, proteger el acceso al inicio y fin de pista y limitar la búsqueda por ventana. Repetir pruebas de ataque, firmas, controles, sanitizadores y tiempos de render. Distinguir el resultado interno de Key de la envolvente final de salida del deck al cerrar un loop.

QA detectó un segundo problema en la salida final. A velocidad nativa, el fundido al cerrar cada vuelta de 5 ms atenuaba un ataque situado en las dos primeras muestras, incluso sin Key. Comprobar hasta 64 muestras de cada extremo, siempre dentro del intervalo exclusivo. Conservar la transición existente y omitir solo el nuevo fundido de cierre cuando haya un ataque aislado sobre el mismo fondo. Conservar el fundido al pasar entre niveles sostenidos, en Scratch y si falta evidencia. A 1× exigir un único ataque y al menos el 95 % del pico en ambas direcciones con Key activo e inactivo, sin prolongación en el silencio posterior. Verificar también los límites fraccionarios, los saltos y loops cortos.

### Vueltas completas y salida del deck en KeyLoop

Se comparó el motor con la versión Ataques. El detector busca dentro de la región circular del loop, utiliza una única referencia para ambos canales y conserva la referencia entre fragmentos que se solapan. Cuando un golpe aislado cae en un extremo sobre un fondo coincidente, el deck evita iniciar un nuevo fundido. Si el fondo cambia de nivel, conserva el fundido. Los controles de Scratch continúan usando su transición original.

| Prueba independiente en Mac | Resultado |
|---|---|
| Un ataque durante cada vuelta, a 12,5 y 100 ms | 5.600 de 5.600 vueltas con una sola respuesta. Antes, 2.680 vueltas con más de una. |
| Pares separados 2, 5 y 8 ms en loops de 100 ms | 2.160 de 2.160 ventanas conservaron ambas respuestas. |
| Salida del motor con Key a 0,84×, 1× y 1,16× | 960 de 960 ventanas con un solo pico de 0,85. |
| Ataques negativos a 1×, límites fraccionarios y escalones de nivel | 2.048 ataques y 64 límites sin residuos ni fugas. Los 32 escalones conservaron el fundido. |

Estos valores se refieren a impulsos digitales en memoria. La transición de salida y la detección dentro del loop se comprobaron por separado. Una señal densa, los efectos y las variaciones de interpretación musical requieren otras referencias.

### Cambios rápidos de velocidad en KeyLoop

Durante una rampa, si ambos lectores coinciden y hay al menos 10 ms de margen antes de un ataque aislado, Key actualiza el instante previsto mediante un fundido de unos 2 ms. Deja los últimos 8 ms para reproducir el ataque. Esta corrección se aplica fuera de loops. La referencia de error es el momento en el que la posición real del transporte cruza la muestra del ataque.

- El barrido de QA de 15.360 rampas mantuvo una respuesta por impulso a 32, 44,1 y 48 kHz en ambos sentidos, con error máximo de 3,064 ms. Los 640 casos de salida del motor completo llegaron a 2,526 ms.
- Los pares durante rampas son una comprobación adicional. Se conservaron ambos golpes y su orden. En la matriz independiente, 8 de 17.280 casos superaron 4 ms de error y llegaron a 4,168 ms. En otra matriz con tasas mixtas, 60 de 20.160 superaron 4 ms, con máximo de 4,644 ms al pasar de 1× a 0,84× con dos ataques separados por 5 u 8 ms. Estas cifras corresponden a la revisión anterior a SaltosCola.
- Las pruebas no acreditan una mejora perceptiva sobre música. Quedan pendientes la escucha comparativa, la auditoría de sonido especializada y el hardware físico.

### Segundo ataque durante el cambio de tempo

Sobre `4aac569`, comprobar los dos ataques del mismo grupo frente al instante en el que el transporte cruza cada posición del archivo. Repetir los 17.280 pares del ensayo de QA y los 20.160 de tasas mixtas, con separaciones de 2, 5 y 8 ms en rampas fuera de loop. Objetivo de una respuesta por ataque, mismo orden y polaridad y un error máximo de 4 ms por golpe. Mantener los ensayos de ataques aislados, silencios, loops, firmas sostenidas, memoria acotada y el presupuesto de render. El cambio se limita a la lectura de Key, sin modificar el transporte ni la interfaz. Si alguna variante empeora la reproducción, conservar la implementación previa.

### Resultados en SaltosCola

En una rampa fuera de loop, al salir de la velocidad normal, el motor puede completar un fundido inicial en 2 ms. Una corrección posterior emplea 1 ms. La ventana protegida antes del ataque dura 8 ms cuando hay señal previa relevante y 4 ms si esa señal está más de 40 dB por debajo del pico. Se aprovecha la exploración que ya hacía el procesador. El reloj, la duración de los loops y la selección de tempo siguen igual.

| Prueba numérica en memoria | Casos | Mayor error temporal |
|---|---:|---:|
| Ataque aislado en rampa | 15.360 | 1,467 ms |
| Dos ataques y distintas amplitudes | 17.280 | 2,256 ms |
| Pares a tasas de entrada y salida distintas | 20.160 | 2,639 ms |
| Pares con posición inicial fraccionaria | 46.080 | 2,907 ms |
| Pares con ataques previos débiles | 20.736 | 2,832 ms |

El límite era 4 ms. Pasaron los 119.616 casos sin pérdidas ni duplicaciones. La prueba fraccionaria detectó 1.568 casos fuera de margen en la versión anterior, 68 en la primera corrección y cero tras el ajuste. Estas medidas corresponden al posicionamiento de muestras en pruebas offline. La escucha comparativa y la latencia física siguen pendientes.

### Uso y comprobación de la biblioteca

[Beat Jump y A continuación](USO.md#preparar-la-cola) se integraron en `b7d1925`. El ensayo de cabina comprueba las ocho distancias firmadas por deck, la restauración de la cola, dos apariciones de una misma pista, el cambio de página y la carga explícita de una pista en pausa. La prueba aislada de la siguiente tarea usa `build/release/dj_tests '[.suggestion-scale]'` para clasificar 10.000 referencias sintéticas y comprobar las tres candidatas. El recorrido se integró en la siguiente entrega, RollTrio.

## Roll y sugerencias en RollTrio

La [guía de uso de Roll](USO.md#hacer-un-roll-sin-perder-el-tiempo) y la [selección de candidatas](BIBLIOTECA.md#sugerir-la-siguiente-pista) corresponden a la aplicación de Mac. [El siguiente bloque propuesto](design/preparacion-mezcla.md) reúne historial, listas inteligentes, curvas de crossfader y cuatro loops con nombre.

Se verificó el regreso a la posición de mezcla tras una repetición, con cambios de pad, reversa, Key Lock y loops de límites fraccionarios. La primera prueba encontró que al acelerar a 1,16× en 1/32 se podía perder un impulso al cerrar una vuelta de 689,0625 muestras. La versión corregida conserva la duración musical y reparte la fracción entre las lecturas. QA comprobó 16.960 ventanas de impulso, 1.944 duraciones de dos vueltas, 1.152 casos dentro de un loop de igual duración y 144 transiciones. Los datos de prueba son numéricos y las mediciones no certifican calidad percibida ni latencia física.

La biblioteca conserva la primera opción de la clasificación anterior, señala la posición y permite volver al inicio. Se probaron ambos decks, lista de 102 apariciones, filtros, borrado de archivos de prueba, recuperación de error de SQLite, aviso de carga protegida y confirmación de la cola.

## Recuento de listas inteligentes

Con varias reglas, SQLite ahora calcula una vez por consulta el BPM efectivo y la tonalidad de cada pista. Conserva la prioridad de la rejilla corregida y las listas sin coincidencias. El [ensayo reproducible](BUILD.md#medir-las-listas-inteligentes) compara el recuento con la consulta individual y el total de cada lista, antes y después de guardar análisis.

Medianas de siete repeticiones en Mac arm64, Release y base sintética en memoria. Las dos primeras columnas de tiempo miden `Catalog::sources()` en `3517823` y en la entrega Vistas. La última incluye una escritura de análisis antes del recuento.

| Pistas | Reglas | Antes (ms) | Vistas (ms) | Escritura y recuento en Vistas (ms) |
|---:|---:|---:|---:|---:|
| 10.000 | 0 | 2,141 | 2,002 | 2,145 |
| 10.000 | 10 | 40,412 | 12,680 | 12,791 |
| 10.000 | 50 | 209,743 | 36,156 | 36,044 |
| 50.000 | 0 | 15,266 | 11,856 | 12,031 |
| 50.000 | 10 | 220,297 | 64,864 | 64,820 |
| 50.000 | 50 | 1.015,338 | 178,216 | 179,236 |

Con 50.000 pistas y 50 reglas el tiempo bajó un 82,4 %. Las mediciones de cero reglas varían entre ejecuciones. El ensayo excluye lectura de medios, análisis de audio, latencia de disco y presentación en pantalla.

También repetimos el mismo ensayo con SQLite en una carpeta local nueva y exclusiva por ejecución, sustituyendo `":memory:"` por `std::to_string(tracks) + ".sqlite3"` en el constructor del arnés. Con 50.000 referencias y 50 reglas medimos 1.620,554 ms antes y 195,504 ms después. Había otras compilaciones simultáneas, así que la comparación en disco es orientativa. [Datos anteriores](../build/benchmark/vistas/smart/disk-before.csv) y [datos actuales](../build/benchmark/vistas/smart/disk-after.csv).
