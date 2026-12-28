# Máster de la consola y preescucha independiente en Mac

Kevin quiere mantener la música para el público por la Numark y preparar el otro deck mediante audífonos USB conectados al Mac. El selector del máster conserva el par, la frecuencia y el búfer. La preescucha permite desactivarla, usar el par 3–4 actual o elegir un par disponible de otro dispositivo. Solo la elección explícita activa una ruta. No cambiar la salida predeterminada ni el volumen del sistema. Sin entradas ni dispositivos agregados. El corte posterior de [salida guardada](PLAN_SALIDA_GUARDADA.md) recuerda la ruta confirmada.

## Contrato de audio

El dispositivo del máster es el único que ejecuta Engine::render. Para una segunda interfaz, los dos canales PFL se copian a una cola SPSC de capacidad fija. El segundo callback adapta la frecuencia con filtrado de banda limitada y una corrección acotada de la deriva del reloj. Mantener la misma fase en ambos canales. Los coeficientes y el almacenamiento se preparan fuera de los callbacks. En saturación o falta de datos, descartar y volver a precargar solamente el cue. Sin recuperar datos de la ruta anterior. Cerrar los dispositivos antes de liberar su memoria.

Activar, sustituir o desactivar la salida independiente sin modificar el máster debe conservar el transporte y la grabación. Los cambios del máster y del número de canales de su interfaz conservan la política de pausa y reanudación manual. Al perder los audífonos, informar sin pasar la señal privada al máster. Al perder el máster, silenciar ambas rutas y no reiniciar. No aceptar salida duplicada, ausente, mono o sin soporte para los dos canales. Se negocian la frecuencia y el búfer propios de los audífonos.

## Aceptación

Probar señal numérica estéreo, niveles, separación de máster, PFL y grabación, reloj único, conexión y desconexión simuladas, cambios en caliente, error al abrir y purga de datos antiguos. Probar conversiones 44,1 y 48 kHz, búferes de 128, 256 y 512, deriva, silencios, límites y concurrencia. Repetir pruebas de pares 1–2 y 3–4, teclado, tamaños de cabina y selección de salida. Ejecutar formato, lint, Debug, Release, sanitizers del núcleo, cobertura, reconstrucción y QA independiente. Reservar ajuste de latencia, escucha, desconexiones físicas y Windows para pruebas reales.

## Cabina aprobada

Kevin aprobó agrupar los mandos en las dos cubiertas. Mantener la posición de las ondas, mezclador, biblioteca y efectos. Situar el tempo en el exterior, el plato y el transporte juntos y los loops y pads hacia el mezclador. Mantener accesibles las acciones existentes y el recorrido de teclado. Comprobar 960×660, 1280×800 y 1920×1080. La [propuesta separada](design/decks-usb.html) usa dispositivos de ejemplo y no controla hardware. La versión JUCE conserva el diálogo de Salida.

## Extensión de preescucha por par independiente

Kevin necesita mantener el máster en el Mac y elegir la segunda pareja de una interfaz externa de cuatro salidas. El panel ofrecerá cada par estéreo completo, con el índice antes del nombre. Aplicar conserva el reloj, la grabación y el transporte del máster si solo cambia la preescucha. La app comprueba nombre, índice y máscara, usa los dos punteros compactos de JUCE y descarta audio pendiente al cambiar de par. Si el controlador devuelve otra máscara o desaparece el par, se desactiva esa preescucha sin redirigirla. La preferencia anterior identifica 1–2 y la nueva guarda el par y sus nombres. Sin inferir el conector por la marca.

Probar con backend simulado de cuatro canales, máster a 88,2 kHz y audífonos a 44,1 kHz, selección y refresco, cambio en vivo, rechazo de pares incompletos, pérdida de canales y restauración de ajustes. Verificar aislamiento de PFL con fader cerrado y continuidad de transporte. Queda pendiente escuchar el jack de la consola física.
