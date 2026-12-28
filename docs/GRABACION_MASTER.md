# Grabación continua del máster en Mac

La grabación guarda la salida estéreo digital del máster en WAV. No incluye la preescucha PFL, el micrófono ni el audio de otras aplicaciones. Compases sigue disponible para tomas cortas y montaje. Consulta el [plan aprobado](PLAN_GRABACION_MASTER.md) y el [estado de verificación](../CHECKPOINT.md).

## Grabar

1. Conecta una salida compatible a 44,1 o 48 kHz. En la cabina, abre **Grabación** y elige explícitamente una carpeta local con permisos de escritura. El volumen debe aceptar enlaces duros. Si la app rechaza un disco externo, prueba una carpeta local del Mac.
2. Comprueba el destino y pulsa **Iniciar grabación**. La app necesita espacio libre para al menos 60 segundos de WAV y su cabecera al iniciar. Puedes grabar incluso durante los silencios de la mezcla.
3. Mezcla con normalidad. El estado y la duración indican el avance. Usa **Plegar** para volver a la cabina. Abre el contador **REC** y pulsa **Detener y guardar** cuando termines y espera la confirmación de guardado. Los decks conservan su estado de reproducción.
4. Revisa los archivos indicados por la aplicación. El formato es WAV estéreo de 32 bits flotantes a la frecuencia de la salida. Una sesión larga se divide en partes numeradas antes del límite de 2 GiB por archivo.

## Interrupciones y recuperación

Si se desconecta la salida, se llena la cola o falla la escritura, la grabación puede detenerse. Revisa el estado y el espacio disponible antes de iniciar otra. La mezcla no se reanuda automáticamente al reconectar.

Conserva juntos los archivos temporales y el registro de recuperación de la parte interrumpida. En **Grabación**, vuelve a elegir la carpeta y usa **Revisar recuperación**. Revisa la parte detectada y confirma la copia. La aplicación verifica el registro y copia únicamente el prefijo confirmado a un archivo nuevo llamado `Recuperada-<id>-NNNN.wav` en la misma carpeta. Debe haber espacio para la copia completa. Si el nombre ya existe, la recuperación no crea otra copia. Las partes ya guardadas y el original se conservan. Es posible perder las muestras posteriores al último punto confirmado.

Los WAV y sus rutas son datos locales privados. Guárdalos fuera del repositorio y de los paquetes de código. La grabación no se importa automáticamente en la biblioteca.

## Alcance y comprobaciones

La aplicación de Mac se instala por separado en `build/package/Master/DJ Desktop.app`. Conserva la entrega anterior de Compases en `build/package/Compases`. Consulta [Compases](COMPASES.md) para su banco y editor. La recuperación depende de que el registro y los datos confirmados sigan íntegros. Windows y las pruebas físicas con la Numark siguen pendientes. Consulta [CHECKPOINT](../CHECKPOINT.md) para los resultados y limitaciones reales.
