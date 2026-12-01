# Geometrías que saltan a >60 fps (interpolación) — investigación

Mapa del código (lib/GXRuntime/backends/aurora/aurora_interp.cpp, líneas aproximadas a 2026-12-01):
- Emparejado `pair_frames` ~286-343: clave `draw_key` ~131-144 = vertex_count, nº de índices, texturas
  (dirección, formato, máscara). No usa bytes de vértice. Entre draws de igual clave elige por distancia de
  traslación (solo columna de traslación de posnormalmatrix), greedy en orden de draw; corta al hallar
  d<=1e-4 o tras 96 candidatos.
- Cámara `estimate_camera` ~240-284 (voto D=C·P⁻¹, mín 3 votos; `SH_INTERP_NOCAM`).
- Sin pareja: `mprev` ~347-389 (adopta matrices de otro draw con mismas matrices); si no, `blend_static`
  ~511-525 (solo se mueve con la cámara).
- `jumped()` ~158-182: traslación >200 (`SH_INTERP_SNAP`) y >25 %, o rotación >90° en una fila, o cambio de
  proyección → draw sin pareja. Snap de frame entero si >8 saltos y mayoría, o hueco >50 ms.
- Se interpola: posnormalmatrix, proyección, texmatrices, matrices de skin, luces. NO vértices: partículas,
  estelas, Im3D, agua, morph y skin por CPU se dibujan con los vértices del frame más reciente (F6 pendiente
  en PLAN_ALTOS_FPS.md).
- `merge_run` ~555-582 (fusión tras emparejar), `draw_first` ~586-657, `draw_again` ~661-712 (skips por
  bind-group/buffer), `pump` ~890-960, cadencia ~720-749.

Depuración: `SH_INTERP_LOG` (interp.log cada 120 frames: paired %, jumps, split, adopted, static, cam, snaps,
cut, skip), `SH_INTERP_DBG` (frames 600-605), `SH_INTERP_NO_MERGE`, `SH_INTERP_CADENCE=0`, `SH_INTERP=120`.
`SH_BURST` captura cada present (también sub-frames interpolados); índice = nº de present.
tools/burst2png.py, tools/burst_diff.py. debugHeroes: `--team/--stage`, `SH_DBG_TEAM`, `SH_DBG_STAGE`,
`SH_DBG_HIDE_UI`, `SH_DBG_EXIT_FRAMES`.

Hipótesis a comprobar en primera persona (no asumir):
1. Emparejado por traslación sola cruza copias de la misma malla con rotaciones distintas.
2. Tope de 96 candidatos con muchas copias iguales (anillos, hierba, piezas de escenario).
3. `jumped()` trata giros rápidos (>90°/frame) como corte → pop.
4. Geometría generada por CPU sin interpolar (va a 60 sobre imagen a 120+).
5. Skips en `draw_again` (falta de buffer) → sub-frame con draws de menos.
Docs con casos abiertos: PENDIENTES.md ~70 (Mystic Mansion / Hang Castle, tapas desplazadas), #61 (giro de
cámara, residuales), PLAN_ALTOS_FPS.md ~108-114, 150, 167.

Resultado (2026-12-01): hipótesis 1 y 2 confirmadas en la práctica como "piezas de un objeto emparejadas con copias
distintas" (más el emparejado voraz en orden). Arreglado: 2 pasadas + consenso por objeto (`mfix`) + huérfanas unidas a
su objeto. Herramienta: `SH_INTERP_JLOG=1` → interp_jumps.log (crack / mispair / still % de emparejados quietos con la
cámara). 14 fases: 0 grietas. Hipótesis 3 (giros >90°) y 5 (skips): sin casos en el barrido (jumps casi 0, full 0).
Hipótesis 4 (vértices por CPU a 60): sin cambio; no es un salto, es animación a 60. Pendiente: medir "still" bajo
(Bingo Highway 6-25 % al correr: esos draws se mueven de verdad; refinar cámara no lo cambiaba).
