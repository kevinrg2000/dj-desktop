# Compilación local

La compilación requiere CMake 3.25 o posterior, Python 3.10 o posterior y un compilador C++20. En macOS se utiliza Xcode con su SDK. En Windows se necesita Visual Studio con el conjunto de herramientas de C++ y el SDK de Windows, desde una consola **Developer PowerShell** para x64. La cobertura requiere Clang, `llvm-cov` y `llvm-profdata` de la misma instalación. La aplicación funciona sin conexión una vez descargadas las dependencias.

## Lectores del sistema

El adaptador de macOS enlaza AudioToolbox y CoreFoundation. En Windows se enlazan mfplat, mfreadwrite, mfuuid, normaliz y ole32 del SDK. Para poder iniciar el ejecutable y usar MP3 y M4A/AAC, comprueba en destino la presencia de Media Foundation y sus códecs, especialmente en Windows N. No se instala un paquete de códecs. Las pruebas del núcleo usan silencio y datos numéricos. Prueba también el selector con un MP3 y un M4A autorizados en cada plataforma. Comprueba que aparece Listo, el reloj está a cero y el formato coincide. Mantén la reproducción detenida para esta comprobación.

## Dependencias del proyecto

Desde la raíz del repositorio, el siguiente comando instala herramientas de desarrollo gratuitas en `.tools/python`. Utiliza un entorno Python compatible con los paquetes binarios de la plataforma.

```sh
python3 -m pip --isolated install --target .tools/python --only-binary=:all: --no-deps --no-cache-dir --disable-pip-version-check cmake==3.31.6 ninja==1.11.1.4 clang-format==19.1.7 clang-tidy==19.1.0
export PYTHONPATH="$PWD/.tools/python"
export PATH="$PWD/.tools/python/bin:$PATH"
python3 scripts/bootstrap.py
```

En Windows x64, abre Developer PowerShell con Visual Studio 2022, el toolset de C++ 14.44 y el SDK de Windows. La matriz de CI utiliza Python 3.12.10 y LLVM 19.1.7. Comprueba que los ejecutables de LLVM, incluidos clang-format, clang-tidy, llvm-profdata, llvm-cov y clang++, corresponden a la misma distribución. La [configuración de CI](../.github/workflows/phase-zero.yml) fija el hash del archivo oficial de LLVM. Usa una carpeta de trabajo limpia y de ruta corta. Desde esa consola instala las herramientas de build en el proyecto.

```powershell
Get-Command cl, clang++, clang-format, clang-tidy, llvm-profdata, llvm-cov
py -3 -m pip --isolated install --target .tools/python --only-binary=:all: --no-deps --no-cache-dir --disable-pip-version-check cmake==3.31.6 ninja==1.11.1.4
$env:PYTHONPATH = "$PWD/.tools/python"
$env:PATH = "$PWD/.tools/python/bin;$PWD/.tools/python/Scripts;$env:PATH"
py -3 scripts/bootstrap.py
```

El script obtiene Catch2 3.8.1, JUCE 8.0.8 y SQLite 3.55.0 desde sus repositorios oficiales. Verifica SHA-256 antes de extraer fuentes en `.tools/Catch2`, `.tools/JUCE` y `.tools/SQLite`. No sobrescribe directorios existentes. Con los archivos comprimidos ya disponibles en `.tools/archives`, se puede usar `python3 scripts/bootstrap.py --offline`. Las herramientas y dependencias locales están excluidas de Git.

La biblioteca compila únicamente `sqlite3.c` y `sqlite3.h` de la [amalgama oficial de SQLite 3.55.0](https://www.sqlite.org/2026/sqlite-amalgamation-3550000.zip). Se contrastó la huella SHA3-256 publicada en [SQLite Download](https://www.sqlite.org/download.html), `d1ae05ff834bde94ce8d795034d3727ea12fae09711b96703539ba580b824214`. El instalador verifica SHA-256 `c3408626159420e3096ff78825648787eb92e3e1250ecbae1ea096cfeb1fd782` y [CMake](../cmake/SQLite.cmake) comprueba los dos archivos. [SQLite es de dominio público](https://www.sqlite.org/copyright.html). Se revisaron los [cambios](https://www.sqlite.org/changes.html) y [avisos de SQLite](https://www.sqlite.org/cves.html) al fijar la versión. El build activa FTS5, omite la carga de extensiones y usa consultas parametrizadas. Mantén la base local aislada y vuelve a revisar los avisos al actualizar dependencias o distribuir.

JUCE ofrece sus módulos bajo AGPLv3 y licencia comercial. El uso local de los módulos JUCE se plantea conforme a AGPLv3. Revisar la compatibilidad y los requisitos de licencia antes de distribuir cualquier binario. Estas instrucciones no cambian la licencia del código propio ni autorizan distribución.

## Configurar, compilar y probar

En macOS, con la consola anterior configurada.

```sh
cmake --preset debug
cmake --build --preset debug
ctest --preset debug
cmake --build --preset debug --target format-check lint
cmake --preset release
cmake --build --preset release
ctest --preset release
```

Los mismos comandos de CMake y CTest se aplican en Developer PowerShell x64 de Windows cuando las herramientas estén disponibles. Si `clang-format` o `clang-tidy` no está disponible, instala una distribución oficial compatible de LLVM y verifica las versiones antes de ejecutar los objetivos de calidad.

## Cobertura y sanitizadores

En macOS, con las herramientas LLVM de Xcode en el PATH.

```sh
cmake --preset coverage
cmake --build --preset coverage
cmake --preset sanitizers
cmake --build --preset sanitizers
ctest --preset sanitizers
cmake --preset tsan
cmake --build --preset tsan
ctest --preset tsan
```

En Windows, la cobertura requiere Clang con interfaz GNU y las herramientas LLVM en la consola con el SDK de MSVC. Los sanitizadores definidos en el preset `sanitizers` están habilitados para macOS. Las pruebas físicas de audio y de Windows requieren hardware y equipos reales.

## Privacidad y pruebas

Los tests de dominio usan valores numéricos. Para pruebas de reproducción utiliza silencio o archivos locales autorizados por su propietario. No añadas música, grabaciones, credenciales ni rutas personales al repositorio.

## Paquetes locales y verificación

El paquete incluye la aplicación y la herramienta de Terminal [dj_catalog_copy](BIBLIOTECA.md). El ZIP genérico contiene archivos de compilación y documentación. Su generación funciona también en la rama remota sin el archivo de GitHub Actions. Ese archivo solo existe en el Mac local hasta que GitHub permita enviar el workflow.

La entrega BibliotecaContinua usa una carpeta separada para conservar los paquetes anteriores. Después de compilar Release, instala con `cmake --install build/release --prefix build/package/BibliotecaContinua`. En macOS comprueba la firma ad hoc con `codesign --verify --deep --strict --verbose=2 "build/package/BibliotecaContinua/DJ Desktop.app"`. El ZIP de fuentes de esta entrega se genera en la misma carpeta con el comando indicado abajo. No abras la aplicación si hay una sesión abierta. La ejecución en Windows x64 queda pendiente.

Desde la raíz, después de Release, ejecuta los comandos siguientes. El archivo `build/package/BibliotecaContinua/DJ-Desktop-source.zip` de fuentes sirve para transferir el código a otro equipo autorizado. Incluye un manifiesto SHA-256 interno y excluye dependencias, herramientas, medios, capturas y binarios. La primera preparación en el equipo de destino requiere los archivos de dependencias o acceso a sus fuentes oficiales. La firma local de Mac es ad hoc y no sirve para distribución pública.

```sh
cmake --install build/release --prefix build/package/BibliotecaContinua
python3 scripts/source_package.py
codesign --force --sign - --timestamp=none "build/package/BibliotecaContinua/DJ Desktop.app"
codesign --verify --deep --strict --verbose=2 "build/package/BibliotecaContinua/DJ Desktop.app"

```

En Windows, descomprime el ZIP en una carpeta vacía, prepara las dependencias como se indicó arriba y ejecuta en Developer PowerShell x64. Si un comando falla, detente y corrige el error antes de continuar. El resultado esperado es un ejecutable local. No hay instalador, firma ni validación Windows desde macOS. Comprueba las DLL requeridas por el runtime de MSVC en el equipo de uso.

```powershell
cmake --preset debug -DCMAKE_CXX_COMPILER=cl.exe
cmake --build --preset debug
cmake --build --preset debug --target format-check lint
ctest --preset debug
cmake --preset release -DCMAKE_CXX_COMPILER=cl.exe
cmake --build --preset release
ctest --preset release
cmake --preset coverage
cmake --build --preset coverage
cmake --install build/release --prefix build/package/BibliotecaContinua
dumpbin /DEPENDENTS "build/package/BibliotecaContinua/DJ Desktop.exe"
Get-FileHash -Algorithm SHA256 "build/package/BibliotecaContinua/DJ Desktop.exe"

```

## Pruebas del dispositivo

CTest ejecuta pruebas con dobles de hardware en Debug y Release. En macOS la cobertura instrumenta también los componentes propios enlazados a las pruebas de dispositivo y cabina. Excluye el punto de entrada de la app, las dependencias y los recorridos físicos independientes. En Windows el preset de cobertura usa Clang para el núcleo y los tests de escritorio se ejecutan con MSVC. Los sanitizadores de macOS se aplican al núcleo en árboles separados.

Las pruebas siguientes usan silencio o datos numéricos en memoria, sin abrir dispositivos. El modo `--roll` mantiene los pads 1/32 y 4 durante 4.096 bloques en dos decks con Key Lock y comprueba ambas posiciones de retorno. El modo `--key-lock` mide las dos velocidades con el grabador activo e inactivo. El modo `--key-loop` repite esa prueba dentro de loops de 12,5 ms en A y 100 ms en B. La columna `max_us` recoge el peor bloque. El caso `[key-quality]` imprime las filas CSV con prefijo `KEY_QUALITY,`. El caso `[key-attack]` verifica amplitud, tiempo y número de ataques.

```sh
cmake --build --preset release --target dj_tests dj_benchmark
build/release/dj_benchmark
build/release/dj_benchmark --key-lock
build/release/dj_benchmark --key-loop
build/release/dj_benchmark --roll
build/release/dj_tests "[key-quality]"
build/release/dj_tests "[key-attack],[key-loop],[key-ramp]"
```

Las siguientes pruebas manuales utilizan silencio. El listado consulta los dispositivos sin abrir una ruta. Los otros modos abren una salida de la aplicación. Cierra otras sesiones de audio antes de cambiar tasa o búfer. En PowerShell usa las mismas rutas de los ejecutables con el sufijo `.exe`.

```sh
cmake --build --preset release --target dj_hardware dj_cabin_check
build/release/dj_cabin_check_artefacts/Release/dj_cabin_check --hardware
build/release/dj_hardware_artefacts/Release/dj_hardware --list
build/release/dj_hardware_artefacts/Release/dj_hardware --smoke
build/release/dj_hardware_artefacts/Release/dj_hardware --30min
```

Para una salida específica, añade al modo de prueba el nombre exacto entre comillas y el primer canal del par, empezando por 1. Se puede añadir el par de argumentos Hz y frames si la interfaz los ofrece. Sin esos dos valores, el backend negocia los ajustes. Registra la tasa y el bloque efectivos. Prueba 44100 y 48000 Hz con 128, 256 y 512 frames cuando estén disponibles. El modo de 30 minutos requiere que el reloj avance, que los dos decks sigan activos, p99 inferior al 50 % del presupuesto y cero XRuns. Los códigos 6, 7 y 8 señalan respectivamente tiempo fuera de objetivo o sin datos, XRuns no disponibles y XRuns detectados. Solo mide el procesamiento del callback de DJ Desktop desde la entrada hasta terminar el render. No incluye el registro de la propia medición, el controlador ni la latencia física. El histograma acumula bloques válidos de la ruta actual, redondea hacia arriba en microsegundos y agrupa la cola de 8192 µs en adelante.

El recorrido de cabina físico crea y retira WAV temporales de silencio, usa la salida predeterminada y escribe capturas locales en `build/ui-check`. Comprueba por separado en la app instalada el selector nativo, arrastre, teclado y reconexión. Para verificar el enrutamiento audible se necesitan dos pistas autorizadas y acceso al equipo de referencia. Para medir latencia física se necesita además una ruta de retorno verificable.

Para conservar las entregas anteriores, instala esta cabina con `cmake --install build/release --prefix build/package/BibliotecaContinua`. La app queda en `build/package/BibliotecaContinua/DJ Desktop.app`. El ZIP de fuentes se genera con `python3 -B scripts/source_package.py`. Conserva una sesión abierta hasta que puedas cerrarla de forma explícita.


## Medir las listas inteligentes

Con el preset Release configurado con pruebas, ejecuta `cmake --build build/release --target dj_smart_benchmark` y después `build/release/dj_smart_benchmark` en Mac. El ejecutable independiente usa SQLite en memoria y referencias sintéticas. Comprueba cada recuento frente a la consulta individual y el total de la lista abierta. Imprime las medianas de siete lecturas y de siete escrituras con lectura, en milisegundos. No abre el catálogo personal.

## Comprobar la copia de ajustes y marcas

Compila los targets `dj_catalog_copy` y `dj_tests` en el preset Release completo. En Mac, `build/release/dj_tests '[settings-copy]'` valida las operaciones de copia y recuperación en carpetas temporales. La [guía de la herramienta](BIBLIOTECA.md#copiar-ajustes-y-marcas) distingue el modo de catálogo y el de ajustes. Los casos de enlaces y espacio insuficiente tienen cobertura específica de macOS. Queda pendiente ejecutar la versión Windows.
