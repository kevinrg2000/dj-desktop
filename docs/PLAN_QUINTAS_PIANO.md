# Círculo de quintas y Piano por carril

Kevin quiere ubicar cada canción por su tono y montar en Compases líneas de platillos, voz o bajo para llevarlas juntas a un deck. Las propuestas visuales son independientes de la aplicación hasta aprobar la interfaz.

## Buscar por tono en Biblioteca

[Abrir el círculo de quintas](design/quintas.html). Conservar la lista, el texto de búsqueda y el origen. Al enfocar una canción, situarla en el círculo. Señalar A y B de forma independiente, incluso si coinciden. Tono de catálogo para las canciones y tono efectivo estimado para los decks según velocidad y bloqueo de tono. Si el pitch queda entre notas, indicar la incertidumbre. Nunca mover el transporte ni cambiar el audio al explorar.

- Do mayor arriba y avance horario por quintas. El anillo exterior representa doce mayores y el interior las doce menores relativas. Cada una de las 24 tonalidades tiene una única posición reversible. Usar el índice de Analysis.key existente y la relación armónica de Sugerencias.
- Una pulsación en un sector filtra por esa tonalidad exacta. «Sin tono» recupera los casos sin una estimación válida. «Todas» elimina solo el filtro tonal. Nunca asignar Do por defecto. La vista refleja estimaciones y no garantiza compatibilidad artística.
- En Biblioteca, los recuentos deben incluir el origen filtrado completo antes de paginar y antes de restringir a un tono. Mantener duplicados intencionales de listas e historial. Omitir acciones que cambien el orden de una lista filtrada. Las carpetas temporales respetan su ámbito local. Sin reanálisis ni otra base de datos.
- Verificar las 24 posiciones, inversa, vecindad, relativas, entradas inválidas y pitch. Consultar más de una página, búsquedas, historial, listas, cambios de origen y resultados vacíos. Contrastar el recuento con todas las páginas. Probar navegación con teclado y ratón y cambios de tema sin volver a cargar pistas.

## Componer una línea en Compases

[Abrir la propuesta de Piano](design/piano-carril.html). Desde cada una de las cuatro líneas, abrir el piano vertical al lado de una rejilla de dieciséis pasos por compás. Al volver al montaje, conservar patrón, carril, compás y selección. Nombres libres para las líneas. Un nombre describe el material que aportas, sin separar instrumentos de una canción.

- Elegir una toma propia del Banco y su nota de referencia manual. La referencia es la tecla que reproduce la toma sin transponer. No deducir su altura de la tonalidad global de una canción. Para percusión se puede usar la tecla original. La propuesta inicial permite un sonido simultáneo por carril y cuatro carriles simultáneos.
- Clic o Intro para colocar. Arrastrar o usar flechas para mover, borde derecho para duración, Borrar para retirar, Esc para cancelar y Deshacer para recuperar. Evitar solapes y ediciones fuera de los límites. Mantener el audio fuente intacto. Probar también copia, recorte izquierdo y grupos.
- Antes de integrar la persistencia, validar el modelo aprobado con proyectos anteriores y preparar una migración transaccional desde la versión 6. Conservar la afinación de las apariciones al duplicar, cortar o reordenar bloques. Referencia neutra para montajes anteriores.
- Evaluar la transposición en el render fuera del callback. Exigir el mismo calendario y duración al variar la altura. Declarar los límites de extensión y calidad de la toma antes de habilitarlos. No unir apariciones contiguas de diferente afinación. La afinación neutra debe conservar el resultado actual.
- Validar con datos numéricos de prueba y silencio, sin crear música. Comparar montaje, secuencia, Play por PFL y máster, envío en pausa a A/B, Sampler y WAV. Probar cancelación, archivo ausente, guardado fallido, reapertura y el caso de un deck ocupado.

## Estado de esta revisión

Los dos HTML son maquetas interactivas locales con datos de ejemplo, sin reproducción, guardado ni acceso a la biblioteca. El núcleo C++ usa las posiciones del círculo para comprobar las relaciones armónicas de Sugerencias. El catálogo ya admite una consulta opcional por tono y recuentos completos. Se extrae la paginación a CatalogPage.cpp para que los datos de la lista y del círculo provengan de una sola lectura consistente. No hay migración de datos ni cambios al callback en esta revisión. El piano, la afinación de los clips y la conexión visual del círculo quedan sujetos a la aprobación de la interfaz.

## Revisión

Aplicar QA independiente al árbol exacto. Comprobar ventanas de 960, 1280 y 1920, Retina, foco, etiquetas y límites. Auditar el audio del piano en 44,1 y 48 kHz antes de entregar el render. Verificar en Mac primero. Windows, CI y la consola física conservan sus comprobaciones independientes.
