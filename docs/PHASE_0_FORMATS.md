# Fase 0 · Carga de los formatos de Kevin

Kevin aprobó el 24 de diciembre ampliar el importador local a MP3, M4A y WAV de 32 bits. La carpeta elegida incluye MP3, M4A con AAC y WAV estéreo Float32. Se mantiene la selección explícita de un archivo por deck, sin explorar en segundo plano, crear copias, convertir la biblioteca en disco ni enviar medios a otros servicios.

## FLAC y etiquetas incrustadas

En Mac, el lector FLAC comprueba el número de muestras declarado en STREAMINFO y exige que la decodificación entregue esa longitud. Rechaza la duración desconocida y los enlaces simbólicos finales. Se han probado 16 y 24 bits con silencio. Windows usa Media Foundation y requiere verificación nativa. El [preanálisis](PLAN_PREANALISIS.md) admite campos ID3v2 y comentarios Vorbis compatibles en MP3, WAV y FLAC. M4A conserva su análisis local. El lector limita el tamaño de las etiquetas y salta las carátulas. No importa bases ni archivos auxiliares de otras aplicaciones.

## Contrato

- WAV RIFF PCM de 16 y 24 bits, PCM de 32 bits y IEEE Float32 mediante el lector acotado existente. Para MP3 y M4A sin DRM usar los decodificadores nativos disponibles, AudioToolbox en macOS y Media Foundation en Windows. Ningún instalador, plugin ni licencia adicional. No habilitar red o resolución de URL remota.
- El worker de cada deck recibe la ruta del selector o arrastre. Misma generación, cancelación y protección de reemplazo que WAV. Mono y estéreo a 44,1 o 48 kHz y, para MP3 en macOS, también a 32 kHz. El límite es de 24 millones de frames decodificados. No basar el éxito solo en la duración declarada. Rechazar decodificación truncada, flujo vacío o inválido y datos no finitos. Ningún trabajo de decodificación ni acceso al sistema en el hilo de audio.
- La cabina muestra la tasa de trabajo del PCM. Para los MP3 de 32 kHz, AudioToolbox convierte a 48 kHz en memoria. La duración, los puntos de entrada y las rejillas usan esa misma base de tiempo. No se modifica el archivo.
- Informar formato real y frecuencia sin presentar la profundidad del búfer como una propiedad de un archivo comprimido. El contenido protegido o incompatible debe fallar sin sugerir eliminar protecciones.
- No se modifican la mezcla, el transporte, los dispositivos de salida ni los gates del roadmap. La propuesta separada de controles y formas de onda pertenece a los cortes siguientes.

## Integridad al final del archivo

Las pruebas de silencio detectaron que AudioToolbox puede omitir una última trama MP3 incompleta sin avisar. Antes de decodificar se recorren tramas MPEG-1 Layer III alineadas a 32, 44,1 o 48 kHz, con límite de trabajo y cancelación. Se admite bitrate variable, padding y tags ID3v2 iniciales. Con cabecera completa de una trama posterior a otra válida, un contenido más corto que el declarado genera un error. El lector nativo resuelve los diseños desconocidos. No se garantiza detectar cortes justo entre tramas sin duración fiable, ni daños que no comunique el sistema. La validación comprueba los errores notificados, las tablas de frames válidos de macOS cuando existen, la finitud de las muestras y los límites de tamaño.

## Criterios de aceptación

Validar archivos originales de Kevin en un proceso aislado sin abrir dispositivos ni reproducir, publicar nombres, rutas o audio. Registrar formato, canales, tasa y cantidad de frames. Probar carga concurrente, cancelación, archivo inválido o ausente, silencio Float32, límites, no finitos y regresión de los casos previos. Verificar el selector y la cabina con pruebas automatizadas y silencio. Repetir Debug, Release, sanitizadores del núcleo, cobertura, lint, paquete, instalación limpia y QA del nuevo diff. Dejar Windows y la escucha física como pendientes si no se dispone del equipo y permiso para cada prueba.
