# Auditoría de cinemáticas de PC

El barrido con `--igc-sweep` recorrió 120 entradas. Cargaron 115 animaciones y cinco entradas carecían de animación de escena. No hubo errores de carga. Los 138 objetos rígidos que requerían dibujo llegaron a ese paso. El barrido posó 213 de 215 miembros del reparto y registró seis actores del mundo sin modelo resuelto en la ejecución aislada.

## Disparos en el cierre de S01

La escena S01_FaPr_IGC3 usa dos pistas de marcador, `fx_cop_gun1` y `fx_cop_gun2`. Entre los 13,9 y 17,4 segundos de la escena emiten 22 eventos de animación. El guion los recibe en `fire_gun` y muestra los fogonazos `fx_muzpistol` y los impactos `fx_vnm_bullethit` que ya están en los archivos de PC.

El render consumía hasta 100 ms del efecto en el mismo cuadro en que lo detectaba por primera vez. La ventana de emisión de varios fogonazos termina a los 100 ms. Ahora el primer paso de un efecto recién mostrado o reactivado tiene un límite de 1/60 s. El motor también entrega a los guiones el identificador de cada evento de marcador. La lista de nombres conocidos se usa para imprimir el registro.

Para probar la secuencia completa, usar Vulkan con los archivos de una instalación propia. El ejemplo dirige las partidas y las opciones de la prueba a un perfil temporal.

~~~powershell
$env:LOCALAPPDATA = (New-Item -ItemType Directory (Join-Path $env:TEMP ("usmproject-parity-" + [guid]::NewGuid()))).FullName
.\build\windows\asset_viewer_win32.exe --game "C:\Juego\Data\packs\pc" --renderer vulkan --picture 0 --retail-ui --hidden --campaign-test --campaign-watch --campaign-chapters s01_fathers_pride --frames 2 --capture ".\s01.bmp"
~~~

En Remaster usar `--picture 2 --remaster-ui`. El registro debe incluir los 22 `IGC_EVENT` de `fx_cop_gun1` y `fx_cop_gun2` y completar el capítulo. `--campaign-watch` deja terminar la escena. Comparar las viñetas del tiroteo en ambas ediciones, con el foco puesto en la posición del fogonazo, el momento del impacto y la superposición con los actores.

## Cómo revisar el resto

1. Localizar en los archivos de PC el recurso y la instrucción o pista que lo habilita. Registrar la misión, el segmento y el cuadro.
2. Ejecutar la misión completa. Verificar que el evento encuentra su entidad, llama al guion en el momento indicado y resuelve las dependencias y la pose. Una escena aislada puede carecer de las entidades que crea la misión.
3. Confirmar que el elemento se entrega al panel correcto y es visible en el cuadro correspondiente. En audio y subtítulos, comprobar la salida y las marcas de tiempo.
4. Corregir el primer paso que se aparta de los datos del juego y probar el caso en Original y Remaster. Reutilizar el cambio en los casos que compartan la misma causa.

## Comparar dos recorridos

Usar `python scripts/compare_cinematic_logs.py base.log nueva.log` con registros del mismo recorrido. La herramienta empareja cada aparición de la escena y señala pérdidas de cámaras, poses, eventos, paneles o audio, así como nuevos fallos de resolución. Conservá el mismo capítulo, forma de entrada y opciones de captura. La verificación de la composición y la visibilidad sigue requiriendo imágenes del cuadro.

## Rescates comprobados dentro de su misión

La prueba aislada marcaba seis referencias sin modelo. Al reproducir las escenas desde sus guiones en Original y Remaster, las seis resolvieron su modelo y tuvieron cuadros posados. Las cuatro cinemáticas terminaron de forma natural.

| Cinemática | Cómo llega el reparto | Resultado |
| --- | --- | --- |
| TAM1SAVEMOM (`46D7374B`) | S10 crea `TAM1_WOMAN` antes del rescate. | Los tres bloques tienen pose para la madre. |
| TAM1SAVESON (`46D750D2`) | S10 conserva `TAM1_WOMAN` y enlaza `TAM1_BOY`. | La madre y el hijo tienen pose en los cuatro bloques. |
| TAM4SAVEGWMS (`7F304BE3`) | S10 crea `TAM4_WOMAN` antes de voltear el auto. | Los tres bloques tienen pose para la mujer. |
| WHEELCHAIRDROPGMNS (`D0C344E6`) | `pn12_med_amb_emergency` pasa el paciente y la persona que lo recibe en la lista de `wait_play`. La animación los enlaza como `LIST_2` y `LIST_1`. | Se resolvieron los tres actores contando a Spider-Man. La silla se mantuvo en la posición de salida y el evento terminó con éxito. Las capturas revelaron copias congeladas durante la entrega. El parche oculta el personal y la silla de juego mientras los mismos participantes están bajo el control de la escena. |

Para repetir S10, cambiar el capítulo de la prueba de S01 por `s10_spidey_vs_sable`. Para repetir el rescate de la ambulancia con el mismo perfil temporal, usar:

~~~powershell
.\build\windows\asset_viewer_win32.exe --city "C:\Juego\Data\packs\pc" --renderer vulkan --picture 0 --retail-ui --hidden --roam-probe --event-probe pn12_med_amb_emergency --frames 2 --capture ".\pn12.bmp"
~~~

La prueba de la ambulancia guarda una captura por bloque de animación cuando se usa `--capture`. Buscar `IGC_LOAD` con `unresolved=0`, `IGC_POSE` para los actores enlazados por el guion e `IGC_END` con `natural=1`. Las pistas de cierre de personajes secundarios se registran en `IGC_ACTOR_RELEASE`. Queda verificar cómo se aplican al devolver el control. En PN12 la pista del paciente se grabó en el esqueleto compartido masculino. Si el guion pasaba un modelo femenino, el visor intentaba usar la jerarquía de ese esqueleto para mover la malla femenina y solo animaba dos huesos. Ahora se decodifican las pistas con el esqueleto del personaje elegido y se conserva el esqueleto fuente para interpretar sus canales. La paciente se sienta en la silla y acompaña su desplazamiento en Original y Remaster. En Original, las cuatro variantes médicas terminaron con éxito, incluida la variante de dos civiles que enlazó ambos modelos.

## Transformación y combate de Electro (V08)

El guion enciende la barra del jefe con el índice 10 durante la pelea con traje y con el 9 en la fase potenciada. La barra y el retrato de ambas interfaces se seleccionan con el mismo dato del guion.

El recorrido asistido capturó ambos retratos, completó los dos segmentos de la transformación y registró los once eventos de los marcadores de carga y descarga. Peter conservó sus 200 puntos y reprodujo la animación de descarga. En una prueba separada con entradas de mando, Electro potenciado pasó a ataques de ráfaga y derrotó al jugador de prueba.

## Plano final de Electro (V08)

En los 74 cuadros de V08_ELECTRO_DEATH, todos los vértices del cuerpo de Venom están detrás de la cámara de la escena. El más cercano al plano de cámara queda a 3,87 metros por detrás. La escena muestra a Electro por encuadre. El barrido aislado había registrado que el cuerpo de Venom se omitía en ambos bloques.

## Recuadros de Throw Down, Beetle y Carnage

En Throw Down, el CUT `3949F968` anima al mercenario `SAW3` y al arma `SAW3_GUN`. El modelo del mercenario tiene el cuchillo en la primera pieza. El visor conserva las piezas y los cuadros de material de la variante que el guion eligió para ese actor. La viñeta muestra el cuerpo, el arma y el cuchillo juntos.

Los recuadros `5730629F` y `62892699` usan la posición del vehículo `VAN2` y la del agente `FOOTAGENT1`, respectivamente. El vehículo entra en la capa de reparto nombrada por el CUT. Los recuadros de Beetle y Carnage usan el mismo vínculo para sus cámaras relativas. El panel de curación de Carnage se cierra al terminar la animación o cuando el guion recibe la señal `HEAL_DONE`.

Para repetir las comprobaciones con el mismo método de S01, usar `--campaign-chapters v03_throw_down,v10_beetle_battle,v12_venvscar`. En los registros de Throw Down, buscar `IGC_LIVE_VARIANT` para `0040BBBE` y dos cámaras `IGC_CAMERA_BIND` enlazadas a los dos participantes. En Carnage, probar el final de combate con entradas normales además del recorrido asistido.

### Alas de Beetle

La lista de texturas contiene un cuadro transparente para las alas retraídas y otro para las alas completamente abiertas. Durante el juego se elige el cuadro según el estado de vuelo. En las cinemáticas, la altura de la pose sobre la superficie decide el estado. El margen de apoyo cambia entre los dos estados para evitar que el material oscile junto al borde de una azotea.

Los recorridos de S05 y Beetle Battle verifican el resultado. Con `USMPROJECT_TRACE_COMIC_LIVE`, buscar el cuadro 103 en el vuelo de la introducción de V10 y el cambio al cuadro 0 en el final del tramo de azotea de S05.

## Fondos y efectos de recuadros en Vulkan

Cada recuadro de seguimiento prepara su propia proyección y lista de fondos. Al terminar la pasada del fondo lejano, Vulkan limpia la profundidad dentro del rectángulo del recuadro. La limpieza de stencil para las sombras usa el mismo rectángulo. Las distancias de dibujo y la lista de sombras de edificios tienen en cuenta las cámaras visibles.

Los efectos que miran a cámara se orientan y ordenan con la vista que los dibuja. La simulación de partículas avanza una vez por cuadro. La agrupación de quads consecutivos usa el identificador de cámara junto con el material y la profundidad.

La prueba de dos recuadros distingue sus fondos rojo y verde y comprueba los dos rectángulos de limpieza de profundidad. También se verificó el recuadro de Silver Sable durante V09 junto con el cierre de S01 y los tres planos de Throw Down en Original y Remaster Ultra. En S01 llegaron los 22 eventos de los disparos en ambas ediciones.

## Casos pendientes de comparación

| Escena | Señal del barrido | Qué comprobar |
| --- | --- | --- |
| V01_Fdtm_IGC1_Part2 | Venom sin cuerpo dibujado en el recuento | La introducción completa carga ambas escenas y termina sin errores de guion. Los dos eventos de alimentación llegan al guion. El motor oculta el cuerpo que queda en pose de descanso y conserva el movimiento de tentáculos. Hay cámaras apuntadas hacia la zona del cuerpo en reposo. Queda cotejar cómo se compone ese plano en la versión de PC. |

## Entidades sin clip con el mismo nombre

El barrido marcó 18 entradas. Al cruzar las tablas de reparto con las pistas de cada escena aparecieron referencias de lista, variantes que solo se animan en otro plano y personajes que usan otro nombre en la pista.

| Escenas | Entradas | Resultado |
| --- | --- | --- |
| S02_Wk_IGC3, S02_Wk_IGC4, S07_GG_IGC4, V08_ElFn_IGC2 y WHEELCHAIRDROPGMNS | 11 referencias `LIST_n` | Son entradas de lista sin clase de generación ni pista propia. En la ambulancia, los dos civiles usan `LIST_1` y `LIST_2` y Spider-Man tiene una pista `hero`. |
| END_ROAR y V09_GrEs_IGC5 | `ENT_WOLVERINE` y `VENOM` | Wolverine se posa durante los cinco bloques con el identificador de su pista. En V09 el cuerpo de Venom tiene una pista `hero` en los cinco bloques. |
| S05_SKCS_IGC1 y S05_SkCs_IGC1_02 | `SHIELD_AGENT` y `MP506` | La primera escena anima a los agentes con nombres numerados y carga seis armas. La segunda carga las cinco con pista. Ambas terminaron desde la introducción de S05. |
| S09_RIOT_IGC2_PART2 | `MP501` y `MP502` | El guion de V08 llega a esta escena. Los dos objetos figuran en el reparto sin pista rígida de arma ni posición independiente. Queda cotejar si se ven en el juego de PC. |
| V12_VnCr_IGC1 | `ZGA_DOOR_HALLWAY` | La malla de esa puerta usa una pista rígida con otro nombre. La auditoría permitió localizar otro fallo en V12, en la puerta del pasillo que el guion crea durante la misión. |

### Reemplazo de la puerta durante V12

El guion crea `zgc_door_hallway` con el modelo y la colisión originales. El intérprete de poses por nombre rechazaba el esqueleto, así que el reemplazo quedaba sin malla al descargar la sala. El visor prueba ahora el programa de pose del mismo esqueleto y usa el índice de cada hoja para colocarla. El reemplazo pasa al render cuando el guion descarga `ZG_INT_C`, en el mismo momento que el sistema de colisión adopta la nueva entidad.

Para repetir la prueba, usar el modo de campaña de S01 con el capítulo `v12_venvscar` y `$env:OPENUSM_WATCH_THINGS = "zgc_door_hallway"`. El registro debe cargar las dos hojas y conservar las 12 caras de colisión de la puerta tras la descarga.
