# Onda de la pista completa

En mezclas con picos frecuentes, la miniatura de ambos decks debe permitir distinguir pausas, subidas y secciones de distinta energía. Mantener una silueta centrada de energía media de los canales, picos discretos detrás y espacio vertical libre. Conservar las marcas de compás, Hot Cues, loop, cursor, ventana, navegación y colores del deck. La onda ampliada mantiene su zoom propio. No cambiar la señal ni el análisis musical persistido.

Obtener energía en la preparación de la onda, fuera del callback, incluso con análisis musical cacheado. Acotar memoria y coste por columna y conservar caché visual. Medir con datos de control no musicales a 44,1 y 48 kHz, silencios, mono, canales opuestos, mismo pico con distintas energías, rangos vacíos, bin final parcial, cancelación y miniaturas estrechas. Comparar renders nativos antes y después sin material personal.

## Marcas al pie de ambos decks

Kevin aprobó sustituir las líneas verticales de la miniatura por marcas de un punto de ancho en el margen inferior. Cada compás confirmado se representa en gris secundario y cada división provisional en el color del deck. Altura máxima de dos puntos, o uno si solo hay BPM. Se conserva la agrupación con menos de tres puntos entre compases, la posición de la rejilla y la prioridad de cursor, ventana, cues y loops. El detalle superior y el audio siguen igual.

Comparar imágenes nativas con y sin rejilla en A y B, a 320 y 650 puntos de ancho y escalas 1× y 2×. El dibujo por encima de las marcas debe ser idéntico. Verificar la posición de las divisiones con ancla desplazada y las guías provisionales, además de la regresión de las ondas superiores.
