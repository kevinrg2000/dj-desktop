# Reverb de cabina

Kevin describe timbre metálico y distorsión en Reverb. Los cuatro retardos previos son múltiplos enteros de 1 ms y realimentan su suma sin amortiguación. A 48 kHz el impulso mono arroja una ganancia de 2,505 a 1, 2 y 3 kHz con Wet al 40 %. La cola entre 100 y 300 ms ocupa solo el 1,6 % de las muestras por encima de 0,000001.

Reutilizar la memoria de retardos exclusiva del efecto en cada deck. Difundir la entrada con filtros de paso todo, retirar graves de la cola, distribuir la energía por cuatro retardos distintos con mezcla ortogonal y amortiguar agudos en cada vuelta. Mantener el control Wet/Dry, bypass, transiciones de 5 ms y reinicio lógico. Conservar el resto de los efectos, Scratch, rutas y controles. Ninguna reserva ni inicialización masiva en audio.

Probar con impulsos numéricos a 44,1 y 48 kHz, mono, estéreo y oposición de fase. Con Wet al 40 %, exigir ganancia inferior a 1,35 a 1, 2 y 3 kHz y ocupación de cola superior al 80 % en la misma ventana. Revisar pico espectral, decaimiento, finitud, nivel de salida, cambio de efecto y ausencia de residuos tras reinicio o bypass. Medir p95 y p99 offline con dos decks a 128, 256 y 512 cuadros. Dejar escucha en cabina y latencia física para prueba autorizada.

## Revisión del nivel al activar el efecto

La curva anterior eliminaba la señal original al llegar al máximo. En la revisión Análisis 6 se conserva el ataque y se usa Reverb como envío paralelo. A nivel máximo se mantiene un 93,6 % de amplitud directa en régimen. El retorno usa difusión estéreo, ocho trayectorias con mezcla ortogonal y absorción dependiente del tiempo. La protección enlazada reduce solo el retorno ante falta de margen. Se conservan la liberación de la cola, el bypass, el búfer preasignado y la curva propia de Echo.

Medir el RMS respecto al bypass con ruido estéreo de ensayo acotado y filtrado, durante activación, régimen y pulsaciones consecutivas. Verificar picos, finitud, cancelación, reinicio y coste por bloque. Un RMS próximo al original no sustituye la escucha en cabina.
