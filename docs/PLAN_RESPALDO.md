# Respaldo de la biblioteca

El objetivo del benchmark es poder llevar la preparación musical a otro perfil sin copiar las canciones. Esta etapa cubre el catálogo SQLite, sus análisis, correcciones, favoritas, listas, cola y sesión guardada. No incluye preferencias de salida, asignaciones MIDI, Hot Cues, proyectos de Compases, grabaciones ni originales.

## Contrato de seguridad y pruebas

- Al migrar del esquema 9 al 10 se conserva el catálogo anterior. La copia debe ser privada, válida, única y contener las transacciones confirmadas, incluidas las presentes en el WAL. Una apertura posterior del esquema 10 no vuelve a copiar.
- El usuario también podrá copiar el catálogo a una carpeta local nueva bajo su control y recuperar otra copia independiente en un perfil vacío. La herramienta local requiere una ruta explícita tanto para el origen como para el destino. No elige una sesión en curso ni reemplaza una carpeta existente.
- Usar SQLite del proyecto y una conexión de origen de solo lectura. Validar el identificador y versión del esquema, integridad, tablas y claves foráneas. Un error no puede sobrescribir otra base, dejar un catálogo final incompleto ni borrar archivos preexistentes. Nunca escribir rutas o nombres personales en consola.
- Probar una base sintética en modo WAL, contenido repetido, carpeta Unicode, colisiones, enlaces, archivos ausentes, base ajena o dañada, disco limitado, copia y recuperación en carpeta vacía. Verificar que los originales sigan intactos y que no se incluyan archivos de audio.
