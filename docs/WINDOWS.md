# Verificación de DJ Desktop en Windows x64

El kit local contiene las fuentes de la cabina con grabación del máster, rejilla, Compases, biblioteca y navegación, JUCE 8.0.8 y Catch2 3.8.1 con sus licencias, la amalgama de SQLite 3.55.0 y el verificador. No incluye instalador, compilador, ejecutable, bibliotecas personales, música ni mapas MIDI. Se prepara en Mac y debe compilarse y probarse en un Windows real. No distribuir. El uso comercial y la distribución de JUCE requieren revisión aparte.

## Antes de empezar

1. Comprueba el SHA-256 del ZIP frente al registro local de entrega. Descomprímelo en un directorio nuevo de ruta corta, por ejemplo `C:\DJCabina`. Deben verse `CMakeLists.txt`, `SHA256SUMS`, `scripts` y `.tools` en esa raíz. No mezcles archivos de otra instalación. El manifiesto interno detecta cambios accidentales, pero no autentica por sí solo la procedencia del ZIP.
2. Usa **x64 Native Tools Command Prompt** de Visual Studio con MSVC v143 14.44 (cl 19.44 x64) y Windows SDK para escritorio. Comprueba que las ediciones Windows N disponen de Media Foundation para MP3 y M4A. Si el dispositivo de audio necesita un controlador, comprueba su origen y licencia antes de instalarlo. El verificador no instala herramientas ni modifica el sistema.
3. Ten disponibles Python 3.10 o posterior, CMake 3.31.6, Ninja 1.11.1 y LLVM 19.1.7 para Windows x64. El perfil de referencia de CI usa Python 3.12.10 y el paquete Python ninja 1.11.1.4. El PATH debe resolver `cl`, `dumpbin`, `cmake`, `ctest`, `ninja`, `clang++`, `clang-format`, `clang-tidy`, `llvm-profdata` y `llvm-cov`. Las cinco herramientas LLVM deben estar en la misma carpeta y las dos de MSVC también deben compartir directorio. Usa una consola de desarrollo ya configurada. No se requieren permisos de administrador para ejecutar estas pruebas.

## Recorrido reproducible

Después de entrar en la raíz extraída, ejecuta cada comando por separado. Si falla, conserva la salida de diagnóstico y detente antes de abrir la aplicación.

```bat
python scripts\verify_windows.py --check-only
python scripts\verify_windows.py
```

Mantén las herramientas y los entornos Python fuera de esta extracción. Las instrucciones de preparación de `docs/BUILD.md` para el ZIP genérico añaden archivos en `.tools` y no se aplican a este kit. El verificador exige una extracción limpia y rechaza archivos adicionales. Guarda los registros fuera de la carpeta de fuentes hasta que termine el proceso. Para repetir una compilación completa usa otra extracción nueva.

El primer comando verifica los archivos y la preparación del proyecto. Es portable. El segundo está reservado a Windows x64. Comprueba las herramientas, compila Debug y Release, ejecuta los tests, formato y análisis, instala el ejecutable local y genera cobertura del núcleo con Clang. Comprueba el formato PE x64 y las dependencias. El perfil de cobertura en Windows excluye la UI JUCE. Revisa el informe y compara manualmente los porcentajes de líneas y ramas con los objetivos de AGENTS.md §9. El verificador genera el informe sin certificar los mínimos. La aplicación no arranca durante el script. La preparación de los árboles CMake se hace sin descargas.

## Prueba manual en un equipo Windows

Cuando el verificador termine correctamente, conserva los resultados y realiza esta prueba sin solaparte con una sesión abierta.

1. Abre `build\package\Windows\DJ Desktop.exe` y comprueba dos decks vacíos, sin arranque de transporte ni reapertura de pistas. Repite el recorrido con ventanas de 960 × 660, 1280 × 800 y 1920 × 1080 cuando la pantalla lo permita, a escala normal y alta.
2. Con dos WAV de silencio de prueba locales y nombres Unicode, usa **Carpeta**, búsqueda, teclado y **Cargar A/B**. Comprueba navegación por carpetas, Subir, selección por arrastre y Load 1 y 2 con mensajes simulados. Abrir carpetas no debe cargar ni reproducir. Abre la lista y ciérrala sin cambiar el transporte. Comprueba zoom, posición, pausa independiente, faders y crossfader. Confirma que una carga no sustituye un deck activo. Revisa la respuesta a un archivo temporal ausente o dañado. Si dispones de MP3 y M4A autorizados, comprueba su carga en pausa.
3. Comprueba WASAPI en el dispositivo autorizado, tasa y búfer efectivos, pérdida y reconexión segura. Separa la prueba de controlador MIDI de la ruta de audio. En esta entrega la verificación física con la Numark está aplazada. PFL separado exige dos pares en la misma interfaz. Un único par no prueba la preescucha.
4. Guarda una playlist con dos pistas de silencio. Comprueba la restauración en pausa, Compases y una toma WAV de máster en NTFS. Verifica nombre, contador, parada, formato estéreo y recuperación tras perder la salida. Un volumen sin enlaces duros debe rechazarse antes de iniciar. No captures el micrófono ni la salida del sistema.
5. Para el ensayo físico de 30 minutos, revisa `docs/BUILD.md` y compila el objetivo `dj_hardware`. Registra p95, p99, XRuns y configuración. La latencia de extremo a extremo requiere medir un retorno físico. El ensayo con reloj simulado no sustituye esa medición.

## Registro que cierra la verificación

Abre una carpeta con dos archivos de silencio sin guardarla. Verifica que aparezca el avance y la ganancia y que la biblioteca siga vacía. Cambia de carpeta y verifica que no reaparezcan resultados de la anterior.

Verifica también **Acciones… → Reanalizar pistas sin BPM o tono** con pistas de silencio ya analizadas. Deben conservarse sin BPM ni tono y con su rejilla manual si existe. Cierra y vuelve a abrir para comprobar que no se repite el cálculo por defecto.

Guarda localmente bajo `build` el SHA de base y de paquete, las versiones de Windows, arquitectura, SDK, herramientas y controladores, resultado de cada comando, hash del EXE, apertura, estado de cada prueba y límites. No subas registros con rutas privadas ni archivos personales. Marca lo que falte como pendiente. Windows, CI, hardware y la apertura del paquete Mac son comprobaciones independientes.

## Preparación local del kit de fuentes

Desde la raíz original, prepara los archivos de dependencias verificados en `.tools/archives` como indica [BUILD](BUILD.md) y ejecuta `python3 -B scripts/windows_kit.py`. El constructor vuelve a validar las tres dependencias y reúne las mismas fuentes que el ZIP genérico. El archivo resultante queda en `build/package/CompasesDetalle/DJ-Desktop-Windows-x64-sources.zip`. Se conservan aparte los kits anteriores. El empaquetado y la verificación de archivos en Mac dejan pendiente la compilación y ejecución en Windows.
