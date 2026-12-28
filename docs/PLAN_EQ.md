# Separación de las bandas de EQ

Kevin detecta graves residuales y demasiada interacción de MID con las demás bandas. Mantener los mandos y asignaciones actuales. Comprobar por separado el ecualizador de tres bandas y el filtro bipolar, en la ruta de pista antes de efectos, máster y preescucha. No cambiar el sampler que se suma después del procesamiento del deck.

Usar secciones de segundo orden sin lookahead, con separación de cuarto orden para las bandas, y un paso alto o bajo de segundo orden para Filter. Mantener el centro transparente, tres cortes en silencio y hasta 2× por banda. Suavizar cambios en 5 ms. Mantener el estado estéreo independiente, resetear en carga y seek, no asignar ni bloquear durante el render.

Medir respuesta al impulso sin salida de audio a 44,1 y 48 kHz. Con LOW al mínimo reducir 60 Hz al menos 24 dB y 100 Hz al menos 18 dB. Con MID al mínimo reducir 1 kHz al menos 18 dB y variar menos de 0,5 dB a 60 Hz y 8 kHz. Con HIGH al mínimo reducir 8 kHz al menos 18 dB. Con Filter +0,5 reducir 100 Hz al menos 20 dB y preservar 4 kHz dentro de 0,4 dB. Con −0,5 reducir 8 kHz al menos 24 dB y preservar 100 Hz dentro de 0,4 dB. Verificar canales, límites, transitorios, rendimiento y contraste independiente. La escucha y la consola física quedan pendientes.

## Cierre del filtro de canal

El centro conserva la señal. Hasta el 90 % de giro en cada sentido se mantiene el barrido anterior. En el último tramo, una curva suave reduce la salida del deck hasta cero exacto al llegar al extremo. La rampa de cinco milisegundos evita un escalón al cerrar o abrir. El cierre se aplica después de efectos y pads, antes de mezclar, medir, preescuchar y grabar. El transporte continúa. Los efectos independientes HPF y LPF conservan su control Wet/Dry.

Probar ambos extremos, la posición contigua, arranque cerrado, reapertura, pads en pausa, colas de efectos, aislamiento entre decks y captura del último paso MIDI. Medir el residuo con datos constantes y alternos en ambos canales a 44,1, 48 y 88,2 kHz con bloques de 128, 256 y 512 muestras.
