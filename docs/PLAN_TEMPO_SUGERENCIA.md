# Tempo fino y sugerencia de biblioteca

Kevin aprobó ajustar el pitch en pasos de 0,01 puntos porcentuales desde su valor o mediante Opción/Alt y flechas. El control conserva posición física, rangos, centro, teclas normales y recuperación MIDI. Comprobar ambos decks, extremos, centro, acciones repetidas, salida de Sync, cambio de rango, lectura de BPM y posición del fader tras editar. Usar ventanas 960, 1280 y 1920.

Desde Acciones, tomar una referencia al pedir una sugerencia con A o B. Usar tempo efectivo y tono de origen si se mantiene la tonalidad. Sin Key, estimar la transposición y considerar inciertos los desplazamientos a más de un cuarto de semitono de una nota. Si falta tono, comparar solo tempo. Usar BPM manual cuando exista. Excluir archivos cargados y resultados sin BPM o no disponibles. Buscar en la consulta filtrada completa hasta la última página. Conservar orden y contenido de listas. Preferir igualdad de tono, relativa o cuarta o quinta del mismo modo dentro del 4 % de ajuste, seguido de proximidad de tempo dentro de 4 %, 8 % y el resto.

La interfaz selecciona una fila y explica la sugerencia. Nunca activa Load o Play. Descartar resultados si cambian el filtro o las cargas. Comprobar paginación, empates, repetidos, archivos inaccesibles, sustitución de referencia, cancelación, silencio, ambos decks, atajos y foco. Verificar con ejemplos numéricos, SQLite aislada y galería JUCE. La escucha, calibración física y Windows siguen pendientes.

## Editor de BPM efectivos

Kevin aprobó abrir la cifra principal con doble clic, escribir con coma o punto, ajustar el borrador en centésimas con las flechas y aplicar solo con Intro. Esc, pérdida de foco o cambio de pista cancelan. Conservar el análisis original y la rejilla, el estado de reproducción y el loop. Revalidar el deck y el número de carga. Solo se admite un objetivo directo alcanzable por el fader. No aplicar mitad/doble automáticamente al escribir. Confirmar el éxito sale de Sync y rearma el control físico. Probar con entradas inválidas, 120 → 120,01, los extremos en los tres rangos, rechazo de 180,01 desde 120, foco, cambio durante edición y capturas en 960, 1280 y 1920.

## Tres alternativas distintas en la consulta del catálogo

La siguiente tarea del [benchmark](BENCHMARK.md) separa el cálculo de propuestas del [recorrido en la interfaz](design/siguiente-cabina.md). El primer corte prueba la consulta de hasta tres pistas en el catálogo, sin modificar el botón ni su respuesta. Se conserva la primera sugerencia de la consulta individual y su coste de acceso a disco. Se recorren todas las páginas de la vista filtrada en orden, con igual puntuación por tempo y tonalidad y empate estable. Se excluyen las pistas cargadas, protegidas, ausentes o sin tempo y se comprueba disponibilidad solo si el resultado puede entrar en la selección. Conservar la identidad de la aparición elegida sin duplicar archivos. No escribir en el catálogo. Una cancelación nunca publica resultados parciales.

Probar de cero a tres opciones, favoritos y listas, repeticiones de una misma pista a ambos lados de los límites de página, orden inverso, bases dañadas, archivos perdidos, identidades compartidas, cancelación después de una consulta de disponibilidad y clasificación sobre 10.000 referencias sintéticas. El recorrido visual y los indicadores requieren aprobación independiente.
