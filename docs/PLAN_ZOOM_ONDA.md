# Escala de las ondas superiores

Kevin aprobó ajustar por separado el tiempo visible y la altura de la señal en los dos decks. Mantener el espacio y el acceso por teclado del selector de la cabecera. Mostrar el valor combinado y ofrecer dos grupos, Tiempo visible (1, 2, 4, 8, 16 y 32 segundos) y Altura de la onda (50, 75, 100, 150 y 200 %). Valores iniciales de 8 s y 100 %. Menos segundos separan los golpes en pantalla. El porcentaje afecta solo al dibujo, incluso en pausa. Conservar los dos ajustes al cambiar uno y durante la carga de una pista. No añadir ajustes de audio ni persistencia.

El cabezal permanece fijo. El arrastre y las marcas conservan la escala temporal. Mostrar fracciones de segundo en las ventanas más cortas. En cada canal limitar la señal ampliada a su propia banda. La miniatura muestra siempre la pista completa y señala la ventana elegida. Mantener el caché existente de extremos por 64 muestras y su coste de memoria. El zoom fino puede ensanchar un ataque hasta un bloque de 64 muestras a cada lado. Evitar inventar detalles al ampliar.

## Aceptación

Comprobar con pulsos numéricos aislados, sin reproducir ni crear material musical. A igual posición, dos eventos separados medio segundo deben quedar ocho veces más separados en 4 s que en 32 s, con tolerancia de un bloque y un píxel por extremo. Verificar crecimiento vertical sin mover eventos, cabezal ni marcas, saturación en los límites de cada canal, mono y estéreo, dibujo en pausa, esquinas de pista, los seis tiempos y las cinco alturas. Probar selección por teclado, arrastre y cambio durante un gesto, continuidad del transporte, 960, 1280 y 1920. Revisar formato, lint, compilación, tests, cobertura, paquete y QA independiente. No tocar el dispositivo ni la instancia en uso.
