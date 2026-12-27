# Salida guardada por usuario

Kevin pide recordar la Numark y los audífonos USB entre aperturas. Se mantienen el panel Salida, sus avisos y las acciones de confirmación existentes.

- Guardar únicamente tras aplicar correctamente una ruta o confirmar Desconectar. Conservar dispositivo, par, frecuencia y búfer solicitados, incluida la selección automática, y modo de preescucha (apagada, canales 3–4 o USB). No guardar transporte, activación PFL ni niveles.
- Preferencia local versionada y acotada en Settings, reemplazo atómico fuera del callback. Cancelar, cerrar, perder un dispositivo o fallar al abrir no cambia la última selección. Advertir si falla la escritura sin interrumpir la salida aplicada.
- Sin archivo rige el primer inicio existente. Con preferencia, validar antes de abrir cualquier salida. Si falta el máster o hay ambigüedad, formato incompatible o datos dañados, quedar sin salida. Si solo falta preescucha, conservar el máster válido sin enviar cue al público. Mantener la selección para el próximo inicio. Sin reproducción ni reconexión en caliente.
- Pruebas con backend simulado y almacenamiento temporal, incluyendo reinicio, orden distinto, Unicode, canales cambiados, mono, duplicados, error de apertura, escritura bloqueada, desconexión y datos inválidos. Verificar Debug, Release, análisis estático, cobertura, paquete limpio y QA independiente. Quedan para prueba física dos arranques con Numark y USB, pérdidas y reconexiones. Windows y CI requieren entornos propios.
