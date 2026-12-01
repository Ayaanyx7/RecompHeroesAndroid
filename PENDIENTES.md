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
60. **Confirmaciones usuario (2026-11-29):** sonidos del menú PC (incl. volver 0xE009) suenan bien; opción de anillos sin low poly verificada por el usuario. #22 descartado por ahora; #35 y #37 aplazados ("ya haremos en otro momento").
61. **Más de 60 FPS sin romper físicas** — EN CURSO. v2 funciona (opción Pantalla > Fotogramas por segundo, 60 por defecto): juego 57-59 fps a 120/144/240, 99,9 % de draws emparejados, sin artefactos en capturas. Falta: frecuencia exacta, probar cinemáticas/menús/2P. Detalle en `PLAN_ALTOS_FPS.md`.
62. **Crash al llegar a selección de equipo con 120 FPS** (fallo usuario 2026-11-30). `abort` en `aurora::gfx::push` ← `capture_replay` ← `draw_again`: en las imágenes intermedias, los uniforms guardados más los nuevos superaban el buffer de 24 MB. ARREGLO: se salta la imagen intermedia si no cabe (`draw_again` comprueba el espacio antes). HECHO: verificado en testdist a 240 Hz, título → selección de equipo → tutorial sin crash (100 % emparejado, ~210 presents/s). Desplegado a dist.
63. **Fuente HD no se aplica al diálogo de memoria "Save successful / Press A Button to continue."** (fallo usuario 2026-11-30, captura en Opciones, `hd_font` activado, `frame_rate = 120`). PENDIENTE.
  - Sin comprobar si pasa también a 60 (¿interpolación?) o si ese diálogo usa otra textura distinta del atlas C8 512x512 / hojas `a_euascii` que reconoce `HdFontAtlas` (`hd_font.cpp:612`).
  - Mismo texto que el #1 ("Loading successful...").
  - Siguiente: volcar con `SH_TEX_LOG` el formato y tamaño de esa textura y comparar 60 vs 120.
  - Usuario (2026-11-30): el diálogo "Guardando partida" (al pasar de fase o cambiar de menú) toma las letras del mismo sitio y tampoco sale en HD. Pide arreglarlo.
64. **Crash del juego en dist** (usuario 2026-11-30, con `frame_rate = 120` y `hd_font = true`, alrededor del diálogo de guardado). PENDIENTE. El `SonicHeroes.log` actual no tiene pila (lo pisó el reinicio). Reproducir en testdist con 120 + guardado.
  - #63/#64 avance (2026-11-30):
    - el crash NO se reproduce en testdist a 120 Hz (título → historia → carga de stage03D, 75 s);
    - el log de dist acaba en la carga de stage01D sin pila (muerte sin handler).
    - `SH_TEX_LOG=28,36` durante el guardado: texturas 2D grandes = 256x256 f5 (RGB5A3), 602x602 f5, 512x512 f14 (CMPR), 512x128 f14.
    - Candidata del diálogo: 256x256 RGB5A3 o 602x602 RGB5A3. `HdFontAtlas` solo acepta 512x512 (C8) y las hojas `kSheet`.
    - Siguiente: confirmar con volcado PNG qué textura lleva "Guardando partida" y darle redibujado HD.
  - #63/#64 cierre parcial (2026-11-30, 01:20, desplegado):
    - #63: el diálogo de guardado usa el mismo atlas 512x512 C8 que "Loading successful". En testdist sale HD siempre (inglés/español, con ini y tarjeta del usuario, pasando por Rumble). La captura del usuario es letra original: `HdFontAtlas` rechazaba el atlas entero si una celda tenía color o tinta bajo las 21 filas. Ahora esas celdas se suavizan y el resto se redibuja (si al menos 1/3 son letras). Log `hd font: atlas con celdas que no son letras` dirá si vuelve a pasar. Pendiente: confirmación del usuario.
    - #64: no era crash. El visor de eventos dice AppHang 00:54 (exe actual) durante la carga de stage01D. El hilo de render solo atendía la ventana si no llegaban chunks; una carga larga con chunks sin present la dejaba sin atender → Windows la cierra. Ahora atiende la ventana tras 200 ms sin present también entre chunks. Nuevo watchdog: `cuelgue: render parado N s (fase …); juego en lr=…` en SonicHeroes.log si el render se para 4 s. Sin reproducir (probado: caché fría + carga de fase, sin cuelgue).
  - #61 (2026-11-30): menús a 60 y alta tasa solo en fases. Caché de texturas arreglada y prioridad del juego: 240 Hz → 231-239/s con juego a 59 en testdist. Desplegado. Pendiente: confirmación del usuario a 240 en su pantalla (su ini está en 60).
  - #61 cámara (2026-11-30): giro de cámara → 60 arreglado (umbral de salto relativo a distancia). Tirones a 240 reducidos mucho (slot de frame reservado para el frame real, intermedios ceden ante vallas). Quedan algunos residuales. Desplegado; falta confirmación del usuario en loops y cámara libre.
65. **Tirones en menús en Steam Deck** (jugador externo con v0.7.0, 2026-11-30: "frame drops on the menus", el juego en fases va bien). Medido en testdist v0.7.0 vs actual (menús a 60): logos limpios en ambas; vídeo de intro con ritmo irregular (15-20 frames/s de 25 ms, juego ocioso 18 ms) igual en ambas, PENDIENTE; cada pantalla nueva de menú 25-36 ms por proceso de texturas en CPU al crearlas (en la Deck ~2-3x). Coste por textura (`SH_TEX_COST=1` → tex_cost.txt): atlas de fuente HD 512² 5-13 ms (`hd_font`, por defecto off), sangrado de bordes para `hud_filter = bilinear` (por defecto) 1-3 ms por textura 512². Arreglo: `HdFontAtlas` reutiliza la clasificación de celdas entre la prueba y el dibujo (se hacía dos veces) y rellena con fill_n; `bleed_transparent` solo recorre el borde (misma salida bit a bit, comprobado; 2-5x más rápido). Además desde v0.7.0: menús fijos a 60 aunque la tasa sea mayor, caché de texturas sin expulsiones.
  - #65 resultado (2026-11-30, desplegado): sangrado 1,8-2,8 → 0,5-0,8 ms por textura; atlas HD 5-13 → 3-7 ms. Con opciones por defecto el render de una pantalla nueva baja a 3-5 ms de CPU. Queda: 1 frame lento (~28 ms) al entrar en algunas pantallas por el propio juego leyendo disco (dvd 18 lecturas, original); vídeo de intro con ritmo irregular (pendiente). Sin confirmar en Deck.
66. **Cuelgue al cambiar aspecto/resolución dentro de fase** (usuario 2026-11-30, dist: Vulkan, frame_rate 165, aspecto → 4:3 y resolución Native 75% → x1 en Opciones PC; AppHang). Log: `cuelgue: render parado 4.0 s (fase interpolacion)`. Reproducido en testdist con SH_INTERP=165 + SH_SETAT aspect=0 en stage03D. CAUSA: el resize del framebuffer vacía la caché de bind groups (`gfx::clear_caches`); la interpolación repetía comandos capturados con ids ya borrados; en release `CHECK` no existe y `find_bind_group` leía `end()` con el mutex cogido → el worker se quedaba colgado y el hilo de render esperando ese mutex. ARREGLO: `find_bind_group` devuelve vacío y el draw se salta; contador `bind_group_generation()` y `draw_again` no repite capturas de antes del vaciado. Watchdog ahora vuelca la pila de todos los hilos con código nuestro. Verificado: 3 de 5 pasadas colgaban antes; tras el arreglo 0 cuelgues en 7 pasadas de 12 cambios.
67. **Steam Deck: selección de historia a ~40 fps y audio entrecortado** (jugador externo, 2026-11-30). EN CURSO. Medido (`SH_PERF_AVG=1`, ruta pad `5:S;8:S;11:S;14:S;18:A;23:A;27:A;31:A;35:A`, historia desde ~38 s): 6443 draws/frame (12 personajes 3D), render parse 8,3 ms/frame y juego 4 ms en PC (otros menús 20-160 draws, 0,5 ms). En la Deck ~2,5x → no llega a 60. Perfil (`SH_PROF=39.5:5` → prof.txt, muestreo de pila cada ms): build_draw_plan 19 %, submit_draw_plan 19 %, parse FIFO 9 % del tiempo del hilo de render (41 % esperando). Perfil por líneas plano (ninguna >1,3 %): coste repartido ~1,3 µs por draw. Probado: fusionar draws consecutivos con mismo estado (`SH_MERGE=1`, apagado): solo 6443→6240 (cada tira cambia matrices de skinning) y +1,2 ms de comparaciones. `SH_MERGE_STATS=1` (merge_stats.txt): entre draws consecutivos matrices iguales 98 %, pipeline/texturas/PS 96-97 %, pero VS entero solo 3,4 %: `cached_normal/tangent/binormal` (último vértice del draw anterior) cambiaba siempre aunque el shader no lo lee si el draw trae normales. Ahora solo se rellena si el shader lo usa → la fusión (por defecto ON, `SH_NO_MERGE=1` la quita) debería juntar casi todo. Si no basta: abaratar build_draw_plan/submit_draw_plan por draw (cachear plan por estado+payload, evitar copias de VertexShaderConstants), o paralelizar.
68. **Icono del contador de emblemas tras completar fase a veces se ve corrupto** (jugador externo Steam Deck, 2026-11-30). PENDIENTE, sin captura.
  - #67 resultado (2026-11-30, desplegado): fusión de draws consecutivos con mismo estado activa. Selección de historia 6443 → 522 draws/frame (render 9,1 → 7,7 ms en PC; el worker y el driver de GPU reciben 12x menos llamadas); fase stage03D 2599 → 799. Píxel idéntico a sin fusión en historia (diferencia 0). Interpolación a 240: 100 % emparejado, 0 saltos. Queda en el hilo de render el coste de construir cada plan (build_draw_plan por tira); siguiente paso si la Deck sigue baja: cachear la decodificación de vértices o paralelizar.
- #69 (2026-11-30, arreglado y desplegado): a >60 FPS se veía entre los vértices de las piezas y algunos elementos parpadeaban 1 frame, sobre todo en la primera carga. Causa: la fusión de draws de #67 agrupaba distinto de un frame al siguiente en modelos animados, y la interpolación no encontraba pareja para esos draws (emparejado 87-95 % frente al 100 % sin fusión). Se dibujaban sin mezclar junto a vecinos mezclados. Arreglo: con interpolación activa no se fusionan los draws 3D (`g_interp_no_merge_3d`). El 2D y los menús (a 60) siguen fusionados. Emparejado de nuevo 99.7-100 %. Coste a 240: primer present 1.2→2.4 ms, intermedios 0.3→1 ms (lo de antes de #67).
- debugHeroes (2026-11-30): F10 (o SH_DBG_HIDE_UI=1) oculta todo el 2D (HUD, tarjeta de título de carga, caja de pausa) y el contador FPS. F3 (o SH_DBG_EMBLEM=1) hace que el próximo guardado reproduzca el contador de emblemas, como tras pasar un nivel por primera vez (necesita partida cargada: en el selector, "Juego normal" o `--stage 0`, cargar partida, luego F9 o jugar y F5 para pasar el nivel). Probado: contador 9→10 a 60 y a 240, sin fallo visible. #68 sigue sin reproducirse; F3 sirve para buscarlo.
- #69 coste (2026-11-30, desplegado): con interpolación, los draws 3D se fusionan ahora dentro de la interpolación, después de emparejar (solo piezas consecutivas con mismo estado cuya pareja del frame anterior también coincide). Emparejado 100 %, sin grietas. Ocean Palace a 240, hilo de render por frame de juego: sin fusión ~11 ms, fusión vieja (con grietas) ~5.5 ms, nueva ~6.7 ms (parse 3.7 + primer present 1.9 + 3 intermedios 0.36). SH_INTERP_NO_MERGE=1 la desactiva.
- Luz del mando (2026-11-30, v0.8): opción Otros > "Luz del mando por equipo" (pad_led, por defecto sí). Fases: color del líder (equipo `*(0x80303DC8+4p)`, +0x3B casilla líder, +0x110 tipos; verificado con HUD). Selección de historia: wrap `fn_1_810C` (OnExec ADV_STORY), página +0x10C (0-3 verificadas; 4 Final Story sin verificar). `runtime/src/pad_led.cpp`. Sin probar con mando físico.
70. **A >60 FPS saltos MUY grandes en la geometría y 60 FPS se siente "choppy"** (usuario 2026-11-30, v0.8.0, Mystic Mansion/Hang Castle: tapas de bloques desplazadas respecto a sus lados, piezas del mismo objeto desalineadas). EN CURSO, a la espera de prueba del usuario. 2026-12-01: piezas separadas reproducidas y arregladas, ver #87.
  - 60 choppy: monitor del usuario 179 Hz. Cada frame se presentaba en cuanto el render acababa (2-4 ms tras el retrace, variando ±1,5 ms) y en una pantalla de 180 Hz eso cambiaba de refresco: frames de 2, 3 o 4 refrescos. Arreglo: `pace_present` (aurora_gx_thread.cpp) presenta a una fase fija tras el retrace del frame (la más tardía reciente + 1 ms, decae lento; `LastRetraceSteadyNs` en devices.cpp). Medido en testdist: intervalos 15,1-18,9 ms → 16,66 ms; judder simulado a 180 Hz ~4/s → 0. La espera no se corta cuando el juego espera (hace GXDrawDone justo después y luego espera el retrace). `SH_NO_PRESENT_PACING=1` lo quita, `SH_PACE_LOG=1` → pace.log.
  - Usuario (2026-11-30): 60 ya fluido, pero al cargar / entrar al nivel choppy y el juego muy lento (47 FPS en la tarjeta de título). Causa: un pico de carga subía el margen a 15 ms y bajaba 0,6 ms/s: el juego quedaba bloqueado ~14 ms por frame durante 20 s (medido: ocupado 14 ms vs 3,8). Arreglo: margen = percentil 95 de los últimos 64 frames + 1 ms, tope 9 ms; frame listo más tarde se presenta ya; si el juego pierde un retrace (carga) el pacing se pausa 60 frames. Medido: ocupado 5,7 ms, judder 0.
  - Usuario: en 0.7 los 60 iban perfectos, ¿qué cambió? Diferencia real en la ruta de 60 de v0.8: `FrameSlotCount` 2 → 3 para todos (puesto para la interpolación): el render podía ir un frame más adelantado respecto a la pantalla. Ahora 3 solo interpolando (`g_deepFrameQueue`), 2 a 60 como en 0.7. El pacing de presentación queda APAGADO por defecto (`SH_PRESENT_PACING=1` lo enciende) hasta que el usuario compare. Pendiente prueba del usuario.
  - Rendimiento a 60 vs 0.7 (2026-11-30, testdist, mismo recorrido por mando, CPU del proceso en 14 s): selección de historia 1,10 → 0,68 núcleos; en fase (stage07D) 0,57 → 0,47; RAM igual (~650 MB). GPU no medida.
  - 60 FPS: usuario confirma fluido (2026-11-30) con 2 frames en cola a 60 y pacing apagado. HECHO esa parte.
  - Usuario: sin vsync deja de ir fluido (mailbox: cada frame sale en el primer refresco tras acabar, fase variable). Pacing activado automáticamente solo con vsync off (`dol_aurora_set_present_pacing` desde SettingsApplyRenderer; `SH_PRESENT_PACING=0/1` fuerza). Con vsync on, la espera del swap chain ya lo ata a la pantalla. Pendiente prueba del usuario sin vsync.
  - Monitores 144/165 Hz sin VRR: 60 no cabe exacto (judder inevitable). Propuesto cambio automático de modo a 60/120 Hz en pantalla completa: el usuario dice que no (2026-11-30). No hacer.
  - Saltos de geometría a >60: trozos del escenario con número de vértices que cambia de un frame a otro (troceo) cambian de clave y quedaban sin pareja: se dibujaban en la posición final mientras el resto interpolaba (grietas de hasta un frame de cámara). Arreglo: un draw sin pareja toma las matrices de un draw emparejado con las mismas matrices (`Entry::mprev`, ~5-15 por frame en Seaside Hill). Además el emparejado compensa el movimiento de cámara (`estimate_camera`, D = C·P⁻¹ votado entre draws de clave única) para no confundir copias idénticas (bloques) cercanas. interp.log: split/adopted/cam.
- AppImage (2026-11-30, v0.8.3): datos junto al .AppImage, recursos dentro. Sin probar en Linux real (WSL sin GPU).
- #70 temblor a >60 (2026-11-30): usuario sigue viendo temblor. Vídeo: el escenario avanza a pasos desiguales. Causa: la interpolación cronometraba cada frame por su llegada al render (varía ms). Arreglo: línea de tiempo por retrace (frame mostrado retrace + latencia p95 ~4 ms, cola de 1 frame g_pend, 4 Frames). También trozos sin pareja ni vecino se mueven con la cámara (blend_static). Pendiente prueba usuario.
- #70 a 180 (2026-11-30, usuario: sigue saltando a 180, monitor 180 Hz, vsync off). Vídeo (Haiku, 644 frames): movimiento suave salvo ~27 tirones/10 s (fondo se desplaza ~15 px 1 frame y vuelve, personajes fijos). Hipótesis: reloj propio de interpolación vs refrescos en mailbox → imagen intermedia perdida/repetida. Arreglo: `aurora_force_vsync(interp::active())` (FIFO mientras se interpola, el ajuste del usuario vuelve al salir). testdist 180,0 presents/s. Pendiente prueba usuario.
- #70 cadencia 144/165 (2026-11-30): la cadencia por FIFO solo cubría múltiplos de 60; 144/165 seguían con reloj (jitter → temblor). Hecho: cadencia fraccionaria (`cadence_frac`, `g_fstep`/`g_carry` en aurora_interp.cpp) para rates no múltiplos de 60: cada present avanza la mezcla 60/rate frames, el present de frontera fija alpha 1 y arrastra el sobrante; paso de posición constante. Compila Windows + Linux. `SH_INTERP_CADENCE=0` vuelve al reloj. SIN probar (testdist ocupado por instancia ajena, PID 19788; no deplegado a dist). Pendiente prueba usuario a 144/165.
- #70 a 180, verificado por mí en monitor real (usuario fuera): captura ddagrab de escritorio (solo frames nuevos, 360 Hz de sondeo) en Ocean Palace con `SH_AUTOSTICK`. 179,6 imágenes nuevas/s, pero ~10 % copias exactas de la anterior y pasos de movimiento irregulares. Log `SH_GFX_INFO=1`: present mode FifoRelaxed aplicado (Vulkan, RTX 3070). Arreglo nuevo: **cadencia** (`cadence_k()`, aurora_interp.cpp): con frecuencia múltiplo de 60 (120/180/240) cada frame del juego recibe exactamente rate/60 presents con alpha 1/k..1; el ritmo lo pone FIFO (tick 0,8×), no el reloj. Medido: desviación mediana de paso 0,19 → 0,07-0,15; pasos >50 % fuera 25 % → 16-20 %. Copias exactas siguen variando 7-15 % entre capturas (ddagrab poco fiable a 180, no concluyente). `SH_INTERP_CADENCE=0` vuelve al reloj. 144/165 siguen con reloj. Desplegado en dist 14:14. Pendiente prueba usuario.
71. **Autoupdater al arrancar** (usuario 2026-11-30). HECHO. Probado Windows (testdist, 2026-11-30): versión fingida 0.8.0 → descarga zip v0.8.2, SHA-256 ok, cierra en 3 s, extrae, relanza a los 5 s; exe = el del zip; ini, saves, custom y debugHeroes intactos. "No preguntar" escribe update_check = false. Linux: compila, sin probar en ejecución. Env de prueba: `SH_VERSION_OVERRIDE`, `SH_UPDATE_ANSWER` (0 sí, 1 no, 2 nunca). `runtime/src/updater.cpp`: SonicHeroes (no debugHeroes) consulta `releases/latest` de GitHub con curl (3 s máx, silencioso sin red); si tag > `SH_VERSION` (CMakeLists, 0.8.3, subir en cada release) modal placeholder SDL Sí / No / No preguntar (`update_check = false` en ini). Sí: descarga asset de la plataforma (PC zip / Linux tar.gz / AppImage) junto al exe, comprueba `digest` sha256 del asset, script espera cierre del exe, extrae encima (solo archivos de programa) y relanza. `SH_NO_UPDATE=1` lo salta. Compila Windows + Linux. Probar: build con `SH_VERSION` antiguo en testdist contra release real. Modal definitivo lo diseña el usuario.
72. **debugLauncher.exe / debugUpdate.exe** (usuario 2026-11-30). HECHO. Targets CMake (Windows + Linux), nunca empaquetados (package usa lista fija). debugLauncher: abre el launcher de instalación aunque game/ exista y sale. debugUpdate: modal de actualización con versión inventada (SH_VERSION + 1 parche), solo informa del botón elegido, sin descargar ni tocar ini. Copiados a dist. SonicHeroes.exe de dist con updater sin copiar aún (estaba abierto).
73. **Ventana de actualización con diseño del usuario** (2026-11-30). HECHO Windows: `runtime/src/update_window.cpp` (GDI+). Fondo `assets/launcher/update.jpg` (Launcher.pak; `launcher/update.*` junto al exe manda), Nunito SemiBold estática (`assets/launcher/Nunito-SemiBold.ttf`, instancia wght 600 de la variable), panel translúcido dibujado, barra superior "Heroes Recompiled" con minimizar/cerrar (cerrar = No), "Actual: x.y.z" arriba izquierda, versión nueva clicable → página de la release (subrayado + icono de enlace externo en hover), botones Sí / No / No preguntar (texto se encoge si no cabe), selector de idioma (bandera + triángulo, lista de 5; arranca en `language` del ini y lo guarda). Sí: descarga en hilo con spinner; error en rojo en el panel, Sí reintenta. Tests sin pantalla: `SH_UPDATE_SHOT=png` (+ `SH_UPDATE_MENU`, `SH_UPDATE_HOVER`, `SH_UPDATE_LANG`, `SH_UPDATE_STATE=busy|error`). Linux: sigue message box SDL.
74. **debugUpdate/debugLauncher adelgazados** (2026-11-30): ya no son el juego entero (107 MB) sino `runtime/src/debug_ui.cpp` + ventana + stubs (Windows): debugUpdate 191 KB, debugLauncher 1,5 MB. No hacen nada detrás (Sí del update: 2 s "descargando" y luego estado de error; launcher exporta a `debug_launcher_game/` solo si se usa de verdad). Idioma leído del ini, nunca guardado.
75. **Launcher y ventana de actualización en Linux = calco de Windows** (usuario 2026-11-30: en Linux solo salía un message box X11 en inglés y el diálogo de archivos; con imagen junto al exe o `SH_DISC` instalaba sin ventana). HECHO: `runtime/src/ui_posix.cpp/.h` dibuja como GDI+ con SDL3 + draw list de ImGui (formas con antialias, degradados, Nunito de Launcher.pak, texto con contorno), sin contexto ImGui propio del juego. `installer_posix.cpp`: misma ventana 1120x640 sin bordes, arte, panel, 5 idiomas, flechas de idioma, botón carpeta, Empezar, barra de progreso, Cancelar, pantalla completa (F11), Esc/Enter/flechas; mismo flujo (exportar → verificar SHA-1 → shaders con progreso del `--precompile` por tubería). Ya no instala solo: siempre la ventana, como Windows. Sin selector de archivos (sin portal/zenity, p. ej. WSL): si hay imagen junto al exe o `SH_DISC`, la rellena; si no, explica en el panel (rojo). `update_window_posix.cpp`: calco de `update_window.cpp`; `updater.cpp` ya no usa el message box SDL en Linux. Pruebas sin pantalla: `SH_LAUNCHER_SHOT=png` (+ `SH_LAUNCHER_LANG`, `SH_LAUNCHER_HOVER`, `SH_LAUNCHER_STATE=ok|wrong|error|nochooser|exporting|verifying|shaders|done`), también en Windows; `SonicHeroes --update-preview` (+ `SH_UPDATE_SHOT`...) abre la ventana de actualización sola. Diferencias: en Linux la letra es Nunito (Windows usa Segoe UI en el launcher), negrita simulada, sin esquinas redondeadas de ventana. SIN probar: selector de archivos real, exportación real desde la ventana, arrastrar la ventana, pantallas HiDPI.
- #75 extra: `SonicHeroes --precompile` en Linux salía con 139 (SIGSEGV) al final: un wgpu::Sampler estático liberado en los handlers de salida destruía el device GL de Dawn con EGL de Mesa ya cerrado. Ahora sale con `_Exit(0)` tras `dol_aurora_shutdown` (solo Linux). Verificado: estado 0, 499 pipelines. El cierre normal del juego (`entry point returned`) podría tener el mismo fallo; sin tocar.
76. **Confirmaciones usuario (2026-11-30, tarde):** #66 va bien; #63 arreglado; #22 ya no se ve; luz del mando perfecta; menú PC (#54) funciona; RB funciona; caída a ~50 fps en 2K (INFORME) ya no ocurre. #68 y #29 se quedan pendientes (nadie puede verlos).
77. **Prompts del menú PC más pequeños** — HECHO (usuario 2026-11-30). L1/R1/LB/RB/Q/E 100 → 66 px a 1080p; píldoras Ayuda (△, debugHeroes) y volver (□) ~0,7x (pc_menu.cpp). Verificado con captura.
78. **RB con forma propia** — HECHO diseño B "esquina" (usuario 2026-11-30): rectángulo redondeado con la esquina superior exterior muy curva (LB espejo). Rehechos btn_xb_lb/rb (200x120) y RB del Team Blast xbox_21a880eda0fe8354.png (128x64). Verificado en menú PC con buttons = xbox; Team Blast sin ver en partida. Antes: PENDIENTE de elegir diseño (usuario 2026-11-30: el RB tiene la misma forma que el R1). Propuestas A bumper / B esquina / C píldora / D inclinado (render en scratchpad, rb_propuestas.png). Tras aprobar: rehacer `assets/pak/menu/buttons/btn_xb_{lb,rb}.png` y el RB del Team Blast (`assets/pak/buttons/xbox_*.png`).
79. **.pak comprimidos** — HECHO (2026-11-30). Formato v2 (`runtime/src/pak.cpp`, lector común juego + exes debug): zstd + ofuscado; v1 se sigue leyendo. `tools/make_pak.py` usa libzstd por ctypes (Linux del sistema, Windows la de Git); sin ella guarda sin comprimir. SonicHeroes.pak 748 → 562 KB, Launcher.pak 2,30 → 2,20 MB.
80. **Instalación Linux desde cero probada por el usuario** (WSL con WSLg, 2026-11-30): AppImage → launcher gráfico → elegir rvz con zenity → exportar → shaders 496/496 → juego. Arreglado por el camino: el paquete Linux no llevaba `Launcher.pak` (launcher salía con el diseño de reserva y sin texto); ahora va en tar.gz y AppImage. GPU en WSL: OpenGL ES sobre D3D12 (`GALLIUM_DRIVER=d3d12`), RTX 3070. `.wslconfig` con `guiApplications=true` (copia `.wslconfig.bak`).
81. **Linux en WSL (GL sobre D3D12): texturas equivocadas 1 frame, ~50 fps, audio entrecortado** (usuario 2026-11-30, AppImage, RTX 3070). EN CURSO.
    - Medido con detector automático (`/root/lx/det.py` en WSL: bloque distinto del frame anterior y siguiente que a su vez coinciden; comprueba que la pantalla es la selección de historia). Base Mesa 25.2.8: 105/118 frames malos.
    - Traza apitrace + reproducción en un solo hilo: mismo flujo GL → d3d12 con fallos, llvmpipe limpio. Es el driver d3d12 de Mesa, no una carrera nuestra. No cambian nada: esperar a la GPU cada frame, WriteTexture directo, uber on/off, backend GL de escritorio, glthread off, quitar base vertex/instance, ES 3.1 sin extensiones.
    - Mesa 26.3.1 (PPA kisak) + toggle Dawn `gl_defer` (GL grabado y ejecutado en Submit desde un solo hilo, sin cambios de contexto entre hilos): 0 frames malos (2/58 = parpadeo normal del rótulo). Activado por defecto en backends GL (`SH_GL_NO_DEFER=1` lo quita). Con Mesa 25.2.8 sigue fallando (107/118): hace falta Mesa >= 26 (`sudo add-apt-repository ppa:kisak/kisak-mesa && sudo apt dist-upgrade`).
    - Buffer de vértices separado del SSBO en GL (D3D12: UAV y vertex buffer no pueden coexistir en el mismo recurso).
    - Audio: la cola se quedaba en 0-22 ms tras el arranque lento y cada lectura del dispositivo (~23 ms) faltaba algo (4-6 cortes/s siempre). Ahora en Linux prebuffer 80 ms y si la cola baja de 4 ms se pausa y se rellena. Cortes solo en cargas (juego <60). `SH_AUDIO_LOG=1` → audio.log.
    - Pendiente: fps estables (frames 17-20 ms en selección de historia en Xvfb), prueba en fase a 120, cierre del juego en Linux, empaquetar.
82. **Linux real (Bazzite, RTX 3070, 180 Hz): tope 240→180, "cámara lenta" y menús** — HECHO (2026-11-30, sin commit).
    - Causa del tope y de la cámara lenta: la interpolación fuerza FIFO (1 imagen por refresco). Con 240 en pantalla de 180 Hz la cadencia era k=4 a 180 presents/s: cada frame de juego duraba 4 refrescos (22 ms) y 1 de cada 4 se saltaba (1279 frames cortados en 23 s): imagen a 3/4 de velocidad con un salto. Ahora en Linux la tasa se limita al refresco de la pantalla de la ventana (`aurora_display_refresh_hz`, `interp::update_rate`): 240 en 180 Hz = k 3, 180 presents/s, 1 frame cortado; en pantalla de 60 Hz no interpola. Windows igual. `SH_INTERP_NOLIMIT=1` quita el límite. Lógica: 60 ticks/s (59,9-60,0) a 60/120/180/240 (fase 30 s, antes de la orden de no probar en fase).
    - Selección de historia (Linux): 413 draws/frame (fusión activa). Antes: render 7,6 ms/frame, 28,7 presents/s fuera del ritmo de 180 Hz (judder), 8,8/s con intervalo desviado >2,7 ms. Después: render 6,6 ms (snapshot de transformaciones construido en sitio, `retail_gx_frontend.cpp`, ~2,3 KB menos copiados por draw) y pace_present con tope 14 ms en Linux (antes 9: la selección está lista 9-14 ms tras el retrace y se presentaba al acabar): judder 1,2/s, desviados 0,7/s, tirones 3→1 en ~16-29 s. Windows sigue con 9 ms (aplicable si se confirma allí). Perfil (perf, cpu-clock): build_draw_plan 22 %, copias memmove 11 %, submit_packet 17 % del hilo render; coste plano repartido por draw.
    - Opción **Otros > Saltar logos y pantalla de inicio** (`skip_intro`, por defecto off; `SH_SKIP_INTRO=1`): salta logos, pulsa START, abre la partida del cursor solo si tiene datos (estado 1 del gestor de tarjeta) con Inicio y confirma "Carga completada". Archivo vacío o sin datos: lo deja al jugador. Tarjeta sin escrituras (md5 igual). Menú principal a 6,5 s (antes ≥19 s con pulsaciones perfectas). `SH_TITLE_LOG=1`: estados de ADV_TITLE / ADV_FILESELECT / ADV_MAINMENU en el log.
    - debugHeroes en Linux (sin selector): `--team N --stage N` o `SH_DBG_TEAM` / `SH_DBG_STAGE` (por defecto Sonic, Seaside Hill); F-keys por SDL. Compilar: `tools/build-linux.sh debugHeroes`.
83. **Linux: el estilo de botones Xbox/PlayStation no cambia nada** — HECHO (2026-12-01, sin commit). (usuario 2026-11-30, Bazzite). No es falta de custom textures: los 23 iconos `buttons/*.png` sí van en SonicHeroes.pak dentro del AppImage. Causa: `runtime/src/button_icons.cpp` es solo Windows (GDI+ para dibujar/cargar los iconos, `#ifdef _WIN32`); en Linux `ButtonIconsUpdate()` está vacío y el juego deja los iconos GameCube. Arreglo: portar como `hd_font.cpp` (imstb_truetype / PNG por SDL en lugar de GDI+), mismo hash de textura.
    - `button_icons.cpp` portado: lo comun (hashes, overlay, pak/custom, escala) compartido; en Linux un rasterizador propio (distancias con signo por pixel, borde suavizado, degradado radial/lineal como los pinceles de GDI+) y letras con Liberation Sans Bold del pak por stb_truetype (estatico en el archivo). Windows igual (solo #ifdef). Probado oculto (Xvfb): playstation/xbox con el arte del pak en el menu, y sin el arte del pak el icono dibujado (overlay 61x38, `custom/buttons/xbox_1dbc...png` creado); RB/R1 y A/B/X/Y / cruz, circulo, cuadrado, triangulo comprobados en un arnes aparte.
84. **Linux: la ventana del juego/AppImage sale sin el logo del recomp** — HECHO (2026-12-01, sin commit). (usuario 2026-11-30, Bazzite KDE). El AppImage sí lleva el icono (`tools/linux/sonicheroes.png` = mismo PNG 256 que `runtime/res/icon.ico`, como .DirIcon), pero la ventana no: en Windows el icono sale del recurso `app.rc`; en Linux nadie rellena `g_config.iconRGBA8` (aurora `window.cpp set_window_icon` no hace nada) y no hay app id. Arreglo: cargar el PNG (pak o junto al exe) en iconRGBA8/iconWidth/iconHeight y `SDL_SetAppMetadata`/`SDL_HINT_APP_ID` = `sonicheroes` (igual que el .desktop), para que KDE/GNOME (Wayland: xdg-toplevel-icon) y el AppImage muestren el logo. Dolphin muestra el icono genérico de AppImage para los .AppImage (captura 23:28) aunque el logo va dentro (.DirIcon -> sonicheroes.png, md5 = icon.ico, verificado con --appimage-extract): KDE no trae miniaturas de AppImage; solo se ve con integración (Gear Lever / AppImageLauncher) o un thumbnailer. No es fallo del paquete.
    - `icon.png` (256 px, copia de `tools/linux/sonicheroes.png`) va en SonicHeroes.pak; `main.cpp` (Linux) lo pasa a aurora (`AuroraBackendConfig.icon_rgba8/icon_width/icon_height` -> `iconRGBA8`) y pone `SDL_HINT_APP_ID` / `SDL_SetAppMetadata` = `sonicheroes`; el .desktop lleva `StartupWMClass=sonicheroes`. Comprobado en Xvfb: WM_CLASS `SonicHeroes`/`sonicheroes`, `_NET_WM_ICON` 256x256. Windows sin cambios (app.rc).
85. **Linux: el instalador debe crear accesos directos con el logo** (usuario 2026-11-30: en Dolphin no se ve el logo). Dolphin no saca iconos de los .AppImage (sin miniaturas para ese formato). Al terminar la instalación: crear `Sonic Heroes.desktop` junto al juego y en `~/.local/share/applications/` con `Exec=` a la AppImage/exe, `Icon=` a `sonicheroes.png` copiado a `~/.local/share/icons/hicolor/256x256/apps/`, `StartupWMClass=sonicheroes` (casa con el app id del #84). Así Dolphin, el menú y la barra muestran el logo sin Gear Lever.
85. **Windows: arranque 42 s antes de crear la ventana** (2026-12-01, tras volver de Bazzite; también con SH08.exe viejo). Causa: SDL enumera mandos DirectInput y se bloquea ~40 s (con `SDL_JOYSTICK_DIRECTINPUT=0` la ventana sale a 1,4 s). Sospecha: DualSense emparejado por Bluetooth cuyo emparejamiento cambió al usarlo en Linux (+ 'Bluetooth Device (RFCOMM)' en Error). Usuario: re-emparejar el DualSense en Windows. Código: valorar iniciar el subsistema de mandos fuera del hilo principal o con tiempo límite, para que un mando roto no congele el arranque a nadie. HECHO (2026-12-01, commit local): `aurora/lib/input.cpp` arranca SDL sin DirectInput (XInput/HIDAPI/RawInput cubren Xbox, PlayStation, Switch) y un hilo pregunta a DirectInput por mandos con límite de 3 s; si contesta y ve más mandos que SDL, reinicia los mandos con DirectInput (pads genéricos viejos); si se cuelga, aviso en renderer_errors.log y se sigue. Ini `directinput = auto/on/off` (`SH_DIRECTINPUT`); `SDL_JOYSTICK_DIRECTINPUT` en el entorno manda. Verificado con el DualSense tal cual: ventana a 1,9 s (antes 42 s), DualSense entra por HIDAPI, sonda abandonada a los 3 s, cierre normal OK. Sin probar: rama de reinicio (no hay pad solo-DirectInput). Desplegado a dist.
86. **Windows: verificación de la build con cambios de Linux** (2026-12-01): compila; saltar logos OK (menú a 5,6 s); fuente HD Windows carga igual (1592 refs, 3 hojas). Select Story en ventana en pantalla secundaria: 35-55 fps con tirones TANTO en exe nuevo como en SH08 viejo (entorno: ventana 1600x900 en DISPLAY4, Windows Update de fondo) → sin regresión, pero falta medir a pantalla completa en el monitor principal.
  - Medición 2 (ventana 1600x900 en DISPLAY2, exe nuevo, `SH_SKIP_INTRO=1`, `SH_AUTOINPUT=9:A`): Select Story 60 fps de media pero 4-8 tirones/s, peor ~31 ms. Frames lentos: `render` 25-30 ms con solo 22 draws, parse 0,2 ms, present 0,2 ms; `juego` 27-30 ms con `vallas` (espera de GPU) hasta 20-22 ms y ocioso ~13 ms. CPU del sistema 15 %. Es decir: CPU casi libre, el frame espera a la GPU. Siguiente paso: medir tiempo GPU por pase (timestamps Dawn) en Select Story: resolución interna (internal=0.0 auto), MSAA, post-procesos/render-to-texture del fondo; comparar con pantalla completa en el monitor principal y con D3D12. En DISPLAY4 iba peor (35-55 fps) con exe nuevo y viejo por igual.
  - Medición 3 (2026-12-01, agente perf): la medición 2 NO era Select Story. Con `SH_SKIP_INTRO=1` + `9:A` el juego queda en **Modo 1J** (Historia/Desafío/Tutorial, 22 draws; captura burst). Select Story real = `9:A;12:A` (4 equipos 3D, 521 draws). Los tirones de la medición 2 no se reproducen: Modo 1J en ventana DISPLAY2 y en ventana sin bordes 1920x1080 sobre DISPLAY2 (simula pantalla completa): 60 fps, 0 frames lentos en 8-30 s, vallas media 2,6 ms (peor 5). Las "vallas" no son esperas de GPU: miden emisión->proceso de GXDrawDone en el hilo render (incluye la espera de pace_present y el present). Present 0,1-0,2 ms siempre: la GPU no frena. Conclusión: artefacto del entorno de prueba de ese momento (carga ajena), no fallo del juego; coincide con el usuario (pantalla completa, 60 fijos).
  - Select Story real (RTX 3070, Vulkan): 60 fps; coste en CPU del hilo render: parse 7,3 ms/frame (sin bordes) a 11-14 ms (ventana, con más carga del sistema); ~1 frame render de 25 ms cada 2-3 s (parse 14-16 ms). Con carga externa el parse sube a 18-20 ms y baja a 50 fps: es la ruta de los jugadores con CPU floja (#67, Deck). Perfil (`SH_PROF=17:5`, hilo render): 49 % esperando; build_draw_plan 12 % propio (20 % incl.), `_NLG_Return2` 7,9 % (símbolo mal atribuido, sin pdb), memcmp 4,2 % (same_plan_state de la fusión), submit_packet 2,6 %, accumulate_assembly 30 % incl. GPU sin coste apreciable. Judder: en menús pesados el frame está listo ~12 ms tras el retrace, por encima del tope de pace de Windows (9 ms) -> presents fuera de ritmo en 180 Hz (Linux usa 14); DISPLAY2 no sirve para validarlo (refresco distinto del principal 179 Hz). Siguiente: abaratar build_draw_plan / comparaciones de fusión por tira y probar `SH_PACE_MAX=14` en el monitor principal.
  - Otro hallazgo: ventana fuera de pantalla (x=-30000) -> el render se cuelga (watchdog 'render parado 6,1 s, fase GX') y crash en SelectThread+0x14C; probable causa de que el runner de escritorio oculto no funcione.
  - ARREGLADO (ventana fuera de pantalla/minimizada): causa real = carrera en ImGui. Al cambiar la escala de pantalla (mover la ventana fuera de pantalla da escala 1,25) imgui::new_frame (hilo render) recreaba los objetos de ImGui_ImplWGPU mientras el render-worker aun dibujaba el ImGui del frame anterior -> SetBindGroup con null -> crash en webgpu_dawn.dll+0xD3470 (volcado CrashDumps 0:25). Arreglo: render_worker::synchronize() antes de recrear (lib/.../aurora/lib/imgui.cpp). Ademas Windows 11 frenaba el proceso minimizado (EcoQoS + timeBeginPeriod ignorado: juego 4->12 ms/frame): desactivado con SetProcessInformation(ProcessPowerThrottling) en runtime/src/platform_win.cpp. Medido: visible 60/60; fuera de pantalla 61/61 sin cuelgue; minimizado 61/61 (ocupado 4,1 ms, antes 12); 228 cambios de escala seguidos sin crash. El runner de escritorio oculto (tools/hidden-desktop.ps1) funciona (60 fps, llega a Select Story).
  - Optimización render Windows (2026-12-01, agente perf, sin commit; probado en build	estdist, base = SH09base.exe): Select Story parse 6,42 -> 5,7-5,85 ms/frame (media 20 s, misma carga). Cambios: (1) estado XF con generación (`xf_gen` en DolGxRecompState, gx_recomp.c/.h): instantánea de transformación compartida entre draws seguidos y sin recopiar matrices/luces en paquete y ConsumedDraw (retail_gx_frontend.cpp/.hpp, render_sink.cpp/.hpp); memcpy 7 % -> 1,3 % del hilo; (2) GxCoreSink: copia de pending_state_ solo si cambió el estado BP, plan reutilizado sin ceros+move por draw (build_draw_plan_into), t_ndc solo en rutas 2D/HUD (gxcore.cpp/.hpp). Burst píxel idéntico a SH09base (3 frames, diferencia 0). Draws 521 -> 325: el plan se inicializa ahora por valor (relleno a cero) y memcmp de texturas ya no falla por bytes de relleno basura, se fusionan más draws con estado idéntico; imagen igual. Perfil después: build_draw_plan_into 10,9 % propio, memcmp 4,1 %, submit_packet 2,6 %, memset 1,9 %; espera 58 % (antes 52 %). Siguiente: decodificación de vértices especializada por formato, saltar memcmp de matrices/luces con igual xf_gen, cachear resolución de arrays.
  - Ritmo (tarea A): DISPLAY2 es 144 Hz (principal 180). pace.log (`SH_PACE_LOG=<desde_s>`) ahora guarda todos los frames con tiempos absolutos. Tras la optimización Select Story está listo ~9 ms tras el retrace (p95 10-11). Tope 9 vs `SH_PACE_MAX=14`: fuera de ritmo simulado 180 Hz 6,3 % vs 4,0 %, 144 Hz 7,7 % vs 17,1 %; mixto, sin mejora clara -> se mantiene 9 en Windows. Sobrepaso del sleep pequeño (mediana 0, máx 0,9-1,3 ms).
87. **Geometría que salta a >60 FPS: piezas de un objeto que se separan** — HECHO (2026-12-01, sin commit, verificado en testdist). Visto de primera mano con debugHeroes (Hang Castle a 144, captura de cada present): en el present 868 el cuenco dorado del pebetero (draws vc63/vc115) se separaba de su poste (vc29) y volaba 80-280 unidades en las imágenes intermedias. Detector nuevo `SH_INTERP_JLOG=1` → `interp_jumps.log`: "crack" = draws con las mismas matrices finales que mezclan desde matrices previas distintas; "mispair" = emparejado con otra copia habiendo una exacta. Causas: (1) emparejado voraz en orden de draw: un draw tomaba la copia previa en la que otro estaba exactamente; (2) cada pieza se emparejaba sola; (3) las piezas sin pareja solo se unían a su objeto si la matriz normal también era igual (piezas sin luz llevan una vieja) → miles por minuto movidas solo con la cámara (Casino Park, Bingo Highway, Egg Fleet). Arreglo (`aurora_interp.cpp`): emparejado en 2 pasadas (coincidencias exactas primero), consenso por objeto (todas las piezas con la misma matriz final usan el origen que mejor encaja con la cámara; `Entry::mfix`), las piezas sin pareja se unen a su objeto, y la matriz normal prestada solo se mezcla si es parecida. Barrido 14 fases (stick + giro de cámara, 34 s): grietas antes 0-4000/fase, después 0 en todas. `SH_INTERP_NOFIX=1` = emparejado viejo para comparar. Probado: refinar la cámara con los draws emparejados no cambiaba nada y costaba 0,3 ms/frame → quitado.
88. **Pruebas visibles en DISPLAY2 (144 Hz) creadas allí** (usuario 2026-12-01). `SH_WINDOW_RECT=x,y,w,h` (aurora_backend.cpp; window.cpp ya acepta x/y negativas). Barrido de saltos con Dark/Rose/Chaotix en 8 fases: 0 grietas. Mystic Mansion: 10-197 "mispair" de 2-5 unidades (máx 36) en vc14/vc4 con 36-56 copias (llamas/partículas): probable falso positivo del detector, sin ver de primera mano.
