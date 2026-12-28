# Pulsos y efectos de tiempo

Kevin aprobó hacer visibles los pulsos estimados en A y B. Propuesta de Designer con Impeccable y diagnóstico del motor sobre BibliotecaDRM.

- En ambas ondas grandes, guiones contrastados sobre la señal y marcas huecas bajo ella si solo hay tempo. El primer tiempo requiere evidencia independiente. La guía estimada nunca dirige Sync. Comparar dos anchos y zoom sobre señal densa.
- Recuperar fase débil solo con repetición en tres tramos independientes y sin rival comparable. Mantener el veto por acentos contradictorios. Verificar empates, huecos, secciones desplazadas, cancelación, 44,1 y 48 kHz. Comparar por índice con 57 archivos autorizados sin reproducción ni exportación. Una coincidencia entre tramos mide estabilidad, no exactitud anotada.
- Revisar resultados antiguos una vez, preservar ajustes manuales, EQ válido, BPM, tono y ganancia. No abrir material protegido.
- Conservar el ataque al mezclar Reverb y Echo, suavizar resonancias y repeticiones. Cambiar el tiempo sin barrer la afinación. Al soltar, cortar el envío y dejar decaer el retorno con duración acotada mientras continúa el transporte. Borrar al pausar, cambiar de fuente, reiniciar o silenciar explícitamente el efecto. Sin reservas ni bloqueos en render.
- Medir respuestas numéricas al impulso, energía, picos, tiempos, mezclas extremas, transiciones y coste de bloque, también a 88,2 kHz. Sin audio audible. Comprobar app macOS empaquetada, fuentes reproducibles, pruebas y QA independiente. Escucha, hardware y Windows quedan pendientes.

## Activación de Echo sin silencio

En Browse, al 100 % de Wet/Dry desaparecía la señal directa aunque aún no existiera audio retardado. Conservar la entrada desde el primer cuadro hasta que se pueda leer la primera repetición. A partir del cuadro de llegada, fundir en 5 ms hacia la mezcla elegida. Al 100 % debe quedar solo el eco al terminar la transición. La entrada directa de espera nunca se reinyecta en la realimentación. Usar la cantidad de historial válido, sin confundir silencio grabado con ausencia de historial.

Si se alarga el intervalo mientras ya se oye el eco, mantener la lectura anterior hasta poder fundir con la nueva. Si todavía no se oye ninguna repetición, actualizar el tiempo de espera. Mantener sin cambios la duración de la cola al soltar, el reinicio por pausa, salto o carga, el bypass al 0 %, Reverb y los otros efectos. Usar el búfer y las rampas existentes, sin reservas ni esperas en el callback.

Comprobar por muestra el inicio inmediato y durante reproducción, cambio 1 → 8 y 8 → 1, impulso y entrada continua estéreo, reinicio y retorno final. Probar 1, 4 y 8 beats a 44,1, 48 y 88,2 kHz, mezcla parcial y total, y verificar máster y PFL. Revisar los casos que antes exigían un primer cuadro silencioso y conservar las aserciones de los demás efectos.
