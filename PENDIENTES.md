# Pendientes (lo que va diciendo el usuario, en orden)

1. **Líneas blancas verticales entre letras con filtro HUD bilineal** (texto "Loading successful. Press A Button to continue.").
   Causa: bilineal muestrea el glifo vecino del atlas. Arreglo hecho en `gxcore.cpp` (UV medio texel hacia dentro en
   cada rectángulo de glifo, también en draws GX_TRIANGLES de 6 vértices por letra). **Probado: ya no salen.**
2. **Barra de título de los menús (OPTIONS, Main Menu, todos) tarda ~3 s en verse extendida en 16:9.**
   Causa: `s_moving_tex` (regla de textura en movimiento, 3 s) tras entrar deslizándose. Arreglo hecho: se libera cuando
   queda quieta 3 frames (`MovingTex.stable`). **Probado en captura 16:9 (Main Menu y OPTIONS a 1,3 s): OK.**
3. **Título del hexágono PC:** usar la fuente del juego, texto "PC Settings", sin cursiva.
   Hecho: en el arranque se leen los títulos del propio disco (`advertise/<E|F|S>/adv_option.one`, PRS + TXD C4)
   y se recortan P, C, "Setting" y s de "Paramètres", "Configurar", "Audio Setting" y "Datos"; se dibuja con la
   misma escala de texel que el título del juego. Si el disco no cuadra, cae a Arial sin cursiva. **Probado.**
4. **Píxel negro arriba a la izquierda en todos los menús** (desaparece mientras rota la transición).
   Es un draw 4x4 f4 (RGB565) en x[-1.038,-1.019] y[0.963,0.988]: fuera del área 4:3, en panorámico entra en pantalla.
   Arreglo hecho en `wide_2d_map`: draws diminutos (<0.1 NDC) completamente fuera de [-1,1] se anclan al borde
   (siguen fuera). **Probado en captura 16:9: ya no sale.**
5. **Audio Room:** el filtro azul tarda en salir (misma regla 3 s, ver 2) y la textura de cubos (panel azul con
   cuadrícula y "MAIN THEME") está estirada en el borde derecho. Debe quedar como en la izquierda: sin extender, nada
   estirado. Hecho: (a) la última casilla de la fila (x 0.79–0.99) contaba como "toca el borde" (umbral 0.98) y se
   estiraba hasta el borde; ahora piezas estrechas (<0.25 NDC) solo cuentan si llegan de verdad (0.999). (b) La banda
   azul usa la misma textura 4x4 que el píxel suelto, así que la regla de textura en movimiento la dejaba 3 s sin
   extender; los rellenos sólidos (texturas ≤8x8) ya no entran en esa regla. **Probado en captura 16:9.**
6. (Anterior) Subtítulos con HUD 16:9: arreglo de agrupado por filas, esperando prueba del usuario.
7. **Ojo de Espio negro:** en la selección de equipo, la pupila amarilla de Espio salía negra. **Hecho y probado.**
   Causa: el renderer usaba `draw.texture` (última textura cargada: mancha de brillo 64x64) en vez de la textura del
   texmap que lee el TEV (atlas del ojo). Arreglo en `gxcore.cpp`: si el draw usa un solo texmap, se toma
   `draw.textures[slot]`. Resto de personajes sin cambios.
8. **Logos del inicio demasiado grandes en 16:9.** **Hecho y probado.** Imágenes 640x480 (plano HUD en perspectiva) ya no
   se amplían: tamaño 4:3 centrado y columnas del borde continuadas hasta el borde de ventana (sin bandas blancas).
9. **Pantalla de resultados (MISSION CLEAR) con HUD 16:9:** paneles partidos (fondos, marcos y columna central separados).
   Causa: el HUD 16:9 anclaba al borde las piezas laterales y dejaba centradas las del medio. Arreglo: si hay paneles
   grandes en ambas mitades (resultados), todo el layout queda 4:3 centrado. Nivel y pausa probados sin cambios;
   **resultados esperando prueba del usuario** (no se llega en prueba automática).
10. **Crash al pulsar F1 > Gráficos** (pantalla completa) — ARREGLADO. Dump de Windows (CrashDumps): violación de
    acceso en webgpu_dawn.dll dentro de `Buffer::Unmap`, llamado por `imgui::add_texture` al subir la foto de ejemplo
    de la opción desde `pcmenu::draw`. La subida mapeaba/desmapeaba un buffer en el hilo principal mientras el render
    worker usaba el device de Dawn (carrera). Ahora toda la subida va al render worker (`Queue::WriteTexture`).
    El log no lo guardó porque el crash era dentro de Dawn; el dump sí.
11. **Título: Sonic, Tails y Knuckles** — HECHO. Ya no se estiran. Tails conserva su sitio 4:3 (encima de Knuckles,
    no pegado al borde), Sonic anclado a la izquierda un 8 % más grande (llega más al centro, sin mostrar el corte),
    Knuckles a 0,6 del camino al borde derecho (más al centro) y dibujado detrás de Sonic (se retiene el draw de
    Sonic hasta después del de Knuckles). Verificado con captura.
12. **Capturas del menú F1** — HECHO. Borrada la captura mientras se juega (y la carpeta previews/). 37 fotos reales del
    juego en `custom/options_screenshots/<clave>.jpg` (todas las opciones y valores; sonido = pantalla de audio del
    juego, idioma = pantalla de idioma del juego, ventana = captura real de la ventana). Sin dibujos. Hook de test
    SH_SETAT. Además: "Vídeos y menús en 4:3" no hacía nada (los FMV son 1024x512): ahora vídeo 4:3 con bandas negras.
13. **Fuente HD a veces no carga** — HECHO. Era el diálogo "Carga completada" (y los demás de partida) en español:
    el juego dibuja las letras de cada diálogo en un atlas 512x512 C8 (celdas 24x24) y el pack HD solo trae los atlas
    del juego en inglés. Ahora, si el pack tiene atlas hermanos (mismo tamaño/formato/paleta) pero no ese, se monta en
    HD: cada celda se empareja con las letras HD del pack (`custom/hd_font_glyphs.png`, creado de tu pack con
    `tools/make_hd_font.py`) y las tildes se rehacen nítidas sobre la letra HD; cada letra con tilde montada
    se guarda en `custom/hd_font_accents.png` y se carga al arrancar. Letras que el pack no tiene: suavizado 4x.
14. **HUD parpadea al entrar al nivel** — HECHO. Reproducido con ráfaga (alternaba 4:3/16:9 cada frame ~0,3 s): los
    emblemas del overlay de carga contaban como "paneles de resultados" y centraban el HUD. Excluidos. 2 pasadas OK.
15. **PC Settings (hexágono)** — HECHO. Icono nuevo gira (1 vuelta / 2,5 s, sin deformar), centrado y +3 %; mano quieta;
    título HD 4x a partir de las letras del pack HD (pc_settings_title_hd.png). Verificado con capturas.
16. **Logo de opciones gira mal** — HECHO. Tu textura 1:1 (`custom/pc_settings_icon.png`, y `custom/settings_logo_hd.png`
    con mods) se estiraba al quad 5:4 del juego: los círculos se volvían óvalos al girar y el recentrado por bordes
    movía el pivote. Ahora el arte cuadrado se usa tal cual (gira sobre el centro del archivo), relleno a 5:4, y el HD
    con mipmaps (trilineal). Medido: centro del logo se mueve ≤3 px (antes ~20) y forma constante; logo +30 % (escala 1.3 sobre el quad, cabe girando).
17. **Título HD "Configurar vibración" más bajo** — HECHO. El juego coloca los títulos por su borde de arriba y esa
    textura (332x36, sitio para tildes) tiene un texel más de margen bajo las letras que las de 34 de alto: se sube
    1 texel. Medido: misma altura que "Configurar audio" (±1 px).
18. **Cursor en PC Settings anima el hexágono Rumble** — HECHO. Ese hexágono lleva 2 iconos (rayas de vibración y
    mano); solo se congelaba el primero y la mano seguía temblando. Ahora cada icono se dibuja en reposo (geometría,
    matrices y proyección de un fotograma sin selección). Medido: 0 píxeles cambian con PC elegido.
19. **Textos sobrantes del menú Opciones PC** — HECHO. Quitados el pie (controles y "Los cambios se aplican...")
    y el subtítulo "Sonic Heroes Recomp" de la cabecera (`pc_menu.cpp`). Verificado con captura.
20. **R1/RB nuevos dentro del exe + sombra del Team Blast** — HECHO. Tus PNG de R1 (PlayStation) y RB (Xbox) van
    embebidos (`runtime/src/button_art_default.inc`); `custom/buttons/` sigue mandando si existe. Las dos pills que
    parpadean detrás (brillo blanco y sombra oscura, 32x16) toman la silueta del botón en uso con su color y opacidad.
    Verificado con capturas (PlayStation, arte embebido). Xbox no probado en partida.
21. **Petardazo blanco al entrar a P1 Play Story / personajes invisibles o por partes** — HECHO. Reproducido con
    caché de pipelines vacía (primera vez o tras actualizar): ~20 frames solo con personajes sobre blanco. Los draws
    cuyo pipeline aún compila se saltaban. Ahora, si un frame tiene draws saltados, se mantiene la imagen anterior
    (máx. 2 s) en vez de mostrar el frame con huecos. Verificado en frío: personajes salen completos de golpe.
22. **HUD 16:9: diálogos y resultados separados los primeros frames** — misma causa que 21 (pieza central sin
    pipeline compilado la primera vez): cubierto por ese arreglo, sin probar en diálogo/resultados reales (no se
    llega en prueba automática). **Línea en medio de los resultados al juntarse: PENDIENTE**, no reproducida; el
    mapeo de las dos mitades es idéntico en código. Hace falta captura del usuario.
23. **Arte propio fuera del exe** — HECHO. `SonicHeroes.pak` junto al exe (PNG ofuscados, `tools/make_pak.py` desde
    `assets/pak/`): logo de ajustes nuevo + HD, título PC Settings HD, botones R1/RB y demás iconos de botones.
    Quitado `button_art_default.inc` del exe. `custom/` sigue mandando. Título normal se corta del disco (no va en
    el pak). Verificado con `SH_NO_CUSTOM=1`: logo nuevo sale solo desde el pak. Zip lleva el .pak.
24. **Lista de mods en Opciones PC** — HECHO. Pestaña "Mods": "Usar mods" + un interruptor por carpeta (incluidas
    las desactivadas con "_"). Packs de texturas se aplican al momento; archivos del disco / códigos Gecko muestran
    aviso rojo "Reinicia el juego para aplicar los cambios de mods". Guardado en `mods_disabled` del .ini.
    Verificado: activar pack HD en vivo carga sus texturas sin crash.
25. **Mod HD Textures desactivado** — HECHO (`mods_disabled = Sonic Heroes AI HD Textures (DDS)`), carpeta intacta.
    Con él apagado, el título PC Settings HD no se usa (solo con un pack de texturas activo).
26. **Fotos del launcher en pak aparte** — HECHO. `Launcher.pak` (background.jpg, title, character1-3) desde
    `assets/launcher/`; `launcher\` manda si tiene archivo; sin ninguno, placeholder como antes. Verificado con
    `SH_NO_CUSTOM=1 --launcher`: las 5 cargan del pak. Zip 47 MB con los dos .pak.
27. **Título: orden de capas como antes** — HECHO. Sonic vuelve a dibujarse detrás de Knuckles (orden del juego;
    quitada la retención del draw de Sonic). Posiciones sin cambios. Verificado con captura.
28. **Título: Sonic más al centro** — HECHO. Anclado al borde izquierdo (sin mostrar su corte) y escala 1.14
    (antes 1.04): llega más al centro. Detrás de Knuckles. Verificado con captura.

29. Fuente HD (Nunito, OFL) — PARCIAL. Opción F1 > Interfaz > Fuente HD (hd_font, por defecto No). Redibuja el atlas de textos 512x512 C8 (menús/diálogos/pistas) reconociendo cada letra contra Arial y pintándola con Nunito a 4x. Reconoce bien salvo C→Q. Falta: verificarlo visualmente en un diálogo/pista, arreglar C/Q, y los números del HUD (a_num_s, adv_num24) que van en hojas aparte.
   - Contorno artificial quitado (queda Nunito 200 ExtraLight). Diálogos/subtítulos: letras se pisaban; ahora cada letra se ajusta al ancho exacto de la original. Falta confirmar con captura.

30. **Entorno debug (debugHeroes.exe)** — HECHO. Target CMake aparte (`debugHeroes`, opción `SH_DEBUG_TOOLS`, ON por
    defecto); SonicHeroes.exe nunca lleva las herramientas y `tools/package.ps1` se niega si las detecta.
    Doble clic → ventana equipo + mapa → arranca directo jugando (~14 s). Probado: Dark/Chaotix/Rose en Seaside Hill
    y Grand Metropolis (cualquier equipo en cualquier mapa funciona). Teclas: F5 victoria, F6/F7/F8 línea de pista.
    `--team N --stage N --lang N` salta la ventana. Env: SH_DBG_HINTS=all (todas las líneas de pista con voz),
    SH_DBG_SHOTS=dir (capturas), SH_DBG_CLEAR_FRAMES, SH_DBG_LOG. Log propio: debugHeroes.log.
    Mapa gris (stage00, id 1): imposible, su stage00D.rel se enlazó contra otro main.dol (saltos a direcciones
    erróneas). Diálogos de pista a 16:9 (Seaside Hill, inglés, 131 líneas, 12 personajes): todos bien.
31. **Enciclopedia RE** — HECHO. `docs/re/INDEX.md` (resumen curado) + `docs/re/funcs.txt` y `docs/re/rels/*.txt`
    (generados con `tools/gen_encyclopedia.py` desde el decomp `../sonicheroes`).
32. ~~**Resultados: el modal de resultados sale unos frames separado** (16:9).~~ HECHO: meta + pantalla de
    resultados (Action modo 12..0x11) se dibujan en 4:3 plano (`g_hud_force_4x3`), refrescado cada frame en
    `hook_GXCopyDisp`. Verificado con victoria forzada: la barra crece continua desde el centro.
34. **Pantalla negra al volver al título tras salir de un nivel** (60 FPS, sin errores de render). Log: Seaside Hill
    → autosave → Grand Metropolis → opciones PC → salir → advertiseD → negro. Pendiente: reproducir
    (debugHeroes `SH_DBG_EXIT_FRAMES`). CAUSA: el parser GX (aurora_gx_thread) dejaba de procesar para siempre
    tras un FIFO rechazado. ARREGLADO: se recupera cada frame y apunta motivo en `renderer_errors.log`.
35. **Tirones / cargas simuladas** (`perf.log` en dist: cada frame >25 ms con desglose). Hecho: los frames sin
    dibujo del bucle de menús ya no esperan vsync (título->menú 66->27 ms, selección partida 66->26, selección
    equipo 85->53). (a) Pop de modelos en selección de equipo (28 pipelines nuevos): compilación en paralelo
    (Dawn `CreateRenderPipelineAsync`, 4 a la vez, `SH_PIPE_PARALLEL`) 595 -> ~300 ms; semilla
    `initial_pipeline_cache.db` (barrido `tools\pipeline_seed_sweep.ps1`) que se compila de fondo al arrancar
    y en el launcher tras instalar (`SonicHeroes.exe --precompile`, oculto). Pendiente: (b) 53 ms restantes en selección de equipo
    (CPU, perfilar); (c) arranque 470 ms (espera al servidor de archivos CRI `adxm_fs_proc`, 1 trozo/vsync;
    acelerarlo con retraces adelantados midió peor). Diagnosticado 2026-11-29 (perfil con pilas, lecturas DVD
    con hora): la tabla de `SH_VOICE_E.afs` se lee en 19 sectores de 2 KB, uno por vsync (~320 ms) mientras
    `main` sondea `GetDvdreadingStatus`/`ADXF_GetPtStat`. Los pasos extra dentro de OSSleepThread no hacían
    nada; tampoco pasadas extra en la entrada de `VIWaitForRetrace`/`OSSuspendThread` con interrupciones
    activas (DI y handler DVD terminan al instante; ADXSTM/ADXF solo piden el siguiente sector en el vsync
    siguiente). Se quitaron; queda a ritmo de consola (pantalla de logo estática). Si se retoma: estado de
    `adxstmf_stat_exec`/`ADXF_ExecServer` entre pasadas. (d) tirones de 50-110 ms al cargar nivel. Medido
    2026-11-29 (Seaside, debugHeroes, perfil 3 s con pilas): frames de carga 30-94 ms con poco ocioso; DVD <=7 ms
    por frame (no es E/S). Trabajo real: `Expand2` (PRS, ~40 ms en total) y espera activa en `GXReadDrawSync`
    (~75 ms: `sub_801B2894` sondea el token de GXSetDrawSync hasta que el hilo render parsea la FIFO anterior;
    no se puede adelantar el token porque el render lee RAM guest al parsear). Ideas: publicar FIFO y despertar
    al render en `GXSetDrawSync`, priorizar ese parse; `Expand2` nativo. Selección de equipo (b): entrada 48 ms
    (5 retraces, 14 ms ocioso, DVD 1 ms) + frame de 31 ms al aparecer personajes (50 texturas, parse 11 ms); en
    estado estable el juego espera al render en `GXCopyDisp` (`gx_thread_present`). Sin arreglar aún.
    (e) Ubershader modo híbrido (Dolphin): draw con pipeline aún compilando se dibuja con el uber de su estado
    fijo en vez de saltarse (`docs/ubershader_plan.md`, `SH_PIPE_FORCE_UBER`, `SH_NO_UBER`). HECHO: selección
    de equipo en frío sin frames congelados ni pop, mismo fps, ubers en semilla y `--precompile`.
36. **Línea "menos coste"** (pedido usuario vía fork, tras ubershader): mismo juego a 60 gastando menos máquina,
    repartir carga CPU/GPU (preferible más a GPU). Medido: GPU 14 % RTX 3070 1280x960; CPU render ~0,45 núcleos
    (parse GX, ~6440 draws/frame), juego ~0,3, Dawn/driver ~0,2. Estudiar y medir: decodificar vértices GX en GPU
    (hoy 152 B/vértice, 3 copias CPU), primitivas->triángulos en GPU, decodificar texturas en GPU (compute),
    formato vértice compacto, agrupar draws mismo estado/bind group, repartir hilos render/Dawn, no recalcular
    frames estáticos, opción resolución interna baja + FSR 1. Validar antes/después e imagen idéntica; lo que
    no compense, descartarlo y apuntarlo en INFORME.
    Hecho (2026-11-29): resolución interna 75 %/50 % + enfoque CAS; quitada pasada de re-muestreo redundante;
    publicación FIFO 8 KB (espera de tokens del juego 3,8 → 0,3 ms/frame); idle despierta con la valla.
    Corrección de medida: CPU real (ciclos) en selección de equipo render ~23 % de un núcleo, juego ~11 %,
    worker ~11 % (los 0,45/0,3/0,2 "núcleos" de antes eran sesgo de ticks). Coste por draw muy repartido
    (build_draw_plan ~27 % del render, resto 2-5 % cada cosa). Siguiente: decodificar vértices en GPU o
    repartir build_draw_plan en hilos si en CPU lenta el render no llega.
    Fallo usuario (2026-11-29): en F1 > Resolución interna, Nativa 75 %/50 % estaban al final de la lista
    (75 % solo yendo hacia atrás desde Nativa). ARREGLADO: orden Nativa, Nativa 75 %, Nativa 50 %, 1x..6x.
    PRS (`Expand2`) nativo hecho y verificado (0 diferencias en 701 llamadas); carga de fase peor 46 → 36 ms.
37. **Renderizador D3D12/D3D11/Vulkan + port Linux** (pedido usuario 2026-11-29). Selector HECHO (F1 > Gráficos >
    Renderizador; D3D11 y Vulkan experimentales; verificado en fase). Port Linux nativo EN CURSO: compila,
    arranca y juega en WSL (Xvfb, GL software): intro, menús, selección y fase. Falta: fuente HD e iconos de
    botones sin GDI+ (stb_truetype), probar instalador Linux, empaquetado tar.gz/AppImage y prueba en Linux
    con GPU real. Detalle en `docs/linux_port.md`.
33. **Menú de opciones PC: nada de modal gigante.** Debe ser nativo y funcionar como las opciones de Sonic Heroes:
    los rombos se van, queda el rombo a la izquierda y las opciones a la derecha. Quitar las fotos (previews).
38. **Opciones PC ordenadas y sin fotos** — HECHO (pedido usuario 2026-11-29). Pantalla: Aspecto, Pantalla completa, Vsync,
    Vídeos y menús en 4:3, Contador FPS. Gráficos: Resolución interna, Filtrado de texturas, Anisotrópico, Brillo
    de los modelos, Renderizador. Interfaz / HUD: Modo HUD 4:3/16:9, Fuente HD, Filtro HUD, Iconos de botones.
    Brillo de los modelos: debe afectar solo a personajes jugables (ahora apaga también anillos y entorno).
    HECHO: dibujos de personajes marcados (XF 0x104F por `[wrap]` del generador); brillo off = etapa del mapa
    de entorno lee negro solo en ellos (arregla también los destellos blancos según el ángulo). Verificado.
39. **Fuente HD: letras cortadas y sombra baja resolución** — HECHO (fallo usuario 2026-11-29). Se cortan por arriba
    tildes e íes; por abajo jotas y exclamaciones. Con fuente HD la sombra del texto no es HD (chirría).
    Arreglo: letras encajadas en las filas que muestra el juego (2..23,5) y sombra con la hoja HD (la pasada
    de sombra pedía mipmaps y el gancho HD la rechazaba). Verificado en pistas en español.
40. **Selección de equipo: Rouge sin pestañas ni alas** — HECHO como opción (fallo usuario 2026-11-29). Al
    cambiar a Team Dark, los 2 primeros frames Rouge sale sin párpados, pestañas ni alas (hueco transparente
    en los ojos). Es el juego: adv_player (advertiseD) no dibuja esas partes hasta su 3.ª actualización (antes
    salen mal puestas). Regla: no cambiar el comportamiento base del juego. Queda en Opciones PC > Nitpicks >
    "Personajes completos al elegir equipo" (`nitpick_team_select`, por defecto desactivado): la primera
    actualización se ejecuta tres veces (`[wrap] fn_1_5E8C`, hle.cpp). Verificado con ráfaga por frame:
    desactivado igual que el original, activado primer frame completo.
41. **Fuente HD: letras mal reconocidas** — HECHO (fallo usuario 2026-11-29). Menú de partidas: "Qancelar",
    "Qarga" (C sale Q); en un diálogo "êxito" (é sale ê). Cada celda del atlas 512x512 se reconoce contra
    letras Arial (hd_font.cpp Classify): la media 12x16 no ve el hueco de la C ni distingue el acento grueso
    del juego. Pistas nuevas: lado derecho abierto a media altura (C/G/e frente a O/Q/o, con zona muerta) y
    la marca de encima muestreada aparte y clasificada por forma (agudo, grave, circunflejo, diéresis, tilde,
    anillo, punto; penaliza si no coincide). Verificado: "Cancelar"/"Carga" con C; ú/á del diálogo de
    tarjeta sin formatear reconocidos como agudos (antes empate con û/â). `SH_CARD=<fichero>` usa otra
    tarjeta (pruebas: una vacía saca los diálogos de formateo).
42. **Título "PC Settings" baja resolución viejo** — HECHO (fallo usuario 2026-11-29). Salía el recorte de las
    letras del título de Opciones del disco: C mal hecha, g fina por abajo. Nuevo `pc_settings_title.png`
    (209x32, reducido del HD) en SonicHeroes.pak. Si `custom/` tiene el recorte viejo sin editar (igual
    píxel a píxel), se sustituye por el nuevo; uno editado por el jugador se respeta.
43. **Línea blanca a la izquierda a resolución interna 1x** — HECHO (fallo usuario 2026-11-29). En los logos
    (Dolby) y en los vídeos. A 1x en 16:9 el destino es 853x480: solo más ancho, y el ajuste de medio píxel
    del viewport exigía ancho y alto mayores (gxcore_draw.cpp): ahora por eje. Vídeo 4:3 con barras: 1 px
    lógico más ancho por lado, bajo las barras (su columna del borde quedaba a medias: blanco del EFB).
    Verificado con ráfaga a 1x: borde de logos negro, sin columna clara junto a las barras del vídeo.
44. **Menú principal 16:9: emblema descuadrado y franja negra** — HECHO (fallo usuario 2026-11-29). El fondo
    (512x512, toca el borde izquierdo y sale por abajo) y el emblema giratorio entraban en la rama del arte
    grande de personajes de la pantalla de título (gxcore.cpp): fondo estirado x1,14 con hueco negro hasta
    sus baldosas; emblema escalado distinto según el giro (a 120/240 grados su caja pasa de 1,9 de ancho).
    Esa rama ahora solo vale en la pantalla de título (su fondo 1024x512 CMPR más ancho que la pantalla se
    dibuja en cada frame de ella). Verificado: fondo continuo, emblema centrado con rojo/azul/amarillo abajo.
45. **Brillo de los modelos "No": los personajes siguen brillando** — HECHO (fallo usuario 2026-11-29).
    Grand Metropolis: el mismo modelo (mismas texturas) se dibuja también fuera de las tres funciones envueltas,
    sin marca de jugador: frames idénticos con brillo sí/no. Arreglo: el mapa de entorno visto en un dibujo
    marcado marca también los dibujos sin marca que lo usan (gxcore.cpp). Luz de esos dibujos: difusa, sin
    especular. Verificado con volcado TEV: esos dibujos leen negro en la etapa del mapa de entorno; otros
    objetos con su propio mapa de entorno siguen igual.
46. **Diálogo "Guardado con éxito" en SD con fuente HD** — no reproducido (fallo usuario 2026-11-29). Mismo
    camino (Opciones > Configurar audio > salir, guarda): con la versión actual "Guardando..." y "Guardado
    con éxito." salen en HD, é incluida. Si vuelve a salir en SD, anotar desde dónde se guardó.
47. **Fuente HD: letras muy separadas** — HECHO (fallo usuario 2026-11-29). Nunito es más estrecha que la
    letra del juego y el juego espacia por sus anchos: cada letra más estrecha que la tinta del juego se
    ensancha hacia ella (hasta x1,12; hd_font.cpp Draw).
48. **Fuente HD: la w sale cortada** — HECHO (fallo usuario 2026-11-29). Las letras anchas se encajaban con
    1 px de sobra por lado y el quad del juego acaba donde su tinta: los lados de la w quedaban fuera. Ahora
    ese margen solo lo tienen las letras finas (l, i, !); las anchas se encajan en la tinta del juego.
49. **Brillo "No": Rouge pierde el color** — HECHO (fallo usuario 2026-11-29). Traje, puños y botas negros. Su material
    es solo mapas de entorno (env x luz + env x alfa, sin textura con UV): leerlos en negro lo dejaba negro.
    Ahora el brillo solo se quita donde el mapa de entorno va sobre una textura con UV; un material hecho solo
    de mapas de entorno conserva su color (gxcore.cpp). Verificado con volcado TEV en Team Dark.
50. **Fondo negro opcional en los subtítulos** — HECHO (petición usuario 2026-11-29). Opción "Fondo de
    subtítulos" (Interfaz / HUD; ini `subtitle_bg = no | translucent | black`, por defecto no). El juego dibuja
    los subtítulos de la hoja de fuente 256x256 C8 en dos pasadas: sombra (oscurece, blend dst x (1 - color))
    y letras, cada letra su propio draw. Las pasadas se retienen y antes se dibuja un rectángulo por línea
    con los quads de las letras (no los de la sombra, desplazados), margen 0,4 de la altura de mayúscula y
    líneas unidas sin solaparse (gxcore.cpp). Ajustado al ejemplo del usuario (cubre toda la letra, margen
    pequeño, líneas juntas). Verificado Negro y Translúcido en Seaside Hill con pistas de debugHeroes.
51. **Fuente HD: tirón grande al aparecer el texto** — HECHO (fallo usuario 2026-11-29). perf.log: primer
    texto 736 ms (letras de referencia Arial creadas en el hilo de render) y cada pantalla de texto nueva
    80-195 ms (suavizado 4x del atlas entero, 2048x2048). Ahora las referencias y las hojas de subtítulos se
    preparan en un hilo aparte al arrancar, y solo se suavizan las celdas que no son letras: 53 ms el primero,
    ~30 ms los siguientes (hd_font.cpp).
52. **Tamaño de subtítulos ajustable** — HECHO (petición usuario 2026-11-29). Opción "Tamaño de subtítulos"
    (Interfaz / HUD, deslizador 50-100 %, por defecto 100; ini `subtitle_size`). Los dos pases de cada letra
    (y la banda de fondo) se escalan en NDC respecto al centro de la pantalla y el tope de la primera línea
    (gxcore.cpp `scale_sub_run`). Verificado al 70 % con fondo Negro en Seaside Hill.
53. **"Opciones" nativo en el menú de pausa** — HECHO (petición usuario 2026-11-29). Pausa de 1 jugador:
    Continuar / Volver a empezar / Opciones / Abandonar. Palabra hecha con letras de la fuente de pausa del
    propio disco (game_disp?.one, nada empaquetado), caja estirada, barra azul del juego. Opciones abre el
    menú PC con el juego en pausa; F1 / Back ya no lo abren (sí lo cierran). runtime/src/pause_options.cpp,
    wrap fn_80019BFC. Verificado es/en en testdist. Sin probar: caso sin Restart, de/fr/it en juego.
54. **Rediseño del menú de opciones PC según maqueta** — HECHO en su mayor parte (petición usuario 2026-11-29).
    Plan y diario en REDISENO_MENU_OPCIONES.md. 16:9 y 4:3, fondo con captura x1 desenfocada, banda y
    título animados, carrusel de secciones, fuente de subtítulos, títulos con la fuente del disco, botones
    según mando, triángulo de información solo en debugHeroes. Corregida la s final de "PC Settings".
    Falta: probar con teclado y mando reales y entrando desde el hexágono; preguntas abiertas en el MD.
55. **Menú PC, ronda 2** — HECHO (usuario 2026-11-29). Botones PNG por mando (L1/R1, △, □), flecha de volver nueva en píldora, fila seleccionada sin borde con contorno amarillo, Nitpicks → Otros, `y` de Display arreglada.
56. **Menú PC, ronda 3** — HECHO (usuario 2026-11-29). Sonidos del juego en el menú (mover, aceptar, volver), letra de opciones más pequeña, % en deslizadores, barra de scroll cuadrada sin sombras ni brillos. Falta confirmar de oído que 0xE009 es el sonido de volver.
57. **Anillos low poly a distancia** — HECHO (petición usuario 2026-11-29). Lejos, los anillos cambian a un modelo de pocos polígonos (se ven planos/prismáticos). Opción en Otros (Nitpick, por defecto OFF, porque es comportamiento original) para usar siempre el modelo bueno. Hecho: `nitpick_ring_lod` ("Anillos lejanos con modelo completo"). TObjRing::Disp y el Disp de los grupos de anillos (cada stageNND.rel) usan OBJ_RINGL.DFF si distancia² > `ringLargeRange` (22500.0 en .rodata+0x1E0; stage13D +0x1F0, stage40D +0x1DC). `ApplyRingLod()` (machine.cpp, al enlazar el REL y al aplicar opciones) escribe FLT_MAX con la opción y devuelve 22500 sin ella; se cambia en caliente. SH_SETAT `ringlod`.
58. **Brillo de modelos también en menús** — HECHO (usuario 2026-11-29). En la selección de equipo e historia los personajes seguían con brillo con la opción apagada: allí los dibuja adv_player Disp (fn_1_5CBC, advertiseD), que no estaba marcado como personaje jugable. Se envuelve igual que las rutinas de jugador (hle.cpp, recomp.ini [wrap]). Comprobado en la selección de historia: con brillo apagado Knuckles pierde el reflejo.
59. **Quitar el texto de inicio (abajo a la derecha)** — HECHO (usuario 2026-11-29). Fuera el aviso de 10 s sobre las opciones PC y F11 (aurora.cpp).
