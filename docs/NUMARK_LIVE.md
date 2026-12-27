# Cabina en tiempo real para Mac

Kevin autorizó adelantar ondas, controles de la propuesta Mixtrack y elección de la pista siguiente desde Browse y Load. La primera entrega mantiene pendientes las comprobaciones de Windows y CI. Preservar la sesión anterior. No modificar volumen del sistema, reproducir archivos personales en las pruebas, copiar pistas ni iniciar reproducción al cargar, al reconectar o al elegir una canción.

## Cortes y aceptación

1. Calcular mínimos y máximos en el worker por generación y entregar una envolvente inmutable independiente del motor. Visualizar ambas pistas alineadas en tiempo, con detalle, zoom, recorrido global y cabezal del snapshot. La pausa, el seek, la cancelación y el reemplazo deben concordar con el audio. Mantener carga, teclado y controles previos.
2. Mostrar una selección de archivos autorizados navegable con Browse, teclado o ratón. Cargar la selección en A o B solo tras una acción explícita y proteger un deck activo. Recibir JUCE MIDI de la Mixtrack Pro FX en cola acotada, publicar actividad, admitir aprendizaje y distinguir control físico sin telemetría. Probar giro en ambos sentidos, notas, liberación, desconexión y saturación.
3. Unificar ratón y consola en acciones para EQ, filtros, tempo, jog, pads, cue, loops, tap, sync y FX. Separar preparación de parámetros de procesamiento por bloque, validar límites, mantener silencio y audio finito. Probar con datos numéricos y silencio. Las salidas de auriculares requieren canales separados verificados. Evitar indicar estados o mediciones inventados.
4. Ejecutar pruebas de dominio, integración, UI y QA independiente, sanitizadores, formato, lint, cobertura, paquete separado, evidencia de macOS y pendientes físicos. Verificar con la sesión anterior intacta.

Referencias de funciones y mensajes provisionales tomadas como datos de interoperabilidad del [manual Numark](https://cdn.inmusicbrands.com/Numark/vAC9uYWEnT/mtprfx/MixTrackProFX-UserGuide-v1.2.pdf#page=3) y [tabla de Audya](https://audya.one/controllers/numark-mixtrack-pro-fx). La tabla de terceros declara que no se probó físicamente. No asumir correspondencia de todos los controles. Contrastar con los gestos de la consola, ofrecer aprendizaje para mensajes ausentes o diferentes y mostrar el origen de los valores.

## Ajustes de seguimiento sin hardware

- Distinguir los 19 controles MIDI absolutos de los eventos de botones, Browse y jog. Esperar a que cada posición física coincida a un paso MIDI con el objetivo lógico al conectar, cambiar de perfil, perder la entrada o modificar ese parámetro desde la UI. No aplicar un salto que cruce el objetivo sin aproximarse. Mostrar posición, destino y dirección en la franja de actividad. Un valor lejano no debe cancelar Sync ni cambiar de golpe los niveles. Rearmar el tempo tras Sync, cambio de rango y cambio de pista.
- Conservar el nivel base durante Cuts y el ajuste de mezcla mientras se renueva una pista. Verificar pulsaciones muy breves y ráfagas, desconexión, reinicio y valores inválidos mediante eventos sintéticos y dos archivos de silencio.
- Revisar el detalle y el resumen de onda a 960, 1280 y 1920 px. Diferenciar el tramo transcurrido del pendiente y el cabezal. Comprobar el arrastre y el zoom sin desacoplar el reloj de audio. Validar el navegador con la carpeta autorizada, sin abrir un dispositivo durante estas pruebas.

## Retorno MIDI y respuesta al gesto

El mapa inicial incluye Scratch, ½, ×2, Browse, Load, los seis selectores FX y las dos palancas de tres posiciones. Los mapas aprendidos guardados conservan sus asignaciones y pueden necesitar aprendizaje de las acciones nuevas. La salida de luces se dirige solo a un único par de puertos Pro FX reconocido. La identificación, transporte, Scratch, loop, modos, pads, selección de efecto, PFL y niveles se actualizan en el hilo de mensajes. Los mapas de entrada aprendidos no cambian el destino de las luces. La comprobación física sigue pendiente.

Scratch retiene la posición al tocar y permite moverla con el giro. Soltar solo reanuda una reproducción previa que continúa siendo válida. Pérdida de foco o conexión cancela la retención. Mientras se mantiene el contacto, la búsqueda es silenciosa. Al soltar con impulso y reproducción previa, el giro continúa mientras sigan llegando movimientos coherentes de la rueda y después recupera la velocidad normal de forma gradual. Un giro rápido tarda más en frenarse. La escala es provisional hasta calibrar la rueda física. Véanse [criterios de inercia](PLAN_INERCIA.md). Shift busca de forma progresiva y los saltos quedan dentro del loop hasta desactivarlo. ½ y ×2 cambian la duración real de un loop activo, también en IN/OUT manual sin BPM. En modo automático se respetan los límites de 1/32 a 64 beats. Consulta [el plan](PLAN_MIXTRACK_RESPUESTA.md).

## Navegación de la biblioteca

Browse recorre carpetas y pistas. Una pulsación entra en la carpeta seleccionada. **Subir** regresa al directorio anterior dentro de la raíz elegida. Load 1 y Load 2 cargan la pista seleccionada en A y B en pausa. Load sobre carpetas no actúa. Un primer toque protege el deck activo. Dos pulsaciones separadas del mismo Load en 600 ms para la misma selección aceptan el reemplazo y dejan la nueva pista en pausa. El aviso caduca si cambias la selección.

Al llegar a la primera canción, seguir girando hacia atrás mantiene la selección ahí, incluso con Shift. Para cambiar de origen desde la raíz de la biblioteca acoplada sin búsqueda, mantén **Shift** y pulsa **Browse**. Suelta Shift, gira para elegir y pulsa Browse para abrir. Repite **Shift + pulsar Browse** para cancelar. Si es una carpeta guardada, se explora temporalmente. Arrastrar una pista o carpeta a Biblioteca abre su ubicación sin importar ni reproducir. La validación física de Browse y Load y la ejecución en Windows siguen pendientes.

## Ajuste fino con el borde del plato

Al girar el borde del plato en reproducción, el primer paso corrige un 0,1 %. Los giros rápidos aumentan la corrección progresivamente hasta un máximo de ±3 %. Al soltar, la velocidad vuelve suavemente al valor de pitch. En pausa, con Shift o al retener el plato en Scratch, el giro sigue moviendo la posición.
