# Respaldo de la biblioteca

El objetivo del benchmark es poder llevar la preparación musical a otro perfil sin copiar las canciones. Esta etapa cubre el catálogo SQLite, sus análisis, correcciones, favoritas, listas, cola y sesión guardada. No incluye preferencias de salida, asignaciones MIDI, Hot Cues, proyectos de Compases, grabaciones ni originales.

## Contrato de seguridad y pruebas

- Al migrar del esquema 9 al 10 se conserva el catálogo anterior. La copia debe ser privada, válida, única y contener las transacciones confirmadas, incluidas las presentes en el WAL. Una apertura posterior del esquema 10 no vuelve a copiar.
- El usuario también podrá copiar el catálogo a una carpeta local nueva bajo su control y recuperar otra copia independiente en un perfil vacío. La herramienta local requiere una ruta explícita tanto para el origen como para el destino. No elige una sesión en curso ni reemplaza una carpeta existente.
- Usar SQLite del proyecto y una conexión de origen de solo lectura. Validar el identificador y versión del esquema, integridad, tablas y claves foráneas. Un error no puede sobrescribir otra base, dejar un catálogo final incompleto ni borrar archivos preexistentes. Nunca escribir rutas o nombres personales en consola.
- Probar una base sintética en modo WAL, contenido repetido, carpeta Unicode, colisiones, enlaces, archivos ausentes, base ajena o dañada, disco limitado, copia y recuperación en carpeta vacía. Verificar que los originales sigan intactos y que no se incluyan archivos de audio.

## Preferencias y marcas en un respaldo local independiente

Extender la herramienta local con `dj_catalog_copy --settings <Settings-origen> <carpeta-nueva>`. Mantener el uso actual con el catálogo. Recuperar repitiendo sobre la copia hacia otra carpeta nueva. Cada ejecución requiere rutas explícitas. No cambiar ni consultar los datos del usuario durante el desarrollo. Conservar la versión Vistas y su paquete.

Admitir archivos opcionales marks.sqlite3 esquema 3 o 4, wave-v1.txt, deck-layout-v1.txt, deck-colours-v1.txt, eq-v1.txt y crossfader-v1.txt. Exigir al menos uno y validar todos los presentes. Excluir audio, proyectos, MIDI, rutas de salida, catálogos, copias previas y otros archivos. Rechazar enlaces, formatos inesperados, destino existente y destino dentro del origen. Carpeta temporal privada hermana, publicación exclusiva y limpieza limitada a archivos propios. La copia de cada preferencia debe coincidir con uno de los valores exactos de la aplicación. Leer marcas con una transacción de solo lectura compatible con WAL confirmado. Recrear solo las tablas y datos legítimos en una base nueva, con ocho Hot Cues, último loop y hasta cuatro loops con nombre por identidad, tamaño y fecha. No migrar, escribir o borrar el origen.

Probar recuperación en dos pasos, Unicode, marcas sin preferencias y preferencias sin marcas, ausencia de sonidos o dispositivos copiados, fichas con solo loops, WAL, formatos y filas erróneas, archivo no regular, falta de espacio, colisión y carrera de destinos. Los errores deben explicarse sin emitir rutas privadas. La consistencia es por archivo y se recomienda cerrar la app antes de la copia real.

La herramienta lee las marcas en una carpeta privada de trabajo. Valida tamaño y fecha antes y después de copiar la base y su WAL, reconstruye el índice de memoria compartida en la copia y abre allí una transacción de lectura. Así evita crear o modificar auxiliares SQLite en el perfil original. Una operación de rollback pendiente o un cambio detectado en los archivos cancela el intento. Tras verificar el formato, transfiere las filas a una base limpia. Retira la instantánea temporal y comprueba que la carpeta final solo contiene archivos permitidos antes de publicarla.
