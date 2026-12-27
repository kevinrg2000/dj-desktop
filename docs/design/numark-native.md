# DJ Desktop · Cabina nativa para Mac

Traducción a JUCE de la [maqueta aprobada](mixtrack.html) y su [mapa de controles](mixtrack.md). Kevin adelantó ondas y controles en Mac. Este documento propone la distribución para la revisión nativa. La compatibilidad de cada función depende de su implementación y de las pruebas con el equipo.

## Geometría de referencia

Unidades lógicas del área cliente, sin contar la barra de título. Mantener una sola cabina, dos ondas alineadas arriba y tres columnas debajo. Interpolar por altura y reservar el resto para el cuerpo. Ancho del centro = 25 % de la ventana, limitado a 256–410. Repartir el resto entre A y B.

| Región | 960 × 660 | 1280 × 800 | 1920 × 1080 |
|---|---:|---:|---:|
| Cabecera | 48 | 56 | 64 |
| Detalle A + B | 2 × 54 | 2 × 72 | 2 × 105 |
| Franja FX | 48 | 56 | 64 |
| Cuerpo | 416 | 496 | 690 |
| Pie fijo | 40 | 48 | 52 |
| Anchos A / mezcla / B | 352 / 256 / 352 | 480 / 320 / 480 | 755 / 410 / 755 |
| Margen lateral interior de cada deck | 12 | 18 | 28 |

**Cabecera.** Identidad, dispositivo y par activos, selector Detalle de 4, 8, 16 o 32 s con 8 s iniciales, MIDI y Salida. En compacto recortar solo el nombre largo con elipsis y ofrecer la ruta íntegra en ayuda y nombre accesible. Conservar los valores efectivos de tasa y búfer en Salida.

**Detalle.** Reservar a ambos extremos de cada banda 132 / 164 / 190 unidades. A la izquierda van letra y tiempo transcurrido y restante. A la derecha, tempo y Tap cuando estén disponibles. Cabezal blanco de 2 unidades en el centro exacto de la ventana. Las dos bandas comparten escala temporal, cada pista conserva su posición. Dejar en blanco el espacio anterior al inicio o posterior al final. Dibujar los extremos reales de la señal y actualizar desde el snapshot. Sin análisis disponible, mostrar el estado y mantener el seek lineal si el transporte está listo.

**FX.** Palancas A y B en los extremos. En el centro, selección HPF, LPF, Flanger, Echo, Reverb o Phaser, división Beats y mezcla Wet/Dry. Distinguir selección del efecto y activación por canal. Mostrar estado apagado, fijo o momentáneo con texto. Liberar acciones momentáneas al perder foco o desconectarse.

**Deck.** Distribuir de arriba abajo en cuatro grupos. Título, estado y Cargar de 52 / 60 / 74 unidades de alto. Onda global de 44 / 52 / 70 con ventana visible, destino de arrastre y seek por teclado. Zona de gesto y transporte de 172 / 210 / 300 con jog a la izquierda y Shift, Scratch, Sync, pitch, bend, loop, Cue, Inicio y Play/Pausa a la derecha. En compacto limitar el jog a 104 de diámetro y separar Inicio en la fila de transporte. Modos y pads de 116 / 134 / 182 con cuatro columnas iguales, huecos de 4–8 y acciones inferiores estables. Reservar los 32 / 40 / 64 restantes para márgenes y separación. No perder la carga por arrastre ni la protección del deck activo.

**Mezcla.** Cinco filas de perillas por canal para Level, High, Mid, Low y Filter con rótulo común al centro y valor junto a cada perilla. Debajo, dos faders horizontales con letra y porcentaje, PFL solo con bus válido y crossfader con distancia al centro. Separar Cue de transporte, Hot Cue y PFL. Evitar botones sin acción o indicadores de nivel sin medición.

## Monitor MIDI y estados

Panel de 540 × 450 centrado, con retorno de foco al botón MIDI. Mostrar puerto, origen, último mensaje recibido, canal, tipo, número y valor sin inferir qué envía la consola. Para asignar, seleccionar destino y deck, activar **Aprender**, mover un control, revisar evento y conflicto, confirmar con **Asignar** o salir con **Cancelar**. Escuchar durante el aprendizaje sin disparar la orden. Si la integración aún es de lectura, limitar el panel a monitor. Al perder el puerto, invalidar la captura pendiente y mostrar **Sin conexión**. La salida de audio se elige aparte.

Pie fijo con prioridad para desconexión y errores recuperables. En estado normal mostrar origen, control y valor confirmado junto al diagnóstico. Diferenciar **Sin asignar** de una acción ya aplicada. No inventar posiciones de controles físicos, niveles LED, BPM ni estados de sincronía. Los nombres largos y mensajes deben poder consultarse completos.

## Estilo y verificación

Reutilizar los tokens de `CabinetStyle.h`. Fondo `#101214`, decks `#181b1e`, A `#76d6ff`, B `#ffae70`, texto `#f3f5f6`, secundario `#b1bbc3`, foco `#fff4a6` de 3 unidades. Fuente de sistema 14–16, títulos 17–20, números monoespaciados 13–15 y reloj 19 / 22 / 26. No depender solo del color. Evitar que el margen del foco reduzca la superficie visible de controles compactos.

Criterios manuales de Impeccable 4.13.20 en modo Operate. Comprobar capturas a los tres tamaños y Retina, con dos pistas, silencio, título largo, análisis pendiente y error. Recorrer Tab en ambos sentidos, flechas, arrastre, pausa, fin de pista y cambio de zoom sin alterar posición. Verificar estados de MIDI conectado, desconectado y asignación en conflicto con evidencia independiente. Las capturas no demuestran latencia, audio ni compatibilidad física.
