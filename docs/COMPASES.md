# Compases en Mac

En **Compases** puedes combinar tus propios sonidos y fragmentos autorizados de A, B o Máster. Cada proyecto tiene un banco de hasta 256 tomas, cuatro carriles por patrón y una secuencia de hasta cuatro bloques. La cabina conserva las ondas y la biblioteca a la vista.

## Crear el primer patrón

1. Pulsa **Nuevo proyecto…**, dale un nombre y elige el BPM. En **Duración…** puedes nombrar el primer patrón y fijar entre uno y ocho compases. Para empezar, prueba con dos.
2. Elige **Crear sonido…** para ajustar un bombo, una caja o un hi-hat. Elige tono, caída y duración. Un paso es una semicorchea. Las duraciones posibles son 1, 2, 4, 8 y 16 pasos. **Probar en PFL** permite revisar el sonido en los audífonos. **Añadir al banco** guarda y selecciona la toma.
3. Si quieres usar una parte de una pista, pausa el deck donde empieza el sonido y pulsa **Tomar de A** o **Tomar de B**. Se guarda el fragmento de audio original, sin efectos. El deck debe conservar la posición y tener audio suficiente hasta el final del recorte. Para capturar efectos, utiliza la grabación en directo.
4. Selecciona una toma y pulsa **Pintar**. Verás dieciséis pasos agrupados en cuatro tiempos. Haz clic en un hueco o arrastra para repetir la toma. Pulsar una pieza ya colocada la selecciona. **Esc** durante el trazo lo cancela. **Deshacer** revierte un trazo completo. Con el teclado, usa flechas e Intro. **Borrar** elimina las apariciones que toques.
5. Usa el selector de compás para pasar al siguiente o volver a **Vista completa**. Elige **Seleccionar** para mover piezas. El porcentaje de cada carril controla su nivel y **M** lo silencia. Pulsa **Golpe** para ajustar solo la aparición seleccionada.

## Variar y ordenar

**Repetir** crea otro bloque vinculado al mismo patrón. Los bloques marcados con ↔ se actualizan juntos. **Duplicar patrón…** crea una copia independiente y permite elegir solo algunos compases. **Nuevo patrón…** empieza en blanco. Se pueden conservar hasta 16 patrones por proyecto.

Pulsa un bloque para seleccionarlo. Las flechas junto a la secuencia lo mueven. **Quitar** retira el bloque y conserva el patrón en la lista. Si ya hay cuatro bloques, el nuevo patrón queda en esa lista. Libera un espacio, elígelo y pulsa **Añadir**. El último bloque se conserva. Un patrón no se puede acortar si se perderían piezas.

## Escuchar por los audífonos

En **Salida** elige la ruta de preescucha. Puedes hacerlo sin cambiar el máster. Con una ruta activa, el botón **PFL** del banco prueba una toma. Abajo elige **Patrón actual** o **Secuencia**, pulsa **Escuchar en PFL** y confirma el rango de compases. El bucle suena por los audífonos y queda fuera del máster, REC y las capturas. Comprueba Cue mix y Cue vol si no lo oyes.

Al editar durante la escucha, la nueva mezcla se aplica al dar la vuelta al bucle. Pulsa **Detener PFL** para parar. Volver a la cabina, cambiar de proyecto o perder la ruta detiene la escucha. No se reanuda automáticamente.

## Grabar una toma

1. Carga una pista autorizada en A o B. Reproduce el deck y abre **Compases**. Puedes controlar la reproducción desde el propio panel.
2. Pulsa **Nuevo proyecto…** e introduce el nombre y el BPM. El tempo queda fijo al crear el proyecto. Se admiten de 60 a 200 BPM, con hasta dos decimales, en 4/4. El proyecto inicial usa 120 BPM.
3. Elige **Deck A**, **Deck B** o **Máster** como fuente. Selecciona 1, 2, 4 u 8 compases. Máster incluye la mezcla de salida y excluye la preescucha PFL. La captura requiere una salida activa a 44,1 o 48 kHz.
4. Mientras suena la fuente, pulsa **Marcar 1** en el primer tiempo del compás. Pulsa **Grabar desde el próximo 1**. La captura empieza en el siguiente primer tiempo calculado desde la marca y se guarda al terminar. **Cancelar captura** descarta la toma en curso.

Si cambia la fuente o se interrumpe la salida, la captura puede cancelarse. Comprueba la fuente y vuelve a marcar antes de intentarlo de nuevo. La marca es manual y el BPM debe coincidir con la fuente para mantener la cuadrícula alineada.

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

Estudio de Compases migra el almacén de las versiones 1 y 2 a la 3 al abrir el editor. Antes de confirmar, crea un respaldo local de la base anterior en una carpeta con prefijo `respaldo-v`. Las tomas WAV se conservan por separado. Las aplicaciones anteriores no pueden abrir directamente la versión 3. Para conservar la opción de volver a una versión anterior, guarda previamente una copia privada de la carpeta de Compases con la aplicación cerrada. Si vienes de una edición anterior a Análisis 9, conserva también la carpeta de Biblioteca.

Los proyectos y las tomas se guardan en la carpeta privada `~/Library/Application Support/DJ Desktop/Compases/`. La base `clips.sqlite3` contiene el montaje y las referencias a las tomas WAV. No se modifican las pistas originales. Evita mover o editar estos archivos mientras la aplicación está abierta y conserva una copia de seguridad de la carpeta si necesitas trasladar el trabajo.

Al volver a abrir Compases, selecciona el proyecto guardado para recuperar sus tomas y posiciones. El montaje enviado al deck se prepara en memoria y queda en pausa. Para recuperarlo después de cerrar la aplicación, vuelve a enviarlo desde Compases. La reapertura del proyecto no inicia la reproducción.

## Control MIDI

El panel MIDI permite aprender **Compases · Abrir o cerrar**, **Compases · Marcar 1** y **Compases · Grabar o cancelar**. Las dos últimas acciones requieren el editor visible. Guarda el mapa si quieres usarlo en otra sesión. La correspondencia con los botones de tu Numark queda para la comprobación física.
