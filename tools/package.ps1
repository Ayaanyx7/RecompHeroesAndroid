# Builds the shareable folder dist\SonicHeroes (+ dist\SonicHeroes-PC.zip).
# Contains only the recomp program and its libraries: no game data, no saves, no settings.
# On first launch SonicHeroes.exe asks for the player's own disc image and exports it to game\.
# -Out: another folder, never the tester's own.
# -Previews: folder with the captures of the PC settings (docs/notas_codigo.md#setting_previews), not in the repository.
# -Bin: folder with the build to pack (build\pgofinal\bin: the PGO one).
# Python (for make_pak.py): the one on PATH, or set SH_PYTHON to another python.exe.
param([string]$Out = "dist\SonicHeroes", [string]$Previews = "", [string]$Bin = "build\main\bin")
$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
$bin = if ([System.IO.Path]::IsPathRooted($Bin)) { $Bin } else { Join-Path $root $Bin }
$out = if ([System.IO.Path]::IsPathRooted($Out)) { $Out } else { Join-Path $root $Out }
$zip = Join-Path (Split-Path -Parent $out) "SonicHeroes-PC.zip"

if (Test-Path $out) {
  # Keep a tester's own game\ / saves\ if this folder was already used; replace only program files.
  Get-ChildItem $out -File | Where-Object { $_.Extension -in ".exe", ".dll", ".txt", ".pak" -or $_.Name -in "initial_pipeline_cache.db", "recomplauncher.json" } | Remove-Item -Force
} else {
  New-Item -ItemType Directory -Force $out | Out-Null
}

if (Test-Path "$out\previews") { Remove-Item "$out\previews" -Recurse -Force }
if ($Previews) { Copy-Item $Previews "$out\previews" -Recurse } else { Write-Warning "sin -Previews: el paquete no lleva las capturas de los ajustes" }

$files = "SonicHeroes.exe", "SDL3.dll", "dxcompiler.dll", "dxil.dll", "libpng16.dll", "zlib1.dll"
foreach ($f in $files) { Copy-Item (Join-Path $bin $f) $out }
# Dawn with three swapchain buffers in every present mode (tools\build_dawn.cmd): with the prebuilt's two,
# fullscreen flashes black on Alt+Tab or the Windows key with V-Sync on or off. Also a Vulkan surface lost
# when presenting or configuring is reported as Lost (aurora makes a new one) instead of losing the device.
Copy-Item (Join-Path $root "res\dawn\win\webgpu_dawn.dll") $out
Copy-Item (Join-Path $root "res\dawn\LICENSE") (Join-Path $out "BSD-Dawn.txt")
# Pipeline seed (GX state configs only, made by tools\pipeline_seed_sweep.ps1): compiled in the background
# at every launch and by the launcher's "--precompile" step, so menus and stages don't wait for shaders.
Copy-Item (Join-Path $root "assets\pipelines\initial_pipeline_cache.db") $out
# RecompLauncher (recomplauncher.com): install, settings and saves of this build, read from the zip's top level.
Copy-Item (Join-Path $root "recomplauncher.json") $out
# Native movie player: minimal LGPL FFmpeg (tools/build_ffmpeg.sh), loaded at run time; without it, Sofdec.
Copy-Item (Join-Path $root "res\ffmpeg\win\*.dll") $out
Copy-Item (Join-Path $root "res\ffmpeg\COPYING.LGPLv2.1") (Join-Path $out "LGPL-FFmpeg.txt")
Copy-Item (Join-Path $root "res\ffmpeg\COPYING.dav1d") (Join-Path $out "BSD-dav1d.txt")

# Our own default art (PC Settings logo/title, button icons): assets\pak -> SonicHeroes.pak.
$py = if ($env:SH_PYTHON) { $env:SH_PYTHON } else { "python" }
& $py -I (Join-Path $PSScriptRoot "make_pak.py") (Join-Path $out "SonicHeroes.pak") (Join-Path $root "assets\pak") --skip menu_words
if ($LASTEXITCODE -ne 0) { throw "make_pak.py failed" }
# HD menu words, one pak per language (the game opens only its language's, read on demand).
foreach ($d in Get-ChildItem (Join-Path $root "assets\pak\menu_words") -Directory) {
  & $py -I (Join-Path $PSScriptRoot "make_pak.py") (Join-Path $out "HDMenus_$($d.Name).pak") (Join-Path $root "assets\pak") --only "menu_words/$($d.Name)"
  if ($LASTEXITCODE -ne 0) { throw "make_pak.py failed" }
}
# Launcher art: assets\launcher -> Launcher.pak.
& $py -I (Join-Path $PSScriptRoot "make_pak.py") (Join-Path $out "Launcher.pak") (Join-Path $root "assets\launcher")
if ($LASTEXITCODE -ne 0) { throw "make_pak.py failed" }

# Licenses of the fonts in SonicHeroes.pak and of rcheevos (RetroAchievements).
foreach ($f in "OFL-Nunito.txt", "OFL-LiberationSans.txt", "OFL-ArchangelFont.txt") { Copy-Item (Join-Path $root "assets\pak\fonts\$f") $out }
Copy-Item (Join-Path $root "lib\rcheevos\LICENSE") (Join-Path $out "MIT-rcheevos.txt")
# App-local Visual C++ runtime so testers do not need the redistributable installed.
$crt = Get-ChildItem "C:\Program Files\Microsoft Visual Studio\2022\*\VC\Redist\MSVC\*\x64\Microsoft.VC143.CRT" -Directory |
  Sort-Object FullName -Descending | Select-Object -First 1
foreach ($f in "msvcp140.dll", "msvcp140_atomic_wait.dll", "vcruntime140.dll", "vcruntime140_1.dll") {
  Copy-Item (Join-Path $crt.FullName $f) $out
}

@"
Sonic Heroes - recompilacion nativa para PC (G9SE8P, GameCube USA)

Requisitos: Windows 10/11 de 64 bits, GPU con DirectX 12.
No incluye los datos del juego. Necesitas tu propia copia del disco (ISO, RVZ, CISO, GCM, GCZ, WIA o nkit.iso).

Uso:
1. Ejecuta SonicHeroes.exe.
2. La primera vez pide la imagen del disco y la exporta a la carpeta game\ (junto al exe).
3. Despues arranca directamente.

Controles: mando (SDL) o teclado: WASD = stick, J = A, K = B, U = X, I = Y, Enter = Start, Q/E/R = Z/L/R.
Esc o Enter = pausa. Raton en las fases: Opciones PC > Controles > Raton (apagado de fabrica).
Opciones PC (resolucion, graficos, interfaz, volumenes, idioma): en el menu Options del juego,
hexagono de las llaves (arriba a la derecha), o en la pausa de una fase: Opciones.
F11 o Alt+Enter = pantalla completa.

Archivos que se crean junto al exe:
- SonicHeroes.ini: opciones (se puede editar o usar Opciones PC > Guardar).
- saves\MemoryCardA.raw: tarjeta de memoria.
- SonicHeroes.log: registro. Si algo falla, envia este archivo y di en que nivel y momento paso.
- renderer_errors.log: errores graficos (solo aparece si los hay). Si existe, envialo tambien junto al SonicHeroes.log.
Con RecompLauncher es igual: todo en la carpeta del juego (la carpeta recompdata\ es del launcher; el juego no la usa).

Partidas de Dolphin: si la tarjeta no tiene partida de Sonic Heroes, en el primer arranque se importa sola
la de Dolphin (Documentos\Dolphin Emulator\GC; solo una vez). Tambien: copia los .gci o la tarjeta
MemoryCardA.USA.raw de Dolphin a una carpeta import\ junto al exe y arranca (la tarjeta actual se guarda
antes como saves\MemoryCardA.raw.bak-fecha; lo importado se renombra a .importado).

Dos jugadores: con dos mandos, cada uno es un jugador. Teclado + mando tambien vale: el ultimo que pulsa
antes de entrar en 2 jugadores es el jugador 1. Para elegirlo, Opciones Co-op en el menu de 2 jugadores.
La pausa de 2 jugadores tambien tiene Opciones.

Mods (carpeta mods\ junto al exe, una subcarpeta por mod, tal cual se descomprime de GameBanana):
- Packs de texturas de Dolphin (archivos tex1_...dds/png, p. ej. Load\Textures\G9SE8P\...): se cargan solos.
  Los iconos de botones Xbox/PlayStation de los packs se ignoran (se usan los del recomp).
- Mods de archivos del disco (carpeta files\ o rutas como las del disco): sustituyen esos archivos.
  El codigo del juego (main.dol, *.rel) esta recompilado: los mods que lo cambian no aplican.
- Mods hechos para la version de PC: valen sus voces, musica y videos; el resto de sus archivos se ignora.
- Codigos Gecko en un .ini de Dolphin ([Gecko], [Gecko_Enabled]): funcionan los que escriben datos;
  los que parchean codigo o insertan ensamblador se desactivan (aparece en SonicHeroes.log).
- Activar / desactivar: Opciones PC > Mods (sin borrar nada). Los packs de texturas cambian al momento; los que
  cambian archivos del disco o codigos Gecko piden reiniciar el juego (sale un aviso).
  Tambien vale poner "_" delante del nombre de su carpeta. "Usar mods" = No los apaga todos.
- Si dos mods tocan lo mismo, gana el que va despues por orden alfabetico.

Arte propio: el del recomp va en SonicHeroes.pak y HDMenus_<idioma>.pak (menús HD, junto al exe, no los borres) y se actualiza con el juego.
La carpeta custom\ de versiones anteriores ya no se usa (se ignora): puedes borrarla.
Lo que el juego genera desde tu disco va a cache\ y se rehace solo al actualizar.

Arte del launcher (carpeta launcher\ junto al exe):
- Por defecto van en Launcher.pak (junto al exe, no lo borres). Un archivo en launcher\ manda sobre el .pak.
- background.png (fondo 2240x1280), title.png (titulo 1000x300), character1-3.png (personajes 320x600).
- Edita o sustituye los PNG (se ajustan a su caja manteniendo proporcion; usa transparencia). Tambien vale .jpg.
- character1 = izquierda, character2 = centro (delante), character3 = derecha; title = logo arriba.
- Los archivos *_old.png u otros nombres se ignoran.
- Mientras background.png siga sin tocar, el fondo animado se mantiene.
- Para verlo con el juego ya instalado: SonicHeroes.exe --launcher (cerrar la ventana arranca el juego).
"@ | Set-Content -Encoding utf8 (Join-Path $out "LEEME.txt")

if (Test-Path $zip) { Remove-Item $zip -Force }
$items = Get-ChildItem $out -File | Where-Object { $_.Extension -in ".exe", ".dll", ".txt", ".pak" -or $_.Name -in "initial_pipeline_cache.db", "recomplauncher.json" }
if ($Previews) { $items = @($items) + @(Get-ChildItem "$out\previews" -File -Recurse) }
# Not Compress-Archive: Windows PowerShell's writes the folders with \ instead of /.
Add-Type -AssemblyName System.IO.Compression, System.IO.Compression.FileSystem
$base = (Get-Item $out).FullName.TrimEnd("\").Length + 1
$archive = [System.IO.Compression.ZipFile]::Open($zip, "Create")
foreach ($i in $items) {
  [void][System.IO.Compression.ZipFileExtensions]::CreateEntryFromFile($archive, $i.FullName, $i.FullName.Substring($base).Replace("\", "/"), "Optimal")
}
$archive.Dispose()
"carpeta: $out"
"zip:     $zip ({0:N0} MB)" -f ((Get-Item $zip).Length / 1MB)

# Release checksums: upload SHA256SUMS.txt next to the zip and paste the hash in the release body.
# If possible, also sign it, e.g. cosign sign-blob --output-signature SHA256SUMS.txt.sig SHA256SUMS.txt
$sums = Join-Path (Split-Path $zip) "SHA256SUMS.txt"
(Get-FileHash $zip -Algorithm SHA256).Hash.ToLower() + "  " + (Split-Path $zip -Leaf) | Set-Content -Encoding ascii $sums
"checksums: $sums"
