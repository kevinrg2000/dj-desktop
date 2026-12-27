# Vinilo, límites de loop y búsqueda con Shift

Kevin pidió corregir tres gestos de la cabina. Se mantienen los controles y el diseño. El plato conserva impulso firmado tras una suelta rápida en Scratch mientras sonaba. La velocidad vuelve a la de reproducción en una rampa breve controlada por el reloj de muestras, sin lanzar órdenes de seek por fotograma. Si se empezó en pausa, se conserva la pausa al soltar. No lanzar ante un toque quieto, un gesto de búsqueda con Shift, una tecla aislada, falta de foco, carga, cambio de modo, corte de salida o pausa explícita. No arrastrar la corrección de tono a velocidades negativas. El ajuste de borde sin Scratch conserva su respuesta suave.

Con loop activo, mantener la posición dentro de la región de origen [IN, OUT), también en pausa, durante reversa, al buscar por onda, CUE y al pedir ±5 s. Aplicar el desplazamiento módulo la longitud sin perder el sobrante. Salir explícitamente del loop o reemplazar la pista libera los límites. La búsqueda Shift usa distancia de giro con aceleración acotada, simétrica, sin depender del tamaño de paquetes, con reinicio al invertir o tras una pausa.

Verificar con vectores numéricos no musicales y silencio. Medir ambas direcciones, estabilidad de distancia por paso y ráfaga, parada y retorno al pitch, loop extremadamente corto y en EOF, Key Lock, dos decks, 44,1 y 48 kHz, 128, 256 y 512 frames. Probar secuencias de comandos del mismo bloque, pausa y desconexión. Revisión independiente sobre las fuentes finales. No se interviene la sesión de Kevin.

## Doble Load

Dos pulsaciones distintas en 600 ms de Load para el mismo deck reproduciendo y la misma pista seleccionada autorizan un reemplazo. Invalidar al cambiar de selección, fuente, deck, actividad o generación. El primer toque mantiene la protección. Preparar la pista antes del intercambio y dejarla en pausa. No permitir reemplazo por arrastre, por un botón mantenido, con el plato sujeto, una muestra activa o una orden pendiente. Comprobar con el navegador simulado, carga fallida y confirmación del motor.

Kevin aprobó también los botones de Biblioteca con el aviso «Pulsa Load otra vez para reemplazar». No combinar el primer toque en pantalla con el segundo en consola. Medir desde la llegada del mensaje MIDI, sin confirmar por notas repetidas o controles de pulsos sin liberación.

## Giro libre progresivo sobre PulsosFX

Kevin encuentra artificial la suelta en reversa. La revisión anterior limitaba la velocidad a ±4× y tras la última orden mantenía 75 ms y recuperaba el pitch en 480 ms. El modelo sigue usando los 12 ms por cuenta provisionales. No se cambian controles ni el gesto de búsqueda silenciosa mientras se toca. Se mantienen Shift, bend exterior, cancelación, loop y protección de pistas.

- Medir velocidad con tiempo MIDI, conservar desplazamiento y signo hasta 8×, comprimir progresivamente los extremos hacia 12× para que una ráfaga no lance el cabezal de forma arbitraria. Validar la misma cota de seguridad en el motor. Sin velocidad inventada cuando no hay intervalo.
- Seguir cambios de sentido y frenadas mientras llegan datos. Al dejar de recibirlos, recuperar el pitch por muestras sin meseta fija. El tiempo de retorno crece con la magnitud de la velocidad final, de 190 ms más 150 ms por múltiplo de velocidad, hasta 1,99 s. Un lanzamiento de 4,8× necesita 910 ms y el de 3,6× necesita 730 ms. Sustituir los antiguos plazos fijos de 600–660 ms y el rechazo de 5× por verificaciones del nuevo contrato, sin perder las garantías de retorno ni seguridad.
- En el inicio del archivo, frenar sin leer posiciones negativas ni saltar de golpe a velocidad normal. Evitar plegado espectral a alta velocidad con filtrado acotado. En loop no mezclar material externo. Preservar el reloj, pausa, inicio desde reposo, Key Lock y el otro deck. Sin reservas, espera ni trabajo de UI en render.
- Verificar duración, distancia, velocidad, cambios de dirección y liberación mediante secuencias MIDI simuladas y pruebas del motor. Medir señal constante, rechazo de frecuencias altas y tiempo de render offline a 44,1/48/88,2 kHz, 128/256/512 cuadros. Usar solo silencio y vectores numéricos no musicales. Validar por QA independiente sin interrumpir la sesión existente. La calibración física queda pendiente.

## Shift + CUE

La combinación borra el punto de transporte del deck cargado y devuelve la referencia al inicio. No desplaza el cabezal ni inicia la reproducción. Repetir sin punto es inocuo. Si ya se estaba escuchando temporalmente un CUE, su liberación conserva el retorno original. El botón Inicio permanece disponible para el salto directo. Probar ambos decks con MIDI simulado, pausa y reproducción, liberación de Shift primero y preservación de Hot Cues, loop, PFL y deck opuesto. Sin cambios de diseño ni de persistencia.

## Shift + − en el deck

Kevin pide invertir la reproducción desde el control de tempo. Separar la dirección del pitch y del lanzamiento de Scratch. Shift + − debe leer el PCM en sentido inverso en el deck en marcha, a su velocidad de transporte, sin saltos periódicos de posición ni arranque en pausa. Mantener el control ±8/16/50 % con acción propia, el bend normal de −4 % y Shift + + para Key. No se altera la disposición visual.

El motor debe cambiar de sentido al inicio del bloque, admitir la salida de reversa incluso con la cola de órdenes llena, suavizar la transición y rechazar la sincronización de fase en reversa. La pausa, CUE de retorno, cambio de pista o desconexión deben impedir una reversa residual. Acotar la lectura al loop, también para límites fraccionarios. Al alcanzar el principio fuera de loop, evitar repetir la primera muestra. Comprobar A y B, selección independiente del rango, recorrido MIDI y ratón, reloj y audio estéreo inverso a 44,1/48/88,2 kHz, bloques de 128/256/512, Key Lock, PFL, restablecimiento y liberación con FIFO llena. Solo vectores numéricos y silencio, sin interferir en la sesión.

Se adopta el gesto momentáneo. La pulsación de − determina si se invierte el sentido. Soltar Shift antes de − conserva la reversa, soltar − continúa desde la posición alcanzada. Al llegar al principio el deck permanece en cero hasta soltar, sin reproducir audio repetido. La cola de transporte conserva el último sentido solicitado por deck, sin reservar una entrada normal para liberar el botón. Key Lock invierte las lecturas y las comparaciones de grano en el mismo intervalo de muestras. El botón de rango usa una acción independiente y conserva el diseño anterior.

## Empuje temporal del botón + de Tempo

Al pulsar + sin Shift, el deck recibe un empuje inicial del 0,5 % del tempo original. Una curva suave y monótona lo lleva al límite de +10 % acordado con Kevin en 500 ms medidos con el reloj de controles. Alcanzado el límite, sostener el botón no acumula más cambio. El fader conserva su valor. Al soltar, vuelve al ajuste vigente con la rampa del motor. Se mantienen el tope global de velocidad y el efecto independiente del borde del plato. Shift + + conserva Key y Shift + − conserva la reversa.

Verificar con reloj inyectado ambos decks, tiempos irregulares, pulsación breve, nota repetida, liberaciones fuera de orden, desconexión, cambio de pista y pérdida de foco. Comprobar velocidad del motor con silencio, lectura de tempo y fader base, sin abrir la instancia del usuario.

## Scratch simultáneo en dos decks

Con dos pistas listas y Scratch activo, los contactos deben retener y proteger sus decks de forma independiente, incluso si llegan juntos. Aceptar giros opuestos, soltar en cualquier orden y mantener detenido el plato que siga tocado. Un deck inicialmente pausado no se pone en marcha. Activar Scratch mientras ya hay contacto debe usar ese contacto real sin inventar un toque por el movimiento del borde ni iniciar una pista al cambiar de modo. Desactivar Scratch, desconectar o recibir una cancelación explícita mantiene el veto de reanudación.

Probar en los canales 1 y 2 con notas de modo y contacto, CC de rueda y reloj inyectado. Distinguir los sucesos juntos de los separados por bloques. Verificar la ruta real del controlador solo si se dispone de observación autorizada de su entrada. No enviar mensajes a la consola ni cambiar la sesión abierta.
