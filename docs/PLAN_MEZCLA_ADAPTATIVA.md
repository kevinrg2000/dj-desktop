# Mezcla adaptativa · Mac

Kevin aprobó el perfil de 300 Hz y 2,4 kHz, la elección global en la franja de efectos, indicación por deck y recuerdo de modo. También aprobó el estado de Sync bajo el BPM y guardar por canción cuatro Hot Cues y el último loop. Se prueban como cortes sucesivos y luego en un único paquete local.

## EQ

En Clásico, modo inicial, el centro conserva la señal. En Adaptativo se estima el reparto estéreo de energía en ventanas a lo largo del archivo antes de ganancia automática. Mantener los mismos cruces. Aplicar únicamente recortes estables por pista, entre 0 y 2 dB por banda. Sin evidencia suficiente o al enviar un montaje sin análisis, mantener Clásico para ese deck. El usuario puede volver a Clásico sin perder las posiciones manuales. Conservar centro del filtro, límites de las perillas, silencio con triple corte y transiciones suavizadas. El análisis no altera archivos, tempo, tono ni ganancia automática.

El worker guarda el perfil en análisis v4 por revisión, independiente de la rejilla manual. Las tres ganancias precalculadas viajan con las muestras para evitar que un reemplazo use las de la pista anterior. El motor lee el modo global una vez por bloque. La preferencia se guarda en el perfil local, separada de la selección de dispositivos.

Probar FFT estéreo, escala de nivel y contrafase, cancelación, datos corruptos, actualización v3, caché, silencio, recarga, modo y ausencia de perfil. Validar respuesta a impulso contra el benchmark (3 kHz, MID −0,65 dB y HIGH −8,52 dB a 48 kHz, tolerancia 0,1 dB), transición sin saltos, bypass, PFL y tiempos de bloque.

## Sync

Igualar BPM y, con referencia de pulso válida en ambos decks en reproducción, desplazar únicamente el seguidor hasta el golpe más cercano en la frontera de audio. Mantener solo tempo si no es seguro desplazar la pista. Nunca arrancar un deck, salir de su loop, usar una generación caducada ni mover el máster. Preferir rejilla aplicada a estimación. Indicar el resultado confirmado. Probar ambos sentidos, diferentes tasas y tempos, ausencia de referencia, loops, pausa, reemplazo y límites.

## Memoria de pista

Conservar los cuatro Hot Cues y el último intervalo válido por pista identificable. Restaurar sin Play ni activación. Shift y pad elimina la marca. Shift y Loop recupera el intervalo. No mezclar datos de archivos sustituidos o montajes sin fuente. Cubrir dos aperturas, reemplazo, borrado, fallos de escritura y canales A/B. Nunca leer ni escribir almacenamiento desde audio.

## Gates

Probar con silencio, datos numéricos y archivos autorizados sin salida audible. Comprobar Release, Debug, migraciones aisladas, pruebas independientes, métricas y reconstrucción desde ZIP. Siguen pendientes Windows, CI y pruebas físicas de la Numark. Sin nueva instancia sobre la sesión actual.

## Pulsos y compases de cabina

Kevin informó que las luces se apagaban y desaparecían las líneas de compás. Aprobó diferenciar primer tiempo reconocido, pulso relativo y guía por BPM. Usar la misma fase en luces, onda y miniatura. Con primer tiempo, luz rellena y línea sólida de compás. Con pulso medido, luz de contorno y separador provisional cada cuatro. Con solo BPM, referencia discontinua desde cero. Una posición anterior al primer golpe visible pertenece al intervalo anterior. Sin tempo válido, al cargar y al terminar se apagan las luces. Estas referencias visuales no se guardan ni alimentan Sync o la grabación. Dar prioridad a las correcciones, respetar el zoom y agrupar solo en la miniatura.

Probar el primer frame, ambos lados de un golpe, avance de cuatro luces, cambios de confianza en la misma columna, salto, pausa, carga y fin. Medir cobertura de análisis con los archivos autorizados sin reproducirlos. Verificar píxeles y capturas de ambas filas y ondas. Comprobar preservación de la rejilla manual y de la fase coincidente en la migración v3.

## Seguimiento del plato y progreso del catálogo

En Scratch usar las marcas temporales de llegada del MIDI para medir la velocidad firmada del lanzamiento. Comprobar que un mismo desplazamiento por segundo produce la misma velocidad con paquetes de distinto tamaño, sin bend simultáneo. Seguir también frenadas e inversiones frescas y dejar la cola de inercia para los silencios entre mensajes. Preservar protección de toque, Shift, fin, loop, carga y desconexión. Referencia provisional de 12 ms por cuenta y límite de ±4× hasta medir la controladora física. Cubrir paquetes simultáneos y tardíos, 1/10, 2/20 y 3/30 cuentas/ms, frenada y reversa con reloj controlado.

El reanálisis completo debe publicar avance de la pasada actual, fila en curso y éxitos confirmados por revisión. Un resultado antiguo no equivale a éxito de esta pasada. Conservar por separado cancelación, fallos y resultados sin BPM o tono. Comprobar porcentaje, denominador cero, orden, filtros, selección, cancelación y reapertura sin arrastrar marcas de otra pasada. Mantener el trabajo de SQLite fuera de UI y audio.

## Ocho pads y espacio para Wet/Dry

Kevin aprobó mantener la fila superior y asignar la inferior al modo de cada deck. Hot Cue y Sampler llegan hasta 8. Auto Loop añade ⅛, ¼, ½ y 16 beats. Cuts añade 10, 25, 50 y 75 %. Conservar Stutter, Anterior y ±5 s mediante Atajos y Shift con la fila inferior en Auto Loop o Cuts. Hot Cue y Sampler siguen usando Shift para borrar. Preservar los cuatro Hot Cues anteriores y el último loop en una migración transaccional. Verificar las ocho teclas y voces, ambas manos, cortes simultáneos, cambios de modo, liberación, luces MIDI simuladas y recarga. El deslizador Wet/Dry debe recorrer ambos extremos sin recorte, separado de Fijar B, en una fila desde 960 hasta 1920 puntos.

Al cambiar de duración con un loop activo se conserva IN. La última pulsación de Cuts prevalece, soltar vuelve al corte que continúe activo o al fader actual. Sampler repite un golpe solo mientras se mantiene el pad y libera la voz con rampa corta, incluso con la cola ordinaria llena. Probar liberación por cambio de modo, pérdida de foco y desconexión.
