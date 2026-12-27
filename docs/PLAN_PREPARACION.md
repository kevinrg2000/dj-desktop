# Preparación local de biblioteca y Load

Al confirmar el guardado de una carpeta se enumeran sus pistas compatibles, incluidas subcarpetas, sin seguir enlaces ni copiar audio. Explorar sigue siendo temporal. Analizar en segundo plano las referencias disponibles sin resultado vigente. Guardar en SQLite por pista, identidad, revisión y versión de algoritmo. Continuar al reabrir, conservar lo ya confirmado si se cancela, saltar dañadas sin bloquear la cola y no modificar ajustes de rejilla del DJ. Probar repetición, cambio, eliminación, migración, búsquedas concurrentes, cierre y cancelación.

Calcular BPM, fase y acento con el analizador existente. Estimar tonalidad mayor o menor por distribución de energía de las doce clases de altura. Abstenerse si falta evidencia. Calcular ganancia conservadora por nivel RMS activo, con margen de pico, tope de realce, silencio neutro y sin alterar originales. Aplicarla una vez en el trabajador de carga antes de entregar el deck en pausa. Mantener separado el ajuste manual de mezcla. Probar silencio, valores extremos, datos numéricos no musicales, canales, ausencia de doble aplicación, caché y material local autorizado sin reproducir. Las ondas detalladas se generan desde el PCM en memoria al cargar, sin guardar audio en la base.

Comprobar la señal real de Load 1 y 2 solo si Kevin autoriza una prueba. Preservar mapas personales y protección de decks en uso. No cerrar la aplicación actual. Validar con tests de bytes, QA independiente, formato, lint, builds, sanitizadores, cobertura y paquetes locales separados. Windows, CI y hardware no probado quedan pendientes.

La cabina Análisis permitía pasar al origen actual al retroceder desde la primera fila. Ahora la selección de origen requiere Shift + pulsar Browse, según el [plan de navegación](PLAN_NAVEGACION.md). Load puede regresar a esa pista únicamente si el origen no ha cambiado y el archivo de la selección sigue siendo exactamente el que estaba resaltado. Cuando se elige otro origen, se mantiene la protección contra cargar la página anterior. Verificar dos cargas con bytes MIDI y la prueba negativa de selección de fuente.

## Método y límites

Se estima la tonalidad mayor o menor a partir de hasta 48 ventanas espectrales, agrupando energía por clase de altura. Véase la [introducción al cromagrama](https://www.audiolabs-erlangen.de/resources/MIR/FMP/C3/C3S1_SpecLogFreq-Chromagram.html). Un resultado legible no demuestra precisión musical. Falta un conjunto etiquetado de referencia.

La compensación apunta a −18 dBFS RMS activo en bloques de 100 ms, con umbral de −50 dBFS, hasta +6 dB de realce y techo de −1 dBFS para el pico de muestra antes de la mezcla. El silencio conserva ganancia unidad. No mide LUFS ni picos entre muestras. La mezcla posterior y los efectos pueden superar ese margen. La carga parte siempre del original y la copia de trabajo se modifica fuera del hilo de audio. La política se evalúa al cargar y no cambia pistas en uso.

## Ordenación aprobada

Mostrar canciones antes de las carpetas. Ordenar inicialmente por BPM ascendente y permitir invertir cada columna desde el encabezado, sin anteponer valores desconocidos ni mover directorios entre canciones. Las listas parten del orden manual y la ordenación de vista no escribe posiciones. Comprobar paginación global, correcciones manuales, empate, selección, acción de Load sobre archivo y rechazo sobre directorio. Ver [diseño de tabla](design/analisis-carpeta.md).
