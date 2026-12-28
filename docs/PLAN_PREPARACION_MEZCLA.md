# Preparación y mezcla en Mac

Base de integración `5b8c646`. Kevin aprobó la [propuesta conjunta](design/preparacion-mezcla.md). La prioridad es mantener la señal y los ajustes existentes cuando no se emplean las nuevas funciones. El historial se inicia expresamente por sesión. Ningún dato se sincroniza por red.

## Contratos y verificación

- Contar muestras de transporte audibles de cada carga después de aplicar la mezcla y el máster. Al completar diez segundos, publicar una vez por generación por una cola acotada. El trabajador guarda referencias de catálogo y la hora del primer cuadro. Probar ambos decks, PFL exclusivo, silencio, recargas, cambio de tasa, desborde, cancelación e historial desconectado.
- Guardar reglas de listas inteligentes separadas de los filtros de búsqueda temporales. Usar consultas parametrizadas y el BPM corregido. Probar combinaciones, límites inclusivos, migración con respaldo, WAL, campos ausentes, borrado y conservación de la cola.
- Ofrecer curvas Lineal, Potencia constante y Corte al pulsar el botón secundario sobre el crossfader o Mayús + F10. Validar preferencias, cancelación, extremos, transición rápida, amplitudes centrales y separación de PFL. Conservar la posición.
- Cuatro loops con nombre en Atajos, por revisión de pista. Guardar solo intervalos confirmados por el motor. Mantener las ocho marcas y el último loop al actualizar por máscara. Probar dos decks con el mismo archivo, cambios de pista, límites, Roll, reversa, reemplazo, errores de escritura y reapertura.

Verificar Debug y Release, UI JUCE con backend aislado, sanitizers, lint, formato, cobertura, coste de render y paquete sin medios. QA independiente sobre el manifiesto exacto. Usar silencio y datos de prueba en memoria. Windows, CI y configuración física quedan pendientes. Mantener las vistas alternativas de decks como propuesta separada.
