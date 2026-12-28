# Roll y tres opciones para la próxima mezcla

Propuesta para Mac sobre `4aac569`. Requiere aprobación visual antes de editar la interfaz. Kevin ya aprobó por separado [Beat Jump y A continuación](saltos-cola.md). Este documento describe la siguiente ampliación de las tareas «Pads y saltos» y «Próxima canción» del [benchmark](../BENCHMARK.md).

## Repetir un fragmento al mantener el pad

En **Pads**, añadir **Roll** después de Beat Jump, sin desplazar Shift ni Atajos. La duración crece de izquierda a derecha y continúa en la segunda fila. Los valores se expresan en tiempos de la pista.

| Fila | Pad izquierdo | Segundo | Tercero | Pad derecho |
|---|---:|---:|---:|---:|
| Superior | 1/32 | 1/16 | 1/8 | 1/4 |
| Inferior | 1/2 | 1 | 2 | 4 |

**Ejemplo a 120 BPM.** En reproducción, mantén 1/2 durante dos segundos. Se repite un fragmento de 250 ms. Al soltar, oyes la pista dos segundos después de donde empezaste. Al hacer lo mismo dentro de un loop, la posición de regreso sigue las vueltas de ese loop. Nunca se modifican sus límites ni la memoria del loop guardado.

- El cabezal y las luces de pulso siguen la posición a la que volverás. El pad que suena se rellena con el color de A o B y muestra el valor en tinta oscura. El encabezado de Pads cambia a «Roll · 1/2» durante la repetición. El control de Loop y la franja verde conservan su significado.
- Mantener con el ratón, Espacio, Intro o un pad MIDI inicia la repetición una vez. Otro pad pulsado cambia la longitud. Al soltar el más reciente, vuelve al anterior si sigue pulsado. Soltar todos, perder el foco de la ventana, desconectar el controlador o cambiar de modo termina el efecto. Si se pausa o reemplaza la pista, nunca debe volver a arrancar sola.
- En vacío, carga o pausa, deshabilitar los ocho pads con una explicación accesible según el estado. En ausencia de tempo usar «Falta el BPM. Usa Rejilla o Tap». Deshabilitar duraciones mayores que el loop activo con «Supera el loop activo». Una orden rechazada debe dejar el pad apagado.
- Dar a cada pad un nombre completo, por ejemplo «Deck B · Mantén para repetir medio tiempo». Indicar en la ayuda «Al soltar vuelves a la posición de la mezcla». La activación accesible de una sola acción debe tener un final acotado y nunca dejar una repetición enganchada.

## Comparar hasta tres pistas sin perder la vista

Conservar **Acciones → Sugerir siguiente con A/B**. Hoy selecciona una pista y explica por qué encaja. Proponemos que repetir la misma acción recorra hasta tres pistas distintas de la vista actual, con la mejor en primer lugar. La repetición posterior a la última vuelve a la primera. Si solo hay una, se mantiene seleccionada.

| Dónde | Primera sugerencia | Segunda sugerencia |
|---|---|---|
| Prefijo de la fila | Con A · 1/3 | Con A · 2/3 |
| Pie amplio | A · 1/3 · +0,8 BPM · Mismo tono | A · 2/3 · −1,2 BPM · Relativa |
| Pie compacto | 1/3 · +0,8 · Mismo tono | 2/3 · −1,2 · Relativa |

En el pie compacto, el número con signo corresponde a la diferencia de BPM. La columna BPM se mantiene visible. La ayuda y el nombre accesible conservan la versión amplia. Si el espacio admite la unidad, conservarla. Las selecciones automáticas por sugerencia no deben ejecutar Load ni Play. El usuario decide si cargar la fila o usar **Añadir a continuación**.

1. Usar el [criterio de tempo y tonalidad vigente](../PLAN_TEMPO_SUGERENCIA.md). Mantener el orden de la tabla y de la cola. Buscar en todas las páginas del filtro y contar cada archivo una sola vez. Conservar el desempate del primer resultado. No inventar energía ni tono.
2. Mientras se calcula, mostrar «Buscando siguiente pista…». Al completar, seleccionar y mostrar la fila correcta, incluso si está en otra página. Conservar el foco de teclado en la tabla. Un fallo de consulta muestra «No se pudo buscar. Reintenta en Acciones» sin perder la selección. Si no hay opciones, mantener «Sin sugerencias en esta vista».
3. Si cambia la referencia musical, la carga de un deck, la búsqueda, el orden, la fuente, la selección manual o la disponibilidad del resultado, descartar el recorrido anterior. Una variación de posición de reproducción por sí sola no reinicia el recorrido. Bloquear el doble envío mientras la consulta siga pendiente.
4. Mantener el aviso de protección de carga y los errores por encima de la recomendación. La confirmación de una pista añadida a la cola tiene prioridad en el pie. No mover la cola ni quitar pistas por sugerirlas.

## Traslado a JUCE y comprobación visual

Conservar `DeckPads`, `ActionButton`, `BrowserSuggestion`, `BrowserTable` y el pie de `BrowserLayout`. Los estados de Roll deben proceder del motor y las sugerencias de un resultado vigente de la biblioteca. Evitar un temporizador visual que simule la duración o un acceso a SQLite desde el componente.

- Usar `CabinetStyle` y sus tokens `kPanel`, `kWell`, `kText`, `kSecondary`, `kDeckA`, `kDeckB`, `kLoopActive`, `kFocus` y `kDanger`. Preservar los cuatro puntos entre pads y el foco de teclado aun con un pad activo. Conservar los tamaños de botón existentes. En fracciones usar dígitos y barra, con una etiqueta accesible en palabras.
- A 1280 × 800 y 1920 × 1080, con escala 1× y Retina, verificar que caben 1/32, el valor activo y Atajos. Conservar dos filas de cuatro, el ancho del jog y los controles de transporte. Revisar también el modo compacto a 960 puntos. Texto normal con contraste de al menos 4,5 a 1 y estados gráficos de al menos 3 a 1.
- En Biblioteca acoplada, el aviso ocupa aproximadamente 201 puntos a 1280 y 152 a 960. Medir el texto con la fuente JUCE real antes de elegir la variante del pie. Mantener los dígitos alineados y el prefijo completo antes de truncar un nombre de pista largo. Probar con uno, dos y tres resultados, un filtro sin coincidencias, una página posterior y dos apariciones de la misma pista.
- Comparar capturas de Beat Jump y de Roll en reposo, pulsado y con loop activo. Comprobar teclado con repetición, cambio de foco, MIDI inyectado y desconexión simulada. Usar únicamente datos numéricos y silencio en el motor de pruebas. Las comprobaciones físicas de la consola y Windows quedan para el final.

Se aplicó la guía local Impeccable 4.13.20 en modo Operate mediante lectura directa de la guía de uso, la rúbrica de revisión y los criterios de composición. El lanzador y la referencia de planificación no están en la instalación del proyecto. La revisión de diseño no certifica la interfaz nativa ni la calidad de audio.
