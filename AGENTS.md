# AGENTS.md — Engineering standards | DJ Desktop

**Estado:** estándar base del proyecto; cambios sujetos a revisión.  
**Alcance:** aplicación nativa de escritorio para macOS y Windows, offline-first.  
**Regla:** estas normas aplican a desarrolladores humanos y agentes de IA, desde el primer commit. Los números de calidad son objetivos iniciales, no resultados ya verificados.

## 1. Principios innegociables

- Simplicidad antes que abstracción. Código legible, predecible y fácil de eliminar o modificar.
- Modularidad por responsabilidad y funcionalidad. Un solo producto, un repositorio, un motor de audio.
- SOLID, DRY, KISS, YAGNI y separación de responsabilidades como guías, no excusas para multiplicar clases o capas.
- Un cambio visual nunca debe romper audio, controles, rutas de teclado, persistencia o flujos existentes.
- No introducir deuda técnica deliberada, TODOs sin seguimiento, lógica simulada presentada como real ni funciones a medias.
- No crear backend, servidor local HTTP, autenticación, telemetría remota ni dependencia de Internet para operar el producto sin aprobación.
- No copiar código, diseños propietarios ni recursos musicales de terceros sin autorización; usar archivos de audio locales que el usuario tenga derecho a utilizar.

## 2. Stack recomendado

| Área | Tecnología propuesta |
|---|---|
| Aplicación y motor DSP | C++20 |
| Interfaz y dispositivos | JUCE, sujeto a validación de licencia |
| Build | CMake + CMakePresets.json |
| macOS | Apple Clang/Xcode, CoreAudio |
| Windows | MSVC/Visual Studio, WASAPI; ASIO opcional sujeto a SDK, licencia y hardware |
| Biblioteca local | SQLite; migraciones versionadas |
| Tests | Catch2 + CTest |
| Calidad | clang-format, clang-tidy, warnings estrictos, sanitizers |
| CI/CD | GitHub Actions con matriz macOS y Windows |
| Distribución | macOS .app/.dmg; Windows .exe/MSI; firma antes de distribución pública |

No usar Electron, Flutter, React Native, Kotlin ni un motor JavaScript para el callback de audio por defecto. JUCE permite compartir interfaz y audio entre ambos sistemas; comparar alternativas solo con un ADR y una prueba de latencia, costo/licencia y mantenimiento. JUCE tiene licencia dual AGPLv3/comercial: resolver compatibilidad antes de distribuir binarios propietarios. El objetivo **no es APK ni Android**. Validar inicialmente Apple Silicon y Windows x64; Intel Mac y Windows ARM64 solo si se incorporan explícitamente a la matriz soportada.

## 3. Arquitectura: monolito modular

Dependencias unidireccionales. El dominio no conoce la UI, el sistema operativo ni la base de datos. El motor de audio no conoce componentes visuales. La aplicación coordina los casos de uso; los adaptadores aíslan hardware y almacenamiento.

```
dj-desktop/
  AGENTS.md
  README.md
  CMakeLists.txt
  CMakePresets.json
  .clang-format
  .clang-tidy
  .editorconfig
  .github/workflows/
  docs/
    PRODUCT.md
    ARCHITECTURE.md
    ROADMAP.md
    adr/
  src/
    app/                 # composición, arranque y ciclo de vida
    domain/              # modelos, invariantes y tipos compartidos
    audio/
      engine/            # reloj, decks, transporte y mezcla
      dsp/               # procesamiento de audio
      devices/           # gestión de salida y enrutamiento
    features/
      library/           # búsqueda, playlists, metadata
      decks/             # controles y estado del deck
      mixer/             # EQ, crossfader, ganancia
      waveform/          # análisis visual, caché y representación
      settings/          # preferencias del usuario
    ui/                  # componentes reutilizables y design tokens
    infrastructure/      # SQLite, archivos, decodificación, OS
  tests/                 # replica las áreas según necesidad
  assets/                # recursos originales o con licencia
  scripts/               # herramientas compartidas de build/calidad
```

El árbol es una guía evolutiva: crear carpetas únicamente cuando exista código que las necesite. No generar capas vacías, placeholders, interfaces de un método sin necesidad ni un archivo por cada constante. Targets CMake explícitos: dominio, motor, infraestructura, app y tests; nuevas librerías internas solo cuando haya un límite real. No duplicar módulos para Mac y Windows.

### Patrones que sí aportan

| Patrón | Cuándo utilizarlo |
|---|---|
| Ports & Adapters | Hardware, almacenamiento, decodificadores, reloj, servicios externos |
| Strategy | Algoritmos intercambiables como filtros o curvas de crossfader |
| State Machine | Estados de transporte, carga, error y grabación |
| Command | Acciones de UI/MIDI/teclado y órdenes hacia el motor |
| Observer / snapshots | Actualizar UI desde un estado coherente, fuera del hilo de audio |
| Repository | Biblioteca y persistencia, nunca para inventar una capa sobre cada clase |
| RAII | Recursos, buffers, handles y ciclo de vida seguro |
| Dependency Injection | Composición explícita por constructor y tests con dobles |

Evitar Singleton global mutable, service locators, event buses universales, God Objects, herencia profunda, metaprogramación innecesaria y acceso directo a SQLite desde vistas. Usar composición y tipos de valor. Interfaces virtuales en límites donde aporten sustitución; no en el camino crítico sin medir.

## 4. Control del tamaño y complejidad

Los límites se miden sobre código propio (no archivos generados, fixtures o dependencias vendorizadas). No dividir artificialmente un método para engañar las métricas.

| Métrica | Objetivo | Regla de revisión |
|---|---:|---|
| Archivo productivo .cpp/.h | <= 300 líneas | > 400 requiere justificar o dividir antes de merge |
| Función | <= 40 líneas | > 60 requiere revisión explícita |
| Complejidad ciclomática | <= 10 | > 15 requiere refactor o excepción documentada |
| Profundidad de anidación | <= 3 | Preferir retornos tempranos y funciones con nombre |
| Parámetros | <= 4 habituales | > 5 revisar si corresponde un tipo de valor cohesivo |
| Duplicación de código | <= 3% inicial | No repetir lógica crítica; no abstraer coincidencias accidentales |
| Archivos por feature | Sin cuota artificial | Revisar archivos nuevos vs reutilizados; mantener cohesión |

- Un archivo debe tener una responsabilidad reconocible por su nombre. Es válido agrupar tipos pequeños relacionados.
- No usar nombres genéricos como Utils, Helpers, Manager o Common para ocultar responsabilidad. Nombrar por lo que hacen, p. ej. TrackPathResolver.
- Eliminar código muerto, imports/includes innecesarios, comentarios obsoletos y componentes duplicados.
- Exponer la API pública mínima de cada módulo; mantener detalles privados.
- Mantener PRs enfocados; objetivo de <= 400 líneas cambiadas de código productivo cuando sea viable. Separar refactor de cambios de comportamiento.

## 5. Estilo, seguridad de C++ y consistencia

- Identificadores y comentarios técnicos en inglés; mensajes UI mediante recursos localizables.
- Clases y tipos PascalCase; funciones y variables camelCase; constantes kPascalCase. Una sola convención.
- C++ moderno: RAII, const-correctness, smart pointers según propiedad explícita, std::span, std::optional y tipos fuertes para unidades.
- No new/delete manual salvo encapsulación justificada de APIs; no raw owning pointers.
- No casts inseguros, aritmética de punteros opaca ni comportamiento indefinido. Comprobar índices, rangos, NaN/Inf y desbordamientos.
- Unidades explícitas: SampleIndex, SampleRate, Beats, Decibels, Milliseconds. Evitar números mágicos.
- Los errores de usuario son resultados tipados y mensajes accionables. No capturar y silenciar excepciones.
- El compilador debe encontrar errores antes que QA; tratar warnings como errores para código propio, sin romper por warnings de terceros.
- .clang-format y .clang-tidy son fuentes únicas de formato y análisis. Prohibido añadir NOLINT o desactivar reglas para hacer pasar CI sin una excepción precisa, revisada y temporal.
- Habilitar checks pertinentes de bugprone, modernize, performance, portability, readability y cppcoreguidelines; desactivar solo falsos positivos justificados.
- Warnings sugeridos: -Wall -Wextra -Wpedantic y relevantes de conversión (Clang), /W4 /WX (MSVC). Aplicarlos por target; /WX no a terceros.
- Includes propios primero, dependencias después; headers autocontenidos, sin using namespace en headers.

## 6. Reglas críticas de audio en tiempo real

El callback de audio tiene presupuesto de ejecución estricto: bufferFrames / sampleRate. Debe ser determinista, acotado y no bloquearse.

**Prohibido dentro del callback:**
- Reservar/liberar memoria dinámica; redimensionar contenedores; destruir recursos pesados accidentalmente.
- Mutex, locks, wait, sleeps, I/O, consultas SQLite, logger, red, acceso al disco, llamadas UI o trabajo de análisis.
- Excepciones que escapen, operaciones de coste impredecible o llamadas a APIs que puedan bloquear.
- Ejecutar modelos o análisis pesados, decodificar archivos desde disco, registrar mensajes por muestra.

**Obligatorio:**
- Un reloj maestro de muestras; transporte, sincronización y loops referidos a él.
- Buffers y recursos preasignados; colas acotadas con propiedad de hilos explícita (SPSC donde aplique); política de cola llena y de buffer vacío.
- Comandos validados y aplicados en fronteras de bloque; timestamps en muestras cuando se requiera precisión.
- Separar hilos UI, audio y workers de decodificación/análisis/exportación; snapshots coherentes y sin contención.
- Ganancia y transiciones suavizadas; controlar clipping, valores no finitos, cambios de sample rate, desconexiones y underflows.
- Política segura cuando falle una salida: detener/silenciar de forma controlada, informar y evitar autoarranque inesperado.
- Medir latencia extremo a extremo cuando sea posible, uso de CPU, underruns y tiempo p95/p99 del callback por dispositivo y tamaño de buffer; no confundir latencia teórica del buffer con latencia real.
- Establecer primero línea base con dos decks y salida estéreo. Meta provisional: cero underruns durante 30 min en hardware de referencia; p99 inferior al 50% del presupuesto por bloque. Revisar con mediciones reales antes de prometer latencias.
- Probar primero 44.1/48 kHz y 128/256/512 frames; soportar configuraciones negociadas de cada dispositivo sin hardcodes.
- Los fixtures de pruebas deben ser propios/autorizados o silencio y datos de prueba no musicales; no descargar canciones ni incorporar música protegida al repo.

## 7. Estado, UX y accesibilidad

- Una fuente de verdad por estado: el snapshot del motor informa transporte y posición. La UI no inventa progreso ni controla el reloj.
- Componentes pequeños y reusables; design tokens centralizados para color, fuente, espaciado, tamaños, bordes y estado.
- No hardcodear colores en cada pantalla. No duplicar widgets para cada deck; componer con parámetros.
- Aplicar teclado, drag & drop, menús contextuales, foco visible, nombres accesibles y escalado de DPI/Retina.
- Diseñar a 1280×800 como referencia inicial y validar 1920×1080, ventanas redimensionadas y pantallas de alta densidad. No asumir fullscreen.
- Waveforms y medidores con frecuencia de refresco acotada y caché; no renderizar en el hilo de audio.
- Disponibilidad de controles según estado real; estados empty/loading/error/disconnected/ready visibles; no botones decorativos que simulen funcionalidad.
- No cambiar comportamiento aprobado al corregir estilos. Comparar antes/después y probar todos los flujos afectados.

## 8. Datos locales, seguridad y privacidad

- La biblioteca referencia archivos elegidos por el usuario; no duplicar su música de forma automática.
- SQLite con migraciones incrementales, transacciones, consultas parametrizadas e índices justificados.
- Guardar ajustes en directorios de datos de cada usuario. Usar std::filesystem y adaptadores portables; no asumir rutas UNIX o de Windows.
- Manejar Unicode, espacios, archivos movidos o desconectados, metadata corrupta, permisos y disco lleno.
- Validar tamaños, formatos y límites de memoria al decodificar archivos. No confiar en metadata ni nombres suministrados externamente.
- Persistencia atómica o transaccional. Recuperación tras cierre inesperado; nunca sobrescribir pistas fuente ni grabaciones silenciosamente.
- No incluir claves, secretos, rutas privadas, archivos personales, media local, build artifacts ni caches en Git. Logs rotados y sin datos sensibles.
- Sin uploads ni telemetría por default. Toda integración externa requiere alcance, consentimiento y documentación.
- Dependencias y codecs: versiones fijadas, revisión de licencia y vulnerabilidades, SBOM/THIRD_PARTY_NOTICES antes de distribuir. ASIO, codecs, plugins y modelos se evalúan por separado. No agregar una librería para resolver algo trivial.

## 9. Testing obligatorio

| Nivel | Qué validar |
|---|---|
| Unit | Reglas de transporte, mezcla, límites, estado, comandos, rutas, persistencia |
| DSP/regresión | Equivalencia numérica con tolerancia documentada, silencio, límites, clipping, pérdidas de muestras y transiciones |
| Integración | Engine + decodificador + colas, SQLite + migraciones, dispositivos simulados |
| UI | Acciones reales, estados, teclado, escalado, manejo de errores |
| E2E | Abrir aplicación, importar dos archivos autorizados, play/pause/seek, mezclar, guardar sesión y reabrir |
| Hardware | CoreAudio y WASAPI en equipos físicos, cambio de buffer, sample rate, rutas y desconexión |
| Performance | Benchmark reproducible, uso de CPU/RAM, tiempo de callback, underruns, tiempo de carga |

- Tests deben ser deterministas, aislados, sin Internet y sin sleeps arbitrarios. Usar reloj falso, directorios temporales y adaptadores controlables.
- Añadir casos positivos, negativos, límites, cancelación y regresión ante cada bug.
- Cobertura inicial mínima propuesta: **80% de líneas** y **70% de ramas** en dominio/audio testeable; **90% de líneas** en reglas críticas de transporte y mezcla. Excluir únicamente código generado y adaptadores que requieren hardware, con pruebas dedicadas. Revisar denominadores; no confundir cobertura con calidad.
- CI debe ejecutar todos los tests, no solo compilar; fallos o regresiones bloquean merge. No actualizar snapshots o desactivar pruebas para ocultar regresiones.
- ASan/UBSan en runner compatible; TSan para pruebas concurrentes separadas del callback real. Debug y Release verificados. No presentar simuladores o CI headless como prueba de hardware.
- Registrar SHA, SO, arquitectura, versiones de compilador, dispositivo, tasa/buffer, resultado y limitaciones de cada prueba manual.

## 10. Builds, CI/CD y Git

- CMake moderno por targets; sin flags globales arbitrarios, glob recursivo para fuentes ni paths absolutos del desarrollador.
- Presets versionados y comandos reproducibles: configure, build, format-check, lint, test, coverage, package. Documentar comandos exactos en README tras implementarlos. CMakeUserPresets.json local, ignorado.
- Pin de compilador/dependencias y GitHub Actions; actualizar de forma controlada, una PR por grupo lógico.
- main siempre estable. Branches feature/<nombre>, fix/<nombre>, refactor/<nombre>; commits Conventional Commits. Sin force-push a main ni merges con checks fallidos.
- CI PR: configurar, formato, análisis, compilar con warnings strict, tests y coverage en ambos SO; sanitizers en entornos compatibles; pruebas de packaging.
- Releases: tag SemVer, changelog, binarios .app/.dmg y .exe/MSI según plataforma comprobada, checksums, notas de compatibilidad. Firma de código y notarización cuando corresponda; secretos en CI, nunca en el repo.
- No agregar simulaciones de workflows que siempre pasan ni utilizar continue-on-error para ocultar resultados obligatorios.
- CI no debe subir bibliotecas de audio de usuarios ni logs con información privada.

## 11. Especificaciones, ADRs y uso de agentes de IA

1. Leer AGENTS.md, docs/PRODUCT.md, ARCHITECTURE.md y el código existente antes de cambiarlo.
2. Identificar el requerimiento, casos de aceptación, dependencias y alcance. Para funcionalidades nuevas, escribir especificación breve y plan de pruebas primero.
3. Buscar funciones y componentes reutilizables antes de crear archivos. Explicar en la PR cualquier archivo nuevo y por qué no se reutilizó lo existente.
4. Mantener cambios enfocados. No reestructurar todo el proyecto para solucionar un bug localizado.
5. Registrar decisiones irreversibles o costosas en ADRs: problema, alternativas, decisión, consecuencias, evidencia. No crear ADR para cada cambio trivial.
6. Ejecutar formatter, build, lint, tests y validación de la entrada real usada por el usuario. Reportar resultado real y qué faltó comprobar.
7. Presentar resumen, archivos modificados, pruebas y riesgos. Si cambia UI, incluir antes/después.
8. No inventar APIs, plugins ni versiones. Consultar documentación oficial de versiones fijadas. No afirmar que compila, funciona o alcanza cobertura si no hay evidencia.
9. No hacer commits, pushes, releases, acciones externas, cambios de licencia ni instalar dependencias fuera del alcance autorizado.
10. No introducir reglas que contradigan estas normas. Cualquier excepción debe tener motivo, alcance, responsable y condición de retiro.

## 12. Definition of Done (bloqueante)

- [ ] Criterios de aceptación cumplidos y reproducibles.
- [ ] Se reutilizó código existente y se mantuvieron los límites entre módulos.
- [ ] Sin archivos gigantes, lógica duplicada ni deuda nueva sin excepción revisada.
- [ ] Cero warnings nuevos, formatting y lint verdes.
- [ ] Tests unitarios, integración y regresión pasan; coverage medido.
- [ ] Validación macOS y Windows en CI; hardware real cuando el cambio afecta audio.
- [ ] Callback no viola reglas de tiempo real; rendimiento medido si corresponde.
- [ ] UI conserva acciones y comportamiento previos; errores y accesibilidad comprobados.
- [ ] Privacidad, dependencias y licencias revisadas.
- [ ] Documentación actualizada; ningún secreto o archivo personal en el diff.
- [ ] Evidencia vinculada al SHA; limitaciones declaradas, no ocultadas.

**Si falta un check que aplica al cambio, la tarea NO está terminada.**

## 13. Primera entrega antes de expandir funcionalidades

1. Confirmar stack/licencias y targets de escritorio.
2. Crear esqueleto mínimo con CMake, reglas de lint, tests y CI para ambas plataformas.
3. Entregar una sección vertical real: importar dos archivos locales autorizados, transportes independientes, mezcla/crossfader y salida estéreo con latencia medida.
4. Empaquetar y abrir en Mac y Windows. Documentar resultados.
5. Solo entonces ampliar biblioteca, waveforms, beatgrid, cues, loops, sync, efectos, controladores, stems y funcionalidades avanzadas de acuerdo con roadmap.

No diseñar primero cien pantallas ni fabricar decenas de archivos vacíos. El núcleo debe funcionar antes de crecer.

## Fuentes técnicas oficiales

- [JUCE — repositorio y plataformas](https://github.com/juce-framework/JUCE)
- [JUCE — AudioDeviceManager](https://juce.com/tutorials/tutorial_audio_device_manager/)
- [JUCE — licenciamiento](https://juce.com/get-juce/)
- [CMake — presets y uso](https://cmake.org/cmake/help/latest/guide/user-interaction/)
- [ClangFormat](https://clang.llvm.org/docs/ClangFormat.html)
- [Clang-Tidy](https://clang.llvm.org/extra/clang-tidy/)

## 14. Orquestación de Codex
Para trabajo de ingeniería utiliza [AGENT_WORKFLOW.md](docs/AGENT_WORKFLOW.md) y los perfiles versionados de .codex/agents/. El chat principal actúa como orquestador y no autoaprueba su implementación. Prioriza trabajo secuencial cuando existan dependencias, paraleliza solo tareas independientes. Cualquier cambio visual necesita propuesta de Designer y aprobación del usuario antes de editar UI; el agente QA verifica el diff exacto. No sustituir modelos ni afirmar Impeccable habilitado sin verificar.
