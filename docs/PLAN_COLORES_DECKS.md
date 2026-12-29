# Vistas y colores de la cabina

[Propuesta interactiva local](design/colores-decks.html) aprobada por Kevin con la petición de añadir colores intensos. La maqueta no controla sonido ni guarda ajustes en la aplicación.

## Uso previsto

Mover la elección de vista desde la fila de efectos a la cabecera, entre **Salida** y el zoom. El selector muestra el modo vigente de los dos decks. Ofrece **Básica**, **Pads + FX**, **Completa** y **Colores de A y B…**. Mantener el mezclador en su sitio y aprovechar el centro inferior para el EQ.

En la vista de colores, elegir por separado para A y B entre los cinco tonos iniciales y dos filas de colores intensos. La segunda fila ofrece rojo, fuego, amarillo, ácido y verde. La tercera incluye turquesa, cian, azul vivo, morado y fucsia. Mostrar el resultado con letras y una onda de ejemplo antes de aceptar. El selector intercambia la pareja si el color elegido ya identifica al otro deck. **Restablecer** prepara azul y naranja. **Cancelar** y Esc descartan la edición. El cambio solo se hace efectivo al guardar.

## Integración y verificación

- Usar preferencias locales independientes para la vista y los colores. Validar la pareja al leerla y restaurar los colores originales si faltan datos o hay un error de formato. Guardar de forma atómica y mostrar cualquier fallo de escritura. Comprobar que la copia local de ajustes admite la preferencia nueva y las copias antiguas.
- Actualizar los acentos de cada deck en ondas, miniaturas, pulsos, rejilla, plato, transporte, pads, cabeceras, niveles, efectos y destinos A/B. Conservar las letras y el significado del loop activo, el foco y las alertas. En el modo por bandas el acento del deck identifica los graves y se mantienen los colores de las demás frecuencias.
- Probar todas las vistas, la selección de ambos colores, restablecer, cancelar, el reinicio y errores de carpeta sin recargar una pista ni alterar el audio. Comprobar el teclado, las acciones de MIDI inyectadas y el estado de botones mantenidos al cambiar de vista.
- Comprobar el selector y las etiquetas a 960 × 660, 1280 × 800 y 1920 × 1080, incluida una pasada a 2×. Mantener la ruta visible y los pulsos centrados. Revisar contraste y confirmar que se repintan las ondas aunque el deck esté en pausa.
- Registrar QA y auditoría de audio sobre el mismo manifiesto. No abrir otra instancia ni intervenir en una sesión activa.
