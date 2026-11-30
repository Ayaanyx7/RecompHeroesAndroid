# Plan: más de 60 FPS sin romper físicas

Estado: ESTUDIO (2026-11-29, sin tocar código). Pedido usuario: render a 120/144/240 Hz con el juego intacto.
Leyenda: PENDIENTE / EN CURSO / HECHO.

## 1. Regla de oro

La lógica sigue a 60 Hz exactos: retrace VI `kRetraceTicks = kTimebaseHz / 60` (`devices.cpp:82`), un Exec por frame.
El juego va ligado al frame. Ejemplos:
- anillos `angX += 0x40` por frame (INFORME 9);
- física, cámara, animación y timers igual.

Nada de dt variable ni VI más rápido: eso acelera el juego.
Solo cambia lo que se **dibuja entre dos frames lógicos**.

## 2. Cómo funciona hoy (hallazgos)

| Pieza | Dónde | Qué hace |
|---|---|---|
| Hilo juego (fibras) | `runtime/` | Escribe bytes FIFO. Como mucho 1 frame por delante (`aurora_gx_thread.cpp`). |
| Hilo render | `backends/aurora/aurora_gx_thread.cpp` | Parsea FIFO (frontend retail) y pasa los paquetes a `GxCoreSink`. |
| Plan por draw | `gxcore.cpp` → `DrawPlan` (`shader.hpp:426`) | Vértices **en espacio objeto**, más uniforms `VertexShaderConstants`. |
| Envío | `gfx/gxcore_draw.cpp:753` `submit_draw_plan` | Crea `DrawData`: rangos de vértices, índices y uniform, bind group de texturas y pipeline. Reutiliza uniform si es igual al anterior. |
| Fin de frame | `aurora_graphics.cpp` `aurora_backend_present_impl` | `flush_frame` + `aurora_end_frame`, **1 present por GXCopyDisp**. |
| Etiquetas | XF 0x104F (`devices.cpp:870` `GxTagPlayer`) | Canal ya usado para marcar draws del jugador. Sirve para meter IDs. |

`VertexShaderConstants` contiene:
- `posnormalmatrix[6]`: modelview y normal;
- `projection`;
- `texmatrices[24]`;
- `transformmatrices[64]`: matrices indexadas por vértice (skin con PNMTXIDX);
- luces y materiales.

**Clave: la transformación se hace en GPU.** Interpolar consiste en cambiar uniforms, sin tocar vértices.
Excepción: geometría que genera la CPU (partículas, estelas, Im3D).

Volumen: ~2200 draws/frame en gameplay. Con uber: ~22900 (INFORME).
El coste por subframe tiene que ser casi cero en CPU.

## 3. Opciones evaluadas

| Opción | Qué es | Veredicto |
|---|---|---|
| A. Subir VI / dt variable | Lógica a 120 Hz | **Descartada.** Rompe físicas y velocidad del juego (frame-locked). |
| B. Re-ejecutar Disp por subframe | Exec a 60 Hz, Disp de cada tarea a N Hz con estado interpolado en memoria guest | **Descartada como base.** Habría que interpolar cada tipo de objeto. Disp tiene efectos secundarios (animación, partículas, contadores). Frágil, objeto a objeto. |
| C. Interpolar en el render (estilo RT64 / Zelda64Recomp) | Guardar draws de frames N-1 y N, emparejarlos e interpolar matrices. Presentar a Hz de monitor. | **ELEGIDA.** Genérica, no toca la lógica, y encaja con el pipeline actual (uniforms en GPU, `DrawData` por frame). |

Por qué A no (pregunta usuario): la lógica suma cantidades fijas por frame.
- Velocidad, gravedad, aceleraciones, rozamiento (`v *= k`), timers en frames, ángulos, contadores de animación, RNG.
- Hay miles de constantes repartidas por el DOL y ~40 REL.
- A 120 Hz habría que encontrar y reescalar cada una a mano: `k → √k`, aceleraciones /4 en posición, contadores impares.
- Aun así cambia la integración (Euler a otro paso):
  - saltos a otra altura;
  - colisiones distintas (atravesar o no);
  - rutas y trucos de speedrun rotos.
- Ningún port serio lo hace: sm64 PC, Zelda64Recomp y RT64 interpolan.
- Única ventaja real de A: menos latencia de mando. Alternativa en C: leer el mando lo más tarde posible.

Coste de C:
- **+1 frame de latencia** (~16,7 ms): se muestra entre N-1 y N.
- GPU × (Hz/60).
- Riesgo de emparejar mal draws.

## 4. Diseño elegido

### 4.1 Grabación de frame (FrameRecord)
- Por frame lógico, lista ordenada de comandos:
  - draws: `DrawData`, copia CPU de constantes VS/PS, clave de emparejamiento, flags (`ui_2d`, `sub_pass`, `opt_role`);
  - EFB copies, clears y cambios de pase, en orden.
- Los buffers de vértices e índices de un frame deben vivir 2 frames lógicos más los subframes.
  - Hoy son por slot de frame: ampliar el anillo, o usar arena persistente por frame lógico.
- Texturas: los bind groups se reutilizan. Las texturas de EFB copy se regeneran en cada subframe en el mismo orden.

### 4.2 Interpolación en shader (clave del rendimiento)
- Cada draw guarda **matrices previas + actuales** en su uniform (VS uniform ~x2).
- Un uniform global por pase lleva `alpha`.
- El shader hace `lerp(prev, cur, alpha)` de:
  - modelview y matriz normal;
  - `transformmatrices` (skin);
  - texmatrices;
  - proyección.
- Ventaja: la lista de draws se codifica **una vez por frame lógico**. Cada subframe solo cambia `alpha`.
  - Se puede reutilizar como RenderBundle de WebGPU, o volver a ejecutar `render()` sin `push_uniform`.
- Lerp lineal de rotación: a 60 Hz el giro por frame es pequeño (10° → error ~0,4 %). Basta.
  - Si molesta: reortonormalizar en el shader.
- Draw sin pareja: prev = cur. Se dibuja estático con el estado nuevo.
- Draw que desaparece en N: no se dibuja. Política simple; sin fantasmas.
- `alpha = 1` debe dar **imagen idéntica bit a bit** al renderer actual. Es la prueba de regresión.
- Subir `GXCorePipelineConfigVersion` (layout VS cambia).

### 4.3 Emparejamiento (la parte difícil)

**Nivel 1, genérico sin parches.**
- Clave = hash de:
  - `PipelineKey`;
  - texturas (dirección/hash);
  - `vertex_count` / `index_count`;
  - hash de vértices crudos (espacio objeto, iguales entre frames en modelos rígidos).
- Más el ordinal entre draws con la misma clave.
- Grupos repetidos (cientos de anillos idénticos, objetos clonados): el ordinal cambia cuando cambia el culling.
  - Dentro del grupo, emparejar por **traslación más cercana** de la modelview.

**Nivel 2, etiquetas del juego** (si el nivel 1 empareja < ~98 % en F0).
- Hook en el render de atomics de RenderWare: escribe el ID (dirección del atomic / tarea) en un XF reservado (como 0x104F).
  - Buscar en `docs/re/funcs.txt`: AtomicRender, RpAtomic, `_rwDlRender`, `setHierarchyForSkinAtomic` 800BD058.
- Clave estable aunque cambien orden, culling o LOD.

**Snap (no interpolar).**
- Por draw: salto de traslación o rotación por encima de un umbral (teletransporte, respawn).
- Por frame: corte de cámara (la mayoría de draws saltan a la vez, o hook a la cámara RW del juego). También cargas y cambios de escena.
- Frame idéntico al anterior (pausa, el juego no dibujó, `RequestEarlyRetrace`): mantener sin interpolar.

### 4.4 Geometría que genera la CPU
- Partículas, estelas, Im3D, agua, sombras y morph cambian vértices cada frame.
- Misma clave (sin hash de vértices) y mismo nº de vértices: lerp por vértice.
  - En CPU al grabar, o con un segundo buffer y lerp en shader.
- Si no: frame nuevo sin interpolar. Fase propia (F6). Se ve aceptable sin ello.

### 4.5 2D / HUD
- `ui_2d`: sin interpolar por defecto (frame más reciente). Contadores y texto no lo necesitan.
- Opcional: lerp de matrices ortho para transiciones deslizantes de menús.
- Subtítulos, hexágono PC y pausa PC (roles especiales): siempre del frame nuevo.

### 4.6 Ritmo (pacing)
- Hoy: 1 present por GXCopyDisp. Nuevo: el hilo render presenta a su ritmo (vsync a Hz de monitor, o límite 120/144/165/240).
- Cada frame lógico se sella con **tiempo VI emulado** (n/60 exacto). El reloj real mete jitter.
- Tiempo mostrado `t = ahora - 1/60`; `alpha = (t - T[n-1]) / (T[n] - T[n-1])`, recortado a 0..1.
- El juego no espera al render: sigue a 60 por VI. Ya está desacoplado (hilo gx; juego ≤1 frame por delante).
  - Revisar que ese límite no frene al juego si se presenta más.
- GPU que no llega: bajar subframes (presentar menos) sin tocar la lógica.
- VRR (G-Sync/FreeSync) recomendado a 144 Hz. Sin VRR, 120/240 dan cadencia uniforme.

### 4.7 Casos especiales
| Caso | Política |
|---|---|
| FMV (`g_movie_draw_count`) | Sin interpolar |
| Pausa / menú PC abierto | Frame congelado (frame idéntico → mantener) |
| Carga | Mantener |
| Cinemáticas in-engine | Interpolan, más snap por corte de cámara |
| Selección de equipo / menús 3D | Interpolan (personajes) |
| 2P pantalla partida | La clave incluye viewport (2 cámaras) |
| Captura de fondo del menú PC (readback) | Usar el frame con alpha=1 |
| Objetos que el juego anima cada 2 frames | Se ve igual que el original (pausa y salto); aceptable |

## 5. Fases

- [ ] **F0 Instrumentación (debugHeroes).** PENDIENTE
  - Log por frame en Seaside Hill, Grand Metropolis, selección de equipo, cinemática y 2P:
    - % de draws emparejados con clave nivel 1;
    - draws con PNMTXIDX (¿skin en GPU o CPU?);
    - draws con vértices cambiantes;
    - EFB copies por frame;
    - tamaño de grupos repetidos.
  - Decide si hace falta el nivel 2.
- [ ] **F1 Grabar y repetir sin interpolar.** PENDIENTE
  - Presentar cada frame 2x volviendo a emitir la grabación.
  - Valida: buffers que sobreviven, EFB copies, pipelines/uber, ImGui y menú encima, captura del menú.
  - Medir CPU y GPU.
- [ ] **F2 Ritmo desacoplado.** PENDIENTE
  - Reloj de presentación propio, alpha, límite y VRR.
  - Verificar reloj HUD 2 s = 2 s (prueba existente), anillos y audio intactos.
- [ ] **F3 Interpolación de modelview y proyección en shader** (clave nivel 1) + snap. PENDIENTE
  - Captura de subframe al girar la cámara a 120 Hz.
  - Regresión: alpha=1 idéntico al actual.
- [ ] **F4 Skin (`transformmatrices`), texmatrices, luces.** PENDIENTE
- [ ] **F5 Etiquetas del juego en XF reservado** (solo si F0 lo pide). Antes, RE de callbacks de atomic. PENDIENTE
- [ ] **F6 Geometría de CPU:** lerp por vértice (partículas, estelas). PENDIENTE
- [ ] **F7 Casos especiales** (tabla 4.7). PENDIENTE
- [ ] **F8 Opción, rendimiento y Linux.** PENDIENTE
  - F1 > Gráficos > "Frecuencia de imagen": 60 (original, por defecto) / 120 / 144 / Monitor / Sin límite.
  - Traducciones.
  - Perf en PC flojo: 60 Hz sin coste extra.
  - Build y prueba Linux (regla siempre Windows + Linux).
  - INFORME y release.

## 6. Riesgos

| Riesgo | Mitigación |
|---|---|
| Emparejar mal → objetos que vuelan o se cruzan (muy visible) | Umbral de distancia → snap. Nivel 2 con IDs. Pareja más cercana en grupos repetidos. |
| Coste CPU de volver a emitir ~2200-22900 draws por subframe | Lerp en shader + alpha global: codificar 1 vez por frame lógico. |
| +1 frame de latencia | Opción apagada por defecto. Aviso en la descripción. |
| VS uniform x2 (memoria y ancho de banda) | Guardar prev solo en draws emparejados con cambio; resto prev=cur (flag). |
| Efectos con EFB copy (calor, blur, reflejos) | Regenerar en cada subframe en orden. Si cuesta, reutilizar la copia del frame nuevo. |
| Pipeline cache envenenada por cambio de layout | Subir `GXCorePipelineConfigVersion`. |
| Juego ≤1 frame por delante: el render más ocupado frena la lógica | Medir en F2. Separar «parsear» de «presentar subframes». |

## 7. Preguntas (para el final)
- ¿Latencia +16 ms aceptable, o se quiere también un modo extrapolación (sin latencia, con artefactos)?
- ¿Por defecto 60 (original) o «Monitor»?

## 8. Diario
- 2026-11-29: estudio del pipeline (FIFO → gxcore `DrawPlan` → `submit_draw_plan` → present por GXCopyDisp). Elegida interpolación en render con lerp en shader. Plan escrito. Sin código.
- 2026-11-30: IMPLEMENTACIÓN v1 (atajo de F1-F3 en CPU, sin cambio de shader). Compila en Windows (SonicHeroes + debugHeroes). SIN PROBAR aún.
  - `lib/GXRuntime/backends/aurora/aurora_interp.cpp` (nuevo, en CMakeLists de GXRuntime):
    - graba los DrawPlan y las EFB copies del frame;
    - empareja con el frame anterior (clave: texturas, nº de vértices/índices, 16 vértices muestreados; repetidos por traslación más cercana);
    - en cada subframe vuelve a enviar todo con constantes VS mezcladas (`blend`: modelview/normal, proyección, texmatrices con wrap, transformmatrices, luces).
    - snap: >200 unidades (`SH_INTERP_SNAP`), giro >90°, ortho↔persp; corte si la mitad salta; hueco >50 ms.
  - Hooks:
    - `aurora_graphics.cpp`: observers graban si `interp::active()`; present → `frame_complete()`; sin `aurora_begin_frame` en modo interp.
    - `aurora_gx_thread.cpp`: espera hasta `interp::deadline`, `interp::pump()` entre chunks.
    - `common.cpp`: `g_texHashHold` / `g_texHashFrame`, para no recalcular hashes de texeles en subframes.
  - Ajuste: `frame_rate` en el ini (60 por defecto = apagado); `SH_INTERP=120` env para pruebas; `SH_INTERP_LOG=1` → % emparejado cada 120 frames.
  - Siguiente:
    - probar en testdist: 60 debe quedar idéntico; 120 fluido; mirar `[interp]` log; anillos; cinemática; selección de equipo.
    - opción en menú PC (Gráficos) + traducciones.
    - build Linux.
- 2026-11-30 PRUEBA v1 (testdist, Seaside Hill, RTX 3070, Vulkan, vsync off, monitor 179 Hz):
  - Sin `SH_INTERP` (exe nuevo): 59 fps. El camino de 60 Hz queda intacto.
  - Con `SH_INTERP=120`: el juego cae a 25-40 fps. El hilo render tarda 27-36 ms por frame del juego:
    - parse+grabar ~7 ms;
    - subframes ~8 ms;
    - texnuevas 14-32 por frame (aún sin explicar).
  - Causa: un solo hilo parsea y además vuelve a enviar ~2200 draws por subframe (`submit_draw_plan` copia vértices, busca texturas y pipelines). El juego espera en los draw-sync de RenderWare mientras el hilo dibuja.
  - **v1 NO usable. Por defecto apagado (`frame_rate = 60`).**
  - Siguiente (v2):
    1. Replay a nivel de `FramePacket` (`common.cpp`): copiar en bloque verts/índices/uniforms del frame grabado a los mismos offsets del staging nuevo. Reutilizar las listas de comandos de los pases (`DrawData` con los mismos rangos). Parchear solo los VS uniforms de los draws mezclados. Sin volver a subir texturas.
    2. Dibujar subframes en trozos (~1 ms) entre chunks del FIFO, para que los draw-sync no esperen.
    3. Investigar texnuevas por frame en modo interp.
    4. Alternativa: lerp en shader (4.2), con la lista codificada una vez.
- 2026-11-30 v2 FUNCIONA (testdist, Seaside Hill, RTX 3070, Vulkan, 1440p):
  - Diseño v2 en `aurora_interp.cpp`:
    - los DrawPlans se **mueven** (sin copiar vértices; los vectores se devuelven al pool del sink);
    - 1.er present de cada frame del juego: `submit_draw_plan` normal, con captura de los `DrawData` (`gxcore_draw.cpp` `capture_*`);
    - resto de presents: `keep_geometry(mark)` (`common.cpp`: verts/índices/uniforms del 1.er present siguen en GPU, mismos offsets, sin copiar) + `capture_replay` (solo sube VS uniforms mezclados).
  - Reloj de presents continuo a `g_rate`. Alpha con periodo fijo 16,67 ms (VI). Salta subframe si no hay frame slot libre (`frame_slot_free`).
  - Clave de emparejamiento sin vértices (skin por CPU cambia vértices): 99,6-99,9 % emparejado.
  - Bug resuelto: con alpha=1 los replays reusaban el uniform ya mezclado del 1.er present (`first_blended`).
  - Medido: 120 → ~103 presents/s; 144 → ~130; 240 → ~200. Juego 57-59 fps en todos. Capturas sin artefactos (cámara girando con R).
  - Pendiente:
    - ticks perdidos (resync del reloj demasiado agresivo);
    - opción en menú;
    - probar cinemática, selección de equipo, menús, 2P;
    - Linux.
- 2026-11-30 v2 cierre de sesión:
  - Opción en menú PC: Pantalla > "Fotogramas por segundo": 60 (original) / 120 / 144 / 165 / 240. Traducida a 5 idiomas. Campo `frame_rate` añadido al final de `AuroraRecompMenu`.
  - Probado recuperar ticks atrasados: a 240 Hz el juego bajó a 48 fps. Revertido: el reloj se reinicia si llega tarde.
  - Medidas finales: 120 → ~103-108 presents/s; 240 → ~200. Juego 57-59 fps. 60 sin cambios.
  - Compila en Windows y Linux. Nada commiteado.
  - Pendiente:
    - temporizador de alta resolución (waitable timer) para clavar la frecuencia;
    - probar cinemática, selección de equipo, menús 2D, 2P y vsync=on;
    - posible trabajo en trozos del 1.er present (submit completo de ~5 ms bloquea los draw-sync).

## Optimización 2026-11-30 (testdist, RTX 3070, 1440p, stage03D, 2600 draws)

| Paso | Presents/s a 240 | Juego |
|---|---|---|
| Antes | 200-210 | 55-58 fps, tirones |
| Caché de texturas | 228-233 | 58-59 |
| Prioridad del juego | 231-239 | 59 |

- Interpolación solo dentro de fases (REL `stage*`, `ApplyFrameRate` en settings.cpp, llamada en cada link/unlink). Título, menús, selección de equipo y vídeos van a 60.
- Caché de texturas (gxcore_draw.cpp):
  - La clave ya no incluye el TLUT en formatos sin paleta. Dos draws de la misma CMPR con TLUT sobrante distinto se expulsaban cada frame (incluida una 512x512 de 10 mips).
  - Cada dirección guarda varias versiones: 4, o 24 si la textura ocupa 16 KB o menos. Así las animadas que rotan contenidos no se decodifican cada frame.
  - Fallos de caché: 6113 → 1204 en 10 s. `SH_TEX_MISS=a,b` los lista en tex_miss.txt.
- Prioridad del juego: los frames intermedios esperan mientras el juego espera al render (sync, frame en vuelo, vallas pendientes; `gx_game_blocked`). El tick se conserva. Además, con chunks en cola, primero se procesan y luego se pinta.
- Coste medido: primer present 3.1-3.6 ms, intermedio 1.25-1.6 ms. Se registra en interp.log con `SH_INTERP_LOG`.
- A 360 Hz: 280-300/s, pero la GPU se satura (skip slot) y el juego baja a 49-55. Tope recomendado: 240.

## Cámara y tirones (2026-11-30)
- Bajada a 60 al girar la cámara (stick, loops, cámaras guionizadas). `jumped()` usaba un umbral absoluto de 200 unidades en espacio de vista. Al girar, los objetos lejanos se mueven distancia × ángulo (cientos de unidades) → cada giro contaba como corte → sin interpolar. Ahora el salto también debe superar la mitad de la distancia (~29° de giro por frame). Prueba girando y corriendo: 0 cortes, 228-240/s.
- Tirones ~1/s a 240 (a 60, ninguno):
  - Un intermedio tomaba el último slot de frame. El present real esperaba a la GPU, las vallas del juego llegaban tarde y perdía un retrace.
  - Ahora: `FrameSlotCount` = 3. Intermedio solo si quedan ≥2 slots y ≥2 staging libres (staging sigue en 5 × 76 MB).
  - Si no hay slot, el tick se conserva y se reintenta en 0,3 ms.
  - Intermedios también esperan si hay vallas en cola o el juego espera present/sync (`gx_game_blocked`).
  - Resultado: 218-240/s. Quedan ~5 frames de juego lentos (30-34 ms) en 30 s, frente a decenas antes.
- Pruebas: `SH_AUTOSTICK` acepta stick C (campos 5-6). `interp.log` registra snaps, saltos y máximos de first/again.
- Pendiente: los tirones residuales ("parada 31 ms, todos los hilos dormidos" con vallas 10-13 ms).

## Menús en equipos lentos (2026-11-30, #65)
- Tirones al entrar en pantallas de menú: proceso de texturas nuevas en CPU. `SH_TEX_COST=1` escribe tex_cost.txt (decode / proc / upload por textura > 0,5 ms).
- `bleed_transparent` (hud_filter = bilinear) recorre solo el borde: misma salida, 2-5x más rápido.
- `HdFontAtlas` clasifica las celdas una vez (prueba + dibujo reutilizan) y limpia con fill_n.
- Pendiente: ritmo del vídeo de intro (frames de 8/25 ms alternos, juego ocioso 18 ms).

## Draws fusionados y herramientas (2026-11-30, #66/#67)
- Cuelgue al cambiar aspecto/resolución con interpolación: el resize vacía la caché de bind groups; las capturas repetían ids borrados. `bind_group_generation()` + `find_bind_group` seguro.
- `GxCoreSink` junta planes consecutivos con mismo estado (pipeline, constantes VS/PS, texturas, viewport, scissor). Clave: `cached_normal/tangent/binormal` solo se rellenan si el shader los lee. Historia 6443 → 522 draws, stage 2599 → 799. `SH_NO_MERGE=1` lo desactiva; `SH_MERGE_STATS=1` escribe qué cambia entre draws.
- `SH_PERF_AVG=1`: media por segundo de CPU del juego y del render en perf.log. `SH_PROF="inicio:segundos[:game]"`: muestreo de pila cada ms → prof.txt (funciones propio/inclusivo y líneas). El watchdog de cuelgues vuelca la pila de todos los hilos con código nuestro.

## Fusión de draws e interpolación (2026-11-30)
- Con interpolación activa (>60 FPS en niveles) los draws 3D no se fusionan: la fusión agrupa según igualdad de constantes, que cambia de frame a frame en modelos animados, y rompía el emparejado (grietas y parpadeos, #69).

## Cadencia fraccionaria 144/165 (2026-11-30, #70)
- Problema abierto del diario: la cadencia por FIFO (`cadence_k`) solo existía para múltiplos de 60 (120/180/240). A 144 y 165 Hz seguía el reloj (`g_lat_ms`, `at`), con jitter → pasos de posición desiguales (temblor que el usuario veía).
- Hecho en `aurora_interp.cpp`: cadencia **fraccionaria** para rate > 60 no múltiplo de 60 (`cadence_frac`). Se pacea igual que la entera (tick 0,8×sub_ms, la contrapresión de FIFO fija el ritmo), pero la mezcla avanza `60/rate` frames de juego por present (`g_fstep`); el present que cruza 1,0 muestra el frame entero (alpha 1) y arrastra el sobrante (`g_carry`) al frame siguiente, de modo que el paso de posición es constante entre fronteras de frame. Cada frame de juego recibe un número variable de presents (2–3 a 144).
  - `cadence_on()` = entera o fraccionaria; usada en `pump` (promover cuando `g_done`), en el paso del reloj (0,8×) y en `deadline`.
  - `SH_INTERP_CADENCE=0` vuelve al reloj para toda frecuencia (comparación).
  - `g_fstep`/`g_carry` se reinician en `set_active`; `promote` continúa desde `g_carry`.
- Compila Windows (SonicHeroes + debugHeroes) y Linux (WSL). Nada commiteado ni desplegado a dist.
- NO probado en ejecución: testdist estaba ocupado por otra instancia (PID 19788, no mía) y la regla prohíbe matar PID ajeno o compartir caché; no lancé instancia rival. La lógica de ritmo/retención de frecuencia es la misma ya validada de la cadencia entera (solo cambia el cálculo de alpha, aritmético). Pendiente prueba del usuario: 144 y 165 Hz deben moverse tan suaves como 120/240; medir presents/s (≈ rate) y fps del juego (57–60) con `SH_INTERP_LOG`.
- Hecho: se fusiona dentro de la interpolación (`merge_run` en aurora_interp.cpp), después de emparejar: draws consecutivos con mismo estado cuyas parejas del frame anterior también coinciden (o todos sin pareja). Las mezclas coinciden, sin grietas. 2344 -> ~511 draws en Ocean Palace. Atajos: el emparejado para en la primera pareja exacta (d = 0); si las dos parejas iban en el mismo grupo el frame anterior no se comparan sus constantes. SH_INTERP_NO_MERGE=1 la desactiva.
- Queda ~1.2 ms por frame de juego sobre la fusión vieja: registro y emparejado de cada pieza (2310 en vez de 640).
