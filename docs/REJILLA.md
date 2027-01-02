# Rejilla de tempo en Mac

La rejilla muestra los tiempos de una pista y destaca el primer tiempo de cada compás de 4/4. Se ajusta por deck. Las marcas se refieren a la posición original de la pista, aunque cambies el pitch. Al cargar, la app busca primero un pulso regular. Las líneas sin números indican pulso estimado. Un acento claro y repetido cada cuatro tiempos permite proponer el primer tiempo. Revísalo en el editor antes de mezclar. Sin pulso claro, puedes marcarlo tú.

Con 36 segundos o más, la aplicación coteja el tempo en tres zonas y afina la fase en centésimas de BPM. Compara ataques y graves por compás. Cuando la acentuación es ambigua busca cambios armónicos que se repitan en la misma posición. Si distintas secciones señalan con claridad posiciones incompatibles, se conserva solo el pulso. La fila en la parte superior sigue a la onda y pasa por el cabezal central fijo. Un compás irregular o sin evidencia suficiente puede quedar sin numerar. El modelo es una rejilla de tempo constante, no sigue cambios locales de velocidad.

Las dos filas de cuatro luces a la derecha del Máster indican el pulso que cruza el centro. Cuando la luz está rellena, la primera columna corresponde al inicio del compás. Arriba se ilumina A en azul y abajo B en naranja. En pausa mantienen el último tiempo. En la onda superior, las líneas verticales separan los compases, incluso antes de una marca manual. En la miniatura, unas marcas cortas en el borde inferior indican las mismas posiciones. Se agrupan por potencias de dos cuando quedarían a menos de tres puntos. Una luz rellena sigue el tiempo del compás detectado o marcado. Si solo se conoce el pulso, avanza un contorno y cada cuatro golpes aparece una división provisional con trazos largos. Si solo hay BPM, ambas ondas muestran guiones con borde oscuro y marcas huecas iguales bajo la señal. La guía parte del segundo cero y no interviene en Sync. Ninguna de estas dos guías provisionales identifica el primer tiempo. Las luces se apagan durante la carga, al terminar o si falta tempo. El primer intervalo puede empezar antes del inicio del archivo.

## Ajustar una pista

1. Carga una pista y espera a que esté lista. En su onda pulsa **Rejilla A** o **Rejilla B**. Puedes plegarla con **Plegar** o Escape.
2. Revisa el tempo estimado. Introduce de 30 a 300 BPM con hasta dos decimales. Los botones − y + ajustan 0,01 BPM. **½** y **×2** cambian la interpretación del tempo. También puedes pulsar **Tap** al menos cuatro veces al ritmo deseado.
3. Pausa el deck si quieres fijar la posición con precisión. Arrastra la onda del detalle para situar el cabezal en el primer tiempo del compás y pulsa **Marcar aquí**. Los botones −10 ms y +10 ms afinan la marca. **Quitar marca** conserva el tempo y puede dejar la guía sin numerar si coincide con el tempo analizado. Las flechas del detalle avanzan o retroceden 1 ms. **Ir a la marca** lleva el cabezal al primer tiempo.
4. Revisa la vista previa y guarda con **Guardar en biblioteca** si la pista está catalogada, o **Aplicar solo a A/B** si es temporal. **Descartar** recupera el ajuste aplicado. **Restaurar análisis** recupera la estimación original, incluida su marca si se detectó. Confirma con el botón de guardar o aplicar.
5. Al volver a cargar una pista catalogada se recupera su corrección si sigue correspondiendo al mismo archivo. La corrección temporal se pierde al sustituir o recargar la pista. Si falla el guardado, revisa el aviso y el archivo antes de reintentar.

Si añades una pista temporal a la biblioteca mientras está cargada, se conserva el ajuste en el deck. Usa **Guardar en biblioteca** para conservarlo también tras la siguiente carga. Si la biblioteca no abre, puedes seguir editando las pistas de carpeta de forma temporal.

La edición de rejilla no desplaza el cabezal por sí sola. **Sync** iguala el tempo una vez. **BPM · Fase** indica que ambos decks en reproducción se han alineado al pulso más cercano. **Solo BPM** conserva el ajuste de tempo si falta una referencia de pulso fiable, hay un loop, falta reproducción estable o no se puede alinear sin salir de la pista. Las líneas provisionales creadas solo a partir de BPM nunca mueven el audio. La restauración de sesión mantiene los decks en pausa.

## Relación con Compases

La rejilla describe la pista cargada. **Compases** conserva su propio tempo de proyecto y la marca manual **Marcar 1** para iniciar una captura. Ajustar la rejilla no alinea ni inicia automáticamente una captura.

En Compases, selecciona una aparición del montaje y usa **Ajuste** para moverla por compás, tiempo, medio tiempo o cuarto de tiempo. Arrastra la aparición a otra posición o carril. Con el montaje enfocado, las flechas mueven la aparición y Mayús con flechas mueve el cursor o cambia su carril. Cada carril admite ocho compases sin solapamientos. Los cambios se guardan al editar. Al reabrir el proyecto, comprueba las posiciones antes de enviar la mezcla a un deck en pausa. Consulta [Compases](COMPASES.md).

La corrección de una pista y el proyecto de Compases se guardan por separado. Windows y la comprobación física con Numark siguen pendientes. Consulta [CHECKPOINT](../CHECKPOINT.md) para conocer las pruebas ejecutadas y sus límites.
