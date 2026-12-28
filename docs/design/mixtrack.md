# DJ Desktop · Ondas y Mixtrack Pro FX

[Explorar la propuesta local](mixtrack.html) · [Volver a la cabina de Fase 0](phase-0.html) · [Consultar el roadmap](../ROADMAP.md)

**Pendiente de aprobación visual.** Esta maqueta es independiente de la aplicación. Abre el HTML en un navegador moderno con JavaScript. No solicita acceso a MIDI, micrófono ni salidas. No reproduce pistas ni procesa efectos. La interfaz refleja gestos manuales. Los botones de transporte solo cambian el estado mostrado y el cabezal se mueve a mano.

## Probar las dos vistas de onda

1. Compara las bandas A y B en la parte superior. El blanco marca la posición actual de cada pista. Las divisiones representan tiempo. El centro compartido no indica sincronización de beats.
2. Arrastra la vista global situada bajo **Pista A** o **Pista B**, o enfócala y usa las flechas. La franja clara señala la porción ampliada. **Detalle** cambia ambas ventanas entre 4, 8, 16 y 32 segundos.
3. Al principio verás **Esquema 1** y **Esquema 2**, ilustraciones sin pistas asociadas. Para ver datos de una pista autorizada, pausa el deck de ejemplo, pulsa **Ver onda**, elige un WAV o un perfil JSON y confirma **Analizar en este equipo**. La etiqueta cambia a **Picos WAV** o **Picos JSON**. No se analiza BPM.
4. Al cancelar o si el archivo falla, se conserva la vista anterior. **Browse / Load** vuelve a cargar un esquema en el deck elegido. **Reiniciar** descarta ambas vistas y los ajustes manuales.

### Archivos y límites de esta vista

- El lector acepta WAV RIFF PCM entero de 16/24 bits o Float32, mono o estéreo, 44,1 o 48 kHz, hasta 64 MiB y 8 minutos. Valida la cabecera antes de decodificar en un contexto de audio sin salida. Conserva picos positivos y negativos por intervalos, tomando los extremos de los canales. Una entrada silenciosa se ve como una línea. Los picos se recortan al rango visible. La cancelación descarta el resultado aunque el navegador todavía esté terminando la decodificación.
- Para otros formatos se puede elegir un perfil JSON local de una fuente autorizada. El contrato usa `duration` en segundos, mayor que cero y hasta 14.400, y `peaks` con entre 1 y 120.000 máximos absolutos de 0 a 1, ordenados por intervalos de la misma duración. Límite de 2 MiB. Ejemplo de silencio, `{"duration":2,"peaks":[0,0,0,0]}`. El dibujo de este perfil es simétrico porque no conserva polaridad. No se abre el audio original.
- Las entradas y sus picos permanecen en memoria durante la sesión. El documento no persiste ficheros, rutas ni ajustes. No usa servidor, recursos remotos ni cargas de red. Los datos no se incorporan al repositorio.

## Qué cambiaría en la cabina

**Corte de MVP.** Mantener la paleta y la lectura A/B de la [propuesta base](README.md). Dos bandas alineadas muestran el detalle sin tapar el mezclador. Cada vista global controla la posición y conserva sus marcas de cue. En JUCE, la posición confirmada procederá del snapshot del motor. Un worker calculará picos por resolución fuera del callback. Durante el análisis, indicar **Preparando onda** y conservar el transporte disponible cuando el motor lo permita. Si el análisis falla, mantener el seek lineal y permitir reintentar. Al cambiar de pista, descartar los picos de la generación anterior. La onda de pista no incluye la suma del máster ni los cambios de EQ o efectos.

**Corte de controlador.** Cada acción se identifica por deck, control, valor y estado. La franja inferior permite comprobar ese vocabulario en la propuesta. En una integración futura, diferenciar **Detectado**, **Sin asignar**, **Asignado** y **Sin señal**. Solo mostrar un valor físico cuando llegue un evento real verificable. Distinguir el valor entrante del aplicado por el motor. Tras desconexión, retirar el estado físico y evitar cambios de transporte inesperados. La ruta de audio de la consola y su conexión MIDI se verifican por separado.

### Recorrido de controles

| Grupo | Interacción visual y límites |
|---|---|
| Navegación y carga | **Browse / Load** cambia el esquema de un deck en pausa. Pulsación de Browse, giro rápido y doble Load requieren verificación física. |
| Canal A/B | Arrastra horizontalmente Level, High, Mid, Low y Filter. El doble clic restaura el ejemplo inicial. El recorrido es ilustrativo, sin unidades DSP calibradas. Los faders y el crossfader muestran valores y pesos lineales. |
| Audífonos y máster | **Guía y monitor** reúne Master Gain, Mic Gain, Cue Mix y Cue Gain. Las posiciones son ejemplos. El indicador de nivel permanece sin lectura. **PFL** designa preescucha anterior al fader. No hay un bus independiente en la maqueta. |
| Jog y pitch | Arrastra la rueda para revisar el gesto. **Scratch** cambia a desplazamiento y **Shift** a búsqueda rápida. Pitch y los dos botones de bend son independientes. Con Shift aparecen rango y Keylock. La respuesta de la superficie, el borde y la función secundaria de Scratch se verificarán en hardware. |
| Tiempo y transporte | Cuatro pulsaciones de **Tap BPM** estiman el intervalo de tus pulsaciones. Shift permite restablecerlo. Sync solo muestra intención. **Cue** fija o recupera una referencia de transporte y Shift + Cue vuelve al inicio. Queda pendiente la escucha temporal. |
| Efectos | Elegir HPF, LPF, Flanger, Echo, Reverb o Phaser marca la selección global. **Fijar**, **Quitar** y **Mantén** representan la palanca de cada deck. Beats y Wet/Dry ajustan parámetros ilustrativos. Los filtros de canal conservan sus propios valores. |
| Pads | La fila superior cambia con Hot Cue, Auto Loop de 1/2/4/8 beats, Fader Cuts o Sampler. En Hot Cue, pulsa un hueco para fijar posición y vuelve a pulsarlo para saltar. Shift + Sampler detiene la indicación del slot. La fila inferior conserva Stutter, anterior y búsqueda atrás/adelante. |
| Bucle | Loop cambia el estado. Mitad y doble modifican la duración del ejemplo cuando está activo. Shift revela Reloop, In y Out. Las acciones secundarias indican el gesto, sin edición ni reproducción real del bucle. |

La referencia de funciones es la [guía oficial de Numark, páginas 7–11](https://cdn.inmusicbrands.com/Numark/vAC9uYWEnT/mtprfx/MixTrackProFX-UserGuide-v1.2.pdf#page=7). Las descripciones españolas de Browse, Scratch y el modo 33 presentan discrepancias. Contrastamos las funciones con las [páginas 3–6 en inglés](https://cdn.inmusicbrands.com/Numark/vAC9uYWEnT/mtprfx/MixTrackProFX-UserGuide-v1.2.pdf#page=3) y la tabla de pads de la página 11. Se requiere observar el equipo antes de fijar combinaciones, mensajes MIDI, LEDs, nombres de canal o rangos. No se presupone que Mic Gain ni los controles de audífonos transmitan información al software.

## Revisión previa y gates

- En la propuesta, Tab y Mayús+Tab recorren los controles, las flechas cambian valores y Escape cierra los diálogos. Shift es un botón persistente por deck para permitir explorar combinaciones con una sola mano. El texto, las letras y los valores acompañan los colores. Las entradas del controlador por USB siguen pendientes.
- Diseño para 1280×800 y 1920×1080. En ventanas estrechas se permite desplazamiento y se traslada el mezclador debajo de los decks. Validar que las etiquetas de archivo, valores y ayudas no se superpongan a 960×660 y con escalado alto. Verificar foco y lector de pantalla con datos reales.
- Base `main`, SHA `1c7907f3c1a48620c6466d5daa061657af0ab2f9`. Aplicación manual de las referencias Operate, Craft floor, Critique y Polish de Impeccable 4.13.20. Sintaxis de JavaScript comprobada con Node 24.7.0. En un DOM de prueba en memoria se recorrieron ambos decks, pads, controles, palancas, navegación, lectura de JSON y límites de las cabeceras WAV. Sin reproducción ni acceso a archivos personales.
- Pendientes la ejecución en navegador, el render a escala real, la decodificación del WAV elegido y las pruebas de teclado y hardware. Esta revisión manual no certifica una UI nativa ni una integración funcional. Siguen vigentes la aprobación de Kevin, el orden de entregas de AGENTS §13, la revisión independiente del diff y los gates de las dos plataformas.
