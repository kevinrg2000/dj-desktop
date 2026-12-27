# Biblioteca local en la cabina

[Propuesta interactiva](biblioteca.html) para revisión visual. Abrir el archivo directamente. La maqueta solo manipula ejemplos en memoria. Se reinicia al recargar. No lee carpetas, reproduce audio, activa MIDI, abre dispositivos ni guarda preferencias. Las ondas son esquemas. El resto de la cabina se representa en modo de lectura.

## Direction contract

**Tesis.** En una cabina con poca luz, elegir la siguiente pista exige ver qué está cargado en A y B mientras se busca. Modo Operate de Impeccable.

**Lenguaje.** Conservar el fondo oscuro y los tamaños de la cabina. Cian y naranja identifican decks. El blanco marca selección, el amarillo indica foco y el coral señala una ausencia.

**Recorrido.** Elegir una carpeta o lista, filtrar, comprobar título y ubicación, cargar en el deck elegido. Resolver referencias ausentes sin perder el lugar en la lista.

**Primer plano.** Ondas alineadas y franja de efectos encima del navegador desplegado. Orígenes a la izquierda, resultados a la derecha, acciones A/B en el pie estable.

**Forma.** Extensión de la vista nativa «Ver lista». Referencias locales `ondas.png` y `lista.png`. `seed: none (pinned)`.

**Interacción.** Al seleccionar una pista, el pie confirma el archivo y el destino disponible. Al cargar, la letra del deck aparece junto al título en todas sus listas. Sin animaciones de reproducción.

## Recorrido para la revisión

- **Buscar.** Pulsa ⌘/Ctrl + F y escribe `orb`, `delta iso` o `dub`. La búsqueda usa el origen activo. Prueba un término sin resultados y limpia el campo con Escape. Desde la búsqueda, Flecha abajo entra en la tabla. Usa las flechas, Inicio o Fin para seleccionar, luego Tab para las acciones.
- **Explorar.** «Carpeta…» abre USB Coral como ejemplo temporal. Aquí se busca por fragmento del nombre de archivo. Guarda una pista o confirma la carpeta, cancela durante el progreso y observa qué referencias se conservan. Cargar un deck por sí solo deja la pista fuera de la biblioteca.
- **Preparar.** «Añadir a lista…» avisa de repeticiones. «Apertura» muestra dos apariciones de una pista. Las flechas de orden operan con el filtro vacío. «Quitar» retira una sola aparición. «Cierre» ilustra una lista vacía. El botón junto a «Listas» crea una lista y «Editar lista…» permite renombrarla o eliminarla.
- **Recuperar.** En «Pista central» selecciona la segunda fila. Las cargas A/B quedan bloqueadas. «Localizar…» permite comparar el supuesto original y otra versión. La alternativa incorrecta impide confirmar. En «Por revisar» hay también ejemplos de pérdida de permiso, contenido cambiado y formato incompatible.
- **Restaurar.** Antes de localizar esa pista, abre «Última sesión…». Con ambos decks ocupados la restauración queda deshabilitada. «Simular arranque con decks vacíos» cambia exclusivamente el estado de la maqueta. A está disponible y B ausente. Selecciona A y confirma o cancela. Una vez resuelta la referencia, revisa B. El guardado manual solo admite pistas ya incorporadas, empieza sin casillas marcadas y requiere confirmar la sustitución del guardado previo. La eliminación de ese guardado conserva la cabina.

## Traslado a JUCE

Ampliar la vista desplegada de `TrackBrowser`. Conservar el original de la cabina al plegar, los controles de salida y FX, los gestos y la validación de carga de cada deck. En esta maqueta, «Plegar» muestra solo un resumen. La simulación de arranque y los textos de ejemplo quedan fuera del producto.

| Medida lógica | 960 × 660 | 1280 × 800 | 1920 × 1080 |
|---|---:|---:|---:|
| Cabecera / onda por deck / FX | 45 / 58 / 36 | 54 / 74 / 42 | 64 / 102 / 50 |
| Navegación lateral | 186 | 224 | 260 |
| Alto de fila | 33 | 37 | 41 |
| Acciones / estado | 54 / 30 | 54 / 30 | 54 / 30 |

Aplicar los tokens de `CabinetStyle.h` con fondo `#101214`, superficies `#181b1e` y `#202428`, texto `#f3f5f6`, secundario `#b1bbc3`, A `#76d6ff`, B `#ffae70`, incidencias `#ff938e` y foco `#fff4a6` de 3 unidades. Tipografía de sistema de 14–15, cabeceras de 17–20 y cifras tabulares de 13–18. A ancho reducido ocultar Álbum, conservarlo en el nombre accesible de fila y la búsqueda. Evitar recortes con Retina y escalado Windows. Verificar lectores de pantalla, foco de retorno y controles críticos con teclado.

Usar el modelo de filas existente con páginas de datos. Identificar cada aparición por ID independiente de su posición, conservar la selección al refrescar y anunciar resultados sin desplazar el foco. La restauración debe revalidar revisión, disponibilidad y deck libre al confirmar y esperar la posición en pausa que indique el motor. No debe emitir transporte de reproducción, abrir dispositivos ni recuperar rutas, mezcla o MIDI.

El [plan del planner](../PLAN_BIBLIOTECA.md) define el alcance futuro. La maqueta no implementa el repositorio, el índice, los permisos reales ni la validación de archivos. Favoritas, ordenación por cabecera, retirada del catálogo y mantenimiento de la base quedan descritos en el plan y fuera de este recorrido. Requiere aprobación visual de Kevin y cierre de los controles aplicables de Fase 0 antes del desarrollo. La aplicación manual de Impeccable 4.13.20 orienta esta propuesta y no certifica la interfaz nativa.
