# 8. Roadmap y primera APK

Estimación orientativa para un ingeniero full-time con apoyo de agentes y validación en teléfonos físicos; no es una promesa de fechas. La complejidad de DSP y dispositivos determina los tiempos.

| Fase | Entrega | Gate |
|---|---|---|
| 0 — 1–2 semanas | Spike Kotlin/NDK/Oboe, dos archivos locales autorizados, master estéreo, reproducción simultánea, control básico y APK debug | Instalar y medir latencia/estabilidad con ambos decks en teléfono real |
| 1 — 4–6 semanas siguientes | MVP de biblioteca, waveform, BPM/grid, cues, loops, sync, mixer, filtro, efectos básicos y grabación WAV | Completar set offline desde importar hasta grabar sin bloqueo, con evidencia real |
| 2 — 4–8 semanas adicionales | Keylock refinado, pads, FX, beat jump, sampler, playlists smart, automix, MIDI, PFL USB y preparación profesional | Flujos repetibles en matriz Android y controlador seleccionado |
| 3 — posterior a benchmarks | Cuatro decks, stems offline, mezcla armónica, sandbox, DVS experimental y edición avanzada | Medir recursos, calidad y hardware para cada capacidad |
| 4 — independiente | Video/karaoke, export interoperable, conexión de audiencia, streaming oficial, cloud opcional | Revisión de compatibilidad, licencia y privacidad; core sigue offline |

**Primer vertical slice (sin diseño superficial):**
- Un proyecto Gradle Android reproducible y test nativo host; APK debug se instala en teléfono.
- Importar dos pistas seleccionadas por el usuario, mostrar metadatos y waveform, cargar A/B.
- Play/pause, seek, mix simultáneo, faders, crossfader, EQ y volumen master con output real.
- Medir frame clock, underruns y touch-to-audio. Proteger sesión ante audio focus y rotación.
- Validar cue/loop y posteriormente BPM/sync/keylock. Grabar y exportar master únicamente después de tener mezcla estable.
- No realizar paridad con VirtualDJ antes de pasar ese gate.

Seguimiento por especificaciones SDD: cada incremento debe incluir historia, reglas y estados, pruebas, criterios y evidencia. Fase 0 debe terminar en una APK funcional, no una maqueta con botones decorativos.

# 9. QA y criterios de aceptación

| Prueba | Resultado esperado |
|---|---|
| 2 decks durante 60 min | Sin crashes ni dropouts audibles en dispositivos de referencia; medir xrun delta, CPU, memoria, temperatura |
| Touch-to-audio (cable/USB) | Objetivo inicial mediana <30 ms, p95 <50 ms; medir físicamente y ajustar al hardware |
| Callback | p99 de cómputo menor al 50% del tiempo disponible por buffer como objetivo inicial; cero I/O/locks/allocations observados |
| Transport/sync | Repetición y seek correctos; hot cues cuantizados consistentes; medir desviación de fase y drift con fixtures autorizados y grid conocido |
| Waveform | Fluida ~60 fps en hardware de referencia, sin que render impacte la continuidad del audio |
| Mix | Curvas de fader/ganancia verificables, filtrado correcto, no NaN/Inf, clipping y picos controlados |
| Grabación | El master se exporta completo al destino local, duración coherente y recuperación de archivo incompleto; PFL excluido |
| Storage | Archivo revocado/ausente/corrupto, USB retirado, poca capacidad, caché agotada: estado explícito y recuperación |
| Audio routing | Conectar/desconectar interfaz o auriculares, focus por llamada, rotar, suspender/reanudar; evitar salida inesperada |
| Offline | Modo avión; importar archivos locales, mezclar y grabar sin cuenta ni red |
| Library | 10.000 pistas como dataset de metadatos de prueba, búsqueda sin congelar cabina, migración y relink |
| Hardware | Validar al menos gama baja, media, flagship, tablet y un controlador USB; publicar matriz de compatibilidad |

Niveles: GoogleTest/Catch2 para transporte y DSP puro (seleccionar licencia), JVM tests para lógica, Room migration tests, Compose tests para UI (engine mock), integración JNI, benchmark físico instrumentado, QA manual en hardware. Los fixtures son archivos autorizados de QA y datos de prueba; no se usan canciones de terceros sin acceso autorizado. Emulador no certifica latencia ni PFL. [OboeTester y diagnóstico de glitches](https://github.com/google/oboe/wiki/TechNote_Glitches).

**PFL:** master estéreo por defecto. Split mono sacrifica estéreo y requiere adaptador apropiado; salida master estéreo + cue estéreo requiere dispositivo multicanal compatible y canales efectivos verificados. No prometer Bluetooth + speaker independientes en todos los teléfonos. MIDI transporta control, no audio. [Android MIDI](https://developer.android.com/reference/android/media/midi/package-summary), [capacidades de dispositivos audio](https://developer.android.com/reference/android/media/AudioDeviceInfo).

# 10. Packaging y definición de terminado

Gradle Kotlin DSL, CMake y NDK con ABI arm64-v8a; x86_64 para emulador. Usar versiones compatibles fijadas, compilación en GitHub Actions con Java/Android SDK/NDK y tests nativos/JVM; instrumentación como job separado. APK sin secretos incrustados; firma debug para pruebas y firma release privada del dueño, nunca en Git. 
- `./gradlew assembleDebug` produce APK debug.
- `./gradlew assembleRelease` produce release con configuración de firma apropiada.
- `./gradlew test lint` y pruebas nativas antes del artefacto.
- Para Play Store en el futuro, AAB, política de target SDK y validación 16 KB/capacidades aplicables. [Compilar APK](https://developer.android.com/build/building-cmdline).

**Definition of Done:** APK instalable de la fase, funciones de esa fase ejecutables de verdad, sin botones que simulan audio, pruebas automáticas y evidencia funcional en dispositivo físico; descripción clara de los formatos y hardware soportados; logs sin datos sensibles.

## Decisiones pendientes antes de implementar
1. Dispositivos Android objetivo y controlador de referencia: se propone un teléfono Android y tablet, salida cable/USB.
2. Nombre de producto y diseño visual propios; nombre de repositorio provisional `dj-android`.
3. Uso personal vs distribución comercial: evaluar licencias de cada biblioteca antes de bloquear implementación.
4. Definir presets de UI y benchmark real del motor, luego escoger el algoritmo de time stretch (no por popularidad).
5. No asumir paridad de stems/video ni sincronización externa hasta pasar la fase correspondiente.

**Recomendación final:** Comenzar por el motor nativo; paralelizar diseño de UI con contrato Engine; construir la primera APK y probar el audio real antes de invertir en funcionalidades avanzadas.
