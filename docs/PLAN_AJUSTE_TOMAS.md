# Compases y Sync · fidelidad al cambiar el tempo

## Primero, calidad de la conversión de una toma de Rejilla

Si para reproducir una toma en el tiempo del proyecto se consumen más de una muestra de origen por muestra de salida, descartar muestras sin limitar antes el ancho de banda introduce frecuencias falsas. El modo de velocidad actual debe seguir cambiando la altura, la duración debe seguir el reloj del proyecto y la toma original permanece intacta.

- Retirar las frecuencias que ya no caben al acelerar. Calcular el filtro fuera del callback, con fase común a ambos canales y sin desplazar la posición de los golpes. Evitar dependencias nuevas.
- Mantener la ruta existente para tomas manuales, muestras sin comprimir en el tiempo y velocidad exacta. No leer fuera del recorte. El resultado del mismo pasaje debe coincidir al exportar un rango o al separar una pieza sin editar las mitades.
- Verificar 44,1 y 48 kHz, pasos enteros y fraccionales, niveles, silencio, bordes y canales. Con señales numéricas en memoria, comprobar ganancia dentro de ±0,5 dB a 0,1, 0,5 y 0,75 de la frecuencia de Nyquist de salida y atenuación de al menos 40 dB a partir de 1,2 veces ese límite en 100→150, 120→180 y 60→200 BPM. Medir el interior sin 512 muestras de cada extremo y verificar los extremos por separado. Registrar el coste offline.
- Repetir pruebas de render, captura, secuencia, preescucha, envío y exportación. Sin conexión a dispositivos ni lecturas de la biblioteca personal. Verificar compilación, formato, análisis estático, sanitizers, cobertura, QA y auditoría independiente antes del envío a la rama.

## Sync puntual

Medir sobre silencio la relación entre los cursores después de igualar dos tempos estables y tras modificar la referencia. Comparar ambas direcciones, relaciones 1:1 y 2:1, y bloques de 128, 256 y 512 con salidas de 44,1 y 48 kHz. El Sync actual conserva el ajuste puntual. No perseguir la fase mediante saltos periódicos. El seguimiento voluntario y conservar tono son funciones separadas del filtrado.

## Segundo corte, tomas más lentas

Una toma grabada a mayor tempo que el proyecto necesitaba interpolación ascendente. La interpolación lineal reducía los agudos y añadía imágenes. Extender el filtro de Compases al caso de menos de una muestra de origen por muestra de salida. Mantener la duración musical, el cambio de altura proporcional, la salida estéreo y la misma fase de lectura. Reproducir una muestra en su posición exacta sin modificarla cuando no se necesite reducir la banda.

- Medir con 44,1 y 48 kHz, incluidas tasas mixtas, en 125→120, 150→100, 180→90 y 200→60 BPM. Probar 0,1, 0,5 y 0,75 de la frecuencia de Nyquist de origen. Objetivos de ±0,5 dB en la fundamental y un residuo interior de −40 dB o menos frente a la señal ideal. Medir aparte los extremos, sin desplazar ni cruzar recortes.
- Mantener iguales las tomas manuales y las que usan una muestra por frame. Tratar como caso límite los recortes más cortos que el radio del filtro. Revisar silencio, fallos, pico, rendimientos, preescucha, exportación y envío. El nivel puede variar entre rangos si el pico global requiere otra normalización.
- No editar la interfaz ni aplicar cambios persistentes a una toma. Repetir la auditoría y las pruebas del primer corte sobre el nuevo manifiesto.
