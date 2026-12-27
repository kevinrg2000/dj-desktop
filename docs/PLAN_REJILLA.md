# Plan de rejilla de beats y primer tiempo en Mac

[Maqueta independiente](design/beatgrid.html) · [Tempo y Sync actuales](PLAN_TEMPO.md) · [Cabina instalada](USO.md)

La revisión de tempo actual mejora el cálculo de BPM y corrige Tap y Sync. Para mostrar los tiempos del compás en las dos ondas falta ubicar el primer tiempo. La longitud de un beat por sí sola no indica dónde empieza el compás. Kevin aprobó la propuesta visual para la implementación en Mac. Consulta [la guía de uso](REJILLA.md) y CHECKPOINT para el estado de verificación. La maqueta usa ejemplos ilustrativos y no modifica audio ni la biblioteca.

## Flujo

1. Seleccionar A o B y abrir la edición de rejilla en la onda. Mantener accesibles las ondas de ambos decks, el cabezal de reproducción, la salida y el estado de grabación. Si el deck no tiene una carga confirmada, desactivar la edición.
2. Partir del tempo conocido o estimado cuando esté disponible. Permitir introducir entre 30 y 300 BPM con dos decimales. Si no hay primer tiempo, señalarlo y no dibujar una rejilla arbitraria.
3. Marcar la posición actual como primer tiempo del compás en 4/4. La marca se obtiene de la posición de la pista confirmada por el motor. Mostrar las fronteras de beat y destacar el inicio de cada compás. La previsualización conserva la posición y el transporte.
4. Aplicar los cambios o descartarlos. Restablecer elimina la corrección y vuelve a la estimación original. En una pista de biblioteca, guardar la corrección por revisión del archivo. En una pista temporal o en un montaje enviado desde Compases, mantenerla solo hasta reemplazar la pista.
5. Conservar el comportamiento de Sync como ajuste puntual del tempo. La sincronización de fase y el movimiento automático del cabezal quedan fuera de esta propuesta.

## Contrato y orden de implementación

- Guardar BPM en centésimas y el primer tiempo opcional en frames de origen. Calcular cada marca desde esa referencia. Para el beat relativo entero n, redondear una sola vez el desplazamiento n × 6000 × frecuencia de origen / BPM en centésimas. Admitir n negativos. Dibujar solo marcas dentro de la pista y de la ventana de zoom. El pitch cambia la velocidad de paso por las marcas y conserva sus posiciones de origen.
- Generar las marcas fuera del callback, reutilizando la geometría de WaveDrawing y la misma ventana por deck. Evitar solapar la escala de segundos, los cues y el cabezal. Mantener navegación por teclado, foco, textos accesibles y diferenciación por forma y longitud además del color.
- Para las pistas catalogadas, proponer migración transaccional v4 a v5 y escritura mediante CatalogWorker. Verificar identidad, revisión, tamaño, fecha y tasa. Una respuesta tardía nunca cambia una pista distinta. Ante error de escritura, comunicarlo y conservar la edición para reintento. No escribir en el archivo de audio.
- Al cambiar de pista, invalidar el borrador de esa generación. Si se modifica una pista presente en ambos decks, proteger las ediciones sin guardar del otro deck. La restauración de sesión conserva la pausa. El análisis automático posterior no reemplaza una corrección manual.

## Aceptación

- Comprobar la aritmética de 44,1 y 48 kHz, primer tiempo al inicio, al final y entre muestras de beats fraccionarios, zoom de 4, 8, 16 y 32 segundos. Tolerancia máxima de media muestra respecto de la marca matemática, sin deriva acumulativa.
- Probar cargas simultáneas, cambio de archivo, cancelación, revisión obsoleta, reapertura y reversión de migración, rutas Unicode y disco lleno. Usar silencio, contadores y datos numéricos.
- Validar la interacción en los dos decks a 960, 1280 y 1920 px. Comparar capturas y repetir pruebas de zoom, seek, cues, loops, Compases, grabación continua y biblioteca. QA independiente revisará el diff exacto y las pruebas del paquete. Windows y Numark física quedan pendientes.

## Verificación de la propuesta separada

- [Vista compacta](../build/grid-preview/ui/960.png), [cabina de referencia](../build/grid-preview/ui/1280.png), [pantalla amplia](../build/grid-preview/ui/1920.png) y [deck temporal sin primer tiempo](../build/grid-preview/ui/temporal.png). WebKit pasó [37 comprobaciones por tamaño](../build/grid-preview/check.log) sobre la maqueta local, sin audio.
- [Aritmética de la rejilla](../build/grid-preview/marks.py) con [36.624 marcas en 1.600 ventanas](../build/grid-preview/marks.log). El error máximo fue de 0,499875 frames de origen.
- [Prueba aislada de migración](../build/grid-preview/schema.cpp) con [SQLite 3.55.0](../build/grid-preview/schema.log) y una biblioteca sintética. Conservó lista y posición, rechazó límites inválidos, revirtió una migración fallida, soportó reapertura y detectó cambio de revisión y escritor concurrente. Los datos de prueba se eliminaron. Este ensayo fue independiente de la migración de la biblioteca de la app.
