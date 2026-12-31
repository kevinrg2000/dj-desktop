# Compases en Mac

En **Compases** puedes combinar tus propios sonidos y fragmentos autorizados de A, B o Máster. Cada proyecto tiene un banco de hasta 256 tomas, cuatro carriles por patrón y una secuencia de hasta cuatro bloques. La cabina conserva las ondas y la biblioteca a la vista.

## Editar clips y nombres

- Para recortar una toma en la rejilla, selecciona un solo clip. Arrastra el borde izquierdo o derecho cuando aparezca el cursor horizontal. El borde se ajusta a la rejilla y se detiene al llegar al clip vecino, al límite del patrón o al final del audio disponible. Para recuperar un tramo, arrastra hacia fuera. **Esc** cancela el gesto y **Deshacer** revierte el último recorte. El Banco conserva el original.
- Arrastra desde el centro para mover. Si seleccionaste varios clips, el arrastre mueve el grupo.
- En **Banco**, selecciona una toma y pulsa **F2** o haz clic derecho y elige **Renombrar…**. En **Sampler**, abre el nivel de un pad guardado con clic derecho y pulsa **Renombrar…**. Usa **Intro** para guardar o **Esc** para cancelar. El nombre de la toma y el de la muestra guardada son independientes.

## Crear el primer patrón

1. Pulsa **Nuevo proyecto…**, dale un nombre y elige el BPM. En **Duración…** puedes nombrar el primer patrón y fijar entre uno y ocho compases. Para empezar, prueba con dos.
2. Elige **Crear sonido…** para ajustar un bombo, una caja o un hi-hat. Elige tono, caída y duración. Un paso es una semicorchea. Las duraciones posibles son 1, 2, 4, 8 y 16 pasos. **Probar en PFL** permite revisar el sonido en los audífonos. **Añadir al banco** guarda y selecciona la toma.
3. Si quieres usar una parte de una pista, pausa el deck donde empieza el sonido y pulsa **Tomar de A** o **Tomar de B**. Se guarda el fragmento de audio original, sin efectos. El deck debe conservar la posición y tener audio suficiente hasta el final del recorte. Para capturar efectos, utiliza la grabación en directo.
   En **Duración** puedes tomar 32 pasos (dos compases), 64 (cuatro) o elegir **Otra cantidad…** y escribir de 1 a 128. A 120 BPM, 37 pasos duran 4,625 s. El formulario muestra el tiempo al BPM del proyecto. Si falta audio, vuelve a un punto anterior o elige una duración menor.
4. Seleccionar está siempre activo. Arrastra desde un hueco para marcar un grupo o usa ⌘ + clic para sumar y quitar. Mayús + clic selecciona un rango. Arrastra los clips marcados o usa las flechas para moverlos juntos. El desplazamiento conserva los huecos entre clips. Una colisión cancela el movimiento completo.
5. Para **duplicar**, mantén ⌘ y arrastra desde un clip. Para **pintar**, elige una toma del Banco, mantén ⌘ y arrastra desde un hueco. ⌥ + arrastrar borra las apariciones que atravieses. Esc cancela antes de soltar. Deshacer revierte el gesto completo. El selector de compás cambia la vista sin modificar los clips.
6. En el Banco, selecciona varias tomas y arrástralas a la rejilla o pulsa Intro para insertarlas en orden. Eliminar abre una confirmación. Si alguna toma se usa en un patrón, se indica dónde y se conserva toda la selección. Quita primero las apariciones en la rejilla. Borrar una toma del Banco conserva el WAV original.

## Editar notas en un carril

1. Abre **Piano** en el carril que quieras editar. En **Nombre del carril**, escribe por ejemplo «Voz» y pulsa **Guardar**. El nombre se comparte entre los patrones de ese proyecto.
2. Elige la toma del **Banco** que usarás para las notas nuevas. En **Nota de referencia**, elige la tecla que corresponde al sonido original. Si tienes una voz aislada que canta un La, indica ese La. Para percusión puedes dejar la referencia por defecto. Cambiarla actualiza las etiquetas de todas las apariciones de esa toma y conserva cómo suenan.
3. Haz clic en un hueco de la rejilla o mueve el cursor con las flechas y pulsa **Intro**. Un compás tiene 16 pasos. Para desplazar una nota, arrástrala o usa las flechas. Puedes subir o bajar hasta una octava respecto a la referencia. Al cambiar la altura se conserva la duración en la rejilla. En sonidos complejos pueden aparecer cambios de textura, sobre todo en los extremos.
4. Arrastra los bordes para recortar o recuperar audio. También puedes elegir **Duración** o usar **Mayús + ←/→**. La duración llega hasta la siguiente nota del carril, el final de la toma o el final del patrón, lo que ocurra primero. Para repetir un sonido corto, selecciona la nota y usa **⌘ + D**. **Borrar** quita la nota seleccionada, **Esc** cancela el gesto y **Deshacer** recupera la edición.
5. Pulsa **Ver carriles** para volver al montaje. Puedes superponer hasta cuatro líneas, con una nota o clip a la vez en cada línea. Para combinar platillos, voz y bajo necesitas una toma de cada uno. Escribir el nombre del instrumento no lo aísla de una canción.
6. Escucha el montaje con **Play** y revisa la salida elegida. Usa **Enviar a A…** o **Enviar a B…** para cargar la mezcla en pausa en un deck libre. También puedes usarla en Sampler o exportarla a WAV.

## Variar y ordenar

**Repetir** crea otro bloque vinculado al mismo patrón. Los bloques marcados con ↔ se actualizan juntos. **Duplicar patrón…** crea una copia independiente y permite elegir solo algunos compases. **Nuevo patrón…** empieza en blanco. Se pueden conservar hasta 16 patrones por proyecto.

Pulsa un bloque para seleccionarlo. Las flechas junto a la secuencia lo mueven. Con el bloque seleccionado, pulsa **Borrar**, **Suprimir** o **Quitar**. Se retira esa aparición. Se conservan el patrón, las repeticiones restantes y un mínimo de un bloque. Puedes usar **Deshacer**. Si ya hay cuatro bloques, el nuevo patrón queda en esa lista. Libera un espacio, elígelo y pulsa **Añadir**. El último bloque se conserva. Un patrón no se puede acortar si se perderían piezas.

## Escuchar sin cargar un deck

Elige **Patrón actual** o **Secuencia** y pulsa **▶ Play** para repetir los compases usados. **Rango…** permite ajustar el intervalo. **■ Detener** para el bucle. Los cambios entran en la vuelta siguiente. Cambiar el destino de escucha, salir del editor o perder la ruta detiene la reproducción.

- **Audífonos (PFL)** es la opción inicial. Configura la ruta en **Salida** y comprueba Cue mix y Cue vol. Las pruebas de una toma del Banco y de un recorte usan solo esta ruta.
- **Máster** se oye junto con la mezcla en la salida del público. La escucha interna queda fuera de REC y de las capturas de Compases. Para grabarla como parte de la mezcla, envíala primero a un deck o a un pad.

## Guardar un montaje en Sampler

Pulsa **Enviar a Sampler…** y elige el primer y el último compás, el deck, uno de sus cuatro bancos y uno de los ocho pads. Cambiar el destino aquí mantiene el banco activo de la cabina. Puedes enviar hasta ocho compases por pad. Si el destino ya tiene una muestra, se pide confirmar el reemplazo. La asignación guarda una copia local en `sampler-v1.sqlite3` y conserva el montaje original. La copia permanece al cambiar de pista o al cerrar la app, y no se reproduce automáticamente.

En la cabina, elige **Sampler 1–4** en el deck de destino. Ajusta el [nivel de la muestra](USO.md#bancos-del-sampler) con clic secundario en el pad. Mantén el pad pulsado para repetir el recorte y suéltalo para detenerlo. Funciona incluso con el deck vacío. Para borrarlo espera a que se detenga y pulsa **Shift + pad**. Las muestras tomadas directamente con un pad de una pista siguen siendo temporales.

## Grabar una toma

1. Carga una pista autorizada en A o B. Reproduce el deck y abre **Compases**. Puedes controlar la reproducción desde el propio panel.
2. Pulsa **Nuevo proyecto…** e introduce el nombre y el BPM. El tempo queda fijo al crear el proyecto. Se admiten de 60 a 200 BPM, con hasta dos decimales, en 4/4. El proyecto inicial usa 120 BPM.
3. Elige **Deck A**, **Deck B** o **Máster** como fuente. Selecciona 1, 2, 4 u 8 compases. Máster incluye la mezcla de salida y excluye la preescucha PFL. La captura requiere una salida activa a 44,1 o 48 kHz.
4. En **Manual**, pulsa **Marcar 1** en el primer tiempo y luego **Grabar desde el próximo 1**. La marca y el tempo del proyecto fijan el inicio y la duración. Es el único modo para Máster.
5. En **Rejilla**, pulsa Grabar mientras el deck suena a velocidad estable. La toma empieza en el siguiente «1» confirmado y termina en el «1» que cierra la cantidad elegida. Si falta el primer tiempo, corrige y aplica la rejilla o usa Manual. Si faltan marcas o la toma excede 32 segundos, elige menos compases.

En Rejilla puedes fijar el pitch antes de grabar. No cambies de pista, posición, velocidad, rejilla o salida durante la espera y la grabación. Desactiva Loop y Roll. **Cancelar captura** descarta una toma en espera o en curso. Si el motor ya terminó, la toma pasa al Banco.

El **Banco** conserva la duración grabada. Dos compases de un deck a 125 BPM duran 3,84 segundos. Al usarlos en un proyecto de 120 BPM, se ajustan a 4 segundos por cambio de velocidad, lo que de forma predeterminada también modifica el tono. El archivo original queda intacto. En rejillas variables se ajusta la duración total y se conservan las variaciones internas.

Selecciona una sola toma de **Rejilla** en el **Banco** y activa **Conservar tono**. El proyecto guarda la elección para todas las apariciones de esa toma. La casilla empieza apagada, también al abrir proyectos anteriores. El siguiente Play, WAV o envío al deck o al Sampler ajusta la duración intentando mantener la altura original. PFL del Banco reproduce el archivo original. Los envíos anteriores se conservan.

Conservar tono admite relaciones de duración de 0,25× a 4×. En fragmentos con golpes muy juntos, el procesamiento puede repetir o atenuar ataques, sobre todo al alejarse del tempo original. Para comparar, desmarca la casilla y vuelve a escuchar el montaje.

Si aceleras una toma de **Rejilla** con la casilla desmarcada, Compases filtra las frecuencias demasiado altas para la salida antes de reducir el número de muestras. Esto evita que reaparezcan como sonidos más graves. Si la ralentizas, reconstruye las muestras intermedias para conservar mejor los agudos. Se aplica al preparar Play, el WAV y los envíos a decks y al Sampler. No hace falta volver a grabar la toma. Los archivos y pads exportados anteriormente se mantienen como estaban.

Si una mezcla supera el nivel máximo, la app baja el nivel del tramo completo para evitar que se recorte el sonido. Por eso, un compás exportado por separado puede quedar a otro volumen que el mismo compás dentro de una mezcla más larga.

## Editar y enviar

- Selecciona una toma en **Banco** y pulsa **Añadir en el cursor**, o arrástrala a un carril. También puedes hacer doble clic o pulsar Intro sobre la toma seleccionada.
- Usa **Ajuste** para mover por compás, tiempo, medio tiempo o cuarto de tiempo. En 4/4, un cuarto de tiempo equivale a una semicorchea. Arrastra una aparición para moverla. Cada carril admite ocho compases. Dos apariciones del mismo carril no pueden solaparse.
- Con el montaje enfocado, las flechas mueven la aparición seleccionada entre posiciones o carriles. Con Mayús y una flecha se mueve el cursor o se cambia su carril. Inicio y Fin llevan el cursor a los extremos. Eliminar o Retroceso quita la aparición seleccionada.
- **Dividir** corta en el cursor. **Quitar tramo…** permite indicar el inicio y el final del hueco. **Quitar clip** elimina la aparición completa. **Deshacer** y **Rehacer** recuperan cambios del montaje. La toma del banco se conserva.
- Selecciona el fragmento del carril y pulsa **Duplicar** o **⌘ + D** en Mac. La copia conserva el recorte y queda justo después en el mismo carril. Al guardarse, queda seleccionada para que puedas volver a duplicar. Si se sale del patrón o choca con otra pieza, no se altera el montaje.
- Pulsa **Enviar a A…** o **Enviar a B…** con ese deck vacío. Se propone el intervalo de compases completos ocupado por las piezas audibles del patrón o la secuencia. Puedes cambiar el primero y el último y comprobar la duración. Se conservan los silencios interiores y la rejilla del proyecto, incluso si el primer golpe está desplazado. Con **Cargar en pausa**, el deck recibe su propia onda desde la posición cero. Pulsa reproducir cuando quieras. Si el deck está ocupado, **Vaciar A…** o **Vaciar B…** pide confirmación y solo está disponible cuando es seguro hacerlo. El archivo fuente y el proyecto se conservan.

## Guardar una mezcla independiente

Para quedarte con una copia fuera del proyecto, elige **Patrón actual** o **Secuencia** y pulsa **Exportar WAV…**. Elige el intervalo, incluidos los silencios que quieras conservar, y un nombre de archivo nuevo. La aplicación guarda estéreo de 32 bits flotantes a 44,1 o 48 kHz. Puedes cancelar mientras se prepara. Si el volumen externo no admite enlaces físicos, elige una carpeta local del Mac y luego copia el archivo terminado.

Al abrir el WAV en Biblioteca puede hacer falta analizar el tempo. El envío directo al deck conserva la rejilla del proyecto. Cuatro bloques de dos compases a 120 BPM duran 16 segundos. El máximo son 32 compases, que a 60 BPM duran 128 segundos.

## Ejemplo de montaje

Con un proyecto de 120 BPM, coloca dos compases en el primer carril, selecciónalos y pulsa **Duplicar**. El segundo carril te permite superponer otra toma sin desplazar la primera. Si todo queda entre los compases uno y cuatro, **Enviar a B…** propondrá un montaje de ocho segundos. Una vez en B puedes usar el loop del deck y seguir editando el proyecto por separado.

## Guardado y recuperación

Al abrir el almacén de Compases, la app migra las versiones 1 a 6 al formato 7. Los clips anteriores conservan la afinación original. Cada toma parte de Do4 como referencia editable y los carriles reciben nombres del 1 al 4. Antes de confirmar, crea un respaldo local de la base anterior en una carpeta con prefijo `respaldo-v`. Las tomas WAV se conservan por separado. Las aplicaciones anteriores no pueden abrir directamente la versión 7. Para conservar la opción de volver a una versión anterior, guarda previamente una copia privada de la carpeta de Compases con la aplicación cerrada. Si vienes de una edición anterior a Análisis 9, conserva también la carpeta de Biblioteca.

Los proyectos y las tomas se guardan en la carpeta privada `~/Library/Application Support/DJ Desktop/Compases/`. La base `clips.sqlite3` contiene el montaje y las referencias a las tomas WAV. No se modifican las pistas originales. Evita mover o editar estos archivos mientras la aplicación está abierta y conserva una copia de seguridad de la carpeta si necesitas trasladar el trabajo.

Al volver a abrir Compases, selecciona el proyecto guardado para recuperar sus tomas y posiciones. El montaje enviado al deck se prepara en memoria y queda en pausa. Para recuperarlo después de cerrar la aplicación, vuelve a enviarlo desde Compases. La reapertura del proyecto no inicia la reproducción.

## Control MIDI

El panel MIDI permite aprender **Compases · Abrir o cerrar**, **Compases · Marcar 1** y **Compases · Grabar o cancelar**. Las dos últimas acciones requieren el editor visible. Guarda el mapa si quieres usarlo en otra sesión. La correspondencia con los botones de tu Numark queda para la comprobación física.
