# Análisis al guardar una carpeta

Kevin aprobó la integración de la propuesta y pidió ordenar por encabezados. La elección de la siguiente pista debe seguir disponible durante el análisis. Mantener tamaño y posición de ondas, platos, mezclador, orígenes y botones de carga. Datos ficticios en el esquema.

```text
A  Pista 01            128,00 BPM         B  Pista 02            126,00 BPM
   La m · Auto −2,3 dB                       Sol · Auto +0,8 dB

Biblioteca       Buscar…       Filtros   Acciones…      Cargar A   Cargar B
Todas            #   Título      Artista    BPM ↑    Tono   Gan. dB   Duración
Favoritas        B   Pista 02    Ejemplo   126,00    Sol       +0,8      03:51
Por revisar      A   Pista 01    Ejemplo   128,00    La m      −2,3      04:13
Carpetas         3   Pista 03    Ejemplo       —       —       −1,6      05:24
Análisis 18/57   4   Pista 04    Ejemplo       …       …          …      03:27
                 5   Carpeta · Sesión 2
──────────────────────────────────────────────────────────────────────────────
Load 1 → A · Pista 01 lista en pausa
```

## Recorrido

1. Soltar una carpeta abre su ubicación temporal. **Guardar carpeta en Biblioteca** muestra en la confirmación existente «Se incluirán las pistas de las subcarpetas y se guardará el análisis en este equipo». Omitir enlaces y elementos ocultos. La confirmación inicia el análisis sin un segundo diálogo. Navegar a otra lista conserva el trabajo.
2. Reutilizar el aviso lateral de `TrackBrowser` para «Buscando pistas…», «Análisis 18/57» y «57 listas» o «55 listas · 2 errores». Contar archivos terminados sobre el total conocido. El detalle accesible distingue éxitos, análisis reutilizados y errores. En **Acciones…** ofrecer la cancelación de la tarea activa y la reanudación de pendientes. Cancelar conserva resultados completos. Sin pistas compatibles, conservar el mensaje vacío actual.
3. En `BrowserTable`, alinear BPM y ganancia a la derecha. Reservar 78, 70 y 84 puntos para BPM, Tono y Gan. dB. Mostrar «…» mientras falta el cálculo, «—» si el resultado no es fiable y «Error» con motivo si el análisis falla. Omitir datos en directorios. Respetar los BPM corregidos. Al actualizar filas conservar la identidad seleccionada, su posición visible y el destino de Load.
4. La ganancia de la tabla es la recomendada. Activar por defecto la ganancia automática para nuevas cargas. En la segunda línea de `DeckView` mostrar la tonalidad original y la compensación realmente aplicada al cargar la pista en pausa. Conservar la información técnica completa en la ayuda y descripción accesible. Si se desactiva **Acciones… → Ganancia automática al cargar**, identificar «Manual» en las siguientes cargas. Una medición tardía y un cambio de preferencia nunca alteran el nivel de un deck que ya suena. Gain sigue ajustable. Error y carga prevalecen sobre estos detalles.
5. Reservar el pie de cabina para Load y los avisos de seguridad. Al recibir una orden válida mostrar «Load 1 → A · Cargando…» y confirmar únicamente tras la respuesta del deck correcto. Explicar rechazos, por ejemplo «Load 2 → B · Pausa B antes de cargar». Ante una nota sin asignar, indicar canal y número en el monitor MIDI y orientar a **Configurar Browse y Load**. No atribuir una nota desconocida a un botón concreto. No desplazar alertas críticas ni permitir que el progreso del lote tape la respuesta.

## Orden que pidió Kevin

- **Primero las canciones, después las carpetas**, también al invertir la dirección. Dentro del grupo de carpetas, «Subir» precede a las subcarpetas cuando hay nivel superior. En la raíz se omite. Abrir una carpeta con pistas deja seleccionada la primera canción, salvo que el usuario haya soltado un archivo concreto o vuelva a una ubicación conocida. Una carpeta nunca se carga en un deck.
- **BPM ↑** inicial para buscar la siguiente pista desde el tempo más bajo. Usar el valor numérico corregido cuando exista. Siempre colocar los BPM desconocidos y pendientes después de las canciones con tempo. Desempatar por nombre natural y una identidad estable. Ordenar carpetas por nombre natural, invirtiéndolas solo al invertir Título. Aplicar el orden a todos los resultados antes de dividir en páginas.
- El encabezado completo y su flecha comparten acción. Primer clic en una columna nueva ordena ascendente. El siguiente invierte el sentido. Una sola flecha sólida ↑ o ↓ marca el orden activo. En los demás encabezados ordenables mostrar una indicación tenue de ambas direcciones al pasar el puntero o enfocar. Reservar el espacio de flecha dentro del ancho, sin desplazar etiquetas ni columnas. Usar valores numéricos para BPM, ganancia y duración. Las filas no cambian de deck al ordenar.
- **Playlists.** Ofrecer **# ↑** para recuperar el orden manual guardado, y **# ↓** para verlo al revés. Ordenar solo cambia la vista. Conservar las apariciones duplicadas por ID de aparición. Permitir mover arriba o abajo únicamente con el orden manual ascendente sin filtros y explicar «Elige # ↑ para reordenar la lista». Nunca guardar un orden de vista como nueva secuencia manual de forma implícita.
- Al recibir resultados del lote, actualizar por grupos y conservar visible la pista seleccionada, incluso si cambia de página. En una operación Browse seguida de Load, la selección manda sobre el índice de la fila. Si se perdió la referencia durante la actualización, explicar el rechazo y pedir seleccionar de nuevo. Mientras se mantiene una fila en arrastre, diferir la reordenación.
- Los encabezados se pueden enfocar con teclado y activar con Intro o Espacio. Anunciar «BPM, ascendente. Activar para ordenar de mayor a menor». Con foco en las filas, las flechas continúan navegando por canciones y carpetas. El giro de Browse y su pulsación mantienen sus funciones.

### Ancho previsto de tabla acoplada

Puntos lógicos de JUCE. Se descuentan la barra lateral de `BrowserDock` y los 16 puntos reservados por `BrowserTable`. Los anchos incluyen relleno y espacio para la flecha. Las cifras son objetivos de diseño para cada tamaño de referencia.

| Ventana | Tabla útil | # | Título | Artista | BPM | Tono | Gan. dB | Duración | Álbum | Género | Formato |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| 960 × 660 | 776 | 44 | 256 | 152 | 78 | 70 | 84 | 92 | — | — | — |
| 1280 × 800 | 1047 | 54 | 282 | 160 | 78 | 70 | 84 | 96 | 135 | — | 88 |
| 1920 × 1080 | 1594 | 54 | 392 | 295 | 78 | 70 | 84 | 104 | 295 | 128 | 94 |

En anchos intermedios asignar el espacio flexible a título y artista. Ocultar primero género, luego álbum y formato antes de comprimir los datos de mezcla. Las columnas ocultas se consultan en la descripción de fila. Verificar títulos con acentos, 100 o más pistas, valores iguales, BPM desconocido, cambio de sentido mientras se analiza y listas con la misma canción dos veces.

## Adaptación y comprobación

A 1280 × 800 priorizar título y artista, BPM, tono, ganancia y duración. A 1920 × 1080 conservar también álbum, género y formato. A 960 × 660 simplificar primero los metadatos secundarios y mantenerlos en la descripción de la fila. Respetar las alturas actuales de 27, 30 y 34 puntos y el escalado lógico de JUCE en Retina. Reutilizar `style::numberFont`, `kText`, `kSecondary`, `kDanger` y el foco existente. Reservar cian A y naranja B para identificar destinos junto a sus letras.

Verificar Tab y foco visible, flechas, búsqueda, menú con teclado, Browse y carga sin perder selección. Leer por fila el nombre, tono mayor o menor, ganancia con signo y unidad, error o estado. Anunciar inicio y final de lote una sola vez. Probar silencio, archivo ilegible, carpeta desconectada, títulos largos, cancelación, reapertura, actualización mientras se carga y protección del deck activo.

Se aplicaron manualmente las guías Operate y Polish de Impeccable 4.13.20 a la captura de Biblioteca y al diseño JUCE existente. Falta el lanzador local. Falta la verificación nativa de la implementación.
