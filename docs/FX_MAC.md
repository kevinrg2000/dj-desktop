# Efectos de tiempo y plugins en Mac

## Objetivo y plan de prueba

1. Reverb debe responder a la duración elegida, conservar el ataque y ofrecer una cola más audible. Echo debe mantener la señal hasta que llegue la primera repetición, cambiar de tiempo sin leer huecos y apagarse sin cortar las repeticiones. Ambos deben dejar caer la cola al cerrar fader o crossfader, sin enviar sonidos nuevos del canal cerrado. Comparar impulso, potencia, continuidad, silencio y preescucha independiente con la versión anterior.
2. Cargar manualmente un efecto estéreo de confianza, Audio Unit instalado o VST3 local. Un proceso auxiliar recibe solo el deck elegido tras sus faders, con retorno paralelo antes del volumen del máster y REC. La señal directa no espera al efecto. El auxiliar no constituye un entorno de seguridad para código desconocido.
3. Verificar con un Audio Unit de Apple y un VST3 de prueba local, sin instalar plugins. Comprobar bypass, interrupciones, reinicio, envíos privados, plazos del retorno, saturación y muestras inválidas. Auditar por separado audio y regresiones en Mac sin reproducción audible ni intervención en una sesión abierta.
