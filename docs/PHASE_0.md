# Fase 0 · Dos decks con salida estéreo

**Plan y propuesta visual aprobados por Kevin el 24 de diciembre de 2026 para implementación local.** Las comprobaciones previas de esta página describen el momento de la propuesta. El [registro de ejecución](../CHECKPOINT.md) recoge las pruebas posteriores y el [ADR de la primera compilación](adr/0001-native-baseline.md) documenta la precarga y la conversión de tasa adoptadas.
**Ampliación posterior aprobada.** El [contrato de formatos](PHASE_0_FORMATS.md) amplía el alcance inicial WAV 16/24 a MP3, M4A y WAV de 32 bits. El plan original se conserva como referencia.

Base de la revisión en `main`, SHA `1c7907f3c1a48620c6466d5daa061657af0ab2f9`. El árbol inicial contiene documentación y perfiles, sin fuentes de la app, tests ni build.

[Ver la cabina local](design/phase-0.html) · [Guía visual](design/README.md) · [Roadmap](ROADMAP.md) · [Flujo de revisión](AGENT_WORKFLOW.md)

## Alcance aprobado

Al abrir la aplicación en macOS Apple Silicon o Windows x64, el usuario elige una salida estéreo y carga dos archivos locales autorizados. Puede desplazar, pausar y reproducir cada pista por separado, ajustar ambos niveles y pasar de A a B. La aplicación arranca en silencio y funciona sin conexión, cuenta ni servidor.

| Decisión propuesta | Efecto para quien mezcla |
|---|---|
| Empezar con WAV PCM entero de 16 o 24 bits, mono o estéreo, a 44,1 o 48 kHz | El selector explica los formatos admitidos. Se duplica mono a ambos canales y se convierte a la tasa efectiva en segundo plano. Otros formatos se rechazan con indicaciones para elegir otro archivo. |
| Faders lineales de 0 a 100 %, inicialmente al 100 %. Crossfader lineal centrado | En el centro cada deck aporta el 50 % de su amplitud tras el fader. Si solo suena A, desplazar el crossfader al extremo A devuelve su nivel completo. |
| Bloquear la sustitución del deck que está sonando | El usuario debe pausarlo antes de cargar otro archivo. El otro deck sigue disponible. |
| C++20, CMake, JUCE en la interfaz y adaptadores, CoreAudio y WASAPI | El dominio y el motor se mantienen independientes de JUCE. Revisar versiones, procedencia y licencias antes de integrar dependencias. Ninguna compra ni distribución incluida. |

La aprobación del **plan** y la de la **propuesta visual** se registran por separado. Ambas deben ser explícitas antes de implementar. La biblioteca, SQLite, restauración de sesión, formas de onda, BPM, cues, loops, EQ, efectos, grabación, MIDI, PFL y ASIO quedan para fases posteriores.

## Contrato de interacción

- **Carga.** Un componente parametrizado para A y B. Selector y arrastre validan igual. Cerrar el selector conserva la pista. Aceptar un archivo inicia una nueva carga. Cancelar esa carga deja el deck vacío. Mostrar nombre, causa y acción de recuperación ante error, sin exponer rutas privadas.
- **Transporte.** Vacío → Cargando → Listo → Reproduciendo ↔ Pausado. Llegar al final silencia el resto del bloque. Reproducir desde Fin vuelve al inicio. El desplazamiento se limita al intervalo de la pista y conserva pausa o reproducción salvo al llegar al final. Mostrar posición y duración confirmadas por el motor.
- **Salida.** Ofrecer dispositivo, tasa y bloque compatibles. Mostrar los valores negociados. Sin ruta estéreo se inhibe la reproducción y se permite corregir la salida. Al cambiarla o perderla, silenciar ambos decks, conservar posiciones y exigir una nueva orden de reproducción tras recuperar la ruta.
- **Accesibilidad.** Teclado y ratón comparten acciones. Mantener foco visible, nombres accesibles con identificación del deck, estados legibles sin depender del color y mensajes de recuperación junto al control afectado.

## Contrato del motor

1. La aplicación coordina la selección y el ciclo de vida. El motor aplica comandos validados en fronteras de bloque y publica snapshots coherentes. Un reloj maestro cuenta frames de salida en 64 bits. La posición temporal de cada pista se conserva al cambiar de tasa.
2. Un worker por deck valida cabecera, tamaños, duración y desbordamientos antes de decodificar. Prepara PCM en bloques preasignados y acotados. Una generación identifica carga, desplazamiento y configuración de salida. Descartar resultados tardíos y liberar recursos pesados fuera del callback.
3. Cada cola tiene productor, consumidor, capacidad y límite de trabajo por bloque definidos. Consolidar movimientos continuos de faders. Si la cola de transporte está llena, indicar que la orden se rechazó y permitir reintento. La UI espera confirmación. Si falta PCM, silenciar solo los frames ausentes de ese deck, avanzar únicamente lo consumido y contar el incidente por separado del fin de pista y de los underruns del dispositivo.
4. Para cada canal, con ganancias `a, b` y posición `x` en el intervalo de 0 a 1, la mezcla estable es `(1 − x) · a · A + x · b · B`. Suavizar transiciones de transporte y ganancia, sanear valores no finitos y acotar la salida a `[-1, 1]`. Fijar la duración y tolerancia de las rampas antes del corte de DSP.
5. El callback consume PCM, mezcla y publica datos acotados. Quedan fuera las reservas y liberaciones, bloqueos, esperas, E/S, logs, UI, análisis y excepciones. Cambios de dispositivo, cierre de workers y agregación de métricas se hacen fuera del hilo de audio.

## Secuencia y revisión

| Paso | Responsable y entrega | Evidencia necesaria para avanzar |
|---|---|---|
| 0.0 | Kevin revisa alcance y cabina. Orquestador verifica herramientas y documenta las decisiones costosas en un ADR al fijar versiones y licencias. | Ambas aprobaciones y dependencias verificadas para el corte. |
| 0.1 | `developer` prepara CMake, presets, calidad, CI Mac/Windows, Catch2 y CTest con una regla de dominio real. | Compilación Debug y Release, tests positivos y negativos, formato, lint, cobertura y QA independiente. |
| 0.2 | Transporte, reloj, mezcla y snapshots sin dispositivo. Revisión de Astra para DSP, reloj y concurrencia. | Posición por bloque, extremos y centro de mezcla, límites y regresión reproducibles. |
| 0.3 | Workers WAV, transferencia de PCM y salida JUCE. | Dos entradas concurrentes, conversión de tasa, cancelación, desconexión y recuperación segura. |
| 0.4 | UI nativa según diseño aprobado y empaquetado local. | Comparación visual y recorrido offline de la `.app` y el `.exe` en cada sistema. |
| 0.5 | `qa` independiente verifica el conjunto integrado, CI y hardware. | Informe por criterio con SHA y diff exactos. Todo defecto vuelve al autor y requiere nueva verificación. |

**Primer encargo después de aprobar.** Limitar 0.1 a `CMakeLists.txt`, `CMakePresets.json`, `.clang-format`, `.clang-tidy`, configuración de CI, una regla de salida en `src/domain/`, sus pruebas en `tests/domain/` y comandos reproducibles en `README.md`. Aceptar configuraciones estéreo negociadas, incluido un bloque válido fuera de los tres tamaños de referencia. Rechazar tasas no positivas o no finitas, bloque vacío y rutas con menos de dos canales. Introducir cada target adicional cuando tenga código propio.

Cada corte pasa a QA independiente con la especificación aprobada, SHA base, diff exacto incluidos archivos nuevos y comandos de reproducción. Paralelizar únicamente trabajo con contratos estables y archivos disjuntos. Reservar `routine_developer` para tareas mecánicas de bajo riesgo. Ejecutar CI remota, publicar o hacer push requiere autorización aparte. Ningún resultado local sustituye una comprobación remota o física pendiente.

## Plan de pruebas y criterios de salida

| Área | Comprobación |
|---|---|
| Transporte | Reloj controlado sin esperas arbitrarias. Pausar A mientras B avanza, buscar al inicio y al final, procesar último bloque parcial, reiniciar tras fin y rechazar órdenes inválidas o tardías. |
| Mezcla | Silencio exacto. Verificar matemáticamente los pesos en extremos y centro, rampas, límites y NaN/Inf. Tolerancia propuesta de `1e-6` para coeficientes estables. Verificar mezcla audible y separación de canales con archivos que Kevin autorice. El silencio por sí solo deja esas pruebas bloqueadas. |
| Carga y concurrencia | Rutas Unicode y espacios, permisos denegados, archivo ausente, truncado o incompatible, cancelación, reemplazo rápido, cola llena, falta de PCM, tasas distintas, cambio de salida y cierre durante carga. Verificar originales intactos. |
| Interfaz y E2E | Abrir ambos paquetes offline en sus sistemas. Cargar dos pistas, reproducir, pausar, desplazar, mezclar, desconectar y recuperar sin autoarranque. Probar teclado, ratón, foco, nombres accesibles, 1280×800, 1920×1080, redimensionado y Retina/DPI. |
| Calidad | Sin avisos nuevos. Formato, análisis, build, tests y cobertura en ambos SO. Objetivos iniciales de 80 % de líneas y 70 % de ramas en dominio/audio testeable, 90 % de líneas en transporte y mezcla críticos. Registrar exclusiones y denominadores. ASan/UBSan en runners compatibles y TSan separado para concurrencia. |
| Hardware | CoreAudio y WASAPI físicos con salida cableada o USB. Probar 44,1 y 48 kHz con 128, 256 y 512 frames donde se admitan. Registrar negociación y combinaciones sin verificar. Dos decks durante al menos 30 minutos por equipo de referencia. Objetivos de cero underruns y p99 del callback inferior a la mitad de `frames / tasa`. |
| Rendimiento | Registrar p95 y p99, CPU, RAM, carga, faltas de PCM y underruns. Medir latencia física aparte con ruta e insumos autorizados. El presupuesto del bloque solo mide tiempo disponible. |

Solo se admite silencio o archivos de audio locales autorizados por Kevin. No generar ni descargar música. Registrar por criterio `PASS`, `FAIL` o `BLOCKED`, SHA y diff, SO, arquitectura, compilador, versiones, dispositivo, tasa, bloque, método y resultado. Si faltan insumos, hardware o CI, dejar la comprobación correspondiente bloqueada. Aplicar la [Definition of Done](../AGENTS.md) completa antes del cierre.

## Verificación previa local · registro histórico anterior a la aprobación

Se leyeron [AGENTS.md](../AGENTS.md), [Producto](PRODUCT.md), [Arquitectura](ARCHITECTURE.md), [Roadmap](ROADMAP.md), [Flujo](AGENT_WORKFLOW.md) y los cinco perfiles de [Codex](../.codex/agents/). Los nombres de cada TOML coinciden con los roles registrados. El catálogo de modelos de la sesión incluye los tres identificadores y admite los niveles configurados.

| Perfil | Modelo y nivel | Ejecución en esta revisión |
|---|---|---|
| `planner` | `gpt-6.3-astra` · xhigh | Invocado primero. Preparó el plan y compartió el contrato con diseño. |
| `designer` | `gpt-6.3-astra` · high | Invocado en paralelo. Responsable de `docs/design/`. |
| `developer` | `gpt-6.2-sol` · medium | Disponible en catálogo. Pendiente de aprobación. |
| `routine_developer` | `gpt-6-luna` · high | Disponible en catálogo. Sin tarea asignada. |
| `qa` | `gpt-6.3-astra` · high | Disponible en catálogo. Pendiente del diff de implementación. |

La orquestación consolidó el plan y comprobó el entorno. La disponibilidad en catálogo no prueba la ejecución de los tres perfiles reservados.

| Comprobación del Mac | Resultado observado |
|---|---|
| `sw_vers`, `uname -m`, `xcodebuild -version`, `xcrun --show-sdk-version` | macOS 27.2.1 (26B131), arm64, Xcode 27.2 (27B52), SDK 27.2. |
| `clang++ --version` y prueba aislada con `-std=c++20 -Wall -Wextra -Wpedantic -Werror` | **PASS**. Apple Clang 21.0.0. Se comprobaron conceptos y `std::span`. El ejecutable Mach-O arm64 enlazó y terminó con código 0. Xcode emitió mensajes sobre eventos de archivos y caché del entorno. Se retiró el binario temporal. |
| `command -v` y rutas habituales | **BLOCKED**. CMake, CTest, clang-format, clang-tidy y Ninja ausentes del PATH. Ninja solo sería necesario si se elige ese generador. `xcrun` localizó llvm-cov y llvm-profdata. |
| Integración JUCE | **BLOCKED**. Fuentes y configuración ausentes del proyecto. Sin JUCE_DIR, JUCE_ROOT ni CMAKE_PREFIX_PATH definidos. No se encontró JUCEConfig.cmake ni juce_core.h en Homebrew, /usr/local o /Library/Frameworks, ni una entrada de JUCE en el registro local de CMake. Sin prueba de enlace con JUCE. |
| Windows, CI, hardware y audio | **Pendientes**. Ninguna medición de rendimiento, cobertura o validación de la aplicación. |

La [documentación de JUCE](https://github.com/juce-framework/JUCE#cmake) indica CMake 3.22 o superior para la rama consultada. Verificar el requisito de la versión que se fije y revisar su [licencia](https://juce.com/get-juce/) antes de incorporarla. La vía comercial puede ser necesaria según el uso y la distribución. No se instaló ninguna herramienta del stack.

**Impeccable · BLOCKED.** La skill no estaba en el catálogo de la sesión, en el repo ni en las rutas de usuario consultadas. Codex descubre las [skills del proyecto](https://learn.chatgpt.com/docs/build-skills) en `.agents/skills`. El intento de crear esa carpeta devolvió `Operation not permitted`. La política del entorno protege `.agents` y Kevin pidió conservar los permisos. No se ejecutó el instalador, no se activaron hooks ni se cambió la configuración. Como referencia manual de diseño se consultaron [Operate](https://github.com/pbakaus/impeccable/blob/main/.agents/skills/impeccable/reference/operate.md) y [Craft floor](https://github.com/pbakaus/impeccable/blob/main/.agents/skills/impeccable/reference/craft-floor.md) del proyecto oficial. Quedan sin ejecutar la skill y su auditoría.

### Repetir las comprobaciones básicas en el Mac

Desde la raíz del repo, estos comandos identifican las herramientas disponibles y repiten la comprobación de sintaxis C++20 sin instalar dependencias ni compilar la aplicación.

```sh
git rev-parse HEAD
sw_vers
uname -m
xcode-select -p
xcodebuild -version
xcrun --show-sdk-version
clang++ --version
for tool in cmake ctest clang-format clang-tidy ninja juceaide Projucer
do
    command -v "$tool" || printf '%s ausente del PATH\n' "$tool"
done
printf '%s\n' '#include <concepts>' '#include <span>' \
    'static_assert(__cplusplus >= 202002L);' 'static_assert(std::integral<int>);' \
    'static_assert(std::span<int>{}.empty());' |
    clang++ -std=c++20 -Wall -Wextra -Wpedantic -Werror -x c++ -fsyntax-only -
```

## Extensión solicitada por Kevin · Consola y USB

El usuario debe poder elegir una consola con interfaz de audio, audífonos USB o la salida del equipo entre los dispositivos que el sistema presenta a CoreAudio o WASAPI. Mostrar pares estéreo reales y los valores negociados. Enumerar en caliente sin cambiar la ruta activa. La selección se aplica explícitamente, deja los decks pausados y no se redirige a altavoces automáticamente si se pierde la consola. Cancelar o aplicar el mismo estado debe conservar el transporte. Una unidad de almacenamiento montada se usa mediante selector y arrastre del archivo elegido. No catalogar el volumen automáticamente.

Verificar sin dispositivo, mono, salida 1–2 y 3–4, par rechazado, dispositivo que desaparece entre selección y aplicación, desconexión mientras suena y reconexión manual. Repetir con hardware físico. Los conectores analógicos de una consola dependen de su enrutamiento interno. El máster estéreo de este corte no incluye MIDI ni preescucha independiente.

### Conexión identificada

Kevin identificó una Numark Mixtrack Pro FX. Al elegir un dispositivo nuevo, proponer un par solo si es el único, con frecuencia y búfer automáticos. En caso de pérdida de una opción, requerir nueva selección sin sustituir el destino por otro dispositivo o par. Si el par activo cambia de nombre, desconectar y pausar. Si la pista llega al fin antes de que cambie el botón Pausar, una pausa tardía debe conservar ese fin. Las pruebas simuladas cubren estas transiciones y la guía de [uso y conexiones](USO.md) delimita las comprobaciones físicas pendientes.
