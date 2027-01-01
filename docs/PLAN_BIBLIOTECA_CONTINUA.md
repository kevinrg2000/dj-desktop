# Biblioteca continua

Kevin necesita ver todas las canciones antes de decidir cuándo vaciar el catálogo para reimportar. El catálogo guardado tiene el total correcto, pero la interfaz corta la tabla cada 100 filas. Kevin se reserva la acción de vaciar desde la aplicación. El cambio de navegación no debe modificar la biblioteca. Cualquier vaciado requiere una acción separada y una copia privada verificada.

## Diseño de Designer aprobado por Kevin

En cabina y en la vista ampliada, usar la misma tabla con desplazamiento continuo y el total filtrado. Retirar los botones de página. Rueda, barra de desplazamiento, teclas y Browse deben atravesar las filas 100 y 101 sin cambiar de origen. Desplazarse no dispara Load. Conservar la selección por identidad de aparición al ordenar, filtrar y actualizar. Mantener las carpetas temporales y su retorno.

## Implementación y verificación

- Activar un modo explícito de consulta continua para la tabla persistente. Mantener el contrato de consultas paginadas internas, las sugerencias cancelables y la vista previa de carpetas. Una lectura coherente en el worker, sin consultas ni decodificación en el hilo de audio. Evitar búsquedas cuadráticas por fila en el progreso de análisis.
- Usar índices de tabla globales y conservar la identidad de cada aparición repetida en listas, cola e historial. Proteger Load durante cambios pendientes. Respetar búsquedas, Quinta, filtros, cambios de orden y drag.
- Probar silencio y catálogos sintéticos vacíos, menores y mayores de 100, 986 y 10 000 filas. Verificar los extremos y saltos, mover y borrar apariciones repetidas, sugerencias, restauración, capturas en ambas vistas, compilación, formato, lint, cobertura y revisión independiente.
