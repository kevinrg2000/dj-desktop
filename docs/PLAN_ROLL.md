# Roll y sugerencias de la biblioteca en Mac

Kevin aprobó el [diseño de las dos funciones](design/siguiente-cabina.md). La base es `00db568` en la rama de Compases. La sesión abierta, los archivos del usuario y el paquete SaltosCola se conservan.

## Motor y controles

En cada deck la pulsación selecciona un intervalo de 1/32 a 4 tiempos desde la posición al comienzo del bloque. Se usa el mapa de pulsos de esa carga o el tempo constante. Durante Roll avanza el transporte subyacente, en el sentido vigente y dentro de sus límites. La lectura audible repite un segmento del mismo deck sin cambiar el loop ni los cues. El retorno suavizado respeta la posición alcanzada, también si atraviesa el final del loop.

El inicio lleva generación, índice de pad y rejilla. La liberación tiene una vía reservada incluso con la cola llena. La propiedad de los mapas sigue el modelo de Beat Jump. El callback no asigna ni libera memoria dinámica. El snapshot confirma el índice activo a cabina y luces. Gana el último pad mantenido. Al soltarlo se recupera el anterior si es válido. Una acción accesible de una sola pulsación se limita a dos vueltas. Pausa, fin, sustitución, fallo de salida, pérdida de foco y desconexión cancelan la repetición y nunca dan Play.

## Biblioteca

La [consulta de tres alternativas](PLAN_TEMPO_SUGERENCIA.md) se realiza en el trabajador del catálogo. Repetir la misma acción recorre los resultados y vuelve al primero. Se comprueba que la vista, las cargas, el tempo y el tono de referencia sigan vigentes. Una nueva selección manual o una pista inaccesible invalida el recorrido. La fila conserva la identidad de su aparición al cambiar de página. La consulta no modifica el orden ni carga pistas.

## Comprobaciones

Comparar contra un segundo deck sin Roll, con cambios de duración, velocidad y dirección, extremos y ciclos de loop, ventana de lectura, orden de mandos, carga obsoleta y parada bajo saturación. Usar solo silencio y datos no musicales en memoria. Probar el selector, ratón, teclado, acción accesible y MIDI inyectado, pérdida de foco y capturas a tres tamaños y 2×. Comprobar la selección de cero a tres opciones, empates, filtros, cancelación y repetición de archivos en cola. Compilar Mac en Debug y Release, ejecutar CTest, formato, lint, cobertura, sanitizadores aplicables y mediciones sin salida física. QA revisa las huellas finales antes de subir a la rama. Mantener Windows y configuración física para el final.
