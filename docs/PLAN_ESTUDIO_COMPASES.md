# Estudio de Compases

**Cuatro etapas aprobadas por Kevin para Mac.** El documento conserva el punto de partida y los criterios de aceptación. [Explorar la mesa interactiva](design/estudio-compases.html) · [Qué funciona hoy](COMPASES.md) · [Ver la cabina actual](../build/compases2/despues-1280.png)

La idea es poder **crear una base mientras sigues mezclando**. Puedes empezar en blanco, sacar un sonido de un deck o grabar parte de una mezcla. Trabajas en los audífonos y, cuando te guste el resultado, lo cargas en el otro deck. Tú decides cuándo entra al público.

**Para explorar la maqueta** abre Crear sonido o Tomar de A, elige una casilla libre con Pintar, duplica el patrón y modifica la copia. Compara el envío a A, ocupado, con el envío a B, libre. Los datos de ejemplo ilustran la edición. La maqueta no lee tus pistas, no reproduce audio y descarta los cambios al recargar.

## Una sesión de principio a fin

Imagina que A está sonando y tienes B libre. Creas un proyecto a 120 BPM, diseñas un golpe y lo combinas con una toma del banco. Si prefieres recortar una pista, puedes hacerlo desde B en pausa y vaciarlo después con confirmación. En ningún caso necesitas detener A.

Construyes dos compases en **Base**, haces una copia llamada **Corte** y le quitas una capa. En la secuencia colocas **Base · Base · Corte · Base**. Al cambiar Corte, las tres repeticiones de Base permanecen iguales. Escuchas la transición por audífonos y envías los ocho compases a B. En B aparece una pista de **16 segundos**, con su onda y su rejilla, detenida al inicio. Puedes hacer loop, usar Sync o mezclarla como cualquier otro deck. La copia enviada se mantiene aunque sigas editando.

## Una sola mesa de trabajo

| Zona | Decisiones de diseño e interacción |
|---|---|
| Banco | El proyecto empieza vacío. Cada sonido muestra nombre, origen y duración. Crear sonido abre los controles de percusión o de recorte. Grabar mantiene la captura de A, B o Máster. |
| Rejilla | Cuatro carriles y 16 pasos por compás, en cuatro grupos de cuatro. Líneas más fuertes en cada tiempo y cursor de reproducción. Se distingue lo seleccionado de lo que está sonando. El primer tiempo se calcula desde el proyecto. |
| Edición | Pintar coloca el sonido seleccionado. Arrastrar en huecos permite repetirlo. Mover, recortar, dividir, duplicar y quitar se aplican a la aparición. Se conserva el sonido del banco. |
| Mezcla | Volumen y silencio por carril, intensidad por golpe. Silenciar una capa permite probar un cambio sin borrar nada. La mezcla del proyecto se aplica también al envío. |
| Escucha | Probar un sonido, una selección o un patrón en bucle y revisar la secuencia por PFL. La ruta de audífonos queda visible. Detener siempre está al alcance. |
| Secuencia | Cada bloque representa un patrón. Se puede usar el mismo patrón varias veces o duplicarlo como variación independiente. Reordenar afecta al montaje, quitar un bloque conserva el patrón. |
| Salida | Enviar a A o B muestra destino, rango y duración. Guardar WAV crea un archivo local independiente solo por petición expresa. Abrir el proyecto, guardar y enviar nunca disparan Play. |

En ventana compacta se da prioridad a la rejilla, la escucha y el envío. El banco se estrecha. El usuario conserva acceso a la cabina y a su transporte. Color, texto y contorno distinguen selección, silencio, bloqueo y progreso. Las acciones de arrastre deben tener alternativa por teclado y foco visible.

## Cuatro entregas dentro de la misma propuesta

### 1 · Crear y colocar sonidos

**Ya existe** la grabación de 1, 2, 4 u 8 compases con «Marcar 1», el banco, dos carriles, recorte, Duplicar, Deshacer y envío en pausa. El motor ya admite golpes individuales y recortes por código. Faltan los controles de creación y Pintar en la app.

- **Crear sonido** permite elegir bombo, caja o hi-hat. Ajustas tono y caída, eliges nombre y duración de 1, 2, 4, 8 o 16 pasos. Un paso es una semicorchea. Se crea un golpe por acción, sin patrones precargados.
- **Tomar de A o B** parte de la posición de un deck listo o en pausa. Guarda solo el tramo elegido del audio original autorizado, sin efectos. Para conservar el procesamiento se usa la grabación en directo. Si cambia la posición o la pista, falta audio o hay protección, se cancela la extracción y se explica cómo corregirlo.
- **Pintar** coloca en un hueco y selecciona al pulsar una pieza existente. El arrastre respeta la duración del sonido y el ajuste. Un trazo es una acción de Deshacer. Esc descarta un gesto sin confirmar. Se mantienen flechas, Intro, Eliminar y el duplicado de una aparición.

**Prueba de salida.** Al guardar, seleccionar la toma solo después de confirmar la escritura. Pintar varias apariciones, mover una, recortarla y deshacer. Reabrir y obtener la misma distribución. Ante una colisión o un error de guardado, conservar el último estado válido sin sobrescribir piezas.

### 2 · Escuchar mientras mezclas

La preescucha de Compases usa la ruta PFL que ya elijas en Salida. Por ejemplo, máster en el Mac y audífonos en la Numark por 3–4 si están disponibles. También admite una ruta USB independiente configurada. No cambia dispositivos ni los botones PFL de A o B.

- Probar el sonido antes de guardarlo, repetir una selección o escuchar el patrón. Al editar durante el bucle, aplicar la nueva versión completa en la siguiente vuelta disponible, sin saltos de posición ni cortes a mitad de reproducción.
- Si falta la ruta, mostrar **Configurar preescucha** y mantener la edición disponible. Al desconectar, detener, cambiar de proyecto o cerrar el editor, cancelar la preparación y silenciar la escucha. Reconectar exige volver a pulsar Escuchar.

**Prueba de salida.** Con ambos decks ocupados, activar y detener la preescucha. Cambia exclusivamente el audio de audífonos. Comparar muestra a muestra el máster, REC y las capturas con y sin preescucha. Comprobar una desconexión durante la preparación y otra durante el bucle.

### 3 · Superponer capas y hacer variaciones

Ampliar de dos a **cuatro carriles**. Cada uno admite diferentes sonidos a lo largo del tiempo. Hasta cuatro piezas pueden coincidir en un paso, una por carril. Los controles de nivel de Compases son independientes de los faders de la cabina.

- Cada patrón ocupa de 1 a 8 compases. Cambiar de compás conserva las piezas largas que lo atraviesan. Acortar queda bloqueado si eliminaría material.
- Duplicar un patrón o una selección de compases crea una variación editable. Las tomas se comparten sin copiar sus WAV. Las posiciones, recortes e intensidades de la copia son independientes. Repetir el mismo patrón en una secuencia sí refleja sus cambios en todas las repeticiones.
- Guardar automáticamente las ediciones confirmadas, incluidas variaciones, niveles y silencios. Deshacer y Rehacer cubren también la mezcla y el orden. Al abrir un proyecto anterior se recuperan los dos carriles originales en el primer patrón.

**Prueba de salida.** Superponer cuatro capas, bajar un único golpe, silenciar una capa en la variación y volver a la base. Confirmar que no cambió. Cerrar y reabrir en silencio. Comprobar que el montaje anterior produce el mismo resultado tras la migración.

### 4 · Terminar y llevar a la cabina

Ordenar hasta **cuatro bloques** de 1–8 compases, con un máximo de 32 compases. Escuchar el conjunto o una selección. Enviar el patrón, la secuencia completa o un rango de compases a A o B. Proponer el rango ocupado y permitir incluir deliberadamente silencios iniciales y finales.

El envío a un deck vacío conserva el tempo del proyecto y el primer tiempo en la muestra cero. Si el deck está ocupado, se protege incluso en pausa. Se mantiene la confirmación independiente de Vaciar. Si el destino cambia durante el cálculo, se cancela el envío. Un montaje en el deck es una copia en memoria. Para reutilizarlo otro día se puede volver a enviar desde el proyecto o **guardar un WAV** y abrirlo en Biblioteca.

**Exportar WAV** guarda audio estéreo de 32 bits flotantes a la frecuencia del montaje. El envío interno conserva la rejilla del proyecto. Si abres el WAV por separado en Biblioteca, puede necesitar análisis de tempo y rejilla.

**Prueba de salida.** Repetir el ejemplo de ocho compases. A 48 kHz deben resultar 768 000 muestras por canal. Comparar tiempo, silencios y mezcla de la preescucha, el deck y el WAV antes de los controles propios de cada salida. Verificar la rejilla en el deck. Cancelar una exportación, intentar guardar sobre un archivo existente y simular disco lleno. Conservar siempre el original.

## Cómo se construirá y verificará

| Área | Contrato y evidencia exigida |
|---|---|
| Reloj | Mantener 4/4 y tempo fijo de 60,00 a 200,00 BPM por proyecto. Redondear cada límite desde el origen de la secuencia mediante `framesAt`, sin sumar duraciones redondeadas. Probar a 44,1 y 48 kHz, tempo fraccionario y 32 compases. Desviación máxima de media muestra respecto al instante matemático exacto de cada límite. |
| Edición y datos | Reutilizar [ClipStudio](../src/app/ClipStudio.h), [Arrangement](../src/domain/Arrangement.h) y [ClipStore](../src/infrastructure/ClipStore.cpp). Conservar hasta 256 tomas por proyecto. Identificar encargos por proyecto, revisión y toma. Migración SQLite versionada y transaccional desde las versiones 1 y 2. Probar corrupción, archivos ausentes, cierre, cancelación y recuperación. Conservar respaldo privado para volver a la versión anterior. |
| Audio | Compartir el cálculo del montaje entre escucha, envío y WAV. Preparar en segundo plano y entregar al motor en fronteras de bloque. Sin memoria dinámica, archivos ni bloqueos en el callback. Comprobar transiciones, pulsos de prueba, saturación, valores no finitos y cambios de frecuencia. No generar música para pruebas. |
| Límites | Separar el límite de una toma de banco del de una secuencia. [ClipFiles](../src/infrastructure/ClipFiles.cpp) limita una toma a 32 segundos a 48 kHz. El montaje completo puede durar 128 segundos a 60 BPM. Adaptar [ArrangementRender](../src/audio/engine/ArrangementRender.cpp) para mezclar la secuencia con una única protección de picos, sin normalizar cada bloque por separado. Validar memoria, espacio y cancelación antes de publicar el resultado. |
| Rendimiento | Dos decks más preescucha, 128/256/512 muestras. Registrar CPU, memoria, interrupciones y p99. Objetivos de cero interrupciones en 30 minutos y p99 inferior a la mitad del presupuesto por bloque en hardware de referencia. |
| Interfaz | Probar ratón, teclado, nombres accesibles, foco, escala Retina, ventana compacta, 1280 × 800 y 1920 × 1080. Verificar errores y cancelación en la app JUCE. La maqueta es una prueba visual silenciosa. |
| Revisión | Developer integra funciones y pruebas. Astra aborda audio y concurrencia. QA independiente revisa cada cambio exacto. Ejecutar formato, lint, Debug, Release, cobertura y sanitizadores. Registrar revisión, evidencias, resultado de auditoría sonora y bloqueos reales en [CHECKPOINT](../CHECKPOINT.md). Windows, CI y Numark física siguen pendientes de validación propia. |

## Alcance de la aprobación de Kevin

La aprobación conjunta cubre las cuatro entregas, los controles y estados descritos aquí y la [propuesta visual](design/estudio-compases.html), incluidos Crear sonido y Pintar. Se conserva lo aprobado de Compases 2. Las entregas se comprueban por separado sin volver a pedir la misma decisión. Cualquier diseño nuevo fuera de este conjunto se reunirá en otra propuesta antes de editar su interfaz.

### Hacia dónde llevarlo después

Estas ampliaciones quedan anotadas para que Kevin no tenga que volver a proponerlas una por una. Quedan fuera de la primera aprobación visual.

| Prioridad posterior | Qué permitiría | Condición para incorporarla |
|---|---|---|
| 1. Transformar una toma | Cortar una muestra en ocho trozos, invertir uno o enviarlo al Sampler. | Conservar el original y poder escuchar cada cambio por PFL sin interrumpir el deck fuente. |
| 2. Dar movimiento | Adelantar o retrasar un golpe, aplicar swing y afinar un bajo propio. | Poder volver a la rejilla exacta sin desplazar el primer tiempo ni cambiar la duración total. |
| 3. Combinar tempos | Ajustar una toma al tempo del proyecto conservando su afinación. | Comparar la calidad con y sin ajuste, medir coste y revisar licencias antes de elegir un procesador. |
| 4. Tocar en directo | Grabar con los pads de la Numark, corregir el momento de cada toque y lanzar variaciones al próximo compás. | Mantener intactos los modos de la cabina y verificar pulsación, liberación, latencia y luces con la consola física al final. |

La propuesta funciona sin servicios externos, paquetes musicales, acceso a micrófono ni dependencias nuevas.
