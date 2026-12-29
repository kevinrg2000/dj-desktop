# Vistas de los decks en Mac

Kevin aprobó el [diseño interactivo](design/vistas-decks.html) sobre la cabina de MezclaLocal. El [selector de la cabecera](PLAN_COLORES_DECKS.md) alterna ambos decks a la vez. Recordar la última vista elegida en las preferencias locales con escritura atómica. Valor inicial y recuperación ante valores desconocidos en Completa. La vista nunca se guarda dentro de un proyecto o una pista.

- Básica da prioridad al plato, al fader de tempo y su rango, CUE, Play, Sync y las tres acciones de loop. Pads + FX muestra ocho pads más grandes, selector de banco, Atajos, Shift, Scratch, Inicio y ajustes de velocidad. Completa añade Tap y Key y conserva el reparto clásico.
- Mantener la posición del mezclador y las ondas. Cada lado dispone de efecto, beats, Wet/Dry, Mantén y Fijar. Los tres primeros son ajustes comunes. Mantén y Fijar se dirigen solo a su deck. Conservar EQ global y el acceso a los seis efectos.
- Reorganizar los mismos controles sin recargar audio. Los controles ocultos no deben recibir foco ni quedar pulsados por un gesto de interfaz que desaparece. No soltar controles MIDI, modificar la mezcla ni interrumpir loops al cambiar la vista.

Validar cambio y reapertura por cada vista, fichero ausente, inválido o no escribible, accesibilidad y navegación de teclado, pulsaciones y parámetros compartidos. Comparar capturas JUCE en 960, 1280 y 1920 con la propuesta y el centro original. Usar un backend aislado con silencio, sin cambiar la sesión de Kevin ni abrir hardware. Revisar el diff con QA antes de enviar la rama.

## Recuentos de listas inteligentes

Sobre 3517823. Medir el coste de `Catalog::sources()` al construir los recuentos que se publican tras actualizar el catálogo. Reutilizar la proyección de BPM efectivo y el predicado SQL de listas. Calcular las propiedades de pista una vez por instantánea para evitar repetir las uniones de rejilla y análisis por regla. Conservar el alcance de la transacción, el orden, los títulos, las reglas y las listas de cero coincidencias.

Comparar con `countSmart` y con el total de `page` para cada regla. Cubrir reglas duplicadas, BPM efectivo y corregido, bandas inclusivas, tono ausente, agrupación por género, favoritas, disponibilidad, cambios de análisis y eliminación. Medir catálogos sintéticos de 10.000 y 50.000 referencias sin medios, junto con 0, 10 y 50 listas. Registrar medianas de varias consultas calentadas y cambios de análisis. Compilar con los flags Release existentes y ejecutar los casos de catálogo en copia aislada.
