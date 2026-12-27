# Sync con tempos a mitad o doble

Kevin aprobó el criterio de menor ajuste desde la velocidad actual. La [explicación del equipo de VirtualDJ](https://virtualdj.com/forums/230941/VirtualDJ_Technical_Support/How_do_I_sync_a_track_so_that_its_tempo___pitch_is_half_or_double_the_detected_bpm_.html) describe el principio general. DJ Desktop tiene su propia regla explícita. Probar los objetivos de tempo de la referencia, su mitad y su doble. De los alcanzables con los rangos existentes, elegir el menor movimiento absoluto en BPM desde la velocidad actual del seguidor. En empate preferir la coincidencia directa. Conservar las restricciones de pitch, el tempo original, el deck de referencia y el ajuste manual.

Indicar la relación respecto al otro deck bajo los BPM efectivos. La fase se alinea usando cada segundo pulso de la pista rápida a partir del ancla de esa pista. Sin referencia válida o con transporte inestable mostrar solo el estado de tempo. Mantener el callback actual y su verificación del número de generación. Salir al editar manualmente o al sustituir la pista.

Cubrir 80 con 158 en ambos órdenes, 80 con 160, referencia desplazada, seguidor ya cerca de la mitad, empates, fuera de rango, cancelación, bucle, fase impar, validación de extremos directos y errores de frecuencia de muestreo a 44,1 y 48 kHz. Verificar los BPM numéricos, el indicador y la estabilidad de posiciones durante la reproducción simulada. La captura de B por sí sola no identifica la pista de A ni confirma el tempo musical de ninguna de las dos.

## Extensión a pulsos medidos en Mac

Al pedir Sync, el deck con una rejilla variable puede usar hasta nueve marcas cercanas de la misma pista. La posición del bloque y el destino deben estar dentro del tramo y los tiempos previstos del siguiente pulso común deben coincidir con una tolerancia de 10 ms. Cuando falta evidencia se mantiene Solo BPM. La operación es puntual. No corrige el tempo de forma continua ni mueve el máster.

Se mantiene el menor cambio de velocidad alcanzable. En la pista rápida los pulsos comunes se cuentan de dos en dos desde el «1» o desde el primer pulso detectado. Se valida la rampa de pitch en curso, el sentido, la generación y la secuencia del transporte. Al cambiar de reloj con Tap se cancela la solicitud pendiente aunque coincidan los BPM. La indicación de fase vuelve a calcularse desde los pulsos que rodean el cursor.

Probar ambos sentidos, ritmos a mitad y doble, reloj fijo y medido, ambos medidos, deriva, falta de cobertura, marcas inválidas, pausa, cambio de generación y Tap antes del siguiente bloque. Usar exclusivamente silencio y datos numéricos con dispositivos simulados.
