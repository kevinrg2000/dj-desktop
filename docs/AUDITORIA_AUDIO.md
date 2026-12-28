# Auditoría de calidad sonora por función

El orquestador envía al perfil local `audio_auditor` el plan, la referencia anterior, el SHA y el diff o manifiesto exacto. Se revisa cada función añadida o afectada, incluidas las dependencias compartidas. Una matriz de cobertura permite distinguir funciones verificadas y pendientes. Para una ruta sin impacto en el sonido se documenta por qué y se comprueba que no modifica el transporte o la salida. El auditor es independiente del autor y complementa a QA.

| Función | Qué comparar antes, durante y después |
|---|---|
| Carga, biblioteca, recuperación | Silencio hasta Play, pista y deck correctos, sin cortar el otro deck, protección de reproducción y ausencia de autoarranque |
| Transporte, tono, jog, scratch y sync | Posición y velocidad frente a referencia, respuesta en ambas direcciones, deriva acumulada, discontinuidades y retorno al soltar |
| Loops, cues, pads y Compases | Límites y longitud en muestras, repeticiones, continuidad al entrar, mover, dividir, duplicar y salir |
| Ganancia, EQ, filtro y efectos | Unidad y bypass, respuesta esperada, nivel por canal, residuo, colas, estabilidad al barrer parámetros |
| Mezcla, faders y máster | Curva, balance, suma, margen de pico, saturación, valores no finitos y saltos de amplitud |
| PFL, auriculares y dispositivos | Aislamiento por par, fugas, desconexión segura, cambios de formato, pérdida de bloques |
| Grabación y exportación | Muestras y canales frente a la salida prevista, exclusión de PFL, inicio y fin, truncamiento, desbordamiento y recuperación |

## Procedimiento

1. Definir la referencia y las tolerancias antes de medir. Usar el contrato de producto, un cálculo independiente o una captura de referencia autorizada. Un pico aislado no prueba un clic. Separar transitorios propios de la entrada y artefactos añadidos por el proceso.
2. Probar reposo, extremos, gestos lentos y rápidos, cancelación y combinaciones entre decks. Para rutas de audio probar 44,1 y 48 kHz con bloques de 128, 256 y 512 cuando corresponda. Registrar huecos sin extrapolar.
3. Comparar muestras de salida y estado observado. Medir error máximo, nivel pico/RMS, discontinuidad residual y tiempo de recuperación donde apliquen. Revisar asignaciones, bloqueos, tiempos p95/p99 y underruns cuando se afecte el callback.
4. Separar datos offline, escucha y medición física. Una prueba numérica no certifica el tacto del plato ni la calidad percibida en cabina. Sin autorización de escucha y hardware, dejar esas columnas pendientes. No usar música generada ni descargada.
5. Para cada criterio informar función, entrada, referencia, tolerancia, resultado con unidad, estado PASS/FAIL/BLOCKED, evidencia y comando reproducible. Registrar revisión, compilador, SO, canales, tasa, bloque y dispositivo o simulación. Un fallo vuelve al implementador y se repite sobre la revisión corregida. Sin evidencia suficiente no cerrar el criterio.
