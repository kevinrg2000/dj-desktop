# Cabina de dos decks y montaje por compases

[Probar la propuesta local](cabina-dj.html) · [Rejilla](beatgrid.html) · [Edición completa de compases](compases.html)

Propuesta para aprobación visual de Kevin. Los títulos, ondas, valores y estados del prototipo son ficticios. Se restablecen al recargar. El prototipo no abre archivos, usa audio, accede a MIDI ni guarda información.

<!-- Development-only surface brief
## Direction contract

- **THESIS** · Modo Operate. Kevin mezcla con poca luz y necesita comprobar de un vistazo qué suena, dónde entra B y si la próxima pista está disponible.
- **OWN-WORLD** · El grafito reduce la luz sobre la mesa. El azul de A y el naranja de B identifican tiempos, aros, formas de onda y origen de clips. La línea blanca del cabezal une ambas pistas.
- **STORY** · Buscar, arrastrar a B, ajustar el primer tiempo y preparar la entrada. Abrir Compases, mover una toma y volver sin perder la búsqueda.
- **FIRST VIEWPORT** · Dos ondas alineadas sobre los platos. El mezclador ocupa el centro. Transporte bajo cada plato, pads hacia dentro y biblioteca visible abajo.
- **FORM** · seed: none (pinned). «Dos ondas apiladas, grandes jogs circulares y decks, mezclador central, efectos, pads y biblioteca inferior siempre aprovechable».
- **FINISH** · “unreviewed and undocumented is unfinished; this build ends with the finish review, the verdict, DESIGN.md, and every shipping raster carrying its provenance”.

-->

## Qué cambia respecto a la cabina actual

La lista actual ocupa el lugar de los decks cuando se despliega. Esta propuesta reserva la parte inferior para buscar, seleccionar y cargar la siguiente pista sin perder de vista los platos. Al pulsar **Compases** cambia únicamente la zona central. Arriba siguen visibles las ondas, la salida y el acceso a la grabación. Cada deck conserva un botón de transporte en la cabecera del montaje.

## Criterios de revisión

Comprobar a 960 × 660, 1280 × 800 y 1920 × 1080 que se leen los títulos, quedan filas seleccionables y el área común conserva salida, ondas y transporte al editar. Ensayar búsqueda sin resultados, protección del deck en reproducción, carga en pausa, edición con teclado y puntero, bordes del compás 8, solapamiento, división, deshacer y vuelta a la biblioteca. Revisar por separado los [contratos de rejilla](../PLAN_REJILLA.md) y [montaje](../PLAN_COMPASES.md).

## Cómo probarlo

1. En la cabina, A aparece en reproducción y B en pausa. Busca «Faro», arrastra la fila sobre B o usa **Cargar B**. El ejemplo se coloca al inicio y espera la orden de reproducción. A está protegido.
2. Arrastra el resumen de B para buscar. Usa el detalle para un ajuste fino. **Rejilla B** permite introducir el BPM y marcar el primer tiempo en el cabezal. Una pista recién cargada empieza sin marca. La [propuesta de rejilla aprobada](beatgrid.html) conserva el flujo completo de corrección, descarte y restauración.
3. Pulsa **Compases**. Arrastra el clip naranja **Corte** desde el compás 3 al 5 del segundo carril. Verás [el destino antes de soltar](../../build/cabin-preview/ui/mover.png). Intenta moverlo encima de **Puente** en el primero. El aviso explica el conflicto y la pieza se queda en el último destino válido.
4. Con **Ajuste → Tiempo**, elige el clip y usa Mayús + flecha derecha para colocar el cursor en el segundo tiempo. **Dividir** separa una pieza. Muévela al otro carril con la flecha vertical. **Deshacer** recupera el estado anterior. Para quitar una sección dejando un hueco, usa **Quitar tramo…**. Los valores indican compás, tiempo y cuarto de tiempo.
5. **Volver a cabina** mantiene el montaje y la consulta. **Enviar mezcla a deck…** muestra la protección de destinos ocupados. Para probar un envío con destino libre, abre el [ejemplo de envío en pausa](compases.html).

La maqueta ensaya gestos y estados. Las ondas, agujas y medidores son dibujos estáticos que cambian con las acciones del ejemplo. No hay avance de tiempo, procesamiento de efectos ni monitorización. La captura añade una toma ficticia al banco. Los paneles de salida, MIDI, sesión y grabación explican el alcance o remiten a propuestas locales independientes. Navegar fuera de la página puede perder el estado temporal.

## Geometría y lectura

Todas las medidas son unidades lógicas. El espacio restante se entrega a la biblioteca y la lista se desplaza por separado.

| Área | 960 × 660 | 1280 × 800 | 1920 × 1080 |
|---|---:|---:|---:|
| Cabecera | 39 | 46 | 54 |
| Dos ondas | 104 | 128 | 173 |
| Decks y mezclador | 274 | 320 | 424 |
| Ancho del mezclador | 232 | 294 | 380 |
| Efectos | 35 | 40 | 48 |
| Biblioteca | 185 | 241 | 356 |
| Pie | 23 | 25 | 25 |
| Filas completas visibles | 4 | 5 | 8 |

En compacto se retira la traza de máster, se abre la sesión desde Acciones y las etiquetas del ecualizador quedan al lado de la perilla. En ancho normal la sesión tiene acceso directo. El orden del transporte se conserva en ambos lados. Pitch queda en los extremos, los pads hacia el mezclador y Cue, Play y Sync bajo el plato. El aro indica la posición relativa y la aguja sigue al jog. Las cuatro acciones inferiores de los pads siguen siendo Stutter, Anterior, −5 s y +5 s.

| Token | Valor | Uso |
|---|---|---|
| Fondo, deck, panel, tecla | `#101214`, `#181B1E`, `#202428`, `#2A3036` | Separar el fondo del instrumento, sus canales y las superficies de interacción |
| Texto, secundario | `#F3F5F6`, `#B1BBC3` | Etiqueta, tiempo, metadatos y referencias de escala |
| A, B | `#76D6FF`, `#FFAE70` | Letras, ondas, origen de piezas y controles activos |
| Relleno A, B | `#153B51`, `#513323` | Pads guardados, transporte y tomas |
| Foco, error, destino válido | `#FFF4A6`, `#FF938E`, `#89E0C0` | Contorno de 2, texto de recuperación y confirmación del destino |
| Tipografía | Sistema, cifras tabulares | Texto de 12, 13 o 15. Títulos de pista de 15, 17 o 21. BPM de 19, 23 o 29 |
| Espaciado | Márgenes de 8, 12 o 18. Separación de 4 a 10 | Teclas con radio de 4. Área de acción mínima de 24 en compacto |

[Contraste de seis combinaciones](../../build/cabin-preview/contrast.log). Texto principal sobre deck 15,81:1, secundario sobre panel 8,01:1, A y B sobre sus rellenos 7,22:1 y 6,25:1. Cada deck lleva letra además de color. La marca de compás combina bandera y línea larga. El destino ocupado tiene mensaje, borde y posición de origen conservada.

## Traslado a JUCE después de la aprobación

- En [Cabin](../../src/ui/Cabin.cpp), reservar la altura inferior de [TrackBrowser](../../src/features/library/TrackBrowser.cpp) al calcular los límites. Mantener una vista ampliada explícita y conservar el contexto al volver. Los paneles de grabación, ajustes y MIDI conservan sus propios flujos y confirmaciones. Evitar duplicar componentes o cambiar los identificadores de acciones.
- En [DeckView](../../src/ui/DeckView.cpp) y [DeckPads](../../src/ui/DeckPads.cpp), parametrizar la orientación por deck. Reutilizar gestos momentáneos, captura de ratón y liberación con pérdida de foco. El mando de pitch propuesto es vertical y aumenta hacia arriba. Validar orientación, reinicio, lectura por teclado y captura suave con el mapa existente antes de adoptarlo. El modo se elige en un selector de cuatro opciones. Mantener acceso a Mayús, Tap, Scratch, Key, medio y doble loop, Cue y protección durante reproducción o sampler.
- [MixerView](../../src/ui/MixerView.cpp) mantiene los medidores de A, máster L/R y B, más niveles, ecualización, filtro, PFL y crossfader. [EffectBar](../../src/ui/EffectBar.cpp) conserva los seis efectos, duración, Wet/Dry, acción momentánea y fijación. La traza del máster se alimenta de las muestras del máster sin preescucha. Mantener en el pie los avisos de MIDI y diagnóstico de bloques de la aplicación.
- Reutilizar [WaveDisplay](../../src/ui/WaveDisplay.cpp), sus envolventes y la escala compartida de 4, 8, 16 o 32 segundos. Los dibujos de ejemplo no se exportan. Conservar en cada detalle los canales L/R cuando quepan, escala temporal, zoom y cues. Cada primer tiempo depende de la marca de esa pista. **Marcar 1** de captura sigue el reloj de proyecto. Sync conserva el ajuste puntual de BPM.
- Adaptar [ClipLayout](../../src/features/clips/ClipLayout.cpp) y [ClipTimeline](../../src/features/clips/ClipTimeline.cpp) a los dos carriles. Mantener el selector de proyecto, creación, banco, añadir al cursor, cancelación, vaciado confirmado y envío mediante las acciones existentes. Acciones secundarias como gestión de proyectos y vaciado pueden desplegarse desde el nombre del proyecto y el diálogo de destino, respectivamente. Reutilizar la validación del dominio para el destino y la confirmación por revisión de proyecto. Evitar que la vista confirme una edición antes de que el trabajo termine.
- Centralizar tokens en CabinetStyle. Dibujar en coordenadas lógicas, cachear el fondo de los platos y los resúmenes por escala y tamaño. Invalidar esas cachés al pasar entre pantallas. Probar 100, 125, 150 y 200 % de escala y Retina. Los valores de posición, estado, niveles, actividad y mensajes vienen de snapshots confirmados, fuera del callback de audio.

### Estados y acceso

| Estado | Respuesta prevista |
|---|---|
| Vacío | Letra, «Cargar» y destino de arrastre. Sin tiempos ni BPM inventados. En biblioteca vacía ofrecer Carpeta y Guardar archivos. |
| Cargando | Nombre de archivo, «Cargando» y Cancelar. Bloquear transporte, rejilla y cargas incompatibles hasta recibir la generación correcta. |
| Listo o en pausa | Mostrar título completo al enfocar o situar el puntero. Play, Cue y desplazamiento habilitados según la ruta. Restaurar siempre en pausa. |
| Activo | Pausa visible y sustitución protegida. La grabación en curso conserva contador y acceso a Detener aunque se abra Compases. |
| Archivo ausente o ilegible | Indicar el fallo y ofrecer Localizar o elegir otra pista. Conservar la referencia cuando proceda. |
| Salida desconectada | Aviso persistente y acción Salida. Sin PFL cuando falte el segundo par. Reconexión manual sin reanudar ni rearmar. |
| Edición inválida | Previsualización de conflicto, motivo y posición intacta. Si falla el guardado, mantener la última revisión válida y ofrecer reintento. |

Orden de foco por grupos de cabecera, ondas, A, mezclador, B, FX y biblioteca. En Compases, pasar del transporte a fuente, banco, montaje y edición. Tab y Mayús + Tab recorren controles. Espacio activa el enfocado. Flechas ajustan el slider o mueven la pieza, Mayús + flechas modifica el cursor. Inicio y Fin van a extremos, Eliminar o Retroceso retiran una aparición. Cmd/Ctrl + F enfoca Buscar. Escape cancela el gesto activo antes de salir. Recuperar el foco tras cada diálogo. Anunciar acción, deck, valor y unidad sin leer cada actualización de transporte. Revisar con VoiceOver y Narrador en las aplicaciones nativas.

## Evidencia local de la propuesta

| Tamaño | Cabina | Compases |
|---|---|---|
| 960 × 660 | [Compacta](../../build/cabin-preview/ui/960.png) | [Montaje compacto](../../build/cabin-preview/ui/compases-960.png) |
| 1280 × 800 | [Referencia](../../build/cabin-preview/ui/1280.png) | [Corte en el compás 5](../../build/cabin-preview/ui/compases-1280.png) |
| 1920 × 1080 | [Amplia](../../build/cabin-preview/ui/1920.png) | [Montaje amplio](../../build/cabin-preview/ui/compases-1920.png) |

Base `main` en `1c7907f3c1a48620c6466d5daa061657af0ab2f9`. La propuesta está fuera de ese commit. macOS 27.2.1 arm64, Apple Clang 21.0.0, WebKit con almacenamiento efímero y directorios aislados. Repetir localmente con `bash build/cabin-preview/check.sh`. [Resultados](../../build/cabin-preview/check.log) de 61 comprobaciones por tamaño y una adicional del destino previo al soltar. [Casos](../../build/cabin-preview/test.js) con eventos sintéticos. [Manifiesto SHA-256](../../build/cabin-preview/sha256.txt).

Se aplicaron manualmente las guías de Impeccable 4.13.20 disponibles en el proyecto. El lanzador no está incluido. Esta revisión no constituye una auditoría automática ni una certificación de JUCE. La captura real del puntero, los lectores de pantalla, el escalado nativo, Windows, el hardware y el audio quedan fuera de estas pruebas. No se abrió la aplicación ni se modificó la sesión.
