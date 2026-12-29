# Sampler · cuatro bancos por deck y nivel por muestra

Diseño aprobado por Kevin. Cubre el [pendiente de Sampler](../BENCHMARK.md). En cada deck se pueden preparar 32 muestras y acceder a ocho desde el banco elegido. El Banco de tomas de Compases conserva su función actual.

## Elegir y tocar

En **Pads + FX** o **Completa**, abre el selector de modo del deck. Elige **Sampler 1**, **Sampler 2**, **Sampler 3** o **Sampler 4**. Al elegir **Sampler 2** en A, los ocho pads pasan al banco 2 de A. B conserva su banco. Al volver desde Hot Cue o al pulsar Sampler en el controlador, se recupera el último banco del deck. Entrar en un banco nunca dispara una muestra.

| Vista | Selector cerrado | Área de pads |
|---|---|---|
| Básica | Oculto como hoy | Se mantienen el loop y el plato. Al volver a una vista con pads se conserva el banco. |
| Pads + FX | Sampler 2 | Encabezado «Banco 2», Atajos, Shift y dos filas de cuatro pads |
| Completa | Sampler 2 | Misma disposición. Si falta ancho, «Sampler» en el selector y «Banco 2» en el encabezado |

En el menú, mantener la fila Sampler del banco actual y los demás modos en sus posiciones habituales. Al final, bajo «Otros bancos de Sampler», ofrecer los otros tres números con el nombre completo. Cerrar con Esc conserva la elección. Con Tab, flechas e Intro se opera el selector existente. Su nombre accesible siempre incluye modo, banco y deck.

- **Mantén** un pad para repetir. Al soltar se detiene. **Shift + pad** borra solo ese destino cuando está detenido. Una asignación guardada funciona incluso sin pista. En un hueco, la primera pulsación con pista toma el fragmento temporal habitual. Al cambiar de banco se conserva. Al sustituir la pista se descartan los temporales de los cuatro bancos de ese deck.
- Conservar el número central. Una línea corta continua en el borde inferior distingue las muestras guardadas, una discontinua indica una temporal y el pad vacío queda sin línea. Usar el relleno activo solo al confirmar reproducción. Ayuda y lector de pantalla indican, por ejemplo, «Deck B, banco 3, pad 6, guardado, Corte, 2,4 segundos, nivel 70 %». A 0 % indicar «Silenciado», incluso mientras el cursor de la muestra avanza.
- Si hay un pad pulsado o todavía activo en A, conservar su banco y mostrar «Suelta los pads de A antes de cambiar de banco». Permitir el cambio en B. No encolar un cambio para cuando se suelte. Si la carga tarda, mostrar «Cargando banco 2…», mantener el banco anterior identificado y bloquear disparos nuevos de ese deck hasta confirmar. Una liberación siempre llega al pad que recibió el inicio.

## Ajustar el nivel

En una muestra guardada, clic secundario, Control + clic en Mac o Mayús + F10 abre **Nivel de la muestra** junto al pad. Interceptar el gesto antes del disparo o del borrado. Ninguna pulsación de menú cuenta como Shift + pad. En un temporal o un hueco, explicar «El nivel se ajusta en muestras guardadas desde Compases».

Panel de 264 puntos, dentro de la ventana, con título «A · Banco 2 · Pad 4», nombre de la toma, deslizador horizontal, porcentaje siempre visible y **Restablecer al 100 %**. Un paso de flecha equivale a un punto porcentual. Inicio y Fin seleccionan 0 y 100 %. El nombre puede abreviarse en pantalla, con el texto completo en la ayuda. Tab recorre el deslizador y Restablecer.

El cambio se escucha mientras se mantiene la muestra, incluso si la inició el controlador. 50 % equivale a la mitad de amplitud, 0 % a silencio y 100 % al nivel original. Aplicar suavemente solo a esa muestra. La pista, el fader y las demás muestras conservan sus ajustes. Mantener la liberación operativa aunque cambie el foco. No reproducir al abrir el panel o restablecer.

Guardar al soltar el deslizador o confirmar el ajuste de teclado con Intro o al salir del campo. Esc cancela el gesto sin confirmar y devuelve el foco al pad. Identificar cada edición por deck, banco, pad y versión de muestra. Si cambia el destino, cerrar sin aplicar al reemplazo. Si falla el guardado, recuperar el último nivel confirmado y anunciar «No se guardó el nivel. Inténtalo de nuevo».

## Enviar desde Compases

En **Enviar a Sampler…**, mantener el rango de uno a ocho compases. En la fila «Deck, banco y pad» situar **Deck A**, **Deck B** y el selector **Banco 1–4** encima de los ocho destinos. Proponer el banco actual del deck elegido. Cambiar de deck o banco limpia la selección de pad. Las flechas recorren la cuadrícula como hoy. La selección de destino es local al formulario.

Mostrar «Libre», «Temporal», «Guardado» o «En uso». Para reemplazar una muestra o un temporal, identificar el destino completo en la confirmación. Si está en uso, bloquear y pedir soltar. Volver a validar al confirmar. Una muestra nueva comienza al 100 %. Si falla, mantener la muestra anterior y el rango elegido. En éxito, indicar «Guardado en B · Banco 3 · Pad 6. Elige Sampler 3 en B para tocarlo». Enviar conserva el modo, el banco activo y el transporte de ambos decks.

## Apertura y recuperación

Primera apertura con banco 1 por deck. Las asignaciones de la versión anterior pasan al banco 1 de su deck al 100 %. En reaperturas recuperar el último banco confirmado de cada deck y los niveles guardados. Mantener todos los pads sueltos y el inicio en silencio. Mostrar «Recuperando muestras…» mientras se resuelve la disponibilidad. Mantener accesibles el transporte y los demás modos.

Ante una preferencia inválida, usar el banco 1 e informar. Si falla la lectura de una muestra, marcar únicamente el destino afectado como «No disponible», impedir que se trate como libre y ofrecer «Reintentar» en su menú. Ante un fallo de cambio de banco, volver al último confirmado e identificar el banco que falló. Reintentar siempre exige una nueva acción. Ningún fallo autoriza borrar o sobrescribir datos.

## Traslado a JUCE y aceptación

- Reutilizar [DeckPads](../../src/ui/DeckPads.cpp) y [DeckPadBank](../../src/ui/DeckPadBank.cpp). Usar identificadores estables para cada banco, independientes del índice de los seis modos. Preservar la orden Sampler existente para el último banco. Consumir el estado confirmado de [PadShelf](../../src/app/PadShelf.h).
- Según [CabinLayout](../../src/ui/CabinLayout.cpp), [DeckView](../../src/ui/DeckView.cpp) y [DeckLayout](../../src/ui/DeckLayout.cpp), el selector mide aproximadamente 112, 154 y 246 puntos en Pads + FX, y 85, 117 y 188 en Completa a 960, 1280 y 1920 de ancho. Son cálculos de diseño. Medir el texto con la fuente JUCE y reservar espacio para la flecha. Mantener las separaciones de 4 puntos. En [StudioSamplerForm](../../src/features/clips/StudioSamplerForm.cpp), la fila de 457 × 30 puntos admite los dos botones de 70, un hueco de 8 y un selector de 128 sin reducir los pads.
- Reutilizar los colores configurados, `kPanel`, `kText`, `kSecondary`, `kDanger` y `kFocus` de [CabinetStyle](../../src/ui/CabinetStyle.h). Texto de 12–16 puntos con contraste mínimo 4,5 a 1. Indicadores y foco de 3 a 1 sobre el fondo adyacente. Confirmar 960 × 660, 1280 × 800 y 1920 × 1080 a 1× y Retina 2×, teclado, lector de pantalla y cambio de vista con el menú abierto.
- Probar los 64 destinos, dos bancos con igual número de pad, carga en frío, migración, error de lectura y escritura, cambio durante reproducción, nivel al vuelo y reapertura. Verificar que el envío al banco inactivo respeta la salida en curso. Emplear silencio y datos numéricos. Windows y prueba física de la Numark quedan para el final.

Diseño con las guías locales de Impeccable 4.13.20 en modo Operate. El lanzador y la guía de planificación no están instalados. La evidencia de validación de la versión nativa se recoge en [CHECKPOINT](../../CHECKPOINT.md).

## Plan de implementación y pruebas

1. **Guardar y recuperar.** Mantener el archivo actual de Sampler y actualizar el esquema en una transacción con respaldo local previo. Los 16 destinos existentes corresponden al primer banco de A y B al 100 %. Identificar cada destino por deck, banco y pad, con revisión para descartar operaciones antiguas. Guardar el nivel separado de los datos de audio para que moverlo no reescriba las muestras. Si no hay valor, usar 100 %. Al borrar una muestra, eliminar también su ajuste de nivel. Comprobar permisos, base ajena, versión desconocida, límites y falta de espacio.
2. **Cambiar de banco.** Preparar el audio de los ocho destinos de un deck fuera del hilo de audio, incluidos los huecos. Conservar el banco anterior si la preparación falla. Publicar el cambio completo entre bloques y confirmar la revisión antes de habilitar los disparos. Las liberaciones de pad siempre deben llegar al motor. Liberar memoria fuera del callback. Preparar como máximo un cambio a la vez para limitar la memoria de las muestras estéreo de 32 s a 48 kHz. Dieciséis muestras activas y ocho en preparación pueden sumar 281,25 MiB de PCM.
3. **Regular el nivel.** Mantener una rampa de ganancia independiente de la entrada y salida del pad. Llegar a 0 % debe conservar la posición y permitir volver a subir sin reiniciar. Comprobar niveles de 0, 50 y 100 %, disparos simultáneos, mezcla, preescucha y grabación con señales de prueba no musicales. Ensayar a 44,1 y 48 kHz con bloques de 128, 256 y 512.
4. **Integrar.** Verificar que el envío desde Compases vuelve a comprobar la identidad y la revisión al confirmar un reemplazo y al acabar el render. Cubrir destino inactivo, recuperación sin reproducción, eliminación, cambio de pista y mensajes MIDI ya existentes. No añadir asignaciones físicas. Repetir sanitizadores, revisión de audio y QA sobre el mismo árbol.

### Línea base local

Los 19 casos de `dj_tests '[pad-store],[sampler],[stored]'` pasaron con 6.037 aserciones antes de implementar bancos. El [ensayo de migración](../../build/benchmark/seguimiento/pads/migrate.py) creó una base de prueba con 16 destinos de silencio a partir del esquema actual. Comprobó el respaldo, la reversión completa tras interrupción, 64 destinos independientes, la edición de nivel en una tabla separada y la eliminación de un solo destino. [Resultados locales](../../build/benchmark/seguimiento/pads/migrate.log). Esta prueba exploratoria usa SQLite de Python. Las pruebas del adaptador C++ se encuentran en [PadStoreTests](../../tests/infrastructure/PadStoreTests.cpp).

El [ensayo del motor actual](../../build/benchmark/seguimiento/pads/load.cpp) activó los 16 pads existentes a la vez en memoria y comprobó el silencio al soltarlos. En [seis configuraciones](../../build/benchmark/seguimiento/pads/load.csv) de 1.500 bloques cada una, el p99 de tiempo de pared alcanzó como máximo el 0,644 % del presupuesto y ningún bloque lo superó. Son cargas numéricas en decks sin pista. La medición sirve como punto de partida y no mide latencia física ni el futuro cambio de banco.
