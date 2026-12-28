# Preparar y repetir una mezcla

Propuesta conjunta para Mac, pendiente de aprobación de Kevin. Abarca cuatro tareas del [benchmark](../BENCHMARK.md). La [interfaz de Roll y sugerencias](siguiente-cabina.md) ya tiene autorización por separado.

## Dónde encontrar cada función

| Quiero… | Acceso | Qué cambia en pantalla |
|---|---|---|
| Volver a encontrar lo que sonó | Orígenes → Historial | Tabla en orden de salida al máster, con hora y deck |
| Preparar una selección que se actualice sola | Filtros → Nueva lista inteligente… | Reglas con recuento y una sección en Orígenes |
| Ajustar cómo entran A y B | Clic derecho en el crossfader → Curva | Una marca junto a la opción aplicada y su nombre en la ayuda del deslizador |
| Recordar varios fragmentos de la misma pista | Atajos del deck → Mis loops… | Cuatro posiciones con nombre, punto de entrada y duración |

Se conservan las alturas de la biblioteca y el mezclador, el ancho del plato, las dos filas de pads y el recorrido completo del crossfader. Ninguna de estas acciones carga un deck, inicia Play o cambia el orden de A continuación por sí sola.

## Historial

En Orígenes, colocar **Historial** después de Por revisar. La primera vez muestra «Guarda en este Mac las pistas de Biblioteca que suenen en el máster» y **Activar para esta sesión**. El registro termina al cerrar la app o al elegir **Detener historial**. Conservar los registros anteriores. **Última sesión** sigue restaurando decks en pausa por separado.

**Historial · Hoy, 21:10 ▾**

| N.º | Hora | Deck | Título | BPM | Tono |
|---|---|---|---|---:|---|
| 1 | 21:11:06 | A | Alfa | 120,00 | Do |
| 2 | 21:13:38 | B | Beta | 122,00 | La m |

El selector de sesión ocupa el encabezado actual del origen. Si falta ancho, muestra «Hoy, 21:10 ▾» y conserva el nombre completo en la ayuda. Las entradas usan la hora del primer envío al máster. La fila aparece después de diez segundos de reproducción de esa carga con señal del deck en la mezcla principal. La escucha por PFL sola, el canal cerrado, el transporte en pausa y el silencio no suman. Un loop, una pausa o mover un fader no crean otra entrada. Volver a cargar el archivo permite otra aparición.

El contador muestra las apariciones confirmadas en la sesión elegida. Vacío activo «Aún no hay pistas con 10 s en el máster». Mientras se consulta, «Abriendo historial…». Un archivo desconectado conserva su fila y la hora. Permitir localizarlo y bloquear la carga hasta verificarlo. Ante fallo de guardado, «Historial detenido. Revisa el espacio disponible». Mantener la mezcla en curso. **Acciones → Borrar este historial…** confirma fecha y cantidad y elimina solo las entradas de esa sesión. Guardar referencias y tiempos exclusivamente en el catálogo local, sin grabar audio.

**Comprobación.** Nueve segundos de máster más un minuto solo en cascos dan cero entradas. Un segundo adicional con señal en el máster completa la primera. Comprobar dos decks simultáneos, cierre, relectura, borrado y ausencia de escrituras en el hilo de audio.

## Listas inteligentes

**Filtros → Nueva lista inteligente…** abre un formulario de una columna. El origen siempre es la biblioteca guardada completa. Aplicar todas las condiciones seleccionadas juntas. Una condición vacía se ignora.

```text
Nueva lista inteligente
Nombre       [ Apertura                        ]
BPM          [ 118,00 ]     a      [ 124,00 ]
Tono         [ Cualquiera                    ▾ ]
Género       [ Cualquiera                    ▾ ]
             [ ] Solo favoritas
             [✓] Solo disponibles

18 coincidencias        [ Cancelar ] [ Guardar ]
```

Admitir coma o punto como separador decimal, límites inclusivos y valores de 30 a 300 BPM según la rejilla del proyecto. El valor corregido por el DJ tiene prioridad. Si se exige tono o BPM, omitir las pistas sin ese dato. Validar nombre, al menos una condición y el orden del intervalo. Durante el cálculo mostrar «Contando…». Descartar recuentos anteriores si se modifica otro campo. Permitir guardar una regla válida con cero coincidencias. Mantener el borrador ante fallos.

Mostrar **Listas inteligentes** bajo las listas manuales solo cuando exista al menos una regla guardada. Cada fila muestra nombre y cantidad. Un cambio de análisis, favorita o disponibilidad actualiza el resultado y conserva el foco por pista. El orden inicial es BPM ascendente. Los filtros temporales y la búsqueda afinan la vista sin modificar la regla. **Filtros → Editar esta lista…** permite cambiar las condiciones o borrar la regla con confirmación. No ofrecer reordenación manual ni quitar una aparición de un resultado dinámico.

**Comprobación.** Con el ejemplo, 118 y 124 entran y 124,01 queda fuera. Tras corregir a 123, esa pista aparece una sola vez. Probar cero resultados, paginación, reapertura y que borrar la lista conserva los archivos, sus marcas y la cola.

## Curva del crossfader

Con foco en el deslizador, **Mayús + F10** abre el mismo menú que el clic derecho. El botón secundario nunca mueve el tirador. La ayuda y el nombre accesible indican «Crossfader A a B · Lineal · Mayús + F10 para elegir curva». Mantener las flechas, el arrastre y los extremos A/B tal como están.

| Opción | Qué se oye |
|---|---|
| ✓ Lineal | Mezcla actual. En el centro, cada canal aporta el 50 % de su amplitud. |
| Potencia constante | En el centro, cada canal aporta alrededor del 71 %. |
| Corte | A y B entran rápidamente desde los extremos. En la zona central los dos canales pasan completos. |

Indicar en la ayuda de Corte y Potencia constante que dos pistas simultáneas pueden subir el nivel del máster. No aplicar al pasar el puntero. Al confirmar, conservar la posición, suavizar la transición y marcar la curva cuando el motor la confirme. Guardar la preferencia global local. Si falla el guardado, indicar «Curva aplicada solo en esta sesión». Si falla la orden, mantener la marca anterior. La curva afecta a la mezcla principal y a los destinos que la escuchan. La señal PFL pura se mantiene independiente.

**Comprobación.** En ambos extremos solo pasa el deck correspondiente. Cambiar la curva con el fader en el centro conserva su posición y evita saltos bruscos. Probar recuperación de una preferencia inválida con Lineal, Escape sin cambios y retorno del foco.

## Mis loops

Añadir **Mis loops…** al final de Atajos, después de una separación. Mantener las acciones anteriores y **Mayús + Loop** para el último intervalo automático. El panel se identifica por el deck y la pista. La duración y el punto de entrada se muestran siempre, incluso si se recorta el nombre.

```text
Mis loops · Deck A · Alfa
1   Entrada      00:12.50    4 beats     [ Activar ] [ … ]
2   Corte        01:03.25    ½ beat      [ Activar ] [ … ]
3   Libre                           [ Guardar loop actual ]
4   Libre                           [ Guardar loop actual ]
                                                [ Cerrar ]
```

**Guardar loop actual** requiere un archivo identificado y un loop activo confirmado. Si falta, explicar «Activa un loop y vuelve a Mis loops». Roll nunca se guarda como loop. Proponer «Loop 3» en la tercera ranura y permitir editar el nombre. En **…** ofrecer Renombrar, Reemplazar por el loop actual y Borrar. Reemplazar y borrar piden confirmación con el nombre. Borrar una memoria conserva el intervalo que está sonando y el último loop automático.

Abrir el panel o cargar una pista no activa nada. **Activar** recupera el intervalo en avance o reversa y respeta la pausa. Mostrar «Activo» y el verde de loop solo si el intervalo coincide con el confirmado por el motor. La onda conserva una sola franja verde. Si un archivo cambió, bloquear activaciones obsoletas. Si cambia la pista mientras se edita, descartar la operación. Al fallar la escritura, mantener el estado anterior y ofrecer «Reintentar».

**Comprobación.** Conservar cuatro memorias y el último loop automático al reabrir. Probar un intervalo manual, uno fraccionario, el mismo archivo en ambos decks y reemplazo de pista con un menú abierto. Los ocho Hot Cues se conservan.

## Aplicación nativa y revisión

- Reutilizar `BrowserSources`, `BrowserTable`, `BrowserDialog` y los menús de `TrackBrowser`. Insertar la operación de memoria en `DeckPads::showShortcuts` y la de curva en el deslizador de `MixerView`. Cualquier resultado asíncrono se muestra solo si sigue vigente la pista, sesión o consulta correspondiente.
- Conservar los colores de `CabinetStyle`. Fondo `kWell`, controles `kPanel`, texto `kText` y `kSecondary`, foco `kFocus`, errores `kDanger`, decks `kDeckA` y `kDeckB`, loop activo `kLoopActive`. Acompañar cada color de un nombre o marca. Usar `numberFont` para horas y cifras. Cuerpo de 14 puntos, tabla de 12–13 y títulos de 18. Separación entre grupos de 12 puntos y controles de formulario de 40 de alto.
- A 1280 × 800 y 1920 × 1080, usar un ancho de 440 puntos para reglas y 520 para memorias. A 960 × 660, limitar el panel al interior de la ventana con margen de 16 puntos y desplazar el cuerpo si hace falta. Mantener acciones de cierre visibles. Validar a 1× y 2× con nombres largos, 0 y 1000 coincidencias, un archivo perdido y un error de escritura.
- Tab recorre campos y acciones, flechas navegan filas, Intro confirma la acción enfocada y Escape cancela y devuelve el foco. Los menús identifican deck y ranura para lectores de pantalla. El número de coincidencias se anuncia al estabilizarse. Contraste mínimo de 4,5 a 1 en texto normal y 3 a 1 en foco y estados de controles.

Propuesta de diseño original con Impeccable 4.13.20 en modo Operate por lectura directa. Se revisaron la interfaz JUCE existente y las capturas locales de la entrega SaltosCola. El lanzador y la guía de planificación no están en la instalación local. La comprobación de las cuatro funciones nuevas requiere su implementación y QA independiente.
