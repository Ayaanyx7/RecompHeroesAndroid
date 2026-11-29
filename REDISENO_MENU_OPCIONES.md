# Rediseño del menú de opciones PC (2026-11-29)

Petición del usuario: rehacer por completo el aspecto del menú de opciones PC, según dos maquetas
(16:9 y 4:3). Este archivo es el plan y el diario de trabajo. Cada punto se marca **HECHO** o
**PENDIENTE**. Cada problema encontrado se anota con su solución (sección "Diario").
Las preguntas al usuario se guardan para el final (sección "Preguntas").

Maquetas (copias locales, no van al repo):
`C:\Users\alexa\AppData\Local\Temp\claude\a45a7528afdd3ebc\7db314c7-b269-4c94-b183-0cce82d1209f\scratchpad\ma\mockup_16x9.png`
(1496x865; el lienzo útil es x 38..1463, y 34..835) y `...\scratchpad\ma\mockup_4x3.png` (1363x954;
el lienzo es x 146..1298, y 48..911).

Recursos del usuario: `dist\SonicHeroes\custom\menu_assets\` (no borrar nunca esa carpeta). Copia
para el pak (arte propio, sin datos del juego) en `assets\pak\menu\`.

## 1. Pautas del usuario (lista de comprobación)

| # | Pauta | Estado |
|---|-------|--------|
| P1 | El texto blanco (todo salvo el título "PC Settings" y los títulos de sección) usa la **fuente de los subtítulos** del juego | HECHO |
| P2 | El **título** y los **títulos de sección** (rojos) son imágenes PNG de texto generadas con la **fuente de títulos del juego** (blanco con borde azul, como el "PC Settings" actual) | PENDIENTE (provisional: arte de "PC Settings" y secciones con la fuente de subtítulos con borde azul; falta C1) |
| P3 | Los títulos de sección se **animan** al cambiar de sección (carrusel L1/R1) | HECHO |
| P4 | Al abrir: el fondo hace **fade-in**; la banda amarilla entra **desde la izquierda**, suave pero rápida; el título **cae desde arriba**, suave y rápido | HECHO |
| P5 | Fondo = **captura del juego a resolución x1** (sea cual sea la escala interna) con **desenfoque ligero** | HECHO |
| P6 | Barra de scroll a la derecha, **azul suave** | HECHO |
| P7 | L1, R1, Help △ y Volver □ son **botones de interfaz** según el mando: PS4, Xbox, PC (teclado), GameCube… | HECHO |
| P8 | **Cuadrado = volver**, como en otros menús | HECHO (y ○/Esc también cierran) |
| P9 | El mismo menú sirve al abrirlo desde la pausa (Opciones) y desde el **hexágono** del menú Opciones | HECHO (probado desde la pausa y desde el hexágono navegando por los menús) |
| P10 | Diseño ajustado a **16:9** y a **4:3** (4:3 según la segunda maqueta, con menos detalles y el texto ocupando toda la pantalla) | HECHO |
| P11 | **Triángulo de información** (Help △): solo en **debugHeroes**, nunca en SonicHeroes; marcador de sitio para un trabajo futuro (información de la opción + gif/vídeo pequeño). En 4:3 también está | HECHO |
| P12 | El **rectángulo rojo** de las secciones lo genero yo, con el color de la maqueta | HECHO |
| P13 | **title_card** normalizado: recortado lo transparente sobrante | HECHO |
| P14 | Plan + diario en este MD, marcando HECHO / PENDIENTE; preguntas al final | HECHO (se mantiene) |
| P16 | La **s final de "PC Settings"** sale algo más oscura y con un borde que choca con el azul del resto: hay que corregirla en todos los PNG (custom, pak) y en el generador (`GameTitle`). Todas las letras con una sola paleta | HECHO |
| P15 | Restricciones del proyecto: nada del disco empaquetado (todo lo del juego se genera en tiempo de ejecución desde el disco del jugador); probar en `build\testdist`; no tocar `dist` con el juego abierto; sin atribución en commits | se aplica siempre |

## 2. Diseño (medidas)

Coordenadas en una base de **1920x1080** para 16:9 y **1440x1080** para 4:3, escaladas a la ventana
(o a la zona 4:3 centrada si el juego está en 4:3). Medidas sacadas de las maquetas (escala 1.347
desde la de 16:9 y 1.25 desde la de 4:3); se pueden ajustar comparando capturas con la maqueta.

### Capas (de abajo arriba)
1. Captura del juego, x1, desenfocada (P5). Sin captura (por ejemplo si falla la lectura):
   `options_background.jpg`.
2. `background_standard.png` (16:9) o `background_standard_4_3.png` (4:3): velo oscuro
   semitransparente (alfa unos 210) con el logo HEROES RECOMPILED y las líneas de barrido ya
   incluidas. `scanlines*.png` se usan solo si hace falta acercarse más a la maqueta.
3. Banda amarilla `title_card.png` (965x113 tras el recorte): en la base 16:9 va en (0, 88); en 4:3
   va en (0, 87) a lo ancho de unos 890.
4. Título "PC Settings" (P2): base 16:9 unos x 238..656, y 105..172 (unos 67 de alto), con sombra
   marrón oscura desplazada abajo a la derecha, como en la maqueta.
5. Fila de secciones: L1 a la izquierda (x unos 279..367, y 257..321) y R1 a la derecha
   (x 1566..1674). La pestaña central es roja #BA3838, de x 692..1252 y y 251..307. Las laterales son
   más oscuras, #7E1919, de x 484..901 y 1043..1460, y 282..331, y quedan detrás de la central. Sus
   textos están atenuados y recortados por la central.
6. Filas de opciones: el nombre a la izquierda desde x unos 367, en la fuente de subtítulos (P1).
   - Valor a la derecha:
     - Elección: flechas ◁ ▷ en x unos 1013 y 1451, con el valor centrado en unos 1242.
     - Deslizador: de x 993 a 1494, con la parte llena gruesa, una muesca de asa y el resto en línea fina.
   - Separación de filas grande, de 110 a 135 en la base. Se ven unas 5 filas y el resto va con scroll.
7. Barra de scroll (P6), entre x 1525 y 1586 y entre y 392 y 924:
   - Pista azul oscura (12,25,116), semitransparente.
   - Pulgar azul suave (55,73,204).
   - Bordes redondeados.
   - Movimiento suave.
8. Abajo a la derecha:
   - "Help" con el icono △ en unos (1646..1875, 897..965), **solo en debugHeroes** (P11).
   - "Volver" con el icono □ en unos (1646..1875, 991..1045).
   - En 4:3 la caja de volver va en unos (1145..1392, 955..1059).
9. Fila seleccionada: la maqueta no la marca. Se pone una barra azul clara translúcida que late
   suave, como el resaltado de la pausa del juego, y las flechas del valor se iluminan (pendiente de
   confirmar con el usuario).

### Animaciones
- **Abrir** (P4):
  - Fondo de 0 a 1 en unos 200 ms.
  - Banda desde x = -ancho hasta 0 en unos 280 ms, ease-out cúbico, desde t = 0.
  - Título cayendo desde unos -120 px con ease-out en unos 300 ms, desde t de 100 a 120 ms.
  - Pestañas y filas con fundido en unos 200 ms desde t de 150 ms.
- **Cerrar**: fundido de salida rápido (unos 150 ms).
- **Cambio de sección** (P3): el carrusel se desliza en unos 220 ms con ease-out. La pestaña que
  llega al centro crece y se aclara, la que sale se encoge y se oscurece, y los textos se mueven con
  ellas.
- **Cambio de fila**: la barra de selección y el scroll se mueven suaves (lerp de unos 80 ms).

### Fuentes
- **Fuente de subtítulos** (P1): son las hojas `font/a_euascii_0..2.png` del disco (256x256, filas
  de 26 px, puntos rojos donde empieza cada glifo, cp1252 de 0x20 a 0xFF). `hd_font.cpp` ya las lee y
  calcula las cajas (`Boxes`), que se reutilizan.
  - Con "Fuente HD" activa se usa su versión 4x redibujada.
  - Si no, el original suavizado a 4x con `upscale_ui_4x`.
  - Cada letra se dibuja blanca con una sombra oscura desplazada, como los subtítulos del juego.
  - Hace falta medir y partir líneas para los textos largos.
- **Fuente de títulos** (P2): las palabras ya dibujadas en `advertise/<lang>/adv_*.one`, blanco con
  borde azul. `options_hex.cpp` ya hace así "PC Settings" (`GameTitle`, `Cut`, ayudantes de disco
  en un espacio de nombres compartido).
  - Se monta un abecedario con las letras de todas las palabras de los 5 idiomas.
  - Las letras que falten se sintetizan a partir de otras parecidas (como en la pausa: O y p salen
    de o).
  - Las palabras se generan en tiempo de ejecución y se guardan en `custom\menu_text\` como PNG
    editables. Si el jugador edita uno, se usa el suyo.

Palabras que hacen falta:

| es | en | de | fr | it |
|----|----|----|----|----|
| Opciones PC | PC Settings | PC-Einstellungen | Options PC | Opzioni PC |
| Pantalla | Display | Anzeige | Affichage | Schermo |
| Gráficos | Graphics | Grafik | Graphismes | Grafica |
| Interfaz / HUD | Interface / HUD | Oberfläche / HUD | Interface / HUD | Interfaccia / HUD |
| Sonido | Sound | Ton | Son | Audio |
| Idioma | Language | Sprache | Langue | Lingua |
| Nitpicks | Nitpicks | Nitpicks | Nitpicks | Nitpicks |
| Mods | Mods | Mods | Mods | Mods |

Las traducciones exactas salen de `pc_menu_text.inc`; esta tabla es orientativa.

### Botones (P7, P8)
- Los iconos siguen el último dispositivo usado y el ajuste `button_style`. La correspondencia es
  posicional (aurora pad.cpp: sur = A, oeste = B, este = X, norte = Y).

| Mando | Sección izquierda / derecha | Help (norte) | Volver (oeste, el B de GameCube) |
|-------|-----------------------------|--------------|----------------------------------|
| PS | L1 / R1 | △ | □ |
| Xbox | LB / RB | Y | X |
| GameCube | L / R | Y | B |
| Teclado | Q / E | (la tecla que dé ese botón en aurora) | Esc |

- Se dibujan con primitivas de ImGui: contorno blanco, como en la maqueta (botón de hombro como
  rectángulo redondeado con su texto, botones de cara como círculo con el símbolo).

### 4:3 (P10)
- Se usa con aspecto `Standard4x3`, o si la ventana mide menos de 1.5 de ancho por alto. Base
  1440x1080 centrada.
- Lleva `background_standard_4_3.png`, la banda más corta y las filas a todo el ancho. La barra de
  scroll va pegada al borde derecho.
- Help (solo en debugHeroes) y Volver van abajo a la derecha.

### Triángulo de información (P11, para un trabajo futuro)
- Solo en debugHeroes. `pc_menu.cpp` está en la biblioteca común, así que la marca se pone en tiempo
  de ejecución desde `debug_tools.cpp` (por ejemplo `aurora_pcmenu_set_debug(true)`), no con
  `SH_DEBUG_TOOLS`.
- Con △ se abre un panel con la descripción de la opción (las que ya existen en `pc_menu_text.inc`)
  y un hueco para un gif o vídeo pequeño. Las imágenes de vista previa de
  `custom\options_screenshots\` pueden servir.
- En SonicHeroes no aparecen ni el panel ni el botón Help.

## 3. Arquitectura
- `pc_menu.cpp` (biblioteca aurora) sigue dibujando con la lista de dibujo de primer plano de
  ImGui. Las texturas se suben con `aurora_imgui_add_texture`.
- El runtime (`sh`) carga y genera las imágenes y se las da a aurora con una API C.
  - Orden de búsqueda por nombre: `custom\menu_assets\` → pak (`menu/…`) → generado.
  - La fuente de subtítulos llega como un atlas RGBA más las cajas de cada glifo.
  - Las palabras de títulos llegan como PNG en RGBA por idioma.
- Captura x1: al abrir el menú se lee el último fotograma y se reduce a 480 líneas (480 de alto y el
  ancho que dé el aspecto). Se desenfoca en la CPU (gaussiano de sigma unos 1.2 px a x1), se sube
  como textura y se dibuja a pantalla completa con filtro lineal.
  - Deseable: que la captura no incluya el recuadro de pausa. Se puede saltar un fotograma de
    dibujos 2D antes de capturar.
- No se pierde nada de lo que hace el menú actual:
  - todas las opciones y la pestaña Mods;
  - el texto de estado (`aurora_pcmenu_set_status`);
  - los avisos de reinicio;
  - los ganchos de prueba (`SH_PCMENU`, `SH_PCMENU_CLOSE`, `SH_SETAT`);
  - los sonidos y el bloqueo de la entrada del juego.
  Solo cambia el aspecto.

## 4. Fases

| Fase | Trabajo | Estado |
|------|---------|--------|
| A0 | Recortar title_card (de 1920x1080 a 965x113, en (0, 88) de la base); copiar los recursos a `assets\pak\menu\` | HECHO |
| A1 | Fuente de títulos: inventario de letras de `advertise/*/adv_*.one` en los 5 idiomas, prototipo Python de todas las palabras de la tabla y revisión visual | HECHO |
| A2 | Paso a C++ del generador de palabras (`runtime/src/menu_title_font.cpp`) + PNG en `custom\menu_text\` | HECHO (falta añadirlo a CMake e integrarlo en C1) |
| B1 | API de imágenes runtime→aurora, carga de `menu_assets` y pak, pestaña roja generada | HECHO (`runtime/src/menu_assets.cpp`, `AuroraMenuAssets` en `pc_menu.hpp`) |
| B2 | Atlas de la fuente de subtítulos + medir y partir texto en `pc_menu.cpp` | HECHO |
| B3 | Disposición 16:9: capas, banda, título, pestañas, filas, deslizadores, scroll, botones | HECHO |
| B4 | Animaciones de abrir, cerrar, cambio de sección y cambio de fila | HECHO |
| B5 | Captura x1 desenfocada de fondo (sin el recuadro de pausa si se puede) | HECHO (sin recuadro de pausa ni HUD) |
| B6 | Disposición 4:3 | HECHO |
| B7 | Triángulo de información solo en debugHeroes (panel de marcador de sitio) | HECHO |
| C1 | Integrar A2 en B (los títulos reales en lugar del provisional) | HECHO |
| C2 | Probar en testdist: es/en, 16:9 y 4:3, pausa y hexágono, mando y teclado; capturas al lado de la maqueta | PARCIAL (B: es/en, 16:9 y 4:3, pausa, debugHeroes y SonicHeroes, mando simulado; hexágono navegando probado el 2026-11-29; falta el teclado y el mando reales) |
| C3 | Commit, push, desplegar en dist, PENDIENTES.md e INFORME.md | PENDIENTE |

## 5. Diario (problemas y soluciones)

- A0: title_card.png venía en un lienzo de 1920x1080 con la banda en (0,88)-(965,201). Se recortó a
  965x113. El original se guardó como `custom\menu_assets\title_card_original_1920x1080.png` y la
  versión recortada se copió a `assets\pak\menu\title_card.png`.
- A1: fuentes de letras → 16 palabras de título por idioma (E F G I S: adv_option 004/037/040/043/046,
  adv_audio, adv_mainmenu 033/075, adv_challenge, adv_2p 004..022), 80 texturas. Todas con la misma
  fuente (mayúsculas 22 filas, x 16). `option_055` (Anti Flicker) es condensada y se descarta. J y K no
  sirven (kana / hangul).
- A1: colores distintos según la palabra → el borde de "Datos" (option_043 F/G/I/S) es azul 222 y el
  de las palabras 2P inglesas 246, frente al 255 del resto. Cada textura se pasa a la paleta de
  "Audio Setting" (E): se reescala azul − rojo por 255/azul propio y se toma el color más cercano de
  esa paleta.
- A1: al recortar una letra de su palabra, la vecina le "come" el borde → el borde que falta se
  rehace con un perfil de color por distancia sacado de la palabra de referencia; al juntar, los
  bordes se unen por cobertura (sin doble borde oscuro) y el relleno va encima.
- A1: espaciado → márgenes izquierdo / derecho por letra ajustados a los huecos de todas las parejas
  del juego (décimas de píxel, con avance fraccionario); espacio = 11,4 px.
- A1: letras que faltan, sintetizadas: `y` (u + cola de la g), `/` (barra inclinada del grosor de la
  l, borde por perfil) y acentos (letra + marca de otra: ä/ö/ü y Ä/Ö desde los puntos de Ü; à ì ò ù
  desde è; í ó ú Á Ó Ú desde é/á/ó...). Sin circunflejo ni tilde en el disco: â ê ñ... salen sin marca.
- A1: todas las filas iguales (baseline en la misma fila) para que las palabras se alineen; recorte
  solo a izquierda y derecha. Hoja de prueba: `scratchpad\tf\contact_words.png`.
- A2: `menu_title_font.cpp` da el mismo resultado que el prototipo píxel a píxel (41 palabras
  comparadas con un arnés compilado aparte, sin tocar la build). El abecedario tarda ~0,3 s la primera
  vez y queda en memoria; cada palabra se guarda en `custom\menu_text\<idioma>_<id>.png`.
- P16: la s final de "PC Settings" sale de "Datos" (borde 222) → corregida en los 9 PNG (custom de
  dist y testdist, pak, build\main\bin; normal, _hd y _old), con copia `*_backup_sfix.png` al lado.
  Generador: parche `scratchpad\tf\options_hex_sfix.patch` (sin aplicar): `GameTitle` pasa cada
  textura por `TitleNormalize`, y el recorte antiguo se sigue reconociendo como no editado.
- A2: "Display" se leía "Displau" (la y = u + cola de la g apenas se veía: en esta fuente la g baja
  solo 2 filas) → la y es ahora la g con el ojo abierto arriba: palos de la u hasta el fondo del
  hueco de la g y, debajo, el fondo del ojo, el palo y el gancho de la g. Los PNG llevan versión del
  generador (`<idioma>_<id>_v2.png`, `kGenVersion`): los antiguos se ignoran solos (no se borran).
  "Otros / Other / Sonstiges / Autres / Altro" (`sec_other`) comprobados en la hoja.
- B1: API → `AuroraMenuAssets` (pc_menu.hpp, copia de la estructura en `menu_assets.cpp`):
  `image(nombre)`, `word(idioma, id, texto)` y `font(hd)`. El runtime guarda todo en caché y un hilo
  lo precarga al arrancar. pc_menu lo pide en hilos aparte y sube la textura cuando llega, así que
  no hay tirones al abrir. Ids de palabras: `title`, `sec_display`, `sec_graphics`, `sec_ui`,
  `sec_sound`, `sec_language`, `sec_nitpicks`, `sec_mods`.
- C1 (pendiente, una línea): en `menu_assets.cpp`, `MenuWord()` llama ahora a
  `MenuTitleWordProvisional`. Hay que cambiarla por `MenuTitleWordCached(lang, id, utf8, rgba, w, h)`
  y añadir `menu_title_font.cpp` a CMake. pc_menu escala cada palabra por la altura de la imagen, así
  que todas las palabras deben tener la misma altura de línea (ya es así en A2).
- B2: las cajas de las hojas de subtítulos son más anchas que la letra → texto muy espaciado ("A s p
  e c t o"). Se recortan a la tinta más 1 px por lado (unos 2 px entre letras, como en el juego) y el
  espacio queda en 7 px. Atlas 4x (1024x3072) y 2x; se usa el 2x hasta unos 2,4 px de pantalla por
  píxel de fuente, para que no tiemble al reducir.
- B5: la lectura sigue el ciclo pedir, esperar y sacar (`aurora_request/take_framebuffer_readback`,
  4 fotogramas después de abrir). La imagen se reduce a 480 líneas y lleva un gaussiano de sigma 2 en
  un hilo. Se sube a una sola textura que se reescribe en cada apertura (`aurora_imgui_update_texture`,
  nueva), porque antes cada `add_texture` era una textura que no se liberaba nunca.
- B5: el recuadro de pausa salía en la captura → gxcore tiene `g_hide_ui_2d`. El runtime lo activa
  mientras el menú está abierto y se está en un nivel, y se descartan los dibujos `ui_2d` (pausa,
  HUD). En el hexágono no se activa: allí todo es 2D. Al empezar a cerrar vuelve a dibujarse.
- P8: cerrar con □ (oeste, el B de GameCube) dejaba ese botón pulsado para el juego, y la pausa
  también se habría cerrado → `PADBlockInput(false)` espera a que se suelten las teclas de cerrar.
  Probado: tras cerrar, la pausa sigue abierta.
- Pruebas: `SH_PCMENU_KEYS="t:TECLA;..."` usa el reloj de SH_BURST y pulsa L1 R1 U D L R A X Y B, kQ
  kE kEsc kI kUp kDown kLeft kRight kEnter, u OPEN (abre como el hexágono).
- Ojo: `SH_SETAT aspect=` no cambia `g_menu_aspect`. Para probar el 4:3 hay que poner `aspect = 4:3`
  en el ini o cambiarlo desde el propio menú.

## 6. Preguntas para el final
- La maqueta no marca la fila seleccionada. Por defecto va una barra azul clara translúcida que late.
  ¿Vale?
- ¿El título se traduce ("Opciones PC" en español) o queda siempre "PC Settings"? Por defecto se
  traduce.
- ¿Se muestra el valor numérico en los deslizadores (por ejemplo "75 %")? La maqueta no lo pone.
- C2: entrada desde el hexágono probada navegando (título → partida → Menú principal → Opciones → hexágono PC → A). El menú abre con el fondo desenfocado de la pantalla de Opciones. Problema aparente: los colores del fondo se veían cambiados. Causa: la hoja de contactos de prueba leía el volcado en BGR. Solución: comprobado con crop.py; el fondo era correcto.

## 7. Ronda 2 de cambios del usuario (2026-11-29) — HECHO
- L1/R1 y los botones de Ayuda y Volver son imágenes PNG propias según el mando: PS (L1 R1 △ □), Xbox (LB RB Y X), GameCube (L R Y B) y teclado (Q E I Esc). Están en `assets/pak/menu/buttons/btn_*.png`, generadas con `scratchpad/mkbtn.py`, y se pueden cambiar en `custom/menu_assets/buttons/`. Mientras no cargan se ve el icono dibujado.
- Flecha de volver rehecha: más pequeña, más gruesa, con la punta rellena y la cola redonda. La flecha y el botón van dentro de una píldora translúcida (Ayuda también, solo en debugHeroes); en 4:3 van una al lado de otra.
- Fila seleccionada: sin borde y más transparente. El nombre y el valor llevan contorno amarillo (`text_ol`).
- El título se traduce según el idioma (ya lo hacía). Sin números en los deslizadores (no había).
- La sección "Nitpicks" pasa a llamarse Otros / Other / Sonstiges / Autres / Altro (id `sec_other`).
- La `y` de "Display" se leía como "Displau". Problema: la g y la p del disco solo bajan 2 filas, así que la u con cola parecía una u. Solución: nueva `y` hecha con los palos de la u más el lazo y la cola de la g (`MakeY`). Caché de palabras versionada (`<lang>_<id>_v2.png`) para que los PNG viejos no tapen los nuevos.

## 8. Ronda 3 (2026-11-29) — HECHO
- Sonidos: el menú pide los sonidos (mover 0xE007, aceptar 0xE008, volver 0xE009) con `aurora_pcmenu_take_sounds`. Los toca el propio juego desde la pausa (`wrap_fn_80019BFC`) o desde la pantalla de Opciones (`hle_fn_1_BF80`). Problema: `Sound()` usa r3..r6. Solución: en la pausa se repone r3 (self) después.
  - De dónde salen los ID: 0xE009 aparece 24 veces en el código del juego junto a E007 y E008. Se toma como cancelar; sin oírlo (las pruebas van sin sonido).
- Letra de las opciones más pequeña (1.9 → 1.65); los títulos no cambian.
- Deslizadores con el valor en % a la derecha (el deslizador se acorta 120 para dejarle sitio).
- Barra de scroll de la derecha cuadrada y plana: sin redondeo, sin sombra y sin brillo.
