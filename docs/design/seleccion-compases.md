# Compases · Seleccionar, mover y copiar con un gesto

Kevin aprobó para Mac la [edición de grupos](../PLAN_SELECCION_COMPASES.md), el borrado protegido del Banco y los gestos de selección, copia y pintura. La selección queda siempre activa. Retirar los tres botones **Pintar**, **Seleccionar** y **Borrar** de la [pantalla actual](../COMPASES.md). El espacio liberado sirve para mostrar cuántos clips están seleccionados y una pista breve sobre el gesto disponible. Kevin también aprobó la ampliación de **Tomar de A/B** y el transporte interno con destino PFL o Máster.

```text
[ Vista completa ▾ ]   3 clips       ⌘ + arrastrar para duplicar
[ Compás 2       ▾ ]                 ⌘ + arrastrar para pintar
```

Son dos estados de la misma fila. La ayuda cambia según el punto de inicio, sobre una pieza o sobre un hueco. Si el usuario trabaja con teclado, **Ayuda** detalla los gestos y las acciones equivalentes.

## Dos selecciones independientes

| Gesto | Banco | Línea de tiempo |
|---|---|---|
| Clic | Elige una toma | Elige una aparición. En un hueco sitúa el cursor y limpia la selección de clips |
| ⌘ + clic | Añade o quita una toma | Añade o quita una aparición, incluso en otro carril |
| Mayús + clic | Selecciona desde la última fila elegida | Selecciona el intervalo desde el clip de referencia hasta el pulsado y los carriles entre ambos |
| Arrastrar desde un hueco | Sin cambio | Dibuja un marco. Se seleccionan los clips que toca por dentro. Con Mayús conserva también la selección previa |
| Arrastrar desde una pieza | Inserta las tomas elegidas en orden | Desplaza el clip o el grupo marcado |
| ⌘ + arrastrar | Mantiene la inserción en orden | Desde un clip, duplica. Desde un hueco, pinta |
| ⌥ + arrastrar | Sin cambio | Borra por trazo solo las apariciones tocadas |
| ⌘ + A | Todas las tomas | Todos los clips del patrón actual. Indicar cuántos quedan fuera del compás visible |
| Eliminar o Retroceso | Abre la confirmación para borrar del Banco | Quita las apariciones elegidas del patrón y conserva las tomas |

El foco decide qué colección recibe los atajos. En un campo de texto se edita el texto. Con Tab se llega al Banco y a la línea. Con flechas se recorre el Banco y con Mayús + flechas se amplía el rango de filas. En la línea se mantienen las flechas para trasladar y Mayús + flechas para mover solo el cursor. Esc cancela un gesto sin alterar la selección previa. Sin gesto, Esc despeja la selección enfocada.

## Mover o copiar una frase

Arrastrar cualquier clip marcado conserva el grupo desde el primer movimiento. Un clic sin arrastre sobre ese clip lo deja como única selección al soltar. La distancia desde el puntero al comienzo del clip agarrado se conserva. **Ajuste** determina el desplazamiento de la referencia y se aplica un único desplazamiento horizontal y vertical al resto. No redondear cada clip por separado. Las flechas mueven un paso de Ajuste o un carril por vez.

Por ejemplo, con Ajuste de un tiempo, una pieza en el carril 1 a 1.2.1 y otra en el carril 3 a 2.1.3 pasan a 1.3.1 y 2.2.3 al pulsar →. Al pulsar ↓ quedan en los carriles 2 y 4. Otra pulsación de ↓ se rechaza para las dos piezas.

- Durante el gesto se ven las siluetas de origen y la posición propuesta de **cada** pieza. El estado muestra «3 clips · +2 tiempos · ↓ 1 carril». Un contorno discontinuo y el mensaje «Ocupado · carril 2 · 3.1.1» señalan el destino que impide soltar. Fuera de los límites, «El grupo no cabe en el patrón». No tapar la posición conflictiva con el texto.
- Validar el resultado completo ignorando las posiciones que el propio grupo deja libres. Admitir extremos contiguos. Si una pieza toca por dentro una ajena, falta una toma, cambia el patrón o alguna pieza sale de los cuatro carriles o la duración, rechazar **todo**. Ni recortar ni empujar las otras piezas.
- Tras soltar, conservar selección, distancias, recortes, intensidades y duración. Un solo **Deshacer** revierte la pasada y **Rehacer** la restaura. Los bloques vinculados mantienen el mismo patrón. Al cambiar de patrón o proyecto limpiar selecciones obsoletas.

Con **⌘ + arrastrar** desde una pieza seleccionada, conservar los originales a plena intensidad y mostrar las copias con un pequeño signo + y «Copiar 3 clips». Si se empieza sobre un clip sin seleccionar, copiar solo ese clip. Los originales siguen ocupando sus posiciones al validar el destino. Un choque invalida la copia completa y deja la selección anterior intacta. Al confirmar, seleccionar las copias. **Duplicar** y **⌘ + D** hacen lo mismo justo después del final del grupo, conservando también los huecos interiores.

## Pintar y borrar mientras se arrastra

- Tomar el punto de origen y los modificadores al pulsar. Distinguir clic de arrastre con el umbral de JUCE antes de cambiar la selección o editar el proyecto. Si ⌘ se suelta a mitad del gesto, mantener su función hasta soltar el ratón. Esc y pérdida de foco descartan la previsualización. Al terminar vuelve a quedar activa la selección.
- **⌘ + arrastrar desde un hueco** repite una única toma del Banco en las posiciones libres recorridas, respetando su duración y el **Ajuste** elegido. Mantener la vista de compás y el zoom, sin saltar a otra escala. Al cruzar una pieza ocupada, conservarla y seguir pintando en los huecos que admitan la toma completa. Volver sobre una celda no la duplica. Un clic con ⌘ sin arrastre sobre un hueco no escribe nada. Con cero o varias tomas seleccionadas, mostrar «Elige una toma del Banco para pintar».
- **⌥ + arrastrar** mantiene el borrado por pincel. Señalar con un trazo y «Quitar 3 clips» todas las apariciones tocadas antes de confirmar al soltar. Un clic aislado con ⌥ no borra. Nunca afectar al Banco ni a los clips que estén seleccionados pero queden fuera del trazo. Eliminar y Retroceso siguen quitando la selección enfocada.
- **Intro** en la línea y **Añadir en el cursor** permiten colocar una o varias tomas por teclado. **Deshacer** revierte un trazo completo, una duplicación o una inserción por lote. Un gesto sin cambios no consume historial.

## Usar varias tomas del Banco

Arrastrar las tomas marcadas al montaje o pulsar **Añadir en el cursor** las coloca una detrás de otra en el mismo carril, de arriba abajo según el orden del Banco. Solo se ajusta el inicio de la primera. Intro sobre el Banco hace lo mismo. La vista previa muestra todas las piezas antes de soltar. Si una no cabe o falta, no se añade ninguna. Al confirmar, las apariciones nuevas quedan seleccionadas juntas para moverlas. La selección del Banco se conserva.

**PFL** de una toma y el gesto de pintar requieren una sola toma. **Golpe**, **Dividir** y **Quitar tramo…** requieren un solo clip. Al deshabilitarlos explicar el motivo en la ayuda y el nombre accesible.

## Borrar sin confundir tomas y apariciones

En el encabezado de Banco, **Banco · 3** a la izquierda y **Borrar…** a la derecha. El botón queda deshabilitado sin selección. Para una toma o varias, el diálogo identifica el proyecto y las tomas por nombre, con desplazamiento si hace falta.

| Caso | Mensaje y acción |
|---|---|
| Todas libres | «¿Borrar 3 tomas del Banco de Montaje 01? Los archivos originales se conservan». **Cancelar** con foco inicial y **Borrar 3 tomas** |
| Alguna en uso | «No se borró ninguna toma. Origen se usa en Base y Variante». Enumerar tomas y patrones, incluidos los que no están en la secuencia. **Cerrar** mantiene la selección |
| Mientras se guarda | «Guardando Banco…». Impedir doble envío y cambios incompatibles |
| Error o revisión antigua | Conservar contenido y selección. «El Banco cambió. Selecciona las tomas de nuevo» o «No se pudo guardar. Reintenta» |
| Banco vacío | «Crea un sonido o graba una toma». Mantener Crear sonido y las fuentes de captura |

**Borrar del Banco** retira referencias del proyecto, sin modificar canciones fuente, grabaciones originales, audio enviado a un deck ni otros proyectos. Conservar el material necesario para Deshacer. Al confirmar, enfocar la fila siguiente o la anterior si era la última. En la línea, el botón actual **Quitar clip** cambia a **Quitar 3** cuando hay tres seleccionados. El título accesible dice «Quitar 3 clips del patrón. Conservar las tomas». Una sola operación de historial por lote, incluida la retirada del Banco.

## Traslado a JUCE y aceptación

- Aprovechar `ClipPanel`, la selección múltiple de `juce::ListBox`, `ClipTimeline` y el historial de `ClipStudio`. Conservar la identidad de cada aparición, aunque dos usen la misma toma. Revalidar la versión al soltar y al confirmar el borrado. Limitar las ediciones a la interfaz y el trabajador del proyecto, fuera del callback de audio.
- En el ancho mínimo del Banco de 175 puntos reservar 72 para **Borrar…** con separación de 4. Usar 26 puntos de alto y descontar el alto adicional solo de la lista desplazable. Colocar el recuento a continuación de **Vista completa** y alinear la ayuda al extremo derecho. Los avisos de colisión tienen prioridad en el pie. No desplazar PFL, el transporte ni los envíos.
- Conservar el color de origen. Marcar cada selección con el borde actual de 2 puntos en `kFocus` y el recuento, el foco con una segunda señal en el área activa y los destinos inválidos con `kDanger` más trazo discontinuo. Anunciar las cantidades, el desplazamiento final y los errores. Evitar anuncios repetidos durante el arrastre.
- Comprobar en 960 × 660, 1280 × 800 y 1920 × 1080 a 1× y 2×. Probar el grupo de dos piezas del ejemplo, cambios de compás, huecos, extremos, Esc, patrón vinculado, una toma ausente, borrado mixto bloqueado, selección completa, Deshacer/Rehacer, fallo de escritura y reapertura. Verificar que eliminar con foco en una colección nunca modifica la otra por accidente.
- Probar ⌘ + clic sin duplicar, copia de tres clips atravesando un hueco, rechazo de una copia sobre sus originales, pintura iniciada en un hueco y extendida sobre una pieza, soltado temprano de ⌘ y cancelación de un borrado por trazo. Verificar que cada final de gesto devuelve el control a la selección y conserva el Ajuste.

Diseño con Impeccable 4.13.20 en modo Operate, lectura directa de la guía local y revisión de la captura JUCE de Compases a 960 × 430 dentro de la cabina compacta. La propuesta aún requiere implementación y pruebas nativas.

## Tomar de A o B · Duración del recorte

Ampliación aprobada por Kevin para Mac. Mantener el formulario de cada deck y sus cuatro pasos iniciales. En **Duración** conservar 1, 2, 4, 8 y 16 pasos y añadir **32 pasos · 2 compases**, **64 pasos · 4 compases** y **Otra cantidad…**. Esta última opción abre un campo para escribir cualquier número entero entre 1 y 128. **Crear sonido** conserva sus cinco duraciones.

```text
Tomar del deck A
Desde 00:12.50 del audio original. Deck en pausa.

Nombre             [ Recorte                       ]
Duración           [ Otra cantidad…              ▾ ]
Pasos · 1 a 128    [ 24                            ]
24 pasos · 3,00 s a 120 BPM

[ Probar en PFL ]       [ Cancelar ] [ Añadir al banco ]
```

- **Una medida común.** Un paso equivale a un cuarto de tiempo del proyecto. Mostrar la duración al cambiar el valor. A 120 BPM, 32 pasos duran 4 s, 64 duran 8 s y 128 duran 16 s. Reutilizar la conversión de pasos a muestras del proyecto para la escucha en PFL y el guardado.
- **Entrada.** Al elegir Otra cantidad, enfocar el campo con la duración anterior seleccionada. Usar el segundo editor de `ClipForm` y ocultarlo al volver a una duración de la lista. Conservar nombre, posición inicial y elección al corregir errores. La etiqueta de rango y la duración deben estar disponibles para lectores de pantalla. Tab avanza, Intro confirma si el dato es válido y Esc cancela.
- **Errores.** Con el campo vacío, decimal o fuera de rango, indicar «Escribe un número entero de 1 a 128». Si falta audio, «No queda audio suficiente. Elige menos pasos o retrocede el deck». Impedir tanto la prueba como el guardado de un intervalo inválido. Si se cambia la duración durante la prueba, detener PFL. Un cambio de pista, posición o proyecto invalida el recorte. No rellenar con silencio ni acortar el fragmento.
- **Banco y patrón.** Permitir guardar un recorte más largo que el patrón actual. Para 33 pasos en un patrón de dos compases, avisar «Para colocarlo, amplía el patrón a 3 compases». Calcular el mínimo redondeando los pasos hacia arriba a compases completos. La duración del patrón se conserva. Si solo falta espacio desde el cursor, ofrecer «Coloca el cursor antes o amplía el patrón».
- **Límite confirmado con planificación.** Antes del cambio, el recorte de deck admitía hasta 16 pasos y el motor limitaba la copia a 4 s. El máximo propuesto de 128 pasos equivale a los ocho compases de `Arrangement`. A 60 BPM, el mínimo del proyecto, son 32 s. A 48 kHz coincide con el límite de 1.536.000 muestras por canal de `ClipFiles`. Actualizar las validaciones de recortes de deck en la aplicación, el motor y el almacenamiento al integrar.
- **Pruebas.** Revisar los dos decks con 1, 17, 32, 33, 64 y 128 pasos, 0 y 129, fin exacto del archivo y una muestra insuficiente. Comprobar la preescucha simulada, el guardado y la reapertura de los recortes, el paso de duración escrita a fija y los avisos del patrón. Verificar las tres anchuras de cabina y las escalas 1× y 2×.

## Play interno de Compases y destino de escucha

Diseño aprobado por Kevin para Mac. Escuchar el montaje en bucle desde Compases sin ocupar A ni B. El destino se elige solo para **Patrón actual** o **Secuencia**. Los botones superiores de reproducción de los decks conservan su función.

### Barra inferior

Sustituir **Escuchar en PFL** por un selector de destino, un botón de transporte y el acceso al intervalo. Conservar Exportar WAV y Enviar a A/B a la derecha. Estos dos ejemplos muestran la misma barra en reposo y en reproducción. Los nombres de dispositivo son ilustrativos.

```text
[Patrón actual ▾] [Audífonos (PFL) ▾] [▶ Play   ] [Rango…]  USB · 1–2         [Exportar WAV…] [Enviar a A…] [Enviar a B…]
[Secuencia     ▾] [Máster          ▾] [■ Detener] [Rango…]  Mezclador · 1–2   [Exportar WAV…] [Enviar a A…] [Enviar a B…]
                                                           Público · Sin REC ni captura
```

- **Audífonos (PFL)** es el destino inicial. Conservar la elección al cambiar de patrón a secuencia dentro del montaje. Empezar en privado al abrir un proyecto o entrar de nuevo en Compases. Al elegir **Máster** mostrar de inmediato y durante toda la escucha «Público · Sin REC ni captura». La ayuda completa dice «El montaje se oirá junto con los decks en el máster. Queda fuera de la grabación y de las capturas». Mostrar el aviso también en el menú de destino antes de confirmar la elección. El cambio de opción por sí solo nunca emite audio.
- **▶ Play** repite directamente los compases usados del ámbito actual, desde el primero hasta el último, incluidos sus huecos interiores. **Rango…** reutiliza los controles de inicio y fin del formulario actual para elegir otro intervalo o volver a **Compases usados**. Confirmar el rango no inicia la reproducción. Mostrar el rango elegido en la ayuda del botón y el nombre accesible. Volver al rango automático al cambiar de proyecto, patrón o ámbito, o si deja de ser válido. Exportar y Enviar siguen teniendo su propia confirmación.
- **Preparando…** aparece en el pie durante el cálculo. El botón permite **Cancelar** y cambia a **■ Detener** cuando se confirma la escucha. Conservar la actualización de ediciones al dar la vuelta al bucle. Al detener, descartar cualquier resultado pendiente. Cambiar el destino, ámbito, patrón, proyecto o rango, volver a Cabina o perder la ruta detiene la escucha y exige otro Play. No cambiar el transporte de A/B.
- **Sin ruta.** Mantener seleccionado el destino solicitado. Mostrar «Sin ruta de audífonos» o «Máster sin salida», y ofrecer **Salida…** en el lugar de Play. Abrir el selector de salida existente solo a petición del DJ. No cambiar de par ni desviar la preescucha al público automáticamente. Al recuperar la conexión, volver a Play en reposo. En un montaje vacío, deshabilitar Play y explicar «Añade un clip al patrón» o «Añade contenido a la secuencia».
- **Banco y pruebas de sonido.** El botón PFL del Banco y **Probar en PFL** siguen siendo privados, incluso si el selector del montaje indica Máster. Impedir que dos escuchas usen el mismo reproductor a la vez. Durante la reproducción de un montaje, la toma individual no se convierte en otro botón de parada del máster. Indicar «Detén el montaje para probar una toma». Durante una prueba privada, mantener su botón de parada disponible.

### Composición y aceptación

Usar la guía Operate de Impeccable y el estilo de la cabina actual. En `ClipPanel::layoutStudio` mantener una fila de 28 puntos útiles en compacto. A 960 puntos reservar 125 para ámbito, 118 para destino, 88 para Play o Detener y 78 para Rango. Con la separación actual quedan unos 152 puntos para dispositivo y aviso. Si el nombre es largo, recortar solo el nombre del dispositivo y conservar siempre el par real. Usar dos líneas de 12 puntos para dispositivo y aviso, con la explicación completa en la ayuda y la descripción accesible. A 1280 y 1920 ampliar el selector de destino a 158 puntos y el transporte a 104. No quitar altura al editor. Usar `kSecondary` para la ruta, `kDanger` para el aviso público y `kFocus` para el foco. Acompañar cada estado con texto. Tab recorre ámbito, destino, transporte y rango. Espacio o Intro sobre el botón enfocado ejecuta una sola acción, sin apropiarse de las teclas de los decks.

Probar ambos ámbitos, los dos destinos, un dispositivo de nombre largo, pares 1–2 y 3–4, 960/1280/1920 y escalas 1× y 2×. Verificar desconexión y cambio de destino mientras se prepara y mientras suena. Con dispositivos simulados y datos numéricos, comprobar que PFL permanece privado, que Máster llega a la salida elegida sin entrar en REC ni en capturas, que la configuración de dispositivos permanece intacta y que ninguna ruta se reanuda sola. La aprobación visual no sustituye la comprobación de enrutamiento.

## Enviar un montaje a Sampler

Kevin pidió que la asignación quede guardada al cerrar. **Enviar a Sampler…** asigna un fragmento de Compases a uno de los ocho pads de A o de B. El usuario puede mantener su pista y preparar el fragmento sin interrumpir la mezcla.

### Elegir un destino

A 1280 y 1920 puntos, colocar **Enviar a Sampler…** en la barra inferior junto a **Enviar a A…** y **Enviar a B…**. En compacto, reservar 158 puntos al extremo derecho de la fila de patrón, después de **Nuevo patrón…**, para mantener visible la ruta de escucha y la advertencia del máster. El formulario conserva el ámbito actual y propone el intervalo usado, editable por compases.

```text
Enviar a Sampler
Patrón actual · Base · 120 BPM

Desde [ 1 ▾ ]  Hasta [ 2 ▾ ]     2 compases · 4,00 s
Deck  [ A ] [ B ]

[1 Libre] [2 Ocupado] [3 Libre] [4 Libre]
[5 Libre] [6 Libre  ] [7 Libre] [8 Libre]

Deck A · Pad 3 · Se conserva al cerrar
                        [ Cancelar ] [ Asignar a A · 3 ]
```

- Usar la distribución de ocho pads de la cabina. Cambiar de deck actualiza el color y la ocupación. No seleccionar una posición ocupada automáticamente. Distinguir **Libre**, **Ocupado** y **En uso** con texto. El foco tiene borde `kFocus` y el destino elegido fondo del deck con tinta `kWell`. Debajo mostrar el destino completo y la duración. En un pad ocupado, identificar el contenido anterior por su origen y nombre.
- El usuario puede sustituir una muestra cuando esté detenida. Mostrar **Reemplazar…** y confirmar «¿Reemplazar la muestra de A · 3?» con **Cancelar** enfocado. Un pad sostenido queda bloqueado con «Suelta el pad para reemplazarlo». Si todos están ocupados se permite elegir uno y confirmar, sin desalojar el primero.
- **Preparando muestra…** mantiene disponible Cancelar y bloquea otro envío. Si cambia el proyecto, el rango o el contenido del pad mientras se prepara, conservar la muestra anterior y pedir que se revise el destino. Si una toma falta, el intervalo está vacío o excede el límite admitido, explicar el motivo y conservar los campos. No truncar el recorte. Al confirmar, mostrar «Asignado a A · 3. Elige Sampler y mantén el pad».

### Usar la muestra

El envío no inicia reproducción ni cambia la pista, el transporte, el modo de pads, las marcas o la ruta de escucha. En **Sampler**, indicar la posición ocupada con el estado visual habitual y una ayuda como «A · Pad 3 · Compases · Base · 4,00 s». Mantener el pad repite el fragmento completo. Soltarlo detiene la muestra. Con **Shift + pad** se vacía la posición sin borrar el proyecto. Mantener el comportamiento de las muestras que ya se toman directamente de la pista.

Kevin pidió que el pad se conserve al cerrar. Guardar una copia local del rango por deck A/B y posición del 1 al 8, independiente de futuras ediciones y de la canción cargada. Mostrar «Se conserva al cerrar» antes de confirmar. Restaurar en silencio al abrir la aplicación. Al vaciarlo con Shift + pad, quitar también su asignación guardada. Comprobar al reabrir que los pads de A y B son independientes y que ninguno se dispara solo. Hasta ocho compases por pad. El motor actual toma referencias del audio del deck. Esta independencia requiere validación específica de propiedad y liberación de memoria fuera del hilo de audio.

### Traslado y pruebas

Reutilizar los controles de intervalo y la vista previa de duración de los envíos. Tab recorre el formulario, las flechas eligen entre los pads, Espacio selecciona y Esc cancela. El lector de pantalla anuncia deck, posición, estado y contenido. El formulario debe caber en 960 × 660 con las acciones siempre visibles. Verificar también 1280 × 800 y 1920 × 1080 a 1× y 2×.

Con datos sintéticos, probar los dos ámbitos, ambos decks, ocho destinos, cancelación al preparar y al reemplazar, pad activo, cambio de pista y de proyecto, pérdida de foco y desconexión simulada. Comprobar ausencia de reproducción al asignar y que al soltar se detiene solo la muestra elegida. Probar que un envío fallido deja tanto la muestra anterior como la pista reproducible.
