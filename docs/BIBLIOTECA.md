# Biblioteca local

Arrastra una o varias carpetas y canciones a Biblioteca. También puedes elegir **Acciones… → Carpetas…** o **Abrir pistas…**. Con varios elementos verás **Lote temporal**. Las canciones elegidas por separado aparecen arriba y las carpetas debajo. Se analizan las pistas WAV, MP3, FLAC y M4A de todas las carpetas y sus descendientes aunque no entres. Si eliges archivos sueltos, se analizan solo esos archivos. Una pista suelta abre su propia carpeta y la deja seleccionada.

El pie de Orígenes muestra la búsqueda, el avance y los errores. La tabla muestra BPM, tono y ganancia cuando están disponibles. Las mediciones de una ubicación temporal se conservan mientras navegas por sus subcarpetas. Cambiar de origen o abrir otro grupo reemplaza el trabajo temporal. La importación y el análisis de la biblioteca guardada tienen prioridad. Si falla el catálogo aún puedes explorar y analizar temporalmente.

## Recuperar la biblioteca tras reiniciar el Mac

Cierra la versión anterior cuando hayas terminado tu sesión y abre la entrega Favoritas. Al arrancar, DJ Desktop comprueba las referencias antiguas con la ruta y los metadatos del sistema de archivos. Si solo cambió el número de montaje, migra la referencia a un identificador estable del volumen cuando está disponible. Conserva los análisis vigentes, las listas, la rejilla y las marcas guardadas. No modifica los archivos de audio. Evita alternar con versiones anteriores que desconocen este identificador.

Para pistas temporales o retiradas del catálogo, la app recupera las marcas antiguas si el identificador del montaje sigue coincidiendo al cargar el archivo. Si el volumen cambió de número y no hay ruta registrada, conserva las marcas por separado sin asignarlas a otra pista.

Si una pista sigue ausente, conecta su unidad o selecciónala y usa **Acciones… → Localizar…**. Si la pista fue reemplazada, comprueba el archivo antes de volver a vincularlo. Para recalcular los datos de las pistas disponibles, usa **Acciones… → Reanalizar toda la biblioteca** sin borrar el catálogo.

## Borrar ausentes

Conecta primero los discos que quieres conservar y usa **Filtros → Actualizar disponibilidad**. Si hay referencias ausentes, pulsa **Borrar ausentes…** junto a **Acciones…** desde Todas, una carpeta, una lista o cualquier otro origen. Está en la cabina y en Biblioteca ampliada. Espera a que termine cualquier importación o análisis en curso. En **Por revisar** el botón permanece visible y desactivado cuando ya no hay ausencias.

El número que aparece en la confirmación abarca **toda la biblioteca**, incluso con una búsqueda activa. Si falta una unidad, pulsa **Cancelar** o **Esc**. Al confirmar, la aplicación comprueba otra vez las rutas y retira del catálogo las ausencias confirmadas, junto con sus análisis y entradas en listas, cola, historial y sesión guardada. Conserva las pistas que reaparecieron, los archivos originales, las marcas guardadas por separado y los decks cargados.

## Volver a la carpeta anterior

La barra lateral marca la carpeta abierta incluso mientras recorres otros orígenes con Browse. Si su ruta está guardada se marca esa carpeta. En otro caso se marca la ubicación temporal. Con **Subir** recuperas la búsqueda, el orden y la posición de la carpeta que acabas de dejar dentro de su carpeta superior o del lote. Si la carpeta desapareció, elige otra fila antes de cargar. La navegación termina en la raíz que abriste.

## Vaciar para importar desde cero

Si solo quieres ver cuántas pistas tienes, selecciona **Todas**, limpia la búsqueda y quita los filtros. El total incluye las referencias ausentes y las pistas incompatibles. La vista de pistas disponibles permite consultar las reproducibles.

Para empezar de cero elige **Filtros → Vaciar biblioteca…** y confirma. Esto retira las referencias, sus análisis y rejillas, las listas y reglas, la cola, los historiales y la última sesión guardada. Los originales y los decks cargados se conservan. Las marcas guardadas por separado pueden reaparecer al importar la misma pista. Después arrastra tus carpetas y guárdalas en Biblioteca. Reanalizar toda la biblioteca sigue disponible en **Acciones…** si prefieres recalcular las pistas sin vaciar el catálogo.

## Datos del archivo y análisis de DJ Desktop

Las **tres barras** al final del título indican que DJ Desktop completó una medición para esa versión del archivo. Pueden aparecer aunque la pista no tenga una tonalidad fiable o sus BPM procedan de una etiqueta. En una carpeta temporal se conservan mientras esté abierta. Guarda la selección o la carpeta para conservar los resultados.

En **Biblioteca → Acciones… → Fuente de análisis** puedes elegir una de estas opciones.

- **Preferir datos del archivo** viene seleccionada de inicio. La app lee las etiquetas que reconoce en MP3, WAV y FLAC. Da prioridad a la rejilla válida del archivo sobre un BPM suelto. Completa los campos ausentes cuando hay evidencia suficiente. Los cambios manuales de Rejilla siguen teniendo prioridad.
- **Usar análisis de DJ Desktop** calcula tempo, tono y rejilla localmente. En los dos modos, DJ Desktop mide ganancia, EQ y energía rítmica. La energía de Mixed In Key se muestra por separado, en una escala de 1 a 10.

La opción queda guardada para próximas cargas y análisis. El lote en curso y los decks cargados conservan sus datos. La tabla muestra el último análisis guardado. Para incorporar etiquetas de pistas medidas antes de esta versión, usa **Reanalizar esta pista** en el menú contextual o **Acciones… → Reanalizar toda la biblioteca** una vez. No hace falta hacerlo para ver las ondas por bandas.

Con clic derecho o Mayús + F10, abre **Datos de la pista**. Compara los valores medidos con los del archivo. Si se desconectó una unidad, los datos guardados se presentan solo para consulta. Un tempo sin fase fiable permite una guía estimada. El primer tiempo del compás necesita evidencia adicional.

Las marcas compatibles de Serato y Mixed In Key ocupan pads libres del 1 al 8. El detalle muestra la posición, el nombre y el RGB disponible. Con la pista cargada y las marcas recuperadas también muestra cambios manuales y borrados locales. **Shift + pad** suprime ese cue para la revisión del archivo. Los dos modos respetan las marcas locales.

DJ Desktop abre la música en modo lectura. Guarda el análisis en el catálogo SQLite privado y los cambios de pads en la base de marcas. No crea archivos junto a tus pistas. Mantén privadas las copias de ambas bases, que pueden incluir nombres y rutas. Las versiones anteriores de la app necesitan sus copias anteriores del catálogo y de las marcas.

## La cola A continuación

En una pista guardada, abre el menú con clic derecho o Mayús + F10 y elige **Añadir a continuación**. También puedes entrar por **Acciones → Gestionar pista…** en la biblioteca acoplada. El pie confirma la posición una vez guardada. Si estás en un lote temporal, guarda primero la pista en Biblioteca. Las pistas inaccesibles o protegidas no se pueden añadir.

En **Orígenes → A continuación**, el contador incluye las repeticiones. Para mover una aparición, vuelve al orden manual y quita los filtros y la búsqueda. Usa las flechas de la lista para subirla o bajarla. **Quitar de la cola** actúa solo sobre la aparición elegida, incluso si ya no se encuentra el archivo. Mantienes la canción en Biblioteca, en tus listas y en las otras posiciones de la cola.

Cerrar y abrir la app conserva el orden. Cargar en A o B deja la canción en la cola. La cola nunca inicia una reproducción por sí sola.

## Historial de sesión

En **Orígenes → Historial**, elige **Activar para esta sesión**. Funciona con pistas guardadas en Biblioteca. Cada deck cuenta diez segundos acumulados de señal de esa carga en el máster. La hora corresponde al primer cuadro que contribuyó a la mezcla. Las pausas, el silencio, la escucha solo por PFL, los pads y la escucha de Compases no cuentan. Repetir un loop no duplica la entrada. Cargar de nuevo una canción permite registrarla otra vez.

Usa el selector para volver a otra sesión, **Detener historial** para dejar de registrar y **Acciones → Borrar este historial…** para eliminar una sesión tras confirmarla. El historial guarda referencias locales, sin grabar el sonido. Al reabrir DJ Desktop verás el historial anterior y el registro estará desactivado. **Última sesión** sigue siendo la opción para recuperar los decks en pausa.

## Listas inteligentes

Abre **Filtros → Nueva lista inteligente…**. Escribe un nombre y combina BPM, tono, género, favoritas y disponibilidad. Por ejemplo, entre 118 y 124 BPM entran ambos límites. A 124,01 la pista queda fuera. Si corriges la rejilla a 123 BPM, aparecerá al actualizar los resultados. Una canción sin tono o sin BPM no cumple una condición que exija ese dato.

Al guardar, busca la lista en Orígenes. Puedes aplicar una búsqueda temporal sin cambiar las reglas. **Filtros → Editar esta lista…** modifica las condiciones. **Borrar esta lista…** pide confirmación y conserva los archivos. Para ordenar a mano, usa una lista normal o **A continuación**.

## Marcar y guardar

En la tabla temporal, **⌘ + clic** en Mac o **Ctrl + clic** en Windows alterna una marca. **Mayús + clic** añade un rango, **⌘/Ctrl + A** incluye las filas visibles y **Esc** limpia las marcas. El check indica qué se va a guardar. Las marcas se conservan aunque cambies el orden, entres en otra carpeta del mismo lote o apliques un filtro. El cursor de Browse elige una sola canción para Load.

Abre **Acciones…** y elige el alcance.

- **Guardar selección…** incluye las marcas, también las ocultas por un filtro o en otras carpetas. Si no hay marcas puedes guardar la carpeta enfocada o usar **Guardar pista…** sobre una canción.
- **Guardar carpeta…** incorpora la carpeta abierta con todas sus subcarpetas.
- **Guardar lote…** en la raíz virtual y **Guardar lote completo…** dentro de una carpeta incluyen todo el grupo original.

Confirma con **Guardar referencias**. Las pistas quedan en **Todas** y en **Carpetas** según el directorio que contiene cada archivo. La biblioteca guarda referencias y resultados locales sin mover el audio ni repetir rutas. Las carpetas sin pistas directas no crean una entrada separada. La vista de cada directorio muestra hasta 4096 candidatos. El recorrido recursivo continúa más allá de ese límite y omite enlaces y elementos ocultos. Cancelar el guardado conserva los lotes ya confirmados. **Filtros → Guardar archivos elegidos…** sigue disponible para la importación directa.

## Preparación de pistas

Al abrir la biblioteca o guardar archivos, la aplicación analiza las referencias disponibles que no tienen resultados vigentes. Puedes buscar y cargar mientras trabaja. **Cancelar análisis** conserva los resultados terminados. **Filtros → Actualizar disponibilidad** revisa las referencias y reanuda el trabajo pendiente. Si sustituyes un archivo revisa **Por revisar**. Los originales se mantienen intactos.

La base guarda el tempo, el pulso y el acento cuando se detectan, la tonalidad estimada y la compensación de nivel. Conserva también los resultados indeterminados para evitar repetir el trabajo. Las correcciones manuales de rejilla tienen prioridad. Las ondas se reconstruyen al cargar. La ganancia se aplica una vez al preparar cada deck, antes de tus ajustes de mezcla. El detalle de pista incluye el tono y los dB de ajuste.

## Reanalizar una selección

Marca canciones con ⌘ + clic o un rango con Mayús + clic. Abre **Acciones → Reanalizar selección (N)** o haz clic derecho sobre una de las pistas marcadas y elige esa opción. Comprueba la cantidad antes de iniciar. Al hacer clic derecho fuera del grupo, el menú se aplica solo a esa pista.

Se procesan las canciones visibles de la selección, con una sola medición por referencia repetida. Seleccionar una carpeta no incorpora sus pistas. Se omiten las pistas con protección DRM y los archivos que hayan cambiado desde la selección. El pie muestra el avance y permite cancelar. Las mediciones guardadas se actualizan en la biblioteca. Las temporales siguen sin guardarse y su reanálisis se interrumpe al salir del lote a una búsqueda global. El audio original y los decks cargados se conservan.

## Reanalizar solo una fila

Clic derecho en la canción → **Reanalizar esta pista**. También se abre con Control + clic en Mac o Mayús + F10 en la fila. Puedes cerrar con Esc sin hacer cambios. La operación se dirige al archivo concreto, incluso cuando aparece repetido en una playlist. Una pista aún sin guardar conserva el resultado solo durante la visita a esa carpeta. El análisis guardado anterior se conserva si falla la operación. Las correcciones manuales tienen prioridad y los decks en uso conservan su carga.

## Volver a analizar

Para recalcular incluso las pistas completas, elige **Acciones… → Reanalizar toda la biblioteca**. Se vuelven a medir BPM, tonalidad, pulso, primer tiempo y ganancia en cada archivo disponible, aunque tenga un análisis vigente. Las correcciones manuales siguen teniendo prioridad. Al cancelar, se conservan las mediciones ya confirmadas y los datos anteriores de las pistas aún pendientes. Si solo abriste una ubicación temporal, guárdala antes de usar esta opción.

Durante **Reanalizar toda la biblioteca**, el pie indica porcentaje y filas procesadas sobre el total, incluidos errores. La fila en curso se ilumina y una línea mate rodea cada resultado guardado durante esta pasada. El orden y la selección siguen bajo tu control. Cancelar conserva las mediciones confirmadas y el avance alcanzado. La tabla distingue las pistas sin tempo o tono de los errores de lectura en el resumen. Vuelve a cargar una pista si ya estaba en un deck antes de repetir su análisis.

Para revisar únicamente resultados incompletos, abre **Acciones… → Reanalizar pistas sin BPM o tono**. El programa revisa toda la biblioteca guardada, incluso si estás viendo una lista o tienes una búsqueda activa. Vuelve a calcular las pistas disponibles sin análisis, sin BPM o sin tono. Conserva los valores anteriores válidos, la ganancia y la rejilla manual. Las pistas completas se saltan. Al terminar, el aviso lateral muestra cuántas siguen sin BPM o tono. Si hay errores de lectura, se cuentan por separado. Espera a que termine el lote activo o cancélalo antes de volver a intentarlo. Si un archivo está desconectado, vuelve a conectarlo y actualiza la disponibilidad.

El analizador v5 revisa una vez los resultados anteriores para recuperar pulsos débiles cuando tres tramos coinciden. Solo completa posiciones ausentes compatibles con el tempo y las marcas conocidas. Mantiene el balance de bandas válido de v4 y los BPM, el tono y la fase válidos desde v3. Los análisis v1 y v2 también reciben la actualización de tempo y tono. Conserva la rejilla manual y los niveles compatibles. Cuando hay silencio, ruido o evidencia ambigua pueden quedar campos vacíos. El resultado se guarda para evitar repetir el cálculo en cada arranque. Puedes reintentarlo desde el menú. La estimación de BPM por sí sola no fija el primer tiempo.

El catálogo usa el esquema 13. Añade la procedencia de los datos y las marcas del archivo y conserva los análisis, historial, cola y listas anteriores. El analizador sigue en la versión 9. Guarda las posiciones individuales de los golpes de las pistas con tempo variable. Guarda la marca de protección por archivo y conserva los tres campos de EQ de la versión 7. Las pistas que el sistema identifica como protegidas se muestran con DRM y se excluyen de los reanálisis. Las bases anteriores se migran al abrir. Al migrar desde los esquemas 9, 10 u 11 se conserva el catálogo anterior en una carpeta privada. Las migraciones de versiones previas utilizan una copia temporal. EstudioCompases y los paquetes anteriores no pueden abrir el esquema 10. Las versiones anteriores no reconocen análisis posteriores a su versión. Si necesitas volver a una versión anterior, conserva antes una copia privada de la carpeta Library con la aplicación cerrada.

## Navegar por ubicaciones

Arrastra una carpeta desde el sistema a Biblioteca para explorarla temporalmente. Si arrastras una pista, se abre su carpeta y queda seleccionada. Las pistas aparecen primero. Al final de las canciones verás **Subir** y después las subcarpetas. Usa **Subir** para regresar dentro de la raíz elegida. La navegación no importa ni reproduce archivos. Entra con doble clic, Intro o Browse. Al subir desde una de las carpetas del lote vuelves a **Lote temporal**. En la raíz no hay fila para subir al directorio del sistema.

Al llegar a la primera canción, seguir girando hacia atrás mantiene la selección ahí, incluso con Shift. Para cambiar de origen desde la raíz de la biblioteca acoplada sin búsqueda, mantén **Shift** y pulsa **Browse**. Suelta Shift, gira para elegir y pulsa Browse para abrir. Repite **Shift + pulsar Browse** para cancelar. Una carpeta guardada se abre como ubicación temporal. Sobre una carpeta, Load te indica que pulses Browse para entrar. Sobre una pista, Load 1 o 2 la envía al deck correspondiente en pausa, si está disponible. Si está sonando, dos pulsaciones separadas del mismo Load en 600 ms confirman el reemplazo. Se conserva el audio previo hasta validar el archivo. La sustitución no arranca la reproducción.

## Orden de la tabla

La biblioteca abre en **BPM ↑**. Primero aparecen los tempos más bajos y al final las canciones sin BPM. Pulsa el título de una columna para ordenar por ella. Vuelve a pulsarlo para invertir el sentido. En el teclado, enfoca los encabezados con Tab, elige con ← o → y activa con Intro o espacio. La tabla muestra «…» para un cálculo pendiente, «—» para datos sin determinar o pistas temporales sin análisis, y «Error» si no puede preparar el archivo. Una corrección manual de tempo prevalece sobre el cálculo.

La vista de una playlist parte de su orden manual. Pulsa **#** para volver a ese orden y alternar entre los dos sentidos. Para mover entradas, usa **# ↑** sin filtros. Ordenar por otra columna no modifica la lista guardada.

**Acciones… → Ganancia automática al cargar** activa o desactiva la compensación para cargas posteriores durante la sesión. La columna **Gan. dB** sigue mostrando el ajuste sugerido. En el deck verás el valor aplicado o **Manual**. La pista que esté sonando conserva su nivel. Para continuar un lote cancelado, usa **Acciones… → Reanalizar pistas sin BPM o tono**.

## Buscar y preparar

- Elige **Todas** y pulsa **⌘F** en Mac para buscar en la biblioteca completa. Escribe partes del título, artista, álbum, género, nombre de archivo o carpeta inmediata en cualquier orden. Por ejemplo, `sion rug` encuentra una pista de «Madrugada» del género «Percusión». Admite hasta ocho fragmentos y 128 caracteres, con o sin tildes. Cada fragmento debe aparecer en algún campo de la misma pista. Desde una carpeta o lista, escribir cambia a **Todas** y mantiene el filtro de tonalidad si está activo. Al limpiar vuelves a la carpeta o lista anterior. Si la biblioteca está vacía puedes buscar en las pistas temporales. Historial, cola, Favoritas y Por revisar filtran su propio contenido.
- **Filtros** permite acotar los resultados. El encabezado muestra el total filtrado. Usa el trackpad o la barra vertical para recorrer toda la lista sin cambiar la selección. Las flechas y Browse pasan de la pista 100 a la 101 en la misma tabla. Load envía la pista seleccionada al deck elegido. El botón de ampliación muestra más filas y Escape restaura la cabina. También puedes arrastrar una fila al deck en pausa. También puedes pulsar **Cargar A** o **Cargar B**.
- En Cabina y en la Biblioteca ampliada, pulsa **☆** junto al título de una pista guardada. La estrella dorada **★** indica que ya está en Favoritas. Vuelve a pulsarla para quitar la marca. Puedes hacerlo aunque otra pista esté seleccionada o la canción esté cargada en A o B. La marca se conserva al cerrar la app. Si la pista es temporal, guárdala primero en Biblioteca.
- Abre **★ Favoritas** debajo de **Todas** en Orígenes para verlas juntas. El contador muestra el total guardado. Al quitar la estrella en esa vista, la pista desaparece de Favoritas y sigue en Todas.
- Pulsa **Nueva lista…**, escribe el nombre y guárdala. Elige una pista de la biblioteca y usa **Añadir a lista…** para seleccionar el destino. Abre la lista y usa **Editar lista…** para renombrarla o eliminarla. Una pista puede aparecer varias veces. **Subir** y **Bajar** cambian el orden de la aparición seleccionada.
- **Acciones…** permite quitar una aparición o retirar la referencia de la biblioteca. Revisa la confirmación. Los archivos originales permanecen intactos.

La extensión solo identifica candidatos. WAV, MP3, FLAC y M4A deben cumplir los límites del [lector](PHASE_0_FORMATS.md). Se admiten archivos locales mono o estéreo de 44,1 o 48 kHz, hasta 24 millones de frames. En macOS también puedes cargar MP3 de 32 kHz. La app los procesa a 48 kHz en memoria. Los códecs de MP3 y M4A dependen del sistema. Un archivo dañado o incompatible puede fallar al cargar.

Al abrir la versión 9 del analizador, la biblioteca revisa los MP3 antes rechazados sin frecuencia conocida y vuelve a medir las pistas incompletas de las versiones 5 a 8 una sola vez. Se incluye la falta de pulso o de primer tiempo aunque haya BPM y tono. Las referencias deben seguir disponibles y sin cambios. Se conservan los valores válidos, las rejillas manuales, las listas y las favoritas. Las mediciones completas de las versiones 5 a 8 se reutilizan. No necesitas importar de nuevo ni solicitar un reanálisis completo. Si falta evidencia suficiente, el campo queda vacío.

Si la velocidad cambia, el analizador puede guardar una secuencia de posiciones en muestras. Las dos ondas, la miniatura y las luces siguen esas posiciones. El BPM de la tabla sigue siendo una referencia global. Con estas pistas Sync solo ajusta el tempo. Si marcas una referencia manual en Rejilla, se usa tu rejilla uniforme. Restablecer el análisis original permite recuperar los tiempos variables.

### Sugerir la siguiente pista

Repite **Acciones → Sugerir siguiente con A** o **con B** para recorrer las tres mejores candidatas de ese deck. Si hay menos, solo verás las disponibles. El prefijo de la fila indica la posición y el total. Si una canción se repite en la cola, cuenta una sola vez. La tabla se desplaza hasta la sugerencia sin cambiar el orden. Al pasar de la última se vuelve a la primera.

La **energía estimada** mide la frecuencia y el contraste de los ataques en la parte activa de la pista, antes de aplicar ganancia o EQ. Una diferencia de hasta 0,08 en la escala de 0 a 1 se describe como similar. Se favorece la energía más cercana únicamente si coinciden el grupo de compatibilidad y la distancia de tempo. Si falta una medición en el grupo empatado o en el deck, se respeta el orden original de ese grupo en toda la lista.

Los análisis guardados antes de esta versión se conservan. Puedes usar **Reanalizar esta pista** con clic derecho para completar la energía de una candidata antigua. Con silencio o pocos ataques puede seguir apareciendo **Energía sin medir**. La pista del deck se mide al cargarla. La etiqueta describe actividad rítmica, sin cambiar el volumen ni la velocidad.

Elegir otra fila manualmente, cambiar la vista, cargar una pista o modificar el tempo o tono de referencia reinicia la selección. Avanzar en la reproducción no reinicia el recorrido. Si ya no se encuentra el archivo, la siguiente petición vuelve a comprobar las alternativas.

La sugerencia se calcula al pedirla, con el tempo efectivo de A o B y todas las pistas de la vista filtrada. Incluye listas y carpetas guardadas. En una ubicación temporal, guarda primero las referencias. Excluye los archivos de ambos decks, las filas que el catálogo marca como no disponibles y las que no tienen BPM. Si hay una rejilla manual, su tempo tiene prioridad.

Con Key se usa el tono de origen. Sin Key se estima el tono transpuesto si está a un cuarto de semitono o menos de una nota. Dentro del 4 % del tempo de referencia se prefieren el mismo tono, su relativo y una cuarta o quinta del mismo modo. Después se busca cercanía de tempo dentro del 4 %, hasta el 8 % y finalmente en el resto. En caso de empate se compara la energía y, a igualdad de condiciones, se conserva el orden de la tabla. Si falta una tonalidad fiable, el criterio es solo tempo. El pie indica los BPM de la candidata menos los de la referencia. Vuelve a pedir la sugerencia si has movido el tempo desde entonces.

## Recuperar y guardar

**Última sesión…** ofrece **Guardar sesión actual…**, **Revisar y restaurar en pausa…** y **Eliminar sesión…**. Guarda solo los decks seleccionados con pistas incorporadas a la biblioteca. Si ya existe una sesión, revisa A/B antes de reemplazarla. La restauración permite elegir decks vacíos y deja las pistas en pausa. Cancelar conserva la cabina.

Si una unidad se desconecta, se conservan las referencias. Al volver a conectarla selecciona **Filtros → Actualizar disponibilidad**. Revisa **Por revisar** para localizar los archivos ausentes. Usa **Localizar…** para elegir el archivo original y confirmar la coincidencia. Una revisión diferente invalida la posición guardada. Si un archivo se abre mediante otra ruta, elige su referencia registrada antes de guardar. Si cambia su identidad al volver a montar una unidad, puede hacer falta localizarlo otra vez. La sesión guarda pistas y posiciones. Los niveles, la salida, los efectos, los pads y el mapa MIDI no forman parte del guardado.

La base pertenece a la cuenta del sistema. En macOS su ubicación base es `~/Library/Application Support/DJ Desktop/Library/catalog.sqlite3`. La app guarda referencias y metadatos, sin copiar audio. Consulta [Uso](USO.md) para la cabina y la salida.


## Privacidad y recuperación

**Filtros → Vaciar biblioteca…** requiere confirmación y elimina las referencias, listas, reglas, cola, historiales y la sesión guardada. No modifica los originales ni vacía los decks en uso. La memoria de Hot Cues y loops se conserva por separado en `Settings/marks.sqlite3`, incluso si vacías la biblioteca. El catálogo local contiene rutas y títulos y no está cifrado por la aplicación. No lo compartas junto con el código.

Si la base está ocupada, cierra la otra operación y vuelve a abrir DJ Desktop cuando termines tu sesión. Si no hay espacio, libera espacio antes de reintentar. Si el catálogo no abre, todavía puedes usar **Carpeta…**. Ante un aviso de migración o corrupción, no borres la base ni la carpeta de respaldo `catalog.sqlite3.before-migration`. Con la aplicación cerrada, conserva una copia privada del directorio completo antes de revisar el problema. La aplicación no reemplaza automáticamente una base dañada.

### Copia automática al actualizar desde el esquema 12

Junto a `catalog.sqlite3` queda `catalog.sqlite3.before-v13/library.sqlite3`. Si el nombre está ocupado se utiliza un sufijo numérico. La copia se crea una vez y contiene el catálogo anterior a la actualización. No se actualiza cuando guardas más pistas. **Vaciar biblioteca no borra ese respaldo privado.** Conserva títulos y rutas de las referencias antiguas. No incluye audio.

Se requiere un volumen con enlaces duros. Si se interrumpe la actualización y queda `catalog.sqlite3.before-migration`, cierra la aplicación y conserva esa carpeta por separado antes de reintentar. No sustituyas el catálogo activo con una copia más antigua.

## Contrato de importación por carpetas

Al soltar o elegir varios elementos se mantiene un origen temporal navegable. Se recorren en segundo plano las carpetas y subcarpetas elegidas, sin seguir enlaces ni incluir archivos ocultos. Una canción suelta no autoriza explorar sus hermanas. La vista de una sola pista mantiene el comportamiento anterior. Al entrar y volver dentro de un lote se conservan trabajo y marcas. Al reemplazar el lote se invalidan los resultados anteriores. Los decks siguen apuntando a una sola fila. Solo la confirmación explícita guarda referencias por carpeta de origen con sus mediciones en SQLite.

Probar con silencio en árboles separados y anidados, archivos repetidos, homónimos, ocultos, dañados y ausentes, cancelación y reapertura. Verificar selección con modificadores, filtros y orden, «Subir», entrada de Browse y Load, vista acoplada y ampliada. La selección parcial debe excluir el resto del lote. La importación completa debe incluir descendientes aunque no se abra su carpeta. Se mantienen las exclusiones por DRM.

Un mapa de pulsos dañado queda pendiente de medición al volver a abrir la biblioteca. Se conservan la corrección manual y los datos válidos. Una pista que se midió correctamente pero no ofreció evidencia de pulso sigue siendo un resultado válido.

## Copiar la biblioteca o recuperar una copia

En Mac, el paquete Preanalisis incluye `dj_catalog_copy` al lado de la aplicación. Esta herramienta de Terminal crea un catálogo independiente dentro de **una carpeta que aún no exista**. Elige un destino privado en un disco local compatible con enlaces duros. El respaldo conserva el esquema 9, 10, 11, 12 o 13 del original.

Para guardar el estado de tu biblioteca, ejecuta el siguiente ejemplo desde la raíz del proyecto. Puedes cambiar el nombre de la carpeta de destino en cada ocasión.

```sh
base="$HOME/Library/Application Support/DJ Desktop"
build/package/Preanalisis/dj_catalog_copy "$base/Library/catalog.sqlite3" "$base/Respaldo 01"
```

Para recuperar ese respaldo en una carpeta nueva y comprobarlo sin reemplazar la biblioteca activa, usa el mismo programa con el archivo de la copia como origen.

```sh
build/package/Preanalisis/dj_catalog_copy "$base/Respaldo 01/catalog.sqlite3" "$base/Library recuperada"
```

Para recuperar el estado anterior a la actualización, puedes usar el archivo `library.sqlite3` de `catalog.sqlite3.before-v13` como origen. El resultado se llama `catalog.sqlite3`. La herramienta comprueba la estructura, las referencias y la integridad de SQLite. No activa la copia por sí sola. Si decides cambiar de biblioteca, cierra DJ Desktop, conserva la carpeta Library actual completa con otro nombre y solo entonces cambia el nombre de la carpeta recuperada a Library. Al abrir, una base antigua se actualizará al esquema actual.

Se conservan las referencias, metadatos, análisis, rejillas, listas, favoritas, cola y sesión guardada. No se incluyen archivos de audio, Hot Cues, preferencias, mapas de la consola o proyectos de Compases. Si trasladas la copia a otro Mac, los archivos referenciados deben seguir en las mismas ubicaciones o volver a vincularse. Los títulos y rutas de tu catálogo son privados.

La copia incluye solo cambios confirmados. SQLite puede necesitar acceso a sus auxiliares si el origen externo sigue en modo WAL. No retires ni separes esos archivos del original. Los respaldos generados por la herramienta son autónomos. Si no hay permisos, falta espacio o el catálogo no es válido, conserva el origen intacto y revisa el mensaje antes de reintentar.

## Copiar ajustes y marcas

La misma herramienta admite una segunda operación independiente de la biblioteca. Copia la vista y los colores de los decks, el modo de color de las ondas y la visibilidad de loops guardados, el modo de EQ, la curva del crossfader y las marcas disponibles en `Settings`. Se conservan las marcas de entrada y salida, los ocho Hot Cues, el último loop y los cuatro loops con nombre de cada pista. Solo se incluyen las preferencias presentes. Necesitas un archivo de marcas de la versión 3 o 4 o al menos una de las cuatro preferencias compatibles.

Para que todos los archivos correspondan al mismo momento, termina tu sesión y cierra DJ Desktop antes de hacer la copia. Usa rutas locales sin enlaces y una carpeta de destino nueva, fuera del origen. En Mac, desde la raíz del repositorio, puedes hacer la copia con estos comandos.

```sh
base="$HOME/Library/Application Support/DJ Desktop"
build/package/Preanalisis/dj_catalog_copy --settings "$base/Settings" "$base/Ajustes 01"
```

Para comprobar y recuperar el respaldo en otra carpeta sin tocar el perfil actual, usa la copia como origen.

```sh
build/package/Preanalisis/dj_catalog_copy --settings "$base/Ajustes 01" "$base/Ajustes recuperados"
```

La carpeta recuperada queda separada. Para usarla en un perfil nuevo que aún no tenga una carpeta `Settings`, elige esa ruta como destino. Si ya existe, la herramienta se detiene y la conserva. Nunca fusiona perfiles ni reemplaza ajustes existentes. Si detecta preferencias dañadas o una base incompatible, la operación falla en conjunto.

La copia puede contener identificadores privados y nombres de loops. Guárdala en un lugar privado. Las marcas se aplican a la misma identidad de pista, tamaño y fecha. Trasladar los medios a otra unidad puede requerir volver a vincularlos. La salida de audio, el mapeo MIDI, los montajes de Compases, los pads, las grabaciones y los archivos de música se quedan fuera. El catálogo se copia con la operación anterior.
