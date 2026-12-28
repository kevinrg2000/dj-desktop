# Mezcla en Mac · seguimiento del benchmark

[Comparación original de las 21 tareas](benchmark-mezcla.html) · [Registro de pruebas](../CHECKPOINT.md) · [Guía](USO.md)

Consulta [el estado actual de las 21 tareas](BENCHMARK.md). La comparación original refleja la versión SalidaGuardada. Esta página distingue los cambios del paquete MezclaAdaptativa de las propuestas para el siguiente corte. La prueba de motor usa datos de control, silencio y mediciones en memoria. La prueba de 57 archivos autorizados no utiliza salida de audio.

| Función | Qué se puede probar en MezclaAdaptativa | Qué sigue pendiente |
|---|---|---|
| Ecualización | Elegir Clásico o Adaptativo. Los dos usan 300 Hz y 2,4 kHz. Adaptativo solo recorta, hasta 2 dB por banda. En 38 pistas se aplicó algún recorte y en 19 el perfil quedó neutro. | Escucha comparativa a igual nivel. El balance de referencia es un preset. |
| Sync | Pulsación puntual con ajuste al golpe más próximo en reproducción si existe fase válida. El seguidor distingue «BPM · Fase» de «Solo BPM». | Seguimiento continuo de tempo variable, alineación de frases y control de deriva. |
| Hot Cues y loops | Cuatro marcas y un intervalo por archivo, compartidos al cargarlo en ambos decks. Shift + Loop lo activa. Shift + pad borra. | Varios loops nombrados y bancos de muestras. |
| Pulso y compás | Luces y guías independientes en 57/57. El análisis encontró un posible primer tiempo en 42, pulso sin primer tiempo en 11 y solo BPM en 4. | Confirmación musical de los primeros tiempos, rejillas variables por tramo. |
| Biblioteca | Reanálisis con avance, fila en proceso y contorno de resultados de esta pasada. | La recomendación llega en TempoFino. Queda pendiente la cola persistente. |
| Scratch | Seguimiento de la velocidad y del sentido tras soltar. El desplazamiento con la mano mantenida sigue silenciado. | Medir cuentas por vuelta, timestamps de la Mixtrack y latencia física. |
| Compases | Captura de A, B o máster, montaje de tomas y envío en pausa. | Anclar al siguiente primer tiempo confirmado y preescuchar montaje por PFL. |

## Por qué cambia el tempo por saltos

En la configuración MIDI de este paquete el fader usa 128 valores y centra tanto 63 como 64. La interfaz divide el recorrido en 200 pasos y centra tres posiciones contiguas. La tabla parte de 120 BPM con el jog y los botones de bend en reposo. El rango figura debajo del fader. Sync puede ampliarlo.

| Rango | Paso MIDI normal | Salida del centro MIDI | Paso de pantalla | Salida del centro en pantalla |
|---|---:|---:|---:|---:|
| ±8 % | 0,151 BPM | 0,227 BPM | 0,096 BPM | 0,192 BPM |
| ±16 % | 0,302 BPM | 0,454 BPM | 0,192 BPM | 0,384 BPM |
| ±50 % | 0,945 BPM | 1,417 BPM | 0,600 BPM | 1,200 BPM |

El paso nominal es BPM de origen × amplitud total del rango / intervalos. En la versión actual, el botón − frena un 4 % y + pasa de +0,5 % a +10 % en medio segundo. Al soltar vuelve al ajuste del fader. [Guía de tempo y reversa](USO.md). La resolución indicada es la que decodifica este programa. La capacidad de la consola y sus posibles mensajes complementarios requieren medición física.

## Incorporado en TempoFino

- Un ajuste fino desde el porcentaje de Tempo, con Opción o Alt y las flechas. Un paso de 0,01 puntos porcentuales equivale a 0,012 BPM a 120 BPM. Debe salir de Sync y respetar la recuperación suave de la posición física.
- Sugerir la siguiente canción desde A o B en la biblioteca filtrada. Tomar una sola referencia de tempo y tonalidad, explorar todas las páginas, descartar las fuentes cargadas e inaccesibles y explicar la elección sin reproducir audio. Probar el cambio de referencia, las claves relativas, el pitch con y sin Key, las listas con repeticiones y los archivos sin analizar.

- **Sync a mitad o doble** sigue la opción más cercana al tempo actual. [Criterio y pruebas](PLAN_SYNC_RELATIVO.md).
- **Reanálisis individual** mediante menú contextual en carpetas, listas y Biblioteca.
- **Miniatura de pista** con energía media, crestas de menor opacidad y margen lateral y vertical.

## Siguiente propuesta

- Para Compases, usar en A o B la rejilla aplicada de la misma carga, nunca las líneas orientativas. Pedir tempo estable compatible con el proyecto. Cancelar la toma automática ante seek, cambio de pitch, salida, generación o loop del deck de referencia. El máster necesita un reloj elegido o la marca manual. Probar los frames de ambos bordes de cada captura a 44,1 y 48 kHz.

## Cambios de cabina en TempoFino

Se puede editar el tempo efectivo con doble clic en el número de BPM, separado del ajuste de sensibilidad del fader. Los loops activos se distinguen por la franja y el botón verde menta. La rejilla conserva la precisión de los bordes aunque el loop ocupe menos de un píxel. Falta valorar la lectura con la consola y las condiciones de luz en cabina.

## Reverb en TempoFino

La reverberación anterior repetía reflejos a intervalos múltiplos de un milisegundo. En una prueba de impulso mono a 48 kHz con Wet al 40 %, la ganancia en 1, 2 y 3 kHz alcanzaba 2,50 veces la entrada. Con el nuevo efecto se mantiene por debajo de 0,70 en los dos canales para esas frecuencias a 44,1 y 48 kHz. La cola ahora es más continua y pierde agudos gradualmente. [Especificación](PLAN_REVERB.md) · [Medición anterior](../build/next/qa/reverb/prior.log) · [Medición actual](../build/next/qa/reverb/current.log).

Para comparar, deja la EQ al centro, conserva margen en el medidor y activa Reverb con Wet al 20–30 %. Alterna Mantén y suelta. En una prueba extrema con entradas opuestas y Wet al 100 % aún hay frecuencias que aumentan de nivel. La evaluación auditiva en cabina queda pendiente.

En la [prueba offline de las 57 pistas autorizadas](../build/next/final/room-tracks.log), con ganancia automática y ecualización al centro, el pico máximo al 40 % pasó de 0,435 a 0,396 sobre una escala de 1. No hubo recorte en ninguna de las dos versiones antes del mezclador. Esta prueba no mide el nivel al sumar ambos decks ni el comportamiento de la salida física.
