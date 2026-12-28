# Preparación de transiciones en Mac

Partimos de a3c5e27 y del [diseño aprobado](design/siguiente-preparacion.md). Estos cambios ayudan a preparar una transición manual. El reloj, el procesamiento del audio de salida y el transporte mantienen sus contratos.

1. Calcular fuera del callback una envolvente de tres bandas por canal en la preparación de cada forma de onda, incluso con BPM en caché. Usar sumas de potencias y limitar memoria. Tanto el detalle como el resumen consultan la misma ventana de muestras. El selector global conserva el modo de color y la visibilidad de memorias, sin cambiar zoom o canales.
2. Guardar entrada y salida de forma atómica con una máscara independiente de Hot Cues y loops. Validar duración, orden e identidad al abrir y aplicar. Actualizar ambos decks tras confirmación del worker. Migrar marcas a v4 con respaldo y comprobar exportación desde v3 y v4. El clic secundario y Mayús + F10 nunca solicitan seek.
3. Mostrar memorias inactivas con corchetes, sin cubrir pulsos, cues ni el loop activo. Unir duplicados y ofrecer información de posición y nombre. Ocultar memorias respeta el loop activo y las referencias manuales.
4. Medir actividad rítmica relativa a la propia pista con datos previos a ganancia y EQ. Dejar el valor ausente ante silencio o información insuficiente. Guardarlo en el esquema 12 del catálogo manteniendo análisis v9. No invalidar mediciones antiguas. Si en el grupo empatado falta algún dato, conservar el orden anterior. No cargar ni reproducir por una sugerencia.

## Verificación

- Datos sintéticos de control sin música. Separación de las bandas, suma estéreo en contrafase, cambio de nivel, pausas externas, silencio, límites, cancelación y lectura con caché.
- SQLite temporal, migración, copia y reapertura, borrado parcial, pista sustituida y coincidencia de ambos decks. Comparar tres resultados incluso ante una cuarta candidata y datos incompletos. Verificar que el operador conserva el control del transporte.
- JUCE con salida simulada, escalado y tamaños de la propuesta. Probar teclado, menús, geometría y coincidencia de memorias. Validar cortes con QA y auditoría de audio independientes sobre el mismo manifiesto. Revisar formato, lint dirigido, Debug y Release, sanitizadores, cobertura y reproducibilidad de paquetes. Reservar el hardware y Windows para el final.
