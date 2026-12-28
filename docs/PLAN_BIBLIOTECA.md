# Biblioteca local de DJ Desktop

**Plan de Fase 1 aprobado por Kevin para implementación en Mac el 24 de diciembre de 2026.** El objetivo es preparar un set, encontrar una pista sin volver a recorrer el disco y recuperar dos decks en pausa. La excepción permite avanzar en biblioteca, listas y sesión en Mac. Kevin mantiene Windows y la consola pendientes. Se conserva la sesión en uso.

## Punto de partida y condiciones de entrada

El [estado de la entrega](../CHECKPOINT.md) identifica la base `main` en `1c7907f3c1a48620c6466d5daa061657af0ab2f9` y el manifiesto de 99 fuentes de QA11, SHA-256 `53ebd4b7d9bd3534cf023863c7c2f221b905b79daf3a894830aad888b8355c1f`. QA11 pasó 3/3 pruebas CTest en Debug sobre macOS arm64 con dos WAV de silencio, salida simulada y MIDI inyectado. La aprobación global quedó bloqueada. Esta evidencia corresponde a la cabina previa a la biblioteca.

Siguen vigentes [AGENTS §§12–14](../AGENTS.md) y el [flujo de agentes](AGENT_WORKFLOW.md). Kevin aprobó este plan y el diseño de Designer tras el [adelanto en Mac](NUMARK_LIVE.md). Los requisitos de ejecución en ambos sistemas, CI y mediciones físicas siguen pendientes para cerrar la entrega global. Cada corte requiere QA independiente sobre el cambio exacto.

## Qué cambia para quien prepara un set

1. **Explorar sigue siendo temporal.** Abrir una carpeta, buscar, arrastrar o cargar A/B no guarda rutas en la biblioteca. Se conserva el navegador actual, incluida su búsqueda por fragmento y el control Browse. «Añadir a biblioteca» muestra el alcance y permite confirmar pistas o una carpeta local. Sin exploración automática de Música, discos externos ni subcarpetas.
2. **Importar guarda referencias.** Reutilizar [FolderScan](../src/features/library/FolderScan.h) con los límites actuales de 4.096 candidatos y 16.384 entradas por carpeta, sin ocultos ni enlaces simbólicos. Informar de límites, altas, repetidos y errores. Cancelar conserva los lotes confirmados y descarta el pendiente. Repetir una importación permite retomar los lotes cancelados de los archivos redescubiertos sin duplicar referencias. El escaneo se detiene antes de ordenar al alcanzar el límite. Repetirlo no garantiza descubrir más archivos. Marcar la carpeta como parcial y permitir seleccionar explícitamente los archivos restantes. Probar 4.097 candidatos y una carpeta con 16.385 entradas.
3. **Encontrar y preparar.** Buscar por título, artista, álbum, género y nombre de archivo. Filtrar por disponibilidad y favoritas. Ordenar por título, artista, duración o fecha de alta, con desempate estable por identificador. Crear, renombrar, reordenar y eliminar listas manuales. Cada aparición de una pista tiene identidad propia para poder repetirla y quitar una sola aparición.
4. **Corregir ausencias.** Distinguir pendiente de comprobar, disponible, ausente, sin permiso, cambiado y no compatible. Una unidad retirada conserva las referencias y listas. «Localizar» exige elegir el archivo, revisar diferencias y confirmar. Rechazar conflictos con otra pista ya catalogada. Quitar de una lista solo quita esa aparición. Retirar de la biblioteca advierte de las referencias afectadas, mantiene los decks cargados y nunca elimina ni escribe el archivo original.
5. **Guardar y revisar una sesión.** Un único guardado local voluntario, reemplazable con confirmación y eliminable. Solo incluye decks escogidos con pistas ya incorporadas. Al reabrir, ofrecer revisión de A/B sin cargar archivos. El usuario decide qué restaurar y cuándo. Cancelar conserva la cabina.

De la [familia B de producto](PRODUCT.md) quedan para otros cortes FLAC y nuevos códecs, carátulas, análisis masivo, edición de etiquetas, historial automático, listas inteligentes, exportación, sincronización y automix. Este plan cubre una parte del [MVP](ROADMAP.md).

## Límites técnicos y datos privados

- Mantener la [arquitectura modular](ARCHITECTURE.md). El dominio contiene identificadores, estados, reglas y errores tipados. La aplicación coordina importación, búsqueda, listas y restauración. Infraestructura implementa el repositorio y adaptadores de archivos y etiquetas. [TrackBrowser](../src/features/library/TrackBrowser.cpp) consume páginas inmutables y emite acciones por identificador. Las vistas, MIDI y el motor desconocen SQL.
- Usar un único trabajador propietario de la conexión SQLite. Propuesta inicial de 32 solicitudes y lotes de 64 pistas. Reemplazar consultas superadas, devolver «ocupado» ante una escritura que no cabe y ceder entre lotes a acciones interactivas. Separar extracción de metadatos de las transacciones y de la carga prioritaria de los decks. Cada resultado lleva generación de consulta o importación, identificador y revisión cuando proceda. Descartar resultados tardíos tras cancelar, relocalizar, borrar o cerrar. Al salir, detener solicitudes, cancelar trabajos y cerrar la conexión en su hilo. Ninguna operación de biblioteca, bloqueo, asignación o llamada a disco en el callback de audio.
- Aceptar candidatos WAV, MP3 y M4A según los [límites de carga](PHASE_0_FORMATS.md) y [TrackReader](../src/infrastructure/TrackReader.cpp). La extensión permite listar. La carga valida formato, canales, tasa, tamaño, duración y daños. Indexar cabeceras y etiquetas acotadas sin precargar PCM ni activar análisis global. Probar los lectores del sistema de ambos SO con los formatos admitidos antes de decidir su cobertura. Omitir campos ausentes, corruptos o excesivos, mostrar el nombre de archivo si falta el título y distinguir duración desconocida de cero. Una estimación de BPM existente solo se asocia a la misma revisión y se etiqueta como estimación.
- Guardar base, archivos auxiliares y respaldo de migración en datos locales privados del usuario, fuera del repo en el producto futuro. En pruebas usar un directorio temporal aislado bajo el árbol de build. Sin audio, contraseñas ni imágenes en la base. Sin red, descargas bajo demanda, telemetría ni rutas, búsquedas, títulos o nombres de listas en registros, capturas de QA o paquetes. Comprobar permisos de directorio y archivos. El aislamiento por cuenta no garantiza cifrado. Ofrecer vaciar los datos de biblioteca, incluida la sesión y las copias gestionadas, con confirmación y sin tocar originales.

## Esquema incremental propuesto

SQLite es la única dependencia nueva prevista. Su [código distribuible es de dominio público](https://www.sqlite.org/copyright.html). Evaluar la misma compilación con [FTS5](https://www.sqlite.org/fts5.html) incorporado en ambos sistemas, sin extensiones cargadas en ejecución. Antes de añadirla, fijar versión y SHA-256 oficiales, revisar vulnerabilidades y avisos, preparar build offline y registrar procedencia. Reutilizar C++20, JUCE, Catch2 y CTest de la [guía de build](BUILD.md). La revisión de JUCE para distribución continúa abierta. Sin compras ni servicios externos.

| Versión | Cambio en una transacción | Invariante verificable |
|---|---|---|
| 1 | `tracks` con `track_id` permanente, ruta seleccionada, `path_key` única, identidad de volumen y archivo cuando exista, tamaño, fecha de modificación, revisión, estado y fecha de alta | Respetar las reglas de mayúsculas y Unicode del volumen. Dos homónimos de carpetas distintas conservan IDs distintos. Tamaño y fecha son indicios de cambio. Una identidad dudosa exige revisión antes de restaurar. |
| 2 | Metadatos opcionales de origen, duración y tasa, favorita independiente y tabla `track_search` FTS5 con `rowid = track_id`. Poblar también filas antiguas. | El escritor actualiza datos e índice en la misma transacción. Poder reconstruir el índice desde las filas sin releer música. Una revisión obsoleta nunca sobrescribe la vigente ni elimina favoritas. |
| 3 | `playlists` y `playlist_items` con ID de aparición, claves foráneas a lista y pista, posición no negativa única por lista e índice por pista | Reordenar en una transacción sin colisiones intermedias. Eliminar una lista conserva las pistas. Retirar una pista elimina sus apariciones tras confirmación. |
| 4 | `saved_decks` con una fila por A/B, clave foránea a pista, revisión, posición en frames de origen y tasa válidas | Guardar la selección completa de forma atómica. Quitar una pista de la biblioteca retira su referencia guardada. Una revisión distinta invalida la recuperación de posición. |

Activar y verificar [claves foráneas](https://www.sqlite.org/foreignkeys.html) antes de iniciar transacciones. Leer [user_version](https://www.sqlite.org/pragma.html#pragma_user_version), crear un [respaldo coherente](https://www.sqlite.org/backup.html) antes de actualizar una base existente y avanzar la versión dentro de cada migración tras comprobar integridad y referencias. Conservar el respaldo hasta verificar la reapertura y eliminarlo después. Si falla una migración, revertir el paso y ofrecer recuperación explícita. Ante versión futura, corrupción, bloqueo persistente, permisos insuficientes o disco lleno, mantener la base intacta en el último estado confirmado y permitir exploración temporal. Nunca reinicializar en silencio.

**Contrato de búsqueda.** Probar `unicode61` con normalización NFC y plegado de mayúsculas Unicode equivalentes en consulta e índice. Conservar las grafías originales para mostrar y aplicar reglas de identidad de archivos independientes de la búsqueda. Cada palabra se trata como prefijo literal y se combinan todas. Acotar a 128 caracteres, ocho términos y páginas de 100 filas. Vacío devuelve la lista filtrada. Solo puntuación devuelve cero coincidencias. Parametrizar valores y construir la expresión FTS a partir de términos escapados, sin pasar operadores del usuario al analizador. Usar una lista cerrada de órdenes. Medir los planes de consulta antes de añadir índices de ordenación. Invalidar la paginación al cambiar la revisión del catálogo y conservar selección por ID.

## Restauración sin arranque ni cambio de ruta

1. Al guardar, asociar el `TrackId` a la generación aceptada por [Session](../src/app/Session.cpp), nunca al título ni a la fila. Capturar ambos decks del mismo snapshot confirmado. Rechazar cargas en curso, órdenes pendientes y posiciones no finitas. Convertir segundos a frames con la tasa de origen y validar límites. Si el guardado falla, conservar el anterior.
2. Tras la confirmación, revalidar identidad, revisión, duración y acceso. Solo actuar sobre decks vacíos y libres. Respetar protecciones de reproducción solicitada, comandos, carga y sampler. Una pista ausente o cambiada queda pendiente de localización o revisión. El otro deck elegido puede completarse con resultado individual.
3. Usar `Session::load`. Generación cero indica rechazo. Esperar carga efectiva, generación coincidente y motor listo. Hoy `Session::seek` no devuelve resultado. Antes de restaurar, añadir acuse de aceptación o rechazo por deck, generación e identificador de orden, desde el motor hasta la sesión. Pedir `seek` una vez, exigir acuse de aplicación coincidente y comprobar el snapshot en reposo con tolerancia de un frame de origen. El mero hecho de que la posición ya coincida no es acuse. Un rechazo, cambio de generación o acción manual anula pasos pendientes del deck. Informar del fallo sin reintentar ni alterar la otra pista.
4. Ninguna orden de Play, Cue, sample, FX, MIDI, PFL o salida. No persistir ganancias, mezcla ni rutas. El constructor actual de `Session` ya llama a `output.open({})`. Comparar con un arranque de referencia y exigir cero llamadas adicionales a dispositivos atribuibles a restauración, también con una salida desconectada. La posición se mantiene hasta una acción explícita.

## Cortes propuestos y responsables

| Orden | Cambio futuro de developer | Evidencia de salida |
|---|---|---|
| 1 | Incorporar SQLite aprobado en CMake y preparación offline, identidad y migración 1 en `src/domain` y `src/infrastructure`, pruebas en `tests`. Sin UI, sesión ni motor. | Alta, reimportación y reapertura en base aislada. Fallos inyectados y rollback. Verificar FTS5 disponible en los dos binarios. |
| 2 | Integrar importación cancelable, etiquetas, índice y búsqueda en `src/app`, `src/features/library` e infraestructura. Migración 2. | Buscar y cargar A/B sin perder el modo temporal. Importar y localizar con fallos visibles. |
| 3 | Listas manuales y acciones de biblioteca. Migración 3. | Orden y repetidos sobreviven al reinicio. Borrado y cancelación conservan fuentes. |
| 4 | Coordinación con `Session` para guardar, revisar y restaurar. Migración 4. | Restauración completa, parcial y cancelada en pausa, sin redirigir audio. |

Designer puede preparar la propuesta visual en paralelo con la revisión de contratos. QA puede preparar casos y datos ficticios independientes. Secuenciar migraciones, cambios de CMake y edición compartida de `TrackBrowser` y `Session`. Registrar decisiones costosas solo tras contrastar los resultados con Kevin.

## Sondeo local de viabilidad ya realizado

El orquestador ejecutó en Mac una [sonda aislada en Python](../build/next/sqlite_probe.py) con SQLite 3.53.4 del intérprete. El [registro local](../build/next/sqlite.log) cubre dos tablas de demostración y 10.000 filas sintéticas. Pasaron la igualdad mediante índice, la reversión al violar una clave foránea, la lectura consistente durante una escritura en WAL y el rechazo del segundo escritor con `SQLITE_BUSY`. Al interrumpir el proceso antes de confirmar un borrado se recuperaron las 10.000 filas y pasó `integrity_check`. La apertura en solo lectura dejó intactos tanto el caso de base ausente como el de contenido inválido.

`NOCASE` no equiparó «Río Ñ / O'Brian» con su variante mayúscula descompuesta. El plegado de mayúsculas y NFC en Python sí dio igualdad. Incorporar este par a las pruebas de ambos sistemas. La sonda no determina la versión ni el modo de diario del producto. Quedan por validar FTS5, el binario C++ fijado, adaptadores, migraciones reales, rendimiento, permisos, UI, concurrencia de la app, audio y Windows. Una maqueta tampoco acredita interacción nativa.

## Verificación reproducible futura

En macOS Apple Silicon con Apple Clang y Windows x64 con MSVC desde Developer PowerShell, partir de dependencias verificadas y preparadas localmente según [BUILD.md](BUILD.md). Integrar las pruebas nuevas en CTest. Ejecutar desde la raíz y con red desactivada una vez preparado el entorno.

```sh
cmake --preset debug
cmake --build --preset debug
cmake --build --preset debug --target format-check lint
ctest --preset debug --output-on-failure
cmake --preset release
cmake --build --preset release
ctest --preset release --output-on-failure
cmake --preset coverage
cmake --build --preset coverage
```

Aplicar los requisitos de LLVM para cobertura en Windows y los presets separados `sanitizers` y `tsan` de Mac de la guía. Incluir las nuevas reglas de dominio en cobertura. Semilla fija 314159, reloj controlado y barreras explícitas, sin esperas arbitrarias. Ejecutar en cada plataforma la siguiente matriz.

| Área | Prueba y aceptación |
|---|---|
| Persistencia | Empezar vacío y desde cada versión previa. Migrar, cerrar, reabrir dos veces y verificar IDs, filas, orden, índice y claves foráneas. Interrumpir antes de cada commit, simular disco lleno, bloqueo, base dañada, versión futura y respaldo fallido. Preservar lo confirmado y permitir recuperación sin pérdida silenciosa. |
| Archivos y privacidad | Dos WAV de silencio, nombres sintéticos Unicode equivalentes, espacios, homónimos, volumen extraíble simulado, enlace, permiso denegado y archivo sustituido. Comprobar límites justo antes y después del máximo, hash de originales intacto, cero escrituras en modo temporal y ausencia de identificadores de prueba en logs y paquetes. |
| Consultas y listas | Importar cuatro lotes de 2.500 filas ficticias en carpetas simuladas. Comparar orden, páginas y resultados contra referencia en memoria con acentos, fragmentos, comillas, operadores y consultas extremas. Verificar planes con `EXPLAIN QUERY PLAN`. Medir 100 búsquedas tras calentamiento, objetivo provisional p95 inferior a 100 ms hasta la primera página. Probar repetidos, reordenación interrumpida y eliminación individual. |
| Concurrencia | Forzar consulta vieja tras una nueva, importación cancelada a mitad de lote, extracción tardía tras borrar o relocalizar, cola llena y cierre con trabajo pendiente. Ningún resultado obsoleto reaparece. Verificar cancelación, cierre y aislamiento bajo TSan fuera del callback físico. |
| Sesión y cabina | Cargar dos silencios, reproducir, mezclar, pausar, guardar, cerrar y reabrir. Antes de confirmar, cero cargas. Tras confirmar, posiciones estables, salida en cero y rutas intactas. Repetir con B ausente, deck ocupado, seek rechazado en la posición ya alcanzada, acuse atrasado de otra generación y carga manual simultánea. Conservar Browse, Load A/B, teclado, foco, arrastre y regresiones QA11 de Brake, sampler, 19 controles absolutos y zoom. Comparar capturas anonimizadas a 960, 1280 y 1920 px, Retina y escalado Windows. |
| Equipo físico | Validar paquetes locales de ambos SO con CoreAudio y WASAPI, sin interferir con sesiones activas. Bajo importación y búsquedas medir CPU, memoria, latencia, p95, p99 y XRuns frente a la misma mezcla sin indexación. Probar 44,1/48 kHz y 128/256/512 frames cuando se admitan. Objetivos iniciales de 30 minutos sin underruns y p99 inferior a la mitad del presupuesto. |

QA registrará por caso PASS, FAIL o BLOCKED con SHA y manifiesto, SO, arquitectura, compilador, versión y opciones de SQLite, dispositivo, tasa, búfer, métricas y limitaciones. La evidencia simulada y la física se presentan por separado. La aprobación final exige los controles aplicables del §12.
