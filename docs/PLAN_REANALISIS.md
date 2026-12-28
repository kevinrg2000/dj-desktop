# Segunda pasada de tempo y tonalidad

Kevin pide completar BPM y tono y repetir el cálculo de los valores ausentes. Se conservan los resultados anteriores cuando hay datos válidos y se mantiene la prioridad de la rejilla manual. El analizador adicional solo se usa cuando falta una estimación. Contrastar la periodicidad en varias escalas y secciones. Comparar perfiles de altura con más ventanas activas. Un tempo sin fase no crea una rejilla ni un acento. No asignar valores por defecto a silencio, ruido o material sin evidencia suficiente. Procesar fuera del callback y respetar la cancelación.

## Biblioteca

La versión 2 reconoce los resultados v1 por pista. Al abrir, reutiliza completas y actualiza las incompletas una sola vez. La acción de análisis pendiente en Acciones vuelve a evaluar las pistas disponibles sin análisis, sin tempo efectivo o sin tonalidad aunque exista un registro v2. No tocar las versiones futuras, los originales, el sonido de los decks cargados ni el orden manual de listas. Mantener el dato previo hasta confirmar la nueva escritura y no perderlo por error o cancelación. Las ondas se generan al cargar.

## Verificación

Comparar 57 pistas autorizadas en memoria, sin reproducir, guardar nombres ni exportar audio. Informar recuperación de datos frente a v1 sin confundirla con precisión musical. Medir con observaciones numéricas de control, pruebas negativas, silencio, cancelación, migración de datos, caché, fallo parcial, archivo cambiado, consultas concurrentes, reapertura y ruta del menú. Conservar la sesión y el paquete Preparación. Verificar Mac, sanitizadores, cobertura, QA, paquete limpio y kit de fuentes para Windows. Quedan fuera la calibración física y la validación de Windows.

## Acción aprobada por Kevin

En el menú de la biblioteca, **Reanalizar pistas sin BPM o tono**. Al terminar debe mostrar el número de pistas que siguen sin BPM o tono y distinguir los errores de archivo. El resultado debe llegar incluso cuando el trabajo acaba entre dos actualizaciones de la interfaz. Probar en la cabina simulada con archivos silenciosos, reintentos consecutivos y archivos desconectados, sin tocar los decks.
