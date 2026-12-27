# Cabina con biblioteca visible y edición de Compases

[Propuesta interactiva](design/cabina-dj.html) · [Diseño y medidas](design/cabina-dj.md) · [Cabina nativa anterior](../build/grid/final/ui/cabina-local.png) · [Montaje actual](../build/grid/final/gesture/clip-screens/compas-5.png)

La propuesta conserva los gestos habituales de dos decks y dedica un espacio a editar el montaje. La aprobación de la rejilla corresponde a la versión Rejilla. Kevin aprobó la redistribución de Cabina y Compases para su implementación local en Mac.

## Lo que debe conservarse

- Una sola sesión de audio. Mantener generación, posición, velocidad, cue, loop, pitch, Tap, Sync, ganancia, PFL, FX, estado de grabación y asignaciones MIDI al cambiar la disposición o volver de Compases.
- El motor conserva el reloj y la posición. Mostrar el estado real de la carga y del dispositivo. La primera carga queda lista y la restauración y los montajes quedan en pausa. No usar tiempos o valores de la maqueta para inicializar pistas.
- Compases conserva dos carriles, ocho compases y un banco de tomas. El recorte se mueve como referencia. Conservar su desplazamiento de origen y longitud. El proyecto, la corrección por pista y la grabación del máster siguen siendo independientes.
- Conservar la gestión completa de carpetas, listas, favoritos, pistas por revisar y sesión. Mantener la selección y el foco entre vistas. No pedir al usuario duplicar su biblioteca ni cambiar la salida del sistema.

## Orden propuesto para la implementación en JUCE

1. **Biblioteca inferior.** Separar la vista acoplada de la ampliación explícita en Cabin y TrackBrowser, con el mismo modelo y el mismo historial. Mantener búsqueda y selección al cambiar de vista. Medir al menos 4, 5 y 8 filas completas a 960 × 660, 1280 × 800 y 1920 × 1080. Buscar desde Compases con Cmd/Ctrl + F o Browse sin abandonar una captura.
2. **Cabina.** Conservar identificadores, foco y acciones de los controles actuales al reubicar platos, transporte, pitch, pads, FX y mezclador. Hacer que la escala, las dos ondas, la posición, los cues y la rejilla coincidan con el snapshot. Mantener el rango de loops de ⅛ a 64 beats y la protección de la carga sobre un deck en reproducción.
3. **Compases.** Usar el espacio central de 309, 360 o 472 px según el tamaño de referencia. Compactar el encabezado sin tapar los dos carriles ni el banco. Mostrar el destino y la causa de un rechazo al arrastrar. Conservar Grabar, Cancelar, progreso, vaciado confirmado de A o B y carga en pausa. Si ambos decks están ocupados, debe seguir siendo posible vaciar uno de forma segura.
4. **Arrastrar desde la biblioteca.** Validar la identidad y revisión de la pista de origen y la generación y disponibilidad del destino al soltar. Si se reemplaza la pista de origen o cambia el destino, cancelar el gesto. Usar la ruta de carga existente y conservar el arrastre externo. Añadir filtro de género en el catálogo antes de paginar y probar más de cien resultados.
5. **Validación independiente.** Comparar capturas nativas con la propuesta y comprobar los flujos de la versión Rejilla en los tres tamaños. Probar tabulación, accesos por teclado, cancelación por Escape y cambio de foco, lectura de etiquetas, carga por MIDI simulado y restauración. Repetir con grabación activa y pérdida de dispositivo simulada. Conservar los paquetes anteriores y entregar evidencia asociada al nuevo manifiesto.

## Prueba de referencia para mover un fragmento

Usar silencio propio. Tomar un recorte de un compás con inicio de origen en el segundo tiempo. Colocarlo en el segundo carril del compás 3. Arrastrarlo al compás 5 y cancelar. Repetir y soltar. Verificar que un destino solapado, un cambio de proyecto durante el gesto y un destino fuera del octavo compás se rechazan sin alterar el historial. Deshacer, rehacer y reabrir. Enviar solo el compás 5 al deck A vacío. Quitar la aparición sin alterar el banco ni el contenido ya cargado en A.

La [prueba nativa actual](../build/grid/final/gesture/test.log) cubre cancelación, movimiento, deshacer, rehacer, reapertura, carga en pausa y retirada. La [prueba de la maqueta](../build/cabin-preview/check.log) cubre la propuesta visual. El [registro de la entrega](../CHECKPOINT.md) separa la comprobación nativa de la prueba de la propuesta. Windows y la configuración física de la Numark quedan para el final.
