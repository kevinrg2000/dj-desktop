# Seguir el tempo y conservar el tono en Compases

Propuesta conjunta para revisión visual de Kevin antes de editar JUCE. Las dos opciones del [benchmark de Mac](../BENCHMARK.md) empiezan desactivadas y funcionan por separado.

## Seguir el tempo de otro deck

Con A a 80 BPM y B a 158, abre el menú de **SYNC** en A y elige **Seguir tempo de B**. A pasa a 79 BPM. Si B llega a 160, A llega a 80. El botón identifica la referencia y la línea de BPM indica si los pulsos coinciden.

| Estado de A | Botón | Bajo los BPM | Menú |
|---|---|---|---|
| Ajuste puntual | SYNC | Solo BPM ÷2 o Fase ÷2 | Seguir tempo de B |
| Solicitado | SYNC | Lectura anterior | Iniciando… |
| Sin marcas fiables | Sigue B | Solo BPM ÷2 | Dejar de seguir a B |
| Corrigiendo deriva | Sigue B | Ajustando ÷2 | Dejar de seguir a B |
| Fase confirmada a ≤10 ms | Sigue B | Fase ÷2 | Dejar de seguir a B |

- Clic secundario, Control + clic en Mac o Mayús + F10 sobre SYNC abren el menú. Flechas e Intro eligen. Escape devuelve el foco. Repetir la orden en **Atajos** cuando esté visible. Conservar clic principal, Espacio, Intro, Mayús + SYNC y Numark. Ayuda «Pulsa para sincronizar una vez. Clic secundario o Mayús + F10 para seguir».
- Un solo seguidor. Revalidar al elegir. En vacío, carga, pausa, desconexión, BPM ausente o captura armada, explicar el impedimento en el menú. Una orden rechazada mantiene la lectura anterior. Conservar ×2, ÷2 o la relación directa sin sufijo. Abreviar a «de B» y «Ajuste» según el ancho. Nombre accesible «SYNC del deck A. Sigue a B a la mitad del tempo. Ajustando fase». Anunciar solo inicio, salida y fallo.
- **Dejar de seguir a B** conserva el último pitch nominal. Fader, BPM confirmado, bend o jog del seguidor toman el control al primer gesto. Pausa, sustitución o desconexión cancelan sin reactivación automática. Al intentar capturar el seguidor, indicar «Deja de seguir a B para grabar por rejilla». La grabación continua del máster sigue disponible.

## Conservar el tono de una toma

En el **Banco**, justo encima de «Crear sonido…» y «PFL», situar la casilla **Conservar tono**. Tab desde el Banco la enfoca y Espacio la cambia. Ayuda «Afecta a todas las apariciones de esta toma en el proyecto. PFL del Banco reproduce el original». Guardar por toma, desmarcada en proyectos anteriores y nuevos.

| Dos compases a 125 BPM | Banco y PFL de la toma | Patrón a 120 BPM |
|---|---|---|
| Sin marcar | Original de 3,84 s | 4 s por cambio de velocidad. Puede variar el tono |
| Marcada | Mismo original de 3,84 s | 4 s con conservación de tono |

- Al aviso de [captura por rejilla](../PLAN_CAPTURA_COMPAS.md) añadir «Después puedes activar Conservar tono en el Banco». El ajuste afecta al siguiente montaje, escucha, secuencia, WAV, envío a deck o Sampler. Conservar el original y los envíos anteriores.
- Deshabilitar con «Elige una toma de Rejilla del Banco» ante selección vacía, múltiple o incompatible. Si falta el archivo, mostrar «Toma no disponible» y su marca guardada. Bloquear doble envío durante «Guardando ajuste de tono…». Cambiar la marca al confirmar. Ante fallo conservar selección y valor anterior. Fuera de rango, informar «No se puede conservar el tono con esta duración. Desmarca Conservar tono para ajustar por velocidad».

## Aplicación y comprobaciones en JUCE

- Reutilizar [DeckPads](../../src/ui/DeckPads.cpp), el [menú del crossfader](../../src/ui/Crossfader.cpp) y [DeckTempo](../../src/ui/DeckTempo.cpp). Consumir estados confirmados. Conservar transporte y huecos de 4 puntos. En [ClipLayout](../../src/features/clips/ClipLayout.cpp) reservar 26 o 30 puntos de alto y 4 de separación dentro del Banco de 175–325 puntos. Mantener la prioridad de errores del [pie](../../src/features/clips/ClipPanel.cpp).
- [CabinetStyle](../../src/ui/CabinetStyle.h), fuente de sistema de 12–16 puntos y BPM a 24. Texto, secundario y error sobre `kPanel` alcanzan 14,28, 8,01 y 7,30 a 1 según luminancia estática. El foco amarillo de 3 puntos sobre relleno sólido A/B solo alcanza 1,46 y 1,62 a 1. Conservar el tinte tenue de SYNC con foco. Verificar texto ≥4,5 e indicadores ≥3 a 1 con todos los colores, también al pasar el puntero y pulsar.
- Comparar las tres vistas a 960 × 660, 1280 × 800 y 1920 × 1080, 1× y Retina 2×. Probar teclado, lector de pantalla, menús cancelados, cambio de pista, ambas direcciones, error de guardado, deshacer, reapertura y PFL original con silencio y datos numéricos. Windows a 125/150 % y Numark física quedan pendientes.

Impeccable 4.13.20 aplicado en modo Operate por lectura directa de guía, criterios de composición y rúbrica. Faltan el lanzador y la referencia de planificación. La propuesta no certifica JUCE ni calidad de audio.
