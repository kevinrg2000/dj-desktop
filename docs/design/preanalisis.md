# Análisis en Biblioteca y lectura de las ondas

Propuesta de interacción para JUCE. El DJ que prepara una carpeta debe poder elegir la fuente una vez y comprobar qué datos se usaron en cada pista, incluso si corrigió su rejilla. Se mantienen la cabina, las columnas y los controles de carga. Ejemplo ficticio con la preferencia del archivo seleccionada.

```text
Biblioteca    Buscar…      Filtros    Acciones…                 Cargar A   Cargar B
                                      Ganancia automática al cargar
                                      Fuente de análisis  ›   ✓ Preferir datos del archivo
                                      Reanalizar pistas…        Usar análisis de DJ Desktop

Título                   BPM       Tono      Gan. dB   Duración
Pista 07.flac      ▂▆▃   126,00    La m        −1,6       04:13
Pista 08.flac            124,00    Sol           …        05:36

Datos de la pista
Pista 07.flac · Analizada por DJ Desktop
Tempo         126,00 BPM             Manual
Rejilla       Primer pulso 00:00,46  Manual
Tono          La m                   Archivo
Energía       7/10                   Mixed In Key
Hot Cue 1     00:16,20 · Entrada     Serato · Azul
Hot Cue 3     01:04,80 · Corte       Manual
```

## Elección y lectura

- En `TrackBrowser::actionsMenu` añadir un submenú de `juce::PopupMenu` antes del reanálisis. Disponible incluso sin selección. Una sola opción marcada, con estado anunciado. Según el [plan aprobado](../PLAN_PREANALISIS.md), **Preferir datos del archivo** es la opción inicial. Guardar la elección global para próximas cargas y análisis, incluidos los de carpetas y lotes. Aviso breve en Biblioteca «Próximas cargas y análisis · Preferir archivo» o «Próximas cargas y análisis · DJ Desktop». Conservar el lote en curso y los decks cargados. La tabla muestra el último resultado confirmado hasta que se reanalice la pista.
- **Preferir datos del archivo** utiliza datos válidos y completa lo que falte con análisis local. Mantener juntos tempo y rejilla compatibles. Un BPM aislado no acredita un primer pulso. **Usar análisis de DJ Desktop** calcula tempo, tono, rejilla y energía sin usar los valores externos. En ambos modos mantener las mediciones locales de ganancia y EQ. Distinguir los datos externos solo informativos de los efectivos. Identificar Serato o Mixed In Key solo cuando la procedencia sea verificable. La energía etiquetada se muestra en su escala de origen, separada de la ganancia en dB y la estimación de energía de sugerencias.
- **Manual** tiene prioridad en cada ajuste y pad. Al reanalizar, respetar también los cues que el DJ eliminó deliberadamente. Mantener índice, nombre, posición y color de cada cue recuperado, incluso con huecos. En los pads existentes conservar número y estado. Usar el color importado como muestra junto al número, con nombre y tiempo completos en la ayuda y descripción accesible. Reservar los colores de deck para identificar A y B. El archivo original permanece intacto.
- En el detalle de selección de `BrowserLayout` mostrar un resumen compacto, por ejemplo «126,00 BPM · Manual · La m · Archivo · Energía 7/10». Conservar la información técnica en el detalle completo. Ofrecer **Datos de la pista** en el menú de fila de `BrowserTrackMenu` para consultar el desglose anterior sin cargar ni reanalizar. Reutilizar el detalle como texto de solo lectura, seleccionable y desplazable si excede el espacio. Un único botón **Cerrar**. Usar la identidad de la pista al abrir, incluso con filas repetidas o reordenadas. Omitir la acción sobre directorios. Incluir FLAC en los selectores compatibles y el campo Formato actual.

## Marca de análisis propio

En `BrowserTable::paintCell`, reservar 18 puntos en el extremo derecho de **Título**. Dibujar tres barras verticales centradas de 2 puntos de ancho y alturas 5, 12 y 8 en `kSecondary`, o `kText` con la fila seleccionada. El símbolo del ejemplo representa ese dibujo vectorial. Mantener a la izquierda la casilla de selección para guardar y en su columna la estrella o las letras A/B. Recortar el título con puntos suspensivos antes de la marca. Conservar el texto original para buscar y ordenar. Añadir «Analizada por DJ Desktop» a la descripción de fila, ayuda y **Datos de la pista**. Sin botón ni foco adicional.

La marca acredita que DJ Desktop completó su análisis para esa revisión, aunque falten BPM o tono fiables o se hayan usado etiquetas para algunos campos. Mostrarla también en duplicados y al reabrir resultados guardados. En carpetas temporales dura lo que dure el resultado en memoria. Leer solo etiquetas, editar la rejilla o iniciar un trabajo no otorga la marca. Al reanalizar, mantener el resultado previo vigente hasta que llegue el nuevo. Cancelar o fallar conserva ese resultado. Retirar la marca si cambia el archivo. Mantener por separado el indicador de progreso y el borde de la pasada actual.

## Tonos por bandas y dinámica

En el selector de zoom de la cabecera, reutilizar **Color → Por bandas** para la nueva lectura y **Color → Por deck** para volver al dibujo original. Propuesta para instalaciones sin preferencia guardada, comenzar en **Por bandas**. Respetar la elección guardada. Aplicar a ambas ondas superiores y miniaturas, incluso en pausa. Conservar zoom, altura, canales, posición y marcas. En la ayuda del selector explicar «El centro muestra graves, los bordes muestran agudos. Más brillo indica más energía en ese tramo».

- Reutilizar `waveDrawing::bandColumn` y la misma escala visual en `WaveOverview`. Del eje al borde, graves en el color elegido para A o B, medios en ese tono aclarado hacia `kText` y agudos en un tono cercano a `kText`. El grosor de cada zona indica su proporción real. Mantener la letra y el acento del deck visibles con cualquier combinación de colores.
- Modular la luminosidad de esas tres tintas por la energía RMS del tramo respecto a una referencia estable de la pista. Pasajes suaves más apagados, subidas progresivamente más luminosas, bajadas más oscuras. Mantener la altura de la señal como segunda pista visual y los picos discretos en la miniatura. Evitar que mover el zoom, el fader o la ganancia cambie la referencia. Conservar silencio sin relleno. La energía global de Mixed In Key no describe estos cambios locales.
- Dibujar primero la señal, luego la rejilla, los cues, el loop, la ventana de la miniatura y el cabezal con sus contrastes actuales. Aprovechar las mediciones y cachés existentes fuera del callback. Mientras se preparan bandas o si faltan, conservar la onda por deck y el aviso actual en el selector. Repintar ambas vistas al recibir datos o cambiar la paleta.

## Estados y comprobación nativa pendiente

Sin análisis, «Sin analizar · Elige Reanalizar esta pista». Durante la lectura, «Analizando…» junto al último resultado confirmado. Si faltan etiquetas, indicar el origen local de cada valor recuperado. Usar «—» para datos indeterminados. Si la rejilla es incompatible, «Rejilla del archivo incompatible» y el origen efectivamente utilizado. Si el archivo está desconectado, mantener los últimos datos identificados como guardados y orientar a **Localizar…**. Si falla guardar la preferencia, conservar la marca previa y avisar «No se guardó la fuente. Vuelve a intentarlo». Respetar avisos de seguridad y progreso de lote.

Mantener los 92 puntos de **Acciones…** a 1280 × 800 y 1920 × 1080. En la primera resolución abreviar el resumen antes de recortar valores y en la segunda mostrar los orígenes completos si caben. Reutilizar `CabinetStyle` con fondo `kPanel`, texto `kText`, origen `kSecondary`, foco `kFocus`, error `kDanger`, `font(14)` y `numberFont(14)`. Contraste objetivo 4,5:1 en texto y 3:1 en foco. Validar a 100 %, 150 % y Retina 2× con nombres Unicode largos, colores extremos, ocho pads y ventana reducida.

Comprobar Tab, Intro o Espacio, flechas entre opciones y submenús, Mayús + F10 sobre fila, Control + clic en Mac y Esc sin cambios. Devolver el foco al invocador. Verificar con lector de pantalla la opción marcada y el origen por campo, sin depender del color ni del puntero. Comprobar reapertura, archivo parcial, etiquetas corruptas, silencio, cancelación y selección estable al ordenar y usar Browse → Load.

Comparar filas con solo etiquetas, análisis local parcial y completo, una favorita marcada para guardar y una pista reemplazada. Verificar que la marca sobreviva al cambio de fuente sin atribuir a DJ Desktop todos los campos. Comparar renders con datos sintéticos de igual pico y distinta energía, igual energía y distintas bandas, subida, bajada y silencio. Probar las dos paletas más claras y más oscuras, zoom de 1 y 32 s, altura automática y manual, mono y estéreo. Alternar por teclado y comprobar que **Por deck** recupera la imagen original sin desplazar marcas ni cambiar el transporte.

Se aplicaron las guías Operate de Impeccable 4.13.20 del proyecto y Shape del cliente a la propuesta. Falta el lanzador local. Esta revisión documental no certifica la interfaz JUCE.
