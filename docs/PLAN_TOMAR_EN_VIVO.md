# Tomar una selección durante la mezcla

Se usa el PCM del deck cargado, con la ganancia que se haya aplicado al cargar y antes de mezclar o añadir efectos. La toma fija el inicio en muestras al abrir. Los transportes, el pitch y el sampler siguen independientes. Cambiar de proyecto o reemplazar la pista invalida la selección.

- Vista sobre la onda inmutable, cursor vivo, inicio independiente y duración de 1 a 128 pasos al tempo del proyecto. La selección tiene que caber íntegra.
- El control copia únicamente el tramo pedido de la generación confirmada. Mantener el contrato antiguo de toma en pausa para los demás consumidores. Ningún trabajo nuevo en el callback. El worker guarda o prepara la prueba con PCM propio.
- Escucha voluntaria solo en PFL. Sin ruta se puede guardar. Si cambia la ruta o la pista, cancelar también una prueba pendiente. Respetar el montaje que ya esté sonando.
- Verificar controles en 960, 1280 y 1920, teclado, dos decks sonando, posición fija, salto, final exacto, reemplazo, Deshacer, reapertura y entrega al banco. Probar 44,1 y 48 kHz, valores no finitos, límite de 32 s y lectura concurrente con el render. Comparar transporte, máster, REC y PFL con datos de prueba no musicales.

## Estado del primer corte

[Maqueta interactiva](design/tomar-del-deck.html) para comprobar la selección con datos gráficos sin audio ni guardado.

Separa el inicio en muestras de la posición viva. El contrato de control y sus pruebas son independientes de la aprobación de la vista. La interfaz existente mantiene el requisito de pausa hasta integrar el selector. No se habilita ninguna preescucha automáticamente.

Los cambios de Engine.cpp y Session.cpp se limitan a sus funciones de copia y validación. Ambos archivos superaban 400 líneas antes de este corte. El acceso a las fuentes y sus reemplazos queda en las implementaciones privadas existentes para conservar un único propietario y evitar prestar punteros a los workers. La copia queda acotada al intervalo solicitado.
