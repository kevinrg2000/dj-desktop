# Cabina de dos decks · Propuesta visual

**Propuesta aprobada por Kevin para implementación local.** [Abrir el mockup local](phase-0.html) · [Revisar el plan de Fase 0](../PHASE_0.md)

Abre `phase-0.html` directamente en un navegador moderno con JavaScript. Los nombres, tiempos y dispositivos son ficticios. La maqueta muestra instantáneas, sin avance automático, audio, archivos reales, acceso al sistema de sonido, red ni servidor. El selector de escenarios y la franja inferior solo sirven para la revisión.

## Recorrido sugerido

1. **Mezcla** muestra A reproduciendo y B en pausa, con niveles de ejemplo de 85 % y 65 %. Pausa A para habilitar su carga. Arrastra la posición de B y compara su tiempo transcurrido con el restante, marcado con un signo menos. Pulsa **Inicio** para ir a cero.
2. **Cabina vacía** representa el arranque con ambos faders al 100 % y el crossfader al centro. Pulsa **Cargar**. Cerrar el diálogo conserva el estado previo. Elegir **Cargando** y después **Cancelar** deja el deck vacío. **Listos para iniciar** permite probar el transporte sin arranque automático.
3. **Archivo dañado** conserva A activo y explica cómo recuperar B. **Fin de pista** permite volver a empezar al pulsar **Reproducir**.
4. **Salida desconectada** conserva las posiciones e impide reproducir. Abre **Salida**, pulsa **Reconectar** y comprueba que los decks esperan una acción manual. Cambiar dispositivo, tasa o búfer durante la mezcla también los pausa.
5. **Restablecer** vuelve a la instantánea elegida. Usa Tab y Mayús+Tab para navegar, Espacio para pulsar botones, flechas para ajustar deslizadores y Escape para salir de un diálogo.

## Decisiones visuales para aprobar

La vista se divide en A, mezclador y B. La letra, el color y el texto de estado se mantienen al cambiar de pista. Cada dial resume la fracción recorrida, el tiempo transcurrido y el restante. Es un indicador pasivo. El control horizontal situado debajo permite desplazarse. Los dos faders comparten escala porcentual y el crossfader conserva las letras de los extremos. «50 % hacia A» significa que el mando está a medio camino entre el centro y A. En ese punto la mezcla lineal asigna un peso de 75 % a A y de 25 % a B antes de considerar los niveles individuales.

| Elemento | Especificación propuesta |
|---|---|
| Superficies | Fondo y mezcla `#101214`, decks `#181b1e`, controles `#202428`, separadores `#373c41`, carriles `#6c777e` |
| Lectura | Texto `#f3f5f6`, secundario `#b1bbc3`, graduación `#87929b`. Tipografía de sistema y números monoespaciados tabulares. Textos de 12–20 px, cronómetro proporcional al dial. |
| Señales | A `#76d6ff`, B `#ffae70`, error `#ff938e`, foco `#fff4a6` de 3 px con separación de 4 px. Estados acompañados por texto. |
| Geometría | A 1280×800, columna central de unos 307 px y márgenes interiores de 30 px. A 1920×1080, columna central de 420 px y márgenes de 45 px. Transporte de 50–70 px. |
| Redimensionado | En la maqueta, a 920 px de ancho o menos el mezclador baja. Hasta 660 px se apilan los decks. Con poca altura se permite desplazamiento. Revisar el tamaño mínimo nativo durante QA. |

## Traslado a JUCE

Reutilizar un componente de deck parametrizado por identificador y una vista para la mezcla. Usar controles nativos accesibles y recursos localizables. Dibujar marcas vectoriales estáticas en caché por tamaño y escala. Actualizar arco, valores y estados desde snapshots del motor fuera del callback. Conservar foco al alternar transporte y devolverlo al control de origen al cerrar diálogos. Selector nativo y arrastre validarán igual. Las opciones de salida procederán del dispositivo, con valores efectivos tras negociar. El prototipo omite el arrastre de archivos reales y la negociación física.

## Evidencia y límites

Base `main` · `1c7907f3c1a48620c6466d5daa061657af0ab2f9`. Diseño original del perfil `designer`. Revisión manual de jerarquía, recuperación, teclado y tokens frente al contrato de Fase 0. Impeccable no se pudo instalar ni ejecutar. Queda pendiente su auditoría.

La comprobación de sintaxis de JavaScript pasó con Node. Para colores sólidos de texto, el cálculo estático de luminancia relativa da un mínimo de 4,92 a 1 entre los tokens de lectura y las tres superficies, 10,32 a 1 para el texto oscuro sobre el botón naranja y 11,47 a 1 sobre el azul. El carril contra las superficies alcanza al menos 3,40 a 1. Estos cálculos excluyen controles deshabilitados y efectos de renderizado.

Pendientes de comprobar en navegador la apariencia, el foco efectivo, los diálogos, los controles y las dos resoluciones indicadas. La validación posterior de JUCE requiere capturas nativas, lector de pantalla, teclado, Retina y escalado de Windows con la versión aprobada.
