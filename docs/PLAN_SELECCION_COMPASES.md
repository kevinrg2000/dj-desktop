# Edición de grupos en Compases

Kevin solicita borrar tomas del Banco y seleccionar varias tomas y fragmentos para trasladarlos sin alterar su separación. [Propuesta de interacción](design/seleccion-compases.md). Base de trabajo `0cfea20` en Mac.

## Guardado e historial

Una operación se valida completa sobre una copia del proyecto. Trasladar el grupo aplica un desplazamiento común de ticks y carriles a sus miembros, nunca un redondeo individual. Se puede ocupar la posición anterior de otra pieza que también se mueve. Una colisión con material externo o un límite inválido cancela el lote. Conservar orden, recortes, niveles, huecos y referencias de audio. Insertar tomas desde el Banco usa el orden de la lista y sus duraciones reales.

Quitar apariciones de un patrón conserva sus tomas en el Banco. Borrar tomas comprueba todos los patrones, incluso los que no suenan en la secuencia. Por defecto, si hay algún uso, rechazar el lote completo. Una eliminación no modifica archivos originales ni elimina WAV. Reasignar los índices de las tomas restantes y mantener sus ondas por identificador. El trabajador guarda una única transacción. Solo al confirmar se publica el resultado con una entrada de Deshacer. Una captura posterior debe sobrevivir a Deshacer y Rehacer. El reproductor de preescucha no debe seguir leyendo una toma retirada.

## Aceptación

Verificar traslados horizontales y verticales en uno y varios carriles, colisiones, cruces de compás, índices inválidos o repetidos y entradas extremas. Borrar tomas intercaladas con otras en uso y comprobar la identidad al reabrir. Probar fallo de guardado, proyecto sin ondas, límites, ramas del historial y cancelación. Usar silencio y datos de prueba. El foco, las teclas, el marco de selección y la confirmación requieren validar el diseño antes de editar la interfaz de Compases. La revisión del motor de edición es independiente de la validación de estos gestos.

## Gestos y duración aprobados

La selección es el gesto por defecto. ⌘ + arrastre duplica un grupo desde un clip o pinta desde una celda libre. ⌥ + arrastre borra por trazo. Un clic modificado sin desplazamiento nunca pinta ni borra. Verificar con ratón, selección por marco y rango, teclado, pérdida de foco y cancelación.

Tomar de A/B permite 32 y 64 pasos, además de cualquier entero de 1 a 128. Dieciséis pasos equivalen a un compás. Conservar los cinco tamaños de percusión. Un único cálculo de cuadros a la frecuencia original y al tempo del proyecto determina la duración de preescucha y guardado. Límite de 32 segundos a 60 BPM. Rechazar pistas cortas o protegidas, cambios de posición del deck y sustituciones de la pista cargada. Comprobar ambos decks, errores de escritura y lectura del almacén de Compases v4 tras migrar v1, v2 y v3 con respaldo transaccional y referencias íntegras.

## Play y envío al Sampler

Play de patrón o secuencia repite el intervalo elegido sin tocar los decks. La ruta privada inicial requiere preescucha configurada. La selección explícita del máster se oye en público y queda fuera de REC y de la captura. Cambiar de destino o perder la ruta debe cancelar el arranque pendiente, el bucle y su cola sin desviar señal. Probar cambio de salida, actualización de una vuelta y desconexión, con y sin PFL. Verificar también los contadores de audio y los dos canales de REC.

Kevin pide conservar la asignación de Sampler tras cerrar. El envío copia la mezcla del rango a un pad local independiente de las pistas de A y B. Verificar que no reproduce al cargar ni al reabrir, pide confirmación de reemplazo, respeta la pulsación y liberación y permite quitar con Shift. Ante errores conservar la muestra anterior. Probar almacenamiento privado, ambos decks, pistas vacías, cambio de canción, reapertura y borrado.
