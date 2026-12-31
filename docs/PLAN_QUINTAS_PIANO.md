# Círculo de quintas y Piano por carril

Kevin quiere ubicar cada canción por su tono y montar en Compases líneas de platillos, voz o bajo para llevarlas juntas a un deck. Kevin aprobó la integración de ambas propuestas en Mac.

## Buscar por tono en Biblioteca

[Abrir el círculo de quintas](design/quintas.html). Conservar la lista, el texto de búsqueda y el origen. Al enfocar una canción, situarla en el círculo. Señalar A y B de forma independiente, incluso si coinciden. Tono de catálogo para las canciones y tono efectivo estimado para los decks según velocidad y bloqueo de tono. Si el pitch queda entre notas, indicar la incertidumbre. Nunca mover el transporte ni cambiar el audio al explorar.

- Do mayor arriba y avance horario por quintas. El anillo exterior representa doce mayores y el interior las doce menores relativas. Cada una de las 24 tonalidades tiene una única posición reversible. Usar el índice de Analysis.key existente y la relación armónica de Sugerencias.
- Una pulsación en un sector filtra por esa tonalidad exacta. «Sin tono» recupera los casos sin una estimación válida. «Todas» elimina solo el filtro tonal. Nunca asignar Do por defecto. La vista refleja estimaciones y no garantiza compatibilidad artística.
- En Biblioteca, los recuentos deben incluir el origen filtrado completo antes de paginar y antes de restringir a un tono. Mantener duplicados intencionales de listas e historial. Omitir acciones que cambien el orden de una lista filtrada. Las carpetas temporales respetan su ámbito local. Sin reanálisis ni otra base de datos.
- Verificar las 24 posiciones, inversa, vecindad, relativas, entradas inválidas y pitch. Consultar más de una página, búsquedas, historial, listas, cambios de origen y resultados vacíos. Contrastar el recuento con todas las páginas. Probar navegación con teclado y ratón y cambios de tema sin volver a cargar pistas.

## Componer una línea en Compases

[Abrir la propuesta de Piano](design/piano-carril.html). Desde cada una de las cuatro líneas, abrir el piano vertical al lado de una rejilla de dieciséis pasos por compás. Al volver al montaje, conservar patrón, carril, compás y selección. Nombres libres para las líneas. Un nombre describe el material que aportas, sin separar instrumentos de una canción.

- Elegir una toma propia del Banco y su nota de referencia manual. La referencia es la tecla que reproduce la toma sin transponer. No deducir su altura de la tonalidad global de una canción. Para percusión se puede usar la tecla original. El diseño aprobado permite un sonido simultáneo por carril y cuatro carriles simultáneos.
- Clic o Intro para colocar. Arrastrar o usar flechas para mover, borde derecho para duración, Borrar para retirar, Esc para cancelar y Deshacer para recuperar. Evitar solapes y ediciones fuera de los límites. Mantener el audio fuente intacto. Probar también copia, recorte izquierdo y grupos.
- Antes de integrar la persistencia, validar el modelo aprobado con proyectos anteriores y preparar una migración transaccional desde la versión 6. Conservar la afinación de las apariciones al duplicar, cortar o reordenar bloques. Referencia neutra para montajes anteriores.
- Evaluar la transposición en el render fuera del callback. Exigir el mismo calendario y duración al variar la altura. Declarar los límites de extensión y calidad de la toma antes de habilitarlos. No unir apariciones contiguas de diferente afinación. La afinación neutra debe conservar el resultado actual.
- Validar con datos numéricos de prueba y silencio, sin crear música. Comparar montaje, secuencia, Play por PFL y máster, envío en pausa a A/B, Sampler y WAV. Probar cancelación, archivo ausente, guardado fallido, reapertura y el caso de un deck ocupado.

## Integración en Mac

Las vistas nativas de JUCE se conectan al catálogo y al proyecto activo. Los dos HTML siguen siendo referencias de diseño independientes. Las decisiones de interacción se documentan en [Biblioteca](USO.md#ubicar-canciones-en-el-círculo-de-quintas) y [Compases](COMPASES.md#editar-notas-en-un-carril).

- La tonalidad del catálogo usa el análisis guardado. Las marcas A/B requieren que coincidan las generaciones de la pista y del motor. Se usa el mismo cálculo de tono efectivo que en Sugerencias.
- La base local de Compases pasa a la versión 7. Se añaden nombres por proyecto, referencia MIDI por toma y desplazamiento en semitonos por aparición. La migración deja los nombres como Carril 1 a 4, la referencia en 60 y el desplazamiento en cero. Los WAV no cambian. La copia de seguridad de la base anterior se conserva en el directorio privado del proyecto.
- La mezcla calcula la altura en el worker antes de entregar el audio. Se reaprovecha el procesamiento de duración y el filtrado del montaje. Se mantiene el reloj del proyecto, con un máximo de 32 s por toma y hasta 64 s de audio intermedio para una octava ascendente. Se procesa una aparición continua por vez. El caso sin transposición sigue la ruta original.
- La vista del piano edita las mismas apariciones que el montaje, con una nota por carril en cada paso. El material disponible limita la duración. Una referencia manual compartida permite etiquetar el sonido sin cambiar sus apariciones ni requerir detección de notas individuales.

## Revisión

Aplicar QA independiente al árbol exacto. Comprobar ventanas de 960, 1280 y 1920, Retina, foco, etiquetas y límites. Auditar el audio del piano en 44,1 y 48 kHz antes de entregar el render. Verificar en Mac primero. Windows, CI y la consola física conservan sus comprobaciones independientes.
