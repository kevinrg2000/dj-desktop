# Memorias de efectos

Propuesta para aprobación de Kevin. El [benchmark](../BENCHMARK.md) identifica las memorias como una mejora de la [barra de efectos](../../src/ui/EffectBar.cpp). La cabina comparte el efecto, el tiempo y Wet/Dry entre A y B. Cuatro memorias locales permiten recuperar esa combinación y decidir después dónde hacerla sonar.

## Acceso desde la cabina

En **Básica**, **Pads + FX** y **Completa**, situar **Memorias FX** junto al selector de EQ, debajo del crossfader. El botón abre un panel dentro de la ventana. También se puede abrir con clic secundario, Control + clic en Mac o Mayús + F10 sobre el selector de efecto de A o B. Su ayuda explica el atajo. El clic normal mantiene las seis opciones de efectos.

```text
FX A   Echo  ▾   ½  ▾   Wet/Dry   Mantén   Fijar A    │ EQ Clásico ▾   Memorias FX │    FX B   Echo  ▾   ½  ▾   Wet/Dry   Mantén   Fijar B
```

Mantener la altura de la barra y el recorrido de Wet/Dry. El selector de EQ ocupa 148 puntos. Centrar ambos controles en el ancho del mezclador con 4 puntos entre ellos y márgenes mínimos de 6. Ajustar el botón al espacio restante hasta 112 puntos.

| Ventana | Centro de la barra | Botón | Texto |
|---|---:|---:|---|
| 960 × 660 | 232 pt | 68 pt | Mem. FX |
| 1280 × 800 | 294 pt | 112 pt | Memorias FX |
| 1920 × 1080 | 380 pt | 112 pt | Memorias FX |

Medidas calculadas a partir de [CabinLayout](../../src/ui/CabinLayout.cpp) y de los márgenes de EffectBar. Elegir el texto corto cuando la etiqueta completa y los márgenes no quepan con la fuente real. El nombre accesible permanece «Memorias de efectos compartidas entre A y B».

## Panel compartido

```text
Memorias FX · A y B                                        Cerrar
Ajuste actual      Echo · ½ beat · 40 %

1    Echo · ½ beat · 40 %         Preparar    Guardar…    Borrar…
2    Reverb · 2 beats · 25 %      Preparar    Guardar…    Borrar…
3    Libre                                    Guardar
4    Libre                                    Guardar

Para aplicar el efecto, usa Mantén o Fijar en el deck.
```

Una sola instancia no modal de 480 × 272 puntos, anclada al botón central. Priorizar la zona de biblioteca si cabe y colocarla encima de la barra en caso contrario. Mantener libres los controles de FX. Al redimensionar, recalcular la posición y limitarla al interior de la cabina. Usar 12 puntos de margen, cuatro filas de 36 puntos con separaciones de 4 y un pie de dos líneas para el estado. Reservar en cada fila 24 puntos al número, 190 al resumen y 76, 72 y 62 a las tres acciones con cuatro huecos de 8. Columna y posición de Guardar estables en filas libres y ocupadas.

- **Guardar** copia los valores actuales en la posición elegida, incluso durante el uso de un efecto. Mostrar el nombre del efecto, el tiempo musical y el porcentaje de Wet/Dry. Conservar la precisión original al guardar. El texto se calcula a partir de los valores. Una posición ocupada abre la confirmación en el propio panel con el número, el ajuste anterior y el nuevo. Si el ajuste cambia mientras se confirma, mostrarlo actualizado y pedir otra confirmación.
- **Preparar** actualiza ambos selectores, sus tiempos y sus deslizadores a la vez. Cerrar el panel y avisar «Memoria 2 preparada en A y B». El usuario activa luego **Mantén** o **Fijar** en el deck deseado. Respetar las colas de Echo y Reverb. Abrir la app, desplegar el panel o recorrer sus controles deja los efectos apagados si ya lo estaban.
- **Borrar…** muestra «¿Borrar la memoria 2?» junto al resumen y las acciones **Cancelar** y **Borrar**. El borrado conserva el ajuste de la cabina. Para ambas confirmaciones, enfocar Cancelar y permitir volver con Esc.
- En una fila libre, mostrar **Guardar** como única acción. Si las cuatro están libres, el pie indica «Ajusta el efecto en A o B y elige Guardar en una fila». Omitir activación, controles físicos, EQ, BPM de la pista y faders del contenido de las memorias.

## Estados durante una mezcla

| Situación | Respuesta |
|---|---|
| Mantén, Fijar o palanca MIDI activos en cualquier deck, incluso a 0 % | Deshabilitar Preparar y mostrar «Suelta o desactiva los FX de A para preparar otra memoria». Ajustar el mensaje a B o a ambos. Comprobar otra vez al ejecutar y descartar el intento si cambió el estado. Al liberar, esperar una nueva pulsación. |
| Lectura al abrir | Mostrar «Recuperando memorias…» con los destinos bloqueados. Los controles normales de la cabina siguen disponibles. |
| Escritura pendiente | Mostrar «Guardando memoria 2…» o «Borrando memoria 2…». Conservar la versión confirmada hasta recibir el resultado y evitar operaciones duplicadas. |
| Fallo de escritura | Recuperar la versión anterior y mostrar «No se guardó la memoria 2. Comprueba el espacio y vuelve a intentarlo». Adaptar para borrado. |
| Contenido ilegible | Identificar la posición afectada como «No disponible». Bloquear uso y sobrescritura accidental. Ofrecer **Reintentar**. Mantener accesibles las memorias válidas. |
| Cambio a Compases o cierre | Ocultar el panel, descartar confirmaciones pendientes y respetar las escrituras ya confirmadas. La reapertura recupera las memorias sin aplicar ninguna. |

## Implementación visual y comprobaciones

Usar los componentes JUCE de la cabina y los [tokens existentes](../../src/ui/CabinetStyle.h). Fondo `kPanel`, bordes `kRail`, líneas divisorias `kRule`, texto `kText`, ayuda `kSecondary`, error `kDanger` y foco `kFocus`. Los colores de A y B permanecen en sus controles de activación. Encabezado en 16 puntos, acciones y resúmenes en 13–14, ayuda en 12. En hover aclarar la superficie del botón, indicar pulsación con relleno y mantener el anillo de foco de 2 puntos. Contraste mínimo 4,5 a 1 para texto y 3 a 1 para el foco y los límites interactivos. Acompañar cualquier error o bloqueo con texto.

Tab recorre FX A, EQ, Memorias FX y FX B. En el panel enfocar la primera acción disponible. Tab y Mayús + Tab recorren cada fila y Cerrar. Intro o Espacio ejecutan la acción enfocada. Esc cancela la confirmación o cierra el panel y devuelve el foco al acceso de origen. Anunciar el número, el resumen y la acción al lector de pantalla. Comunicar cada resultado una vez. Comprobar que abrir el panel no pierda liberaciones MIDI ni deje Mantén enganchado.

Comparar antes y después en los tres tamaños a escala 1× y Retina 2×. Verificar los extremos del deslizador, la separación mínima de 8 puntos antes de Mantén, las seis opciones de efecto y la navegación del EQ. Ensayar guardado, reemplazo, cancelación, borrado, persistencia al reabrir, activación simultánea en ambos decks y recuperación tras error. El alcance conserva un único efecto compartido y activación independiente por deck.

Diseño en modo Operate con las guías locales de Impeccable 4.13.20. El lanzador no está disponible en el proyecto. Esta propuesta queda pendiente de aprobación, comprobación en JUCE y auditoría de sonido.
