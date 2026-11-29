# Ubershader GXCore (plan)

Objetivo: ningún draw se salta mientras su pipeline específico compila (hoy `bind_pipeline` falla y el
modelo "poppea"). Mientras no esté listo, el draw usa un **ubershader**: mismo resultado, la config TEV /
texgen / luces / fog / alpha test / indirectas se lee de un uniform por draw en vez de ir horneada.
Cuando el específico termina (paralelo, semilla), se usa el específico (más barato en GPU).

## Fuente de verdad
- `lib/GXRuntime/graphics/gxcore/src/gxcore_shader.cpp` `generate_wgsl(ShaderKey)` (978 líneas):
  `emit_tev_fragment` (260-476), `emit_fog` (207), `tev_regular`/`tev_compare` (137-200),
  `emit_light`/`emit_lighting_chan` (485-602), `alpha_cond` (90), vertex (texgens) en `generate_wgsl`.
- Claves: `ShaderKey`/`TevStageKey`/`TexGenKey`/`LightChanKey`/`PipelineKey` en
  `include/gxruntime/gxcore/shader.hpp`. Uniforms: `VertexShaderConstants`, `PixelShaderConstants`.
- El uber debe ser la traducción 1:1 de cada rama `if (key...)` del generador a una rama en tiempo de
  ejecución sobre el uniform (WGSL: datos de uniform buffer = control de flujo uniforme, así que
  `textureSample` dentro de `switch`/bucles sobre esos valores es válido).

## Diseño
1. `UberConfig` (uniform dinámico por draw, std140): ShaderKey empaquetado a u32 (etapas TEV 8 x ~10
   u32, texgens 8 x 2, litchan 4, indirectas, alpha test, fog, flags has_*). ~600 B/draw. Nuevo rango
   dinámico (como `pixelUniformRange`), grupo extra o ampliar el grupo PS.
2. Varyings fijas máximas: 8 texcoords (vec3/vec4), color0/1, normal/pos si luces por píxel no (luz por
   vértice como hoy). Layout de vértice ya es fijo (kVertexStrideBytes) — el uber declara todas las
   @location (normal, texmtxidx, binormal, tangent) y la config dice si usarlas (`has_vertex_*`).
3. Texturas: grupo de texturas con los 8 texmaps siempre (dummy 1x1 + sampler en los no usados).
   Muestreo por `switch (texmap)` sobre valor de uniform. Bind group "uber" propio por draw (cache por
   conjunto de handles), layout fijo `texture_bind_group_layout(0xFF)`.
4. Pipeline uber por estado fijo: (cull, depth test/func/update, blend enable/sub/src/dst, color/alpha
   update, msaa, formatos). `UberStateKey`. Pocos (decenas): semilla los genera de las filas GXCore
   existentes (deduplicar estado) y se compilan al arrancar ANTES que los específicos.
5. Flujo en `submit_draw_plan` / `pipeline_ref`: específico listo -> como hoy. Si no -> uber del estado
   listo -> DrawData con `uber = true`, rango UberConfig, bind group uber. Si tampoco -> saltar (hoy).
6. Validación: `SH_PIPE_FORCE_UBER=1` fuerza uber en todos los draws; capturas (SH_BURST) por fase con uber vs
   específico y diff de píxeles (`tools/burst2png.py` + script de diff). Debe ser ~0.
7. Coste: medir render ms con SH_PIPE_FORCE_UBER en selección de equipo (6440 draws) y gameplay.

## Notas del generador (leído 629-976: cabecera + vértice + fragmento no-TEV)
- Bind groups: 0 estático, 1 `vsc` (VertexShaderConstants; struct WGSL recortado si no hay luces/cached —
  el uber declara el struct COMPLETO: lights, materials, cached_*), 2 `psc` solo si TEV (si no, texturas
  en 2), texturas en 3 (TEV) con binding 2t/2t+1 por texmap t (o tex0/samp0 si <=1 texmap). Uber: siempre
  layout de 4 grupos, psc siempre, texturas 8 texmaps fijos.
- VertexIn: loc 0 rawpos, 1 posmtx u32, 2/3 rawcolor0/1, 4-7 rawtex0-3, 8 rawnormal, 9 texmtxidx u32,
  10 rawbinormal, 11 rawtangent (8-11 opcionales en el pipeline: el uber las declara todas; el pipeline
  uber debe listar los 12 atributos — el buffer ya tiene el layout fijo completo).
- VertexOut: color0 loc0, color1 loc1 si (tev || texgen Color1), uv_i vec3 en loc base+i. Uber: color1
  siempre, 8 uv fijos.
- Vértice: posmtx por vértice (transformmatrices[posidx..+2]) o posnormalmatrix[0..2]; clip.z = -clip.z.
  Colores: vc0 = rawcolor0 / rawcolor1 / 1.0 según has_color0/1; vc1 = rawcolor1 solo si ambos.
  Canal lit (channel_lit_path) -> calc_lighting_chnN(vc, viewpos, normal) (emit_lighting_chan); normal =
  normalize(posnormalmatrix[3..5] · (rawnormal | cached_normal)), o (0,0,1) si no lit. num_color_chans
  0 -> color0=0, <=1 -> color1=0. Texgens: fuente (Geom/Tex0-3 si uv_mask/normal/tangent/binormal/color0),
  AB11 -> z=1, Regular: matriz por vértice (texmtxidx byte i, si tex_mtx_idx_mask) o texmatrices[3i..];
  ST/STQ; q==0 -> uv.xy*0.5 clamp. Color0/Color1 -> (color.xy,1). Emboss: uv[src] + (ld·tn, ld·bn, 0).
- Fragmento no-TEV: prev = color0; textured -> textureSample(tex0, uv0 (/z si proyección)).
- TEV (leído 45-476): tablas kTevCInput[16]/kTevAInput[8]/kKselC/kKselA[32]/kTevOutput; regs prev=psc.colors[0],
  c0..c2=colors[1..3]; col0i/col1i = round(color*255). Por etapa: rastemp = (col0i|col1i|0).swizzle(ras_swap)
  si colorchan 0/1; texcoord = tevorders_texcoord (>= num_tex_gens -> 0); texunit = tevorders_texmap&7 si
  multi-texmap, si no 0 (el único texmap va en slot 0) -> en el uber usar SIEMPRE tevorders_texmap&7 con los
  8 texmaps en su slot real. textemp: si indirecta (ind!=0) tevcoord fijo-punto (fpuv = uv*tcdims*128, ind
  bt/fmt/bias/mid/sw/tw/addprev, indmtx, wrap) y sample en tevcoord/(tcdims*128); si enable && num_tex_gens>0
  && textured -> sample uv (/z si projection) ; si num_tex_gens==0 -> 0 ; si no -> 255. Swizzle tex_swap.
  konst = kKselC[ksel_kc], kKselA[ksel_ka]. tevin_a/b/c &255, d sin máscara. Combine: bias==3 -> tev_compare
  (op: 1 EQ; scale = modo R8/GR16/BGR24/RGB8|A8), si no tev_regular (bias 1 +128, 2 -128; op 1 resta; scale
  1 x2, 2 x4, 3 /2; lerp = (a<<8)+(b-a)*(c+(c>>7)), escala dentro + redondeo 127/128 (no en /2), >>8).
  Clamp 0..255 o -1024..1023. Destino cc_dest/ac_dest (resto del vec4 se conserva). Fin: prev.rgb/a =
  destino de la última etapa si != prev. Alpha test alpha_cond(comp0, ref.x) LOGIC alpha_cond(comp1, ref.y),
  discard. Fog tras alpha test (emit_fog: fsel, proj persp/orto, range adjust, tipos exp/expsq/backwards,
  mezcla entera con fogcolor). Indirectas: iindtex_j de ind_texcoord/ind_texmap/ind_scale (s,t shift).
- Luces (485-627): calc_lighting_chnJ(base_color, pos, normal): mat = vertex ? round(base*255) :
  materials[j+2]; lacc = enablelighting ? (ambsource vertex ? round(base*255) : materials[j]) : 255; mat.w /
  lacc.w igual con litchan[j+2] (mat.w solo si alp.matsource != col.matsource). Por luz i en light_mask:
  attn None/Dir: ldir=normalize(L.pos-pos), attn=1, ldir==0 -> normal. Spec: attn = dot(n,ldir)>=0 ?
  max(0,dot(n,L.dir)) : 0; cosAttn=L.cosatt; distAttn = diffuse None ? L.distatt : normalize(L.distatt);
  attn = max(0,dot(cosAttn,(1,a,a²)))/dot(distAttn,(1,a,a²)). Spot: ldir=L.pos-pos, dist, ldir/=dist,
  attn=max(0,dot(ldir,L.dir)), attn=max(0,cos.x+cos.y*a+cos.z*a²)/dot(distatt,(1,d,d²)). Difuso Sign dot,
  Clamp max(0,dot), None 1. rgb: lacc.rgb += round(attn*dterm*L.color.rgb); alpha: lacc.a += round(...a).
  Fin: lacc clamp 0..255; out = (mat*(lacc+(lacc>>7)))>>8 /255. channel_lit_path: captured && (enable
  col|alp || matsource col|alp == Register).

## Petición confirmada (usuario + fork local_7552db36, 2026-11-29): modo HÍBRIDO estilo Dolphin
- Draw cuyo específico no está listo NO se salta: dibuja con el uber de su variante de estado fijo;
  el específico sigue compilando (async, 4 en paralelo) y el draw cambia a él al estar listo.
- Uber pipelines (decenas) precompilados al arrancar y en `--precompile`. Semilla sigue útil.
- Validar uber == específico (capturas), medir GPU selección de equipo (hoy 14 % RTX 3070 1280x960),
  comprobar cero pop en frío (cachés borradas). kMaxTevStages aquí = 8 (no 16).

## Implementación (2026-11-29)
- `gxcore/src/gxcore_uber.cpp`: `generate_uber_wgsl()` (módulo constante; offsets de la clave emitidos con
  offsetof como `const K_*`; `diagnostic(off, derivative_uniformity)`), `uber_key()` (copia de la clave +
  flags derivados en `pad2`: multi-texmap, chan0/chan1 lit, any_ind). `UberPixelConstants` = psc + clave
  (912 B) en grupo 2. Clave leída byte a byte (`kb(o)`) desde `array<vec4u,28>`.
- `gxcore_draw.cpp`: `PipelineConfig{version = GXCoreUberConfigVersion (0x55420001), key.shader = {}, estado
  fijo normalizado, msaa}` = pipeline uber; `build_pipeline` usa WGSL uber, layout 4 grupos con texturas
  0xFF y los 12 atributos. `submit_draw_plan`: si el específico no está listo (set local de listos) y el
  uber sí -> sube UberPixelConstants + bind group 8 texmaps (dummy 1x1) y lo pone en DrawData. `render()`:
  específico listo -> normal; si no -> uber; si tampoco -> skip (cuenta para retener frame).
- `pipeline_cache.cpp`: `request_pipeline_first` (cola delante, sin persistir), `pipeline_ready`; el
  cargador de semilla/caché llama `prepare_uber_pipeline` por fila (y variante MSAA).
- Semilla a mitad de barrido: 19 estados fijos distintos (338 pipelines) -> ~20-40 uber.
- Bug arreglado en generador: alpha compare A8 (modo 3) generaba vec3 en escalar (WGSL inválido).
- perf.log: `uber N draws` en la línea `pipes ... listos`.

## Iteración 2 (2026-11-29)
- 1ª versión (clave cruda byte a byte, arrays privados indexados): compila (tras renombrar `enable`,
  palabra reservada WGSL) pero FORZADO en Seaside Hill = 16-22 fps (frames 45 ms, GPU) vs 60 fps normal.
- 2ª versión: `UberConfig` empaquetada (12 vec4u: common, litchan, texgen x2, stage x8; layout en
  comentario de `pack_uber_config`), `extractBits`, registros TEV y texcoords en vars privadas con
  accesores switch, componentes con select (`comp4i`), muestreo directo tex0 si 1 texmap, y 2 módulos:
  sin `discard` (alpha test siempre pasa -> early-Z) y con (`uber_alpha_test`, `key.shader.pad3` del
  config uber). (`common` también es palabra reservada WGSL -> campo `gen`.)
- Medido 2ª versión: FORZADO en Seaside Hill = 60 fps (sin tirones de juego), igual que específicos.
- Validación (capturas Seaside, forzado vs SH_NO_UBER, `tools/burst_diff.py`): geometría estática idéntica
  (diff 0 en hierba, muros, cielo, palmeras); difieren solo agua/anillos/personajes/HUD animados porque las
  capturas caen en tiempos de juego distintos (timer 11:23 vs 11:14). OK.
- Híbrido real en frío (sin semilla ni cachés, SonicHeroes.exe menús -> selección de equipo, capturas cada
  frame `SH_BURST=30:240:1`): al aparecer los personajes piden 25-28 pipelines (~0,5 s de compilación).
  Con SH_NO_UBER esos ~30 frames se retienen (imagen congelada, faltan 28 de 240 capturas); híbrido: 0
  retenidos, ~22900 draws uber en esos 0,5 s, personajes visibles 30 frames antes. Diffs consecutivos
  planos (0,6-0,8) al pasar de uber a específico: sin pop. Uber vs específico en la misma escena: iguales
  (solo cambia el scroll del fondo/parpadeo por timing). Mismo fps (58-59).
- GPU en selección de equipo (semilla, nvidia-smi 37-44 s; ruido de otras apps en la GPU): específicos 38,5 %
  @ 1016 MHz 47,7 W; uber forzado 40,6 % @ 1935 MHz 87 W -> el uber cuesta ~2x GPU. Irrelevante: solo dura
  lo que tarda en compilarse el específico.
- `--precompile` incluye los ubers (el cargador llama a `prepare_uber_pipeline` por fila): 435 vs 394 pipelines,
  1,8 s, dawn_cache 4,4 vs 2,1 MB. Arranque tras precompile igual con y sin uber (primer frame ~460 ms, ya
  existía: hitch de arranque aparte).
- Test: `scratchpad/ubertest.ps1 -Mode force|none|hybrid` (copia exes, Seaside frío, errores, perf).
  Diff de capturas: `tools/burst_diff.py dirA dirB --every N --window K --out dir`.
- Observado aparte: Seaside Hill sube ~6 texturas nuevas/frame (tex=821KB) incluso sin uber -> investigar.

## Estado (2026-11-29)
- Hecho antes: compilación paralela (Dawn async, 4), semilla + barrido, `--precompile` (sin probar),
  pasos extra CRI fs (sin medir). Barrido de semilla corriendo -> `dist/SonicHeroes/initial_pipeline_cache.db`.
- Ubershader híbrido: HECHO y validado (ver Iteración 2). `gxcore_uber.cpp` (`generate_uber_wgsl`,
  `pack_uber_config`, `uber_alpha_test`), integración en `gxcore_draw.cpp`, contador `uber N draws` en perf.log.
