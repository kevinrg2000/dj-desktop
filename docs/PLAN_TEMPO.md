# Ajustes de tempo en la cabina existente

El análisis del planificador identificó dos fallos reproducibles en Sync. Con 100 y 108 BPM se elegía el rango de 16 % por redondeo. Con 100 y 84 BPM se llegaba a 50 %. Tap por MIDI también aceptaba un deck vacío. Este corte conserva las acciones, el diseño y la sincronización puntual de tempo que se describen en [Uso](USO.md).

## Criterios y comprobaciones

- Usar la generación de pista confirmada en ambos decks, rechazar órdenes sobre pistas vacías o reemplazadas y no iniciar el transporte ni desplazarlo. Cubrir por MIDI y controles locales, con archivos de silencio y un reloj de prueba.
- Conservar el rango elegido si alcanza el objetivo. Admitir los extremos de ±8, ±16 y ±50 %, comprobar valores inmediatamente fuera del intervalo y no modificar el pitch al rechazar. Rearmar la captura del mando físico. Probar Tap con cuatro pulsaciones, reinicio con Shift y cambio de pista.
- Para pistas sin un tempo aportado por Compases, refinar el período estimado en el trabajador de análisis con ventanas acotadas y cancelables. Verificar el período con vectores numéricos de actividad, sin generar audio ni música. Objetivo de error máximo de 0,1 BPM en los casos inequívocos. Mantener desconocido ante silencio, información insuficiente o ambigüedad entre tempos. Comprobar entradas a 44,1 y 48 kHz y la conservación de valores conocidos.
- Verificar el diff por separado, con QA independiente, formato, lint, Debug, Release, sanitizadores y cobertura. La edición de la rejilla, el primer tiempo y la sincronización de fase necesitan propuesta propia. Windows, CI y hardware siguen pendientes.
