#!/usr/bin/env bash
# Linux package: dist-linux/SonicHeroes (+ dist-linux/SonicHeroes-Linux.tar.gz) from the build in
# SH_BUILD_DIR (default ~/shbuild). Only our files: binary, own art (.pak), pipeline seed list, licenses.
# The game data comes from the player's own disc (installer on first run).
# SH_PREVIEWS: folder with the captures of the PC settings (docs/notas_codigo.md#setting_previews), not in the repository.
set -e
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
BUILD="${SH_BUILD_DIR:-$HOME/shbuild}"
OUT="$ROOT/dist-linux/SonicHeroes"
mkdir -p "$OUT"
# Refresh only our files; game/, saves/, mods/, custom/ in an existing folder are the player's.
rm -f "$OUT/SonicHeroes" "$OUT/SonicHeroes.pak" "$OUT/Launcher.pak" "$OUT"/HDMenus_*.pak "$OUT/initial_pipeline_cache.db" "$OUT"/*.txt \
    "$OUT/recomplauncher.json"
cp "$BUILD/bin/SonicHeroes" "$OUT/"
strip --strip-debug "$OUT/SonicHeroes" 2>/dev/null || true
cp "$ROOT/assets/pipelines/initial_pipeline_cache.db" "$OUT/"
cp "$ROOT/recomplauncher.json" "$OUT/"  # RecompLauncher (recomplauncher.com) metadata
# Native movie player: minimal LGPL FFmpeg, dlopen'd next to the binary (rpath $ORIGIN); without it, Sofdec.
cp "$ROOT"/res/ffmpeg/linux/*.so.* "$OUT/"
cp "$ROOT/res/ffmpeg/COPYING.LGPLv2.1" "$OUT/LGPL-FFmpeg.txt"
cp "$ROOT/res/ffmpeg/COPYING.dav1d" "$OUT/BSD-dav1d.txt"
rm -rf "$OUT/previews"; PREVIEWS=""
if [ -n "$SH_PREVIEWS" ]; then cp -r "$SH_PREVIEWS" "$OUT/previews"; PREVIEWS=./previews; else echo "sin SH_PREVIEWS: el paquete no lleva las capturas de los ajustes"; fi
python3 -I "$ROOT/tools/make_pak.py" "$OUT/SonicHeroes.pak" "$ROOT/assets/pak" --skip menu_words
HDPAKS=""
for d in "$ROOT"/assets/pak/menu_words/*/; do  # HD menu words, one pak per language (read on demand)
    l=$(basename "$d"); python3 -I "$ROOT/tools/make_pak.py" "$OUT/HDMenus_$l.pak" "$ROOT/assets/pak" --only "menu_words/$l"
    HDPAKS="$HDPAKS ./HDMenus_$l.pak"
done
python3 -I "$ROOT/tools/make_pak.py" "$OUT/Launcher.pak" "$ROOT/assets/launcher"  # installer + update window art and font
# Licenses: the fonts in SonicHeroes.pak, Dawn and rcheevos (both linked in).
cp "$ROOT"/assets/pak/fonts/OFL-{Nunito,LiberationSans,ArchangelFont}.txt "$OUT/"
cp "$ROOT/res/dawn/LICENSE" "$OUT/BSD-Dawn.txt"
cp "$ROOT/lib/rcheevos/LICENSE" "$OUT/MIT-rcheevos.txt"
cat > "$OUT/LEEME.txt" <<'EOF'
Sonic Heroes (recompilación nativa) - Linux x86-64

Primera vez: ejecuta ./SonicHeroes y elige tu imagen de disco de Sonic Heroes USA (G9SE8P)
(también vale SH_DISC=/ruta/al/disco.iso ./SonicHeroes o dejar la imagen junto al ejecutable).
Los datos se copian a game/ junto al ejecutable. No se incluyen los datos del juego.

Requisitos: @CPU@, GPU con Vulkan (Mesa o driver propietario), SDL usa X11 o Wayland.
Controles: mando (SDL) o teclado: WASD = stick, J = A, K = B, U = X, I = Y, Enter = Start, Q/E/R = Z/L/R.
Esc o Enter = pausa. Ratón en las fases: Opciones PC > Controles > Ratón (apagado de fábrica).
Ajustes: SonicHeroes.ini (se crea al arrancar) u Opciones PC (menu Options del juego o pausa > Opciones).
Partidas: saves/. Caché de shaders: ~/.local/share/HeroesRecomp/.
Con RecompLauncher es igual: ajustes, partidas, mods y caché en la carpeta del juego (recompdata/ es del launcher).
Partidas de Dolphin: si la tarjeta no tiene partida de Sonic Heroes se importa sola la de Dolphin
(~/.local/share/dolphin-emu/GC o ~/.dolphin-emu/GC). También: copia los .gci o MemoryCardA.USA.raw a una
carpeta import/ junto al ejecutable (en la carpeta del juego con el launcher) y arranca.
Dos jugadores: con dos mandos, cada uno es un jugador. Teclado + mando también vale: el último que pulsa antes
de entrar en 2 jugadores es el jugador 1. Para elegirlo, Opciones Co-op en el menú de 2 jugadores.
Mods: carpeta mods/ en la carpeta del juego, una subcarpeta por mod. Valen los packs de texturas de Dolphin, los
archivos del disco y los mods de la versión de PC (sus voces, música y vídeos). Se activan en Opciones PC > Mods.
EOF
# The CPU this build needs (CMake option SH_COMPAT_ISA).
grep -q "^SH_COMPAT_ISA:BOOL=ON" "$BUILD/CMakeCache.txt" && CPU="CPU de 64 bits" || CPU="CPU con AVX2"
sed -i "s/@CPU@/$CPU/" "$OUT/LEEME.txt"
# Flat like the Windows zip (RecompLauncher), every entry under ./: the in-game updater (0.9.3 on,
# updater.cpp) extracts with --strip-components=1, which only drops that ./.
# Entries without the builder's user name, nor writable by everyone (/mnt/c reports 777).
tar -C "$OUT" --owner=0 --group=0 --numeric-owner --mode=go-w -czf "$ROOT/dist-linux/SonicHeroes-Linux.tar.gz" \
    ./SonicHeroes ./SonicHeroes.pak ./Launcher.pak $HDPAKS ./initial_pipeline_cache.db \
    ./OFL-Nunito.txt ./OFL-LiberationSans.txt ./OFL-ArchangelFont.txt ./BSD-Dawn.txt ./MIT-rcheevos.txt ./LEEME.txt ./recomplauncher.json \
    ./libavcodec.so.61 ./libavformat.so.61 ./libavutil.so.59 ./LGPL-FFmpeg.txt ./BSD-dav1d.txt $PREVIEWS
ls -la "$ROOT/dist-linux/SonicHeroes-Linux.tar.gz"

# Release checksums: upload dist-linux/SHA256SUMS.txt as a release asset next to the tar.gz and
# paste the hashes in the release body. If possible, also sign it, e.g.
#   cosign sign-blob --output-signature SHA256SUMS.txt.sig SHA256SUMS.txt
# package-appimage.sh appends the AppImage hash to the same file: run it before publishing.
(cd "$ROOT/dist-linux" && sha256sum SonicHeroes-Linux.tar.gz > SHA256SUMS.txt)
echo "checksums: $ROOT/dist-linux/SHA256SUMS.txt"
