# Port nativo a Linux (en curso)

Objetivo: `SonicHeroes` nativo en Linux x86-64 (Xubuntu/Ubuntu 24.04), render Dawn + Vulkan, SDL3 para
ventana/mando/audio. Mismo código recompilado (`ppc/`). Build de pruebas: WSL Ubuntu-24.04 (clang 18,
cmake, ninja y devs instalados con apt; Mesa Vulkan; WSLg para ventana).

## Ya portable
- Render: aurora + Dawn. Dawn para Linux: `AURORA_DAWN_PROVIDER package` descarga
  `dawn-linux-x86_64.tar.gz` (AuroraDawnProvider.cmake). nod: `libnod-linux-x86_64.tar.gz`.
- SDL3 (vendor, lib/SDL), disc_export, shexport, dsp, mods, hd_text, perf.
- GXRuntime: casi todo ya protegido con `_WIN32` (OSMemory, pipeline_cache, render_worker, gpu.cpp...).
  Sin proteger: `backends/aurora/aurora_gx_thread.cpp` (windows.h + CreateThread del hilo juego con pila 16 MB).

## Capa Windows del runtime (runtime/src) y sustituto
Regla: una capa `runtime/src/platform.h` + `platform_win.cpp` / `platform_posix.cpp`; el resto del
runtime no incluye windows.h salvo lo que sea solo Windows (launcher Win32, debug tools).

| Pieza | Archivos | Linux |
|---|---|---|
| Espacio guest 4 GB | memory.cpp (VirtualAlloc) | mmap PROT_NONE + mprotect MEM1 |
| Hilos guest = fibras | threads.cpp (ConvertThreadToFiber/CreateFiberEx/SwitchToFiber/DeleteFiber), machine.cpp (BindContextToCurrentFiber) | ucontext (makecontext/swapcontext) con pila mmap |
| Tiempo | machine.cpp (QPC, timeBeginPeriod, waitable timer, CreateEventW, timer thread) | clock_gettime, clock_nanosleep, eventfd/condvar para WakeIdle, std::thread |
| Hilo juego 16 MB | aurora_gx_thread.cpp (CreateThread) | pthread_attr_setstacksize |
| Rutas/archivos | main, devices, dvd, options_hex, pc_previews, custom_assets (`_wfopen`, GetModuleFileNameW, _wgetenv APPDATA) | std::filesystem + UTF-8, /proc/self/exe, XDG_DATA_HOME/~/.local/share |
| Variables entorno | main, installer, custom_assets (GetEnvironmentVariableA) | getenv |
| Crash / símbolos | main.cpp (dbghelp, MessageBoxA) | SIGSEGV handler + backtrace(), SDL_ShowSimpleMessageBox |
| Línea de comandos | main.cpp, debug_tools (CommandLineToArgvW) | argv de main |
| GDI+ (dibujo texto/PNG) | button_icons, hd_font, options_hex, custom_assets, installer | stb_truetype + stb_image/stb_image_write; fuente: Nunito (ya incluida) en vez de Segoe UI |
| SHA-1 disco | installer (BCrypt) | SHA-1 propio pequeño |
| Launcher/instalador | installer.cpp (ventana Win32, GetOpenFileName, DWM, DPI, CreateProcessW precompile) | v1 Linux: ventana SDL simple o terminal + SDL_ShowOpenFileDialog; precompile con fork/exec |
| Perfilador / watch | profiler.cpp, debug_watch.cpp | desactivados en Linux (stub) |
| Debug picker | debug_tools/debug_picker.inc | solo args `--team/--stage` en Linux |

## CMake
- `if(MSVC)` ya separa flags; añadir rama Clang/GCC: `-mavx2 -mfma -g1` (sh_ppc `-w`), sin `app.rc`,
  libs Windows solo en WIN32, Linux: `pthread dl`.
- `ppc_context.h`: rama no-MSVC con `__builtin_bswap*`, `__attribute__((always_inline/noinline))`.

## Orden
1. CMake + Dawn/nod Linux + compilar sh_ppc y GXRuntime en WSL.
2. platform layer: memoria, fibras, tiempo, hilos, rutas, entorno, crash (juego arranca con `game/` ya exportado).
3. Texto/PNG sin GDI+ (stb).
4. Launcher/instalador Linux mínimo.
5. Empaquetado: tar.gz (+ AppImage después).

## Estado
- [ ] 1  - [ ] 2  - [ ] 3  - [ ] 4  - [ ] 5
