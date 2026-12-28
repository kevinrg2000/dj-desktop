# Rejilla, saltos y cola en Mac

Corte del [benchmark de mezcla](benchmark-mezcla.html) sobre 57c4da9. [Diseño de Pads y Orígenes](design/saltos-cola.md). Trabajo local offline. Windows y la consola física se prueban al final.

## Precisión de los tiempos

Auto Loop usará la distancia entre pulsos medidos de la misma carga para conservar la fracción de tiempo de entrada aunque cambie el tempo. Al cambiar el pad, dividir o duplicar se conserva IN. En reversa, la primera entrada queda antes del punto de activación. Fuera de la zona medida, con Tap o con una corrección del usuario, se usa el tempo fijo. La indicación del loop muestra la longitud realmente disponible en los extremos. Se conservan los intervalos manuales en segundos y el modo de recuperar el último loop.

Un mapa almacenado dañado debe volver al análisis automático. No se inventan marcas equidistantes ni se repiten análisis parciales legítimos. Se comprueban reapertura, revisión vigente, correcciones manuales y la segunda lectura después de reparar el registro.

## Saltos y preparación

Beat Jump opera en el motor sobre la posición al comenzar el bloque, no sobre el último dibujo. Las pulsaciones se acumulan y la liberación no repite. El salto conserva dirección y pausa. Dentro de un loop se calcula el resto de la distancia musical sin alterar IN ni OUT. Un cambio de carga invalida las órdenes anteriores. No se procesan órdenes sin BPM ni se asigna memoria en el callback.

La cola mantiene identidad propia, orden manual y apariciones repetidas. Se guardan referencias de biblioteca mediante una transacción. No se añaden carpetas ni pistas temporales automáticamente. Quitar una aparición no toca la biblioteca ni las listas. Abrir o restaurar la cola no inicia la reproducción.

## Pruebas

- Mapas acelerados y retardados, 44,1 y 48 kHz, fracciones, bordes, reversa, fin de archivo, pausa, repetición rápida, rejilla manual y degradación segura al tempo fijo.
- Migración desde la versión anterior, homónimos, búsquedas, ordenación, cambio de selección con menú abierto, identificadores obsoletos, duplicados, eliminación y reapertura.
- Dispositivos simulados, silencio y datos numéricos. Comprobar cabina a varios tamaños, teclado y MIDI inyectado. Ejecutar pruebas automatizadas, revisión independiente, firma y verificación de integridad en Mac.
