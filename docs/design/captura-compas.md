# Compases · Grabar desde el siguiente «1»

**Diseño aprobado por Kevin para Mac.** En **Rejilla**, el deck elegido determina el inicio y la duración. Con **Manual**, marcas la referencia y la toma dura los compases indicados al tempo del proyecto. **Máster** mantiene el inicio manual.

En la fila de captura, el selector de 94 puntos va entre la duración y **Marcar 1**, con separaciones de 6 puntos a 1280 y 1920. A 960, usar 86 puntos para el selector, separaciones de 3 y al menos 122 para el estado en dos líneas. **Marcar 1** solo aparece en Manual. El espacio que deja en Rejilla pasa al estado.

**Ejemplo de dos compases.** Rejilla graba desde el siguiente «1» de A a 124 BPM hasta dos compases después. La toma dura 3,87 s en el Banco. En un patrón a 120 BPM ocupa 4,00 s. El ajuste de velocidad puede cambiar el tono. El audio del Banco conserva su duración original.

[Probar la maqueta interactiva sin audio](captura-compas.html)

## Cómo se usa

1. Reproduce A o B y abre **Compases**. Elige el deck y la duración de la toma, como haces hoy.
2. En el selector de inicio cambia **Manual** por **Rejilla**. Comprueba la duración prevista en segundos y si el siguiente «1» está confirmado. Cambiar el selector nunca empieza una grabación.
3. Pulsa **Grabar desde el próximo 1**. Aparecen la cuenta atrás y **Cancelar captura**. Al llegar al siguiente «1», empieza a llenarse la barra. Cuando termina la toma, se guarda en el Banco. No se coloca automáticamente en el patrón ni en un deck.

## Una sola fila de captura

Se amplía la fila actual entre el selector de duración y la acción de grabar. La onda, el Banco, la cuadrícula y la fila de reproducción interna conservan su sitio. Ejemplo ilustrativo con el proyecto y el deck a 120 BPM, en 4/4, y dos compases de duración.

```text
Manual, como hoy
Fuente  [Deck A ▾] [2 compases ▾] [Manual  ▾] [Marcar 1] [Grabar desde el próximo 1]  Primer tiempo marcado
                                                                                      00:04.0

Rejilla, antes de pulsar Grabar
Fuente  [Deck A ▾] [2 compases ▾] [Rejilla ▾]            [Grabar desde el próximo 1]  A · 1 confirmado
                                                                                      00:04.0

En espera
[Cancelar captura]  Esperando el 1 de A
                    En 00:00.8

Durante la toma
[Cancelar captura]  Grabando A
                    00:01.0 / 00:04.0
                    ━━━━━───────────────

Máster, como hoy
Fuente  [Máster ▾] [2 compases ▾] [Marcar 1] [Grabar desde el próximo 1]  Primer tiempo marcado
```

En **Rejilla**, el botón oculto de **Marcar 1** no recibe foco y el comando MIDI de marcar queda inactivo. Con **Máster** desaparece el selector nuevo. El modo inicial es **Manual**. Al cambiar de fuente se vuelve a Manual, sin borrar las marcas manuales que sigan siendo válidas. Volver de Rejilla a Manual nunca crea una marca.

## Cuándo se puede grabar

| Situación | Mensaje y acción |
|---|---|
| No hay pista, está cargando o está en pausa | Indicar **Carga una pista**, **Cargando…** o **Reproduce A** según el caso. Grabar deshabilitado. |
| El deck está en marcha y su rejilla tiene un «1» confirmado por análisis o por corrección manual | **A · 1 confirmado**. Grabar queda disponible si se pueden alcanzar ambos límites. Una guía estimada o solo BPM no bastan. |
| No hay «1» confirmado | **Sin 1 confirmado**. Mantener visible Rejilla y explicar en el pie **Corrige Rejilla A o elige Manual y pulsa Marcar 1**. Nada se arma al confirmar después una rejilla. |
| Velocidad inestable, reversa, Scratch, Roll o loop que impide alcanzar el «1» de forma inequívoca | **Espera al avance normal**. Ofrecer Manual en la ayuda. No modificar el transporte. |
| La pista o la rejilla medida terminan antes de abarcar los compases elegidos | **Falta audio** o **Rejilla incompleta**. En el pie, **Elige menos compases o retrocede en la pista**. |
| La toma supera 32 segundos | **Supera 32 s**. Pedir menos compases y conservar la fuente. No acortar la toma automáticamente. |
| El tempo efectivo del deck difiere del proyecto | Avisar antes de grabar. Ejemplo, **A a 124 BPM · Proyecto a 120 BPM**. Al colocar la toma en el patrón, el ajuste de velocidad puede cambiar el tono. |
| No hay salida compatible, el banco está lleno o hay otra operación en curso | Conservar las restricciones y los mensajes de la captura actual. No cambiar de dispositivo ni activar otra fuente. |

## Espera, cancelación y recuperación

- Usar el primer «1» confirmado **posterior** a la solicitud aceptada por el motor. La grabación abarca de ese «1» hasta el que cierra los compases elegidos. Con tempo variable se usan los dos límites medidos. Con pitch estable, los segundos reflejan la velocidad efectiva. El reloj de pantalla puede redondearse.
- En espera, bloquear fuente, duración y modo. Mantener **Cancelar captura** disponible en espera y mientras se graba. La barra de la toma sigue a cero hasta empezar. La cuenta atrás procede del reloj del motor.
- Si durante la espera se sustituye o pausa la pista, se salta a otra posición, se edita la rejilla o cambia la velocidad, cancelar sin guardar. Indicar el motivo en el pie, por ejemplo **Cambió el tempo de A. Vuelve a pulsar Grabar**. No rearmar al reanudar y no buscar otro «1» por cuenta propia. Los cambios en el otro deck no desplazan el inicio.
- Si la salida se interrumpe durante la captura se descarta la toma parcial. Una cancelación posterior al último bloque conserva la toma completa. En ese intervalo, el botón y su equivalente MIDI deben dejar visible el estado de guardado y evitar pedir otra marca. El guardado solo se considera completado cuando la toma aparece en el Banco. Ante un fallo de escritura se conserva el proyecto anterior.
- El nuevo modo no altera la preescucha, la grabación continua del máster, la escucha interna del patrón ni **Tomar de A/B** con la pista pausada.

## Traslado a JUCE y revisión

Extender `ClipPanel::layoutCapture` y `refreshCapture` con un selector del mismo tipo que el de Fuente. Título accesible **Inicio de captura del deck A** o B. Orden de foco de izquierda a derecha. Intro y Espacio activan el botón enfocado. Escape cierra el selector sin armar ni descartar una toma. Al empezar la espera, el foco permanece sobre la acción que ahora dice **Cancelar captura**. Anunciar cambios de estado una vez y omitir la lectura de cada décima.

Conservar los botones de 26 o 30 puntos de alto de la fila actual. A 960, ocultar solo el rótulo **Fuente** manteniendo el nombre accesible del selector y pasar la explicación al pie. En el estado de 36 puntos, reservar 15 para el texto, 17 para el tiempo y 4 para la barra. Usar `kDeckA` o `kDeckB` como acento junto a la letra, `kText` y `kSecondary` para el estado, `kFocus` para teclado y los colores actuales de captura y error. No transmitir el estado solo mediante color.

Verificar capturas de Manual, Rejilla lista, Rejilla sin «1», espera, cancelación, grabación y Máster a 960 × 660, 1280 × 800 y 1920 × 1080, con una pasada a escala 2×. Probar A y B, 1/2/4/8 compases, rejilla editada, primer tiempo en mitad de bloque, clic en el límite, cambios durante la espera y cancelación justo antes de empezar. El [benchmark](../ESTADO_TRANSICIONES.md) propone un error de inicio de hasta una muestra a 44,1 y 48 kHz para bloques de 128, 256 y 512, usando silencio y contadores de muestras.

Probar además dos compases a 124 BPM en un proyecto de 120, reabrir y comprobar la duración independiente del Banco y del patrón. A 50 BPM, ocho compases ocuparían 38,4 segundos y deben bloquearse antes de grabar. Verificar que un loop, la ausencia de un «1» y una cancelación tardía no provoquen un inicio inesperado.

Diseño revisado con las guías locales de Impeccable 4.13.20 en modo Operate sobre el [flujo de Compases](../COMPASES.md#grabar-una-toma). La maqueta independiente ilustra la interacción sin reproducir audio. La validación de JUCE es independiente.

El [plan técnico](../PLAN_CAPTURA_COMPAS.md) detalla los límites de la captura y las pruebas de precisión.
