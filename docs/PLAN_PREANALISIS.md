# Preanálisis de archivos y FLAC

Kevin autorizó importar información incrustada en modo lectura, completar con análisis propio, elegir la fuente y admitir FLAC en Mac. La preferencia de [Biblioteca](design/preanalisis.md) afecta a las próximas cargas y análisis. Nunca cambia el transporte en vivo. La tabla conserva el resultado del último análisis hasta que se vuelve a analizar.

## Contratos y aceptación

- FLAC pasa por los lectores del sistema y las mismas comprobaciones de duración, formato, tamaño y cancelación que los demás archivos. Incluir extensiones mixtas, carpeta, lote, carga directa, arrastre, reanálisis y recuperación. Fallar de forma segura ante archivos truncados y formatos incompatibles.
- Solo se leen etiquetas acotadas de MP3, WAV y FLAC. ID3v2, Vorbis, Serato y Mixed In Key aportan BPM, tono, pulsos, cues y energía cuando existan. Validar formato, rangos y duración. Omitir bloques rotos, desconocidos o excesivos. Nunca ejecutar contenido ni acceder a enlaces.
- Preferir datos del archivo por defecto. Conservar las ediciones locales de rejilla y Hot Cues, incluso los borrados explícitos. Usar una rejilla válida antes que BPM sueltos. Si un tempo es incompatible con la fase calculada, no combinar ambos relojes. Mantener mediciones propias de ganancia y EQ. El modo de DJ Desktop mide sin usar el tempo, tono, rejilla ni energía externos.
- Usar el mismo camino para lotes, análisis individual, catálogo y decks. Guardar el resultado en SQLite con control de revisión. Evitar mezclar una medición anterior de otro origen con la medición solicitada. El menú de detalles permite comparar resultados. Ningún análisis escribe en el archivo original ni crea archivos a su lado.
- Probar con silencio y metadatos artificiales. Verificar contenido antes y después, ausencia de archivos adyacentes, claves musicales, posiciones inválidas, bloques dañados, discrepancias, recargas, persistencia y cancelación. Comprobar la biblioteca sin reproducir música ni abrir la sesión de Kevin. Revisar el árbol final con QA y auditoría de audio. Windows y consola física quedan para pruebas separadas.
