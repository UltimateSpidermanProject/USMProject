# S04 · Rhino Beatdown

Revisión iniciada sobre v1.0.8. El control de referencia usa los paquetes de PC aportados por el usuario.

## Qué se corrigió

| Área | Evidencia de PC y cambio |
| --- | --- |
| Llegada al tanque y persecución en el cemento | Las órdenes de movimiento de 0x6DF9B3 y 0x6DFDF1 conservan el valor 3. El estado de locomoción 0x20A elige la animación y aplica el desplazamiento de la raíz en 0x4A161A. Antes el actor avanzaba a 3 m/s incluso al correr. La pista RhinoRun recorre unos 10,88 m en un ciclo de 1 s. Las colisiones siguen activas durante la carrera. |
| Agarre | PullTank.interact de S04_RHINO_PHASE1 contiene el punto de colocación. Ahora se usa el sistema de referencia del tanque, se anima el objeto y se espera su pista cuando está disponible. Un golpe interrumpe el levantamiento y deja terminar RhinoTnkLose. |
| Bloqueo sin intervenir | La 1.0.8 produjo 23 abandonos del tanque en seis minutos sin pulsar nada. El controlador de fuerza recibía siempre cero como si esperara a un jugador. Se incorporó el cálculo para la IA de 0x451810, vtable 0x87CE80, con constantes de 0x91F6A4. El reloj compartido se limita al encuentro. Los controles de fuerza del jugador se mantienen. |
| Impactos | El programa RHINO usa la mano derecha tras 0,36 s en wait_punch_pound y tras 0,18 s en is_stuck. Se cargan fx_rhino_chrgpunch, fx_concretesplat y fx_concreteripple. La física adicional de prepare_attack y frame_advance solo corresponde a objetos SD_NUM_5 igual a 42. |
| Barra | El guion PK_S04_RHINO_BEATDOWN llama a turn_on_boss_health en @3a6e, tras la grúa. Se comprobó el dibujo de ambas interfaces y la reducción de vida contra el segundo actor. En el tanque se conserva la ausencia de barra del guion de PC. |

## Archivos

- `USMProject/tools/asset_viewer_win32.cpp` aplica el movimiento, las interacciones, los efectos y las capturas opcionales.
- `USMProject/engine/world/interaction.h` e `interaction.cpp` separan el esfuerzo de la IA de la entrada del jugador.
- `USMProject/engine/world/rhino_impact.h` contiene los tiempos de impacto y el impulso radial.
- `USMProject/tests/test_interaction.cpp` y `test_boss_chase.cpp` cubren los dos desenlaces de la prueba de fuerza y el filtro de objetos del golpe.

## Cómo verificar

Para reproducir los recorridos, configurar `OPENUSM_TRACE_RHINO=1`, `OPENUSM_TEST_WEB=1` y `OPENUSM_TEST_RHINO` con la letra de la ruta. Usar el visor con `--city "<packs>" --mission s04_rhino_beatdown --renderer vulkan --hidden --frames 2 --no-mods --play-probe --play-probe-honest --play-probe-dodge --capture "<TEMP>\run.bmp"` y elegir `--retail-ui --picture 0` o `--remaster-ui --picture 3`. Para dejar al jugador quieto, usar `--play-probe-idle` en lugar de las opciones de controles y esquiva.

- Suite de motor con datos de PC. Pasaron 1777 pruebas, sin fallos ni omisiones. El caso del tanque cubre 30, 60 y 120 Hz.
- Clásica A y Remaster C. Ambos recorridos completaron el capítulo con controles simulados, sin reintentos. Se verificaron las capturas de escombros, cemento y salud.
- Compilación integrada con los cambios de interfaz que ya había al iniciar la integración. Clásica D completó en 23 277 ticks y Remaster C en 22 701. Ambas registraron completed=1, failed=0, retries=0, rival=0 y RHINO_GETTING_STUCK antes de la grúa.
- En la prueba sin controles se observó INTERACTION_SUCCESS, panel de derrota y CAMPAIGN_SCRIPT_RESTART. El verificador genérico de derrota esperaba una salida permanente. La comprobación específica opcional pasó con S04_IDLE tank_lifted=1 failure_panel=1 restarted=1.
- Pendiente de confirmar en partida manual el comportamiento en otros ángulos y la comparación cuadro a cuadro con el ejecutable original. Se ven las partículas de escombros. El lanzamiento de objetos físicos de tipo 42 se probó con objetos de prueba, sin confirmar un ejemplar real en el lugar del golpe. Durante la monta, la cámara puede quedar demasiado cerca de la malla.
