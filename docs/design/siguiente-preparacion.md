# Preparar una transición

Kevin aprobó el diseño conjunto de las cuatro mejoras para Mac el 27 de diciembre de 2026. El [plan de integración](../PLAN_TRANSICIONES.md) y las [pruebas locales](../../CHECKPOINT.md) documentan la versión para Mac. Continúa el [benchmark de Mac](../BENCHMARK.md) después de las [tres vistas de los decks](vistas-decks.html). La idea es poder ver dónde cambia una pista, marcar la entrada y la salida y elegir qué canción poner después. Todas las acciones se hacen en la cabina actual, con el mismo mezclador central.

## Una pasada por la cabina

1. En el selector superior de ondas, elige **Color → Por bandas**. Distingue dónde entran los graves, dónde domina la voz y dónde hay más agudos. El color indica contenido por frecuencia. Una voz puede ocupar varias bandas.
2. Haz clic derecho sobre la miniatura del deck A y elige **Marcar salida aquí**. En B elige **Marcar entrada aquí**. El menú muestra el segundo exacto antes de guardar. Las pistas siguen en su posición.
3. Comprueba los corchetes de los loops guardados. Un tramo verde menta indica el único loop activo. Puedes recuperar una memoria desde **Atajos → Mis loops…** en las vistas con pads.
4. En Biblioteca, elige **Acciones → Sugerir siguiente con A**. Junto al tempo y la relación tonal verás si la energía estimada de la propuesta es similar, mayor o menor. La pista se selecciona. Tú decides cuándo cargarla.

## 1. Color de las ondas

Ampliar el selector de zoom existente con una sección **Color** y las opciones **Por deck** y **Por bandas**. Por deck conserva la apariencia actual y es el valor inicial. Recordar la opción localmente para ambas pistas. Mantener separados el tiempo visible, la altura, los decks visibles y la presentación de canales. La cabecera cerrada conserva su lectura corta de tiempo y altura.

| Banda | Cómo se reconoce en la onda |
|---|---|
| Graves | Base de la silueta en el color de A o B |
| Medios | Cuerpo en un tono intermedio entre ese color y el texto claro |
| Agudos | Filo claro en los ataques con presencia aguda |

En cada columna repartir la altura disponible según energía por banda. Conservar la altura de la envolvente, la escala temporal y la separación L/R. En la miniatura conservar una silueta, con margen y picos tenues. Evitar que los picos llenen toda la altura. Mostrar la misma pista en las dos vistas de tiempo con las mismas referencias. No teñir el silencio ni el fondo. La ayuda del selector describe las tres bandas y conserva la letra del deck en pantalla.

Mientras se calculan las bandas, conservar el color del deck y anunciar **Preparando bandas** en la ayuda. Si se interrumpe el análisis, mantener la onda legible y ofrecer **Reanalizar esta pista** desde Biblioteca cuando corresponda. Evitar reanálisis masivos al activar la vista. La corrección global de EQ de una canción no permite localizar las bandas a lo largo del tiempo.

## 2. Entrada y salida para mezclar a mano

La miniatura admite clic derecho o Control + clic. **Mayús + F10** con foco en la miniatura abre el mismo menú en la posición confirmada del deck. El clic izquierdo, el arrastre y las flechas conservan el comportamiento actual. El menú identifica el deck y la pista y fija el instante de la apertura, aunque la pista siga sonando. Ejemplo de texto con tiempos ficticios.

```text
Deck B · 00:16,00
Marcar entrada aquí
Marcar salida aquí
────────────────────────────
Quitar entrada · 00:08,00
Quitar salida  · 03:20,50
```

Se pueden guardar las dos marcas o una sola. Con ambas presentes, la entrada debe preceder a la salida. Si hay un cruce, deshabilitar la acción incompatible y explicar **La entrada debe quedar antes de la salida**. Quitar una marca ausente queda deshabilitado. Escape cierra y devuelve el foco. Un aviso breve confirma **Entrada B guardada · 00:16,00**. Si falla la escritura se conserva la marca anterior y se ofrece reintento. Cambiar de archivo descarta el menú pendiente.

Dibujar dos pequeñas banderas de contorno ancladas al borde superior de la miniatura, una abierta hacia la derecha en la entrada y otra hacia la izquierda en la salida. En la onda grande añadir **Entrada** y **Salida** al lado de su bandera cuando haya espacio. Los nombres y las horas también se leen desde teclado. Conservar la referencia al archivo y su revisión al reabrir, incluso si está cargado en ambos decks. Mover o borrar estas referencias no cambia CUE, Hot Cues, loops, rejilla, reproducción ni cola. Son ayudas para mezclar a mano. El fundido automático queda fuera de esta propuesta.

## 3. Loops guardados a la vista

En el mismo selector superior, **Marcas → Mostrar loops guardados** es una opción independiente del color. Empieza activa. Solo afecta a los intervalos inactivos. Mantener el botón de duración, el título y el tramo verde menta mientras haya un loop activo.

- Mostrar los cuatro intervalos con nombre como corchetes finos sin relleno en el borde inferior de la señal. Añadir el número de ranura en la onda grande cuando quepa. El último loop automático lleva un corchete punteado si es distinto de los anteriores.
- Cuando coincidan varias memorias, compartir los extremos y dejar los detalles en **Mis loops**. Si se activa una de ellas, su franja verde sustituye a todos los corchetes del mismo intervalo. Al salir, reaparecen. Un intervalo más estrecho que dos puntos se representa con una muesca, sin ensanchar el tiempo real.
- Mantener la fila de pulsos debajo de la señal y las marcas de compás visibles. En un choque de etiquetas, conservar por orden el cursor, el loop activo, las marcas de Hot Cue, la entrada y la salida y después las leyendas de las memorias. Ocultar primero el texto secundario. El puntero sobre una marca revela ranura, nombre y tiempos sin disparar ninguna acción.

## 4. Energía en las sugerencias

Reutilizar la fila seleccionada y el pie de Biblioteca. No añadir una columna permanente. Ejemplo de una segunda propuesta entre tres.

```text
Con A · 2/3     +1,20 BPM · Relativa · Energía similar
```

La comparación expresa actividad rítmica estimada. Usar una medida que tolere cambios uniformes de ganancia y silencios al principio y al final. No deducir energía solo a partir de volumen, ganancia automática o BPM. El sentido de la comparación se toma respecto al deck elegido. La ayuda distingue **Energía estimada similar**, **Más energía** y **Menos energía**. En poco espacio abreviar como **Similar**, **Más** o **Menos** únicamente si se conserva la palabra **Energía**. Si no cabe, dejar el detalle en la ayuda y en el nombre accesible.

Conservar las tres propuestas, los filtros y la prioridad de tempo y tonalidad. Usar la proximidad de energía solo para deshacer empates de compatibilidad con datos comparables. Si faltan mediciones válidas en el grupo empatado, respetar el orden anterior. Una estimación ausente no cuenta como energía baja. La ayuda muestra **Energía sin medir**. Ninguna sugerencia cambia el transporte ni inicia la reproducción.

## Implementación y comprobación en JUCE

- **Controles.** Extender el selector de `CabinLayout`, los marcadores de `WaveDrawing`, el menú de `WaveOverview` y la explicación de `BrowserSuggestion`. Los componentes de presentación leen una misma posición en muestras de origen. Usar datos calculados fuera del hilo de audio y una caché por revisión. Guardar las marcas con la memoria de pista y las opciones visuales en preferencias globales. Un cambio de vista nunca recarga el audio.
- **Legibilidad.** Reutilizar `kDeckA`, `kDeckB`, `kText`, `kSecondary`, `kWell` y `kPanel`. Reservar `kLoopActive` para el loop activo y `kFocus` para el foco de dos puntos. Fondo oscuro bajo etiquetas sobre la onda. Cifras con `numberFont`, etiquetas de 12–14 puntos y formas vectoriales de 1,5–2 puntos. Contraste objetivo de 4,5:1 para texto y 3:1 para foco y marcas. Anunciar resultados al guardar y al cambiar de sugerencia, evitando anuncios en cada pulso.
- **Tamaños.** Comprobar 960 × 660, 1280 × 800 y 1920 × 1080 a 1× y 2×. En el mínimo usar banderas sin texto si chocan. A 1280 mantener el pie en una línea. A 1920 ampliar el espacio entre etiquetas. Los controles de mezcla y los FX conservan sus límites en las tres vistas.
- **Estados.** Sin pista o mientras cambia la carga, no ofrecer edición. Las fuentes temporales sin identidad muestran **Guarda la pista para conservar marcas**. Para datos antiguos, corruptos o incompatibles, mantener la visualización disponible y omitir las referencias inválidas. Un archivo protegido conserva el aviso DRM.
- **Aceptación.** Comparar los mismos instantes con zoom de 1 y 32 segundos, mono y estéreo, antes y después de redimensionar. Cruzar las banderas con Hot Cues y loops de 1/32, probar memorias superpuestas, grabar y quitar una sola marca, reabrir y sustituir la pista con el menú abierto. Verificar que el clic secundario no mueve el cabezal y que el teclado no entra en controles ocultos. Comparar sugerencias con nivel distinto, falta de datos y empates. Probar con silencio y datos de control en memoria, sin acceso a hardware ni reproducción audible.

Propuesta de Designer elaborada con la guía local Impeccable 4.13.20 en modo Operate, el producto y los componentes existentes. El lanzador automático no está instalado en el proyecto. Esta revisión orienta el trabajo de interfaz. La aprobación de Kevin y la verificación de capturas y eventos JUCE son pasos independientes.
