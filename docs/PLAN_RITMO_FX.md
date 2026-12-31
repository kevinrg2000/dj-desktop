# Avance musical y efectos temporales · Mac

Reproducir con datos numéricos locales los dos problemas de la cabina. Mantener intactas la sesión, las salidas, la biblioteca y la asignación de controles.

- Comparar 96 BPM con 87,99 al +9,20 %, luego igualar a 96 mediante ajuste y Sync. Medir el avance en pulsos, separando tiempo de archivo y fase inicial. Verificar seguimiento y rejillas sin ancla. No forzar tempos aproximados.
- Escala de reproducción aprobada por Kevin para los dos decks. Convertir la ventana de reproducción a tiempo de archivo con la velocidad nominal, manteniendo centrado el cursor, sin cambiar la miniatura completa. Comprobar puntero, pausas, zoom y velocidad manual frente a Sync. Las marcas de posición conservarán el tiempo de origen.
- Echo debe conservar la señal directa hasta que haya una repetición disponible, también después de soltar y reactivar. Comprobar cambios de duración, cola larga, retorno estéreo sin sobrecarga adicional, bypass y reset. Medir discontinuidades en reactivaciones y picos de un solo canal.
- Reverb debe tener un retorno mediblemente más presente al 40 %, manteniendo el ataque directo y los límites a máxima profundidad. Medir impulso, caída, densidad y picos. Conservar la protección enlazada gradual. Compartir la curva de margen por canal entre los dos efectos en EffectReturn.h para evitar dos implementaciones distintas.
- Verificar 44,1 y 48 kHz, bloques de 128 a 512, Release, Debug, sanitizadores, formato, lint, cobertura, paquete y revisión independiente. Escucha real, Windows, hardware y CI se registran por separado.
