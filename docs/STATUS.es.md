# Estado del proyecto

Última actualización: 21 de noviembre de 2026. Segunda versión.

## Qué funciona

* **Arranque**: arranque HLE desde el descriptor de la cabecera de la ROM (`0x10000400 -> 0x0C010000`,
  3 MB, entrada `0x0C010000`). Logos, título, demo, monedas, selección de personaje, juego, tienda (STAR SHOP).
* **Partida**: un guion de pruebas sin ventana (60.000 fotogramas, unos 16 minutos de juego) recorre las fases
  1, 2 y 3 con sus jefes y la tienda entre fases.
* **Recompilación**: 27.456 bloques (26.754 del SH-4 principal, 702 del secundario) generados a partir de
  18.602 puntos de entrada. En el arranque + primera fase el 99,99 % de los bloques ejecutados son
  recompilados. Verificación en paralelo contra el intérprete (`-verify`) durante 6.000 fotogramas (arranque,
  selección e inicio de la fase 1): 328 millones de bloques iguales; la única diferencia es el signo de un NaN
  en el bloque `0C0E5540` (`fsub fr11,fr11` con un registro sin inicializar).
* **Sonido**: las dos placas AICA ejecutan el driver de Sega (música y efectos).
* **Controles**: palanca analógica (teclado con recorrido progresivo o stick del mando), disparo, misil,
  bomba, cambio de vista, start, moneda, test y service.
* **País**: Japón / EE. UU. / Exportación / Australia / Corea (byte 5 de la EEPROM del MIE). Con un chip en
  blanco se escriben los ajustes de fábrica antes de que la BIOS lo lea.

## Novedades (diciembre de 2026)

* **DirectX 11** en Windows (Vídeo > Gráficos: Vulkan o DirectX 11, al reiniciar; si uno no arranca se usa el
  otro). Sin probar en ejecución por el autor del código (compilado en cruzado; HLSL comprobado con glslang).
* **Juego libre** (Sistema > Juego libre): el ajuste de monedas #27 FREE PLAY del menú de servicio de la placa
  (byte 11 de la EEPROM del MIE; 10-15 = indicador, ajuste y monedas/créditos de cada ranura), que la BIOS lee al
  arrancar: cambiarlo en pausa reinicia la máquina, como el país. Se guarda en pharrier.nv.
* **Ajuste automático de calidad** para equipos lentos y Steam Deck: en la primera partida mide la velocidad y,
  por debajo de 55 FPS, quita el MSAA y baja la resolución interna a 2x y después a 1x (Vídeo > Ajuste
  automático de calidad).

## Novedades (30 de noviembre de 2026)

* **Logos con fondo blanco**: el bit 24 de la orden 191 (color de fondo) dice que el fondo es opaco y tapa las
  capas 2D colocadas detrás del 3D (1B8). Los logos guardan el cuadro blanco de "Produced and Created by" en la
  capa 2 detrás de un fondo azul oscuro hasta que lo necesitan; lo ignorábamos y se veía desde el principio.
* **Estados guardados**: `state.c`, 4 ranuras (F5 / F8, Back+X / Back+Y, menú). Se guarda toda la máquina
  (unos 35 MB comprimidos); el formato depende solo del tamaño de las estructuras, así que sirven en Windows y
  Linux con la misma versión. Probado: cargar un estado y seguir da la misma RAM que la partida original
  (salvo una palabra de la RAM del SH-4 secundario).
* **Cámara lenta** 100/50/25/10 % (F6, Back+LB, menú) y avance de un fotograma en pausa (F7).
* **Ratón**: la posición mueve la palanca; botones izquierdo, derecho y central = disparo, misil y bomba.
* **Capturas**: además de F12 y el menú, Back+RB en el mando.
* **Sincronización de Vulkan**: los pases de render no tenían dependencias externas. Con las capas de validación
  (comprobación de sincronización) salían lecturas y escrituras sin esperar entre el 3D, las capas 2D, los
  menús y la copia a la ventana; llvmpipe lo hace todo en orden, las tarjetas AMD no (issues #5 y #8).
* **Sonido**: el flujo se remuestrea ±1 % para mantener la cola del sistema cerca de 70 ms, en vez de tirar o
  repetir bloques enteros (chasquidos y cortes tras un fotograma lento; issue #7).
* El botón Guía del mando ya no abre el menú (Steam lo usa para su menú en la Deck; issue #7).
* `build_game.sh` funciona en carpetas con espacios en la ruta (tarjetas SD; issue #2).
* Shader: el ajuste de coordenadas de textura ya no usa `/` ni `%` con negativos (indefinidos en GLSL).

## Novedades (noviembre de 2026, segunda versión)

* **Enemigos**: no aparecían porque el registro de longitud de la DMA de texturas (`15000010`) se quedaba a
  cero tras la transferencia. La interrupción de fin de DMA de la librería del sistema (`@0C01D4F4`) lo suma a
  su contador de texturas copiadas (GBR+0xB4) y el juego espera a ese contador (`@0C012950`) antes de dar
  por cargados los modelos de una fase; sin él los generadores de enemigos (`@0C068660`) nunca llamaban a la
  creación (`@0C068E00`). Ahora el registro se lee sin cambios, como documenta Odin.
* **Semillas**: 3.184 puntos de entrada nuevos (código de enemigos, jefes y tienda): 31.962 bloques; en una
  partida de 16.000 fotogramas el intérprete ejecuta menos del 0,01 % de los bloques.
* **Iluminación**: modelo documentado (ambiente del viewport × material, difusa, especular, emisión, luces
  direccionales, puntuales y focos con atenuación) y modos de texel; el renderizador por software sigue al de
  Vulkan.
* **Menús**: lanzador al iniciar (desactivable) y menú de pausa con pestañas (Partida, Vídeo, Controles,
  Sistema), dibujados con `ui.c` sobre un lienzo RGBA que Vulkan superpone. Fuentes Orbitron y Rajdhani
  (SIL OFL) incrustadas; stb_truetype para rasterizar.
* **SteamOS / Steam Deck**: `PlanetHarriers.sh` (lanzador para añadir a Steam), pantalla completa y 16:9 en
  modo juego, menú con View+Menu o L3+R3. `build_game.sh` ya no necesita make y, si no hay compilador de C,
  descarga Zig una vez en `builder/zig`.

## Cambios respecto al motor de Star Wars Racer

* Placa de ROM de Planet Harriers: 8 EPROM de 4 MB (cuatro parejas, una por página de 16 MB) y 16 mask ROM
  de 16 MB (ocho parejas de 32 MB); clave 315-5881 `0x2912C68A`. Las páginas vacías ya no se leen como ceros
  (la BIOS compara páginas entre sí para localizar las EPROM).
* El juego exige la segunda placa de sonido: el bit 2 de la primera palabra de la página de sonido la anuncia
  (sin él: "ERROR !! NO AICA EXTENSION BOARD.").
* La BIOS deja a 1 el byte GBR+20 durante su arranque y el juego no cuenta monedas ni tiempo mientras siga
  así; el arranque HLE lo pone a 0 al entregar el control.
* Bucles de espera propios del juego (contador de vblank en `0C0125CE` y espera activa leyendo TCNT0 en
  `0C01C14A`): el 90 % de los ciclos se saltan.
* Procesador de comandos: niveles de detalle (005, 055, 095, 561 y saltos/llamadas condicionales; el juego
  elige así uno de tres modelos por objeto), matriz local (161 L), filas de matriz independientes.
* Capas 2D de 32 bits (A2BGR10) y bits de "capa con transparencia" del registro 0x1BC.
* Formato de textura 2 como intensidad de 4 bits (antes ABGR1111). Tablas de materiales y texturas con
  índices y bases de 16 bits.
* Tipos de polígono "fondo" (mezcla sin escribir profundidad) y sombras (opacos).

## Pendiente / fallos conocidos

* **Vulkan sin probar en GPU real con este juego.** Las capturas de verificación salen de lavapipe (Vulkan por
  software) y del renderizador por software. Los binarios de Windows se compilan de forma cruzada y los prueba
  el usuario. SteamOS sin probar en una Deck real (la descarga de Zig del constructor tampoco se ha probado).
* Capas 2D de 32 bits reducidas a 5 bits por canal (se nota en degradados del HUD y de los logos).
* El mezclador de fotogramas con una capa 2D como entrada (fundidos de los logos) no está hecho.
* **Texturas equivocadas en la segunda mitad de la fase 2** (agua y hojas con ruido de colores): el juego
  sustituye texturas en TEXRAM a mitad de fase (fotograma 25.077 del guion) y parte de la geometría sigue
  usando cabeceras de textura con el formato anterior. Causa sin localizar.
* Sesgo de profundidad (101) sin aplicar: calcomanías, halos y estrellas pueden parpadear.
* Desplazamiento de texturas (0D1) y modos U de combinación texel/material sin aplicar.
* **Árboles de la fase 1 y efecto que se queda fijo (fase de lava)**: no se reproducen en el entorno de
  pruebas (lavapipe). Pendiente de un estado guardado justo antes del fallo.
* La sombra del jugador usa el patrón de puntos 501; su color aún no es el correcto.
* Arranque con la BIOS real: se queda esperando tras las comprobaciones; se usa siempre el arranque HLE.
* Cobertura de bloques: fases 4 y 5, final y menú de test aún sin recorrer (el intérprete los cubre).
  Para ampliar: `hikaru_run -seen fichero` y añadir las direcciones a `builder/seeds_hikaru.txt`.
* Placa de comunicaciones (juego en red de dos muebles) ausente.
