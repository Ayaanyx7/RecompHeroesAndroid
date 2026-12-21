# Logros (RetroAchievements) — diseño y RE

Estado: en desarrollo (dev). Solo modo casual/softcore: NUNCA hardcore (decisión del usuario).

## Política RetroAchievements (dic 2026)
- Recomps/decomps pueden integrar sets existentes en casual sin aprobación
  (foro RA topic 38675 comment 453458; resumen: steamdeckhq.com "Recomp Projects Get RetroAchievements Casual Mode Support").
- Condiciones: sets tal cual (sin modificar) + User-Agent propio y único.
  Formato RA: `Nombre/vX.Y.Z (OS ver) core/vX` → usar `HeroesRecomp/0.9.x (Windows 10.0)`.
- Hardcore: no (requisitos en docs.retroachievements.org/general/hardcore-compliance-requirements.html).
- Set: Sonic Heroes GameCube, retroachievements.org/game/19366 (~114 logros).

## rcheevos
- Consola RC_CONSOLE_GAMECUBE (16). Memoria: una región, RA 0x00000000-0x017FFFFF = guest 0x80000000 (24 MB MEM1).
  Guest RAM ya es big-endian en g_base+0x80000000 (Read32 = ppc_ld32 bswap): read_memory = memcpy directo.
- Hash GC (rc_hash_gamecube → rc_hash_nintendo_disc_partition): md5 de [0, 0x2440+0x20+apploader body+trailer)
  del disco + 18 segmentos del DOL leídos en offset ABSOLUTO de disco = offset de sección del DOL (sin sumar el
  offset del DOL: rareza de rcheevos, replicar tal cual). Necesita bytes crudos del disco (no reconstruible desde
  game/ extraído) → calcular desde disco con nod (rc_hash_init_custom_filereader) y guardar; respaldo: hash fijo USA.
- Llamar rc_client_do_frame una vez por frame lógico del juego (hilo del juego), rc_client_idle en pausa.

## Menú EXTRA (advertiseD, módulo REL 1; funciones REL fn_1_X = sub_(0x900000EC+X) en ppc)
- ADV_MAINMENU (vtable data+0x10D8): +0x28 modo (8 = EXTRA), sel[5] widgets cursor de 0x8C en +0x94:
  {s32 ids[32]; +0x80 count; +0x84 index; +0x88 wrap}. EXTRA = sel[2] (+0x1AC), ids {0 CG Theater, 1 Audio Room}.
- fn_1_4360 = controlador EXTRA por frame: fn_1_11FFC (arriba/abajo) sobre sel[2]; cambio → SE 0xE007,
  fn_1_4058(t,2,r) + fn_1_4028(t,2); sin cambio → fn_1_42D8(t,2) (bucle anim) y fn_800A9398(pad,-1):
  1 atrás (SE 0xE009, fn_1_3F3C), 2 decidir (+0x3AC[idx] != 0: SE 0xE008, +0x88==0 → +0x48=1,+0x40=0xA;
  ==1 → +0x40=9; fn_1_3FDC), 3 (fn_800A8174 con rodata_12C[idx]). +0x88 = id seleccionado.
- Escena = ADV_MAINMENU.TXD + MAIN.ANM (animación 2D de sprites; selección = rango de keyframes).
  Cada botón = 1 textura 266x116 con texto horneado: CG Theater main_081 (gris) / main_084 (selecc.),
  Audio Room main_078 / main_088. Huecos 2x2: CG arriba-izq, Audio Room abajo-der → Logros arriba-der.
- Botón nativo (2026-12-16), como SALIR: tarjeta clonada de CG Theater dentro de MAIN.ANM (main_menu_cards.cpp,
  docs/re/menus/botones.md), segmento ach..achented; el juego la dibuja, anima (entrada, zoom del marco,
  destello de A) e ilumina. Sustituye a la maqueta vieja de gxcore (kExtraBtn).
- Fuente HD (2026-12-16): tarjeta 4x = main_081/084 4x de las palabras HD (caja limpia) + capa propia
  `menu_words/<es|en>/ach_plain.png` / `ach_lit.png` (Kimberley, ajustadas sobre el arte 1x que vuelca
  `SH_ACH_DUMP` en debugHeroes; fuera de words.txt).
  Se monta la primera vez que el gancho de texturas ve la tarjeta con las palabras HD listas
  (`AchievementsReplace`).
- Texto del botón con letras del juego (sin fuente TTF): tipografía de botones = misma que etiquetas
  categoría Audio Room, ADV_AUDIO.TXD (adv_audio.one) audio_y_030/038/042/046 (blancas; 011/014/017/020
  grises), 280x30, mismo tamaño que el botón (cap 16-17 px). Textos: E Theme Song/Stage BGM/Event BGM/Others;
  S Canción oficial/BGM de la etapa/BGM del evento/Otros; F Chanson officielle/BGM de l'étape/BGM de
  l'épreuve/Autres; G Offizielles Lied/BGM der Ebene/BGM des Ereignisses/Sonstige; I Brano ufficiale/BGM
  Quadro/BGM Evento/Altro. Corte por columnas con R*A/255 > 100 (la sombra oscura une letras; brillo no):
  nº segmentos = nº letras en los 20. Base por palabra varía 1 px → alinear a fila 22. Hueco 2 px. è = é con
  acento (filas < 10) espejado. 35 letras: cubre Achievements/Logros/Succès/Erfolge/Obiettivi.

## Backend + pantalla (2026-12-07)
- rcheevos v12.5.0 vendorizado en lib/rcheevos (MIT; rc_libretro quitado). Lib `rcheevos` en CMake.
- runtime/src/retroachievements.cpp: rc_client casual (set_hardcore_enabled 0 siempre). Memoria = memcpy
  de MEM1 (g_base+0x80000000). HTTP = curl hijo (System32\curl.exe / curl), cuerpo por stdin, `-w \n%{http_code}`;
  callbacks al hilo de juego en RaFrame (hook_GXCopyDisp). UA `HeroesRecomp/<ver> (<SO>) rcheevos/12.5.0`.
- Hash: disco reconstruido desde game/sys (boot/bi2/apploader/main.dol, hueco a ceros) =
  0d6cf5995685f52d80d789216d86f0a8 → servidor r=gameid devuelve GameID 6313 (no 19366).
- Sesión: retroachievements.ini junto al exe (user + token; nunca contraseña). Sin login no hay red.
- Insignias: media.retroachievements.org → UserDataDir/ra_badges (3 descargas a la vez), LoadFileRgba.
- Pantalla: modo `g_achMode` del menú PC (pc_menu_ach.inc), como Co-op: formulario (teclado, texto vía
  io.InputQueueCharacters + SDL_StartTextInput, dibujado en foreground), lista con insignia/título/desc/
  puntos/progreso, desc completa abajo, START/Supr x2 = cerrar sesión (LOGOUT), Y/I (NORTH) = descripción.
  Aviso al desbloquear con popup propio (pc_menu_ach.inc, aurora_ach_unlock_popup), con 4 estilos: Completo,
  Reducido, Minimalista y Desactivado (ya no existe Silencioso).
- Pantalla (2026-12-16, petición usuario): cabecera sin nombre del juego, "n / total" izquierda y
  "puntos / total PUNTOS" derecha en Kimberley, barra inclinada amarilla sobre gris; filas sin borde ni esquinas
  redondeadas: título (blanco conseguido, gris no), debajo "Conseguido: fecha" amarilla (es/fr/it dd/mm/aa,
  en mm/dd/aa, de dd.mm.aa) o el progreso; derecha % de jugadores (rc_client rarity) y número + PUNTOS en
  Kimberley. Kimberley = tira pre-renderizada assets/pak/menu/ach_font.png + métricas pc_menu_ach_font.inc,
  generadas aparte (la fuente nunca va al repo).
- Filtros y orden (2026-12-16): cajitas bajo la barra (como las filas: sin borde ni esquinas), clicables.
  Filtro Todos / Completados / Sin completar con el botón frontal libre (el que no es Atrás) o F: su icono
  delante, suelto, sin caja y grande. Orden: LB (L1 / L / Q) Rareza, RB (R1 / R / E) Puntos, independientes
  y a la vez (g_achSortDir[2]): cada botón enciende el suyo y luego alterna su sentido sin tocar el otro; el
  último pulsado manda y el otro desempata (g_achSortMain); cada caja lleva dentro su botón de hombro (arte del mando,
  btn_img como las pestañas, 36 px), el nombre y el icono de 3 barras = sentido. Ninguna encendida = orden
  del juego. Páginas: RePág / AvPág.
  Botones de menú comunes (pc_menu_rich.inc, kMenuButtons): [FACE2] (frontal libre / F), [NORTH] (Y / I,
  descripción), [LOGOUT] (START / Supr, cerrar sesión), [SHL] / [SHR] (hombros / Q E). Un mismo token
  dibuja el arte del dispositivo en uso (tecla con su
  icono en teclado) y menu_pressed() lee ese mismo botón: lo que se ve es lo que funciona.
  g_achOrder = índices mostrados, se rehace al cambiar lista (serial), filtro u orden.
- Detalle: A / Intro / clic en la fila elegida. La lista se funde; la card de la fila (insignia, título,
  puntos) sube en vertical (mismo tamaño y x) hasta donde estaban contadores y barra (0,5 s, ease
  in-out): el resaltado azul pasa a card normal, fecha y % se funden y el título se centra en la card.
  Misma función de dibujo que la lista (ach_card). Derecha: caja 16:9 negra con la captura (<id>.jpg
  vía AuroraAchApi::photo_full; fuera de Windows LoadFileRgba solo lee PNG → miniatura). A otra vez:
  captura a pantalla completa (crece desde su caja); A / Atrás vuelven un nivel.
  Orden de lectura del detalle: descripción (grande) → estado (etiqueta pequeña sobre valor: Conseguido
  + fecha amarilla / Progreso + barra / Estado Sin conseguir) → % en Kimberley centrado sobre DE LOS
  JUGADORES, barra del % a su derecha. Textos desde el borde de la insignia; foto 40 % del ancho, al
  margen derecho. Descripción: las líneas que caben sobre estado y % (límite y=1000), la última con "...".
  Título: en la fila una línea con "..." (respeta fecha debajo, % y puntos); en el detalle, si no cabe,
  dos líneas (fundido durante el vuelo). Bajo la lista ni descripción ni miniatura: solo en el detalle.
- Bajo la lista: la cuenta. Avatar de RA (columna de insignias, 84 px; rc_client_user_t avatar_url o
  rc_client_user_get_image_url; solo en memoria: se baja otra vez en cada apertura a un temporal que se
  borra al decodificarlo; la de pantalla sigue hasta que llega la nueva y su textura toma los píxeles en
  el sitio; al arrancar se borran restos: sh_ra_avatar_* del temporal y ra_badges/avatar_*.png), nombre (columna de títulos) con "(△ Cerrar sesión)" detrás, y debajo puntos casual
  (score_softcore; rc_client lo pone al día en cada desbloqueo) en Kimberley con separador de miles del
  idioma. API: AuroraAchStatus::user_points, AuroraAchApi::avatar. Prueba: SH_RA_FAKE_AVATAR=<png local>.
- Sonidos: snd() (1 cursor, 2 decidir, 4 atrás) los toca el juego desde wrap_fn_1_4360 (EXTRA, debajo de
  la pantalla). Al abrir no suena nada: el decidir ya sonó en la carta.
  SH_RA_FAKE: cada 6, títulos de 63 caracteres y descripciones de 259 (los máximos de un set).
- Pruebas: SH_RA_FAKE=n (lista inventada, sin red), SH_NO_RA=1 (apagado). Login real sin probar (sin cuenta).

## Registro por tarjeta + captura (2026-12-08, estilo PS4)
- saves/achievements/<tarjeta>/ (tarjeta = stem de SH_CARD o MemoryCardA): `unlocks.txt` (id TAB fecha local
  `YYYY-MM-DD HH:MM:SS` TAB título), `<id>.jpg` (1366x768, calidad 75, ~100 KB, encuadre con bandas negras si
  el aspecto difiere) y `<id>_mini.png` (384x216, la lista; Linux solo decodifica PNG).
- Solo la primera vez en esa tarjeta (Record() false → sin foto nueva). Sin modo encore (reglas de RA para recomps): un logro ya
  conseguido en la cuenta no vuelve a saltar; solo la tarjeta donde se consiguió tiene foto.
- Captura: aurora_ach_request_shot(id) → cola; pc_menu ach_shot_pump() (cada frame, menú abierto o no) pide
  el readback del EFB (sin menú ni toast encima); no pisa al fondo del menú (g_cap Arm/Wait espera). El píxel
  va a ApiShot en hilo propio: filtro caja a 1366x768 → runtime/src/jpeg_write.cpp (JFIF baseline 4:2:0,
  tablas Anexo K escaladas IJG) + SavePngFile (custom_assets.cpp).
- Lista: fecha a la derecha del título si desbloqueado (tarjeta; si no, unlock_time de la cuenta); miniatura
  150x84 abajo a la izquierda del seleccionado.
- Prueba: SH_RA_FAKE=23 SH_RA_FAKE_UNLOCK=<frame> desbloquea la 1ª entrada en ese frame.
- Servidor añade "Warning: Unknown Emulator" (id >= 101000001, siempre verdadero, 0 puntos) a clientes
  no listados: aviso de hardcore. rc_client lo excluye del resumen pero lanza TRIGGERED → filtrado
  (kWarningId): sin fila, toast, registro ni foto; LoadRecords ignora registros viejos de ese id.
  Login real probado por usuario 2026-12-08: set 114 logros / 932 puntos.
