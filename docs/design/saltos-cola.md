# Saltos por tiempos y cola de preparación

Propuesta de diseño para Mac. Requiere aprobación antes de modificar la interfaz. Se conserva la disposición de la cabina y la biblioteca. Se aplicó la guía local Impeccable en modo Operate mediante lectura directa. La instalación incluye `SKILL.md` y `reference/operate.md`, pero carece del lanzador de contexto y de `shape.md`. No se ejecutó una auditoría de JUCE.

## Saltar en el deck

En el selector de Pads de cada deck, añadir **Beat Jump** después de Sampler. Cada columna representa una distancia en tiempos. Los cuatro modos anteriores, Shift y Atajos conservan sus posiciones.

| Fila de pads | 1 tiempo | 2 tiempos | 4 tiempos | 8 tiempos |
|---|---:|---:|---:|---:|
| Superior | −1 | −2 | −4 | −8 |
| Inferior | +1 | +2 | +4 | +8 |

Una pulsación desplaza la posición una vez. Conserva la fracción de tiempo, el sentido de marcha y la pausa. Dentro de un loop, el salto vuelve por el otro extremo sin mover sus límites. Fuera de un loop, el salto queda limitado por la pista. El pad se ilumina solo al pulsarlo. Si el salto equivale a una vuelta completa del loop, la posición permanece igual.

Reutilizar `DeckPads`, sus botones y la separación de 4 puntos. Mostrar signo y número en cada pad. Para teclado y lector de pantalla, «Deck A · Retroceder 4 tiempos» y «Deck B · Avanzar 1 tiempo». Espacio o Intro ejecutan un salto por pulsación. Sin pista, durante la carga o sin BPM válido, los pads quedan deshabilitados. Explicar «Falta el BPM. Usa Rejilla o Tap» cuando corresponda. Mantener visible el verde de Loop activo.

## Preparar la siguiente canción

En Orígenes, situar **A continuación** entre Favoritas y Por revisar. Mostrar a la derecha el número de apariciones, incluido el cero. Conservar la tabla, la búsqueda, la navegación y los botones Cargar A/B. El orden inicial es el de incorporación. Solo una acción explícita del usuario carga o quita una pista. La cola se recupera al abrir y ninguna pista se reproduce automáticamente.

- En una pista guardada, clic derecho o el botón de acciones de pista abre el mismo menú. Conservar **Reanalizar esta pista** en primer lugar. Debajo, **Añadir a continuación** agrega al final sin cambiar el origen, el foco ni la lista original. Confirmar en el pie «Añadida a la cola · posición 3». Cada incorporación tiene su propia posición.
- En el lote temporal, indicar «Guarda la pista en Biblioteca para añadirla a la cola». No guardar automáticamente. Bloquear altas de archivos protegidos o inaccesibles. Si una referencia ya en la cola deja de estar disponible, permitir quitarla.
- Dentro de la cola, **Quitar de la cola** actúa solo sobre la aparición enfocada. Mantener el foco en la siguiente, o en la anterior si era la última. Las flechas de subir y bajar reutilizan el orden manual de listas. Con filtros, búsqueda u orden por columna, se deshabilitan igual que en una lista. La cola tiene identidad propia, aunque una lista manual tenga el mismo nombre. Ocultar las acciones de renombrar y eliminar la cola.
- Vacía, mostrar «Cola vacía. En Biblioteca, elige una pista y pulsa Añadir a continuación». Durante la operación bloquear envíos duplicados, actualizar el contador tras el guardado y conservar la selección si falla. Avisar en el pie «No se pudo guardar la cola. Vuelve a intentarlo». Si se cambió de pista con el menú abierto, cancelar la acción.

## Comprobación visual en JUCE

Usar `CabinetStyle` con `kPanel`, `kText`, `kSecondary`, `kDeckA`, `kDeckB`, `kLoopActive`, `kFocus` y `kDanger`. El signo, el título y el texto de estado aportan la información sin depender del color. Respetar escala nativa, tipografía de Orígenes de 12–13 puntos y contador numérico de 12. Comprobar a 1280 × 800 y 1920 × 1080, 1× y Retina, con foco visible, sin abreviar «Beat Jump» ni «A continuación», sin perder el contador ni estrechar la zona de transporte. En compacto, verificar también el acceso desde teclado al menú y las dos filas de pads.
