// Platform layer: the OS services the runtime core needs, so that memory.cpp, threads.cpp,
// machine.cpp and the file code build unchanged on Windows (platform_win.cpp) and Linux
// (platform_posix.cpp). Windows-only features (Win32 launcher, GDI+ drawing, profiler) keep
// their own #ifdef _WIN32 code.
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>

namespace sh::plat {

// Guest address space: 4 GB reserved (no access) with `ram` bytes of read/write memory seen at
// both +0x80000000 and +0xC0000000 (the cached and uncached mirrors share it, so a guest address
// is base + ea with no masking). nullptr if the OS can't map it twice (Windows before 10 1803).
uint8_t* ReserveGuest(uint32_t ram);

// Guest threads run as fibers on one host thread.
void* FiberFromThread();  // the calling thread becomes a fiber (once per host thread)
void* FiberCreate(size_t stack_size, void (*entry)(void*), void* param);
void FiberSwitch(void* fiber);
void FiberDelete(void* fiber);

// Monotonic clock.
uint64_t Ticks();
uint64_t TickFreq();

// Guest idle: sleep up to `ns` nanoseconds, or until IdleWake() from any thread.
void IdleWait(uint64_t ns);
void IdleWake();

// Host threads.
void StartThread(const char* name, void (*fn)(void*), void* arg);  // detached
void SetThreadName(const char* name);
void LowerThreadPriority();  // calling thread below normal (background preparation work)
void SleepMs(unsigned ms);
void TimerResolution1ms();  // finer Sleep granularity where the OS needs asking (Windows)
unsigned long ThreadId();

// Files: ExeDir = writable game folder (next to the exe / AppImage / RecompLauncher install);
// ResourceDir = read-only shipped files.
// Notas: docs/notas_codigo.md#platform-paths
std::filesystem::path ExeDir();
std::filesystem::path ResourceDir();
// Per-user cache dir: %APPDATA%\HeroesRecomp, ~/.local/share/HeroesRecomp; RecompLauncher: cache/shaders
// in the game's folder (nothing outside it).
std::filesystem::path UserDataDir();
// That folder's name, also aurora's app name (its caches and pad mappings go to SDL_GetPrefPath of it).
// Up to 0.9.82 it was "Sonic Heroes": the first call moves that one to HeroesRecomp (caches, badges and
// all). If it can't be moved (a 0.9.82 still open has its files), "Sonic Heroes" is used as it is.
const char* UserDataName();
// Where the per-user folders are: %APPDATA%, $XDG_DATA_HOME or ~/.local/share (empty if unknown).
std::filesystem::path DataHome();
// RecompLauncher (recomplauncher.com) started this process (RECOMPLAUNCHER=1): it installs and
// updates the game, so the game's own updater stays off. Nothing is written to the ini: started
// by hand later, the game checks for updates again.
bool FromRecompLauncher();
// RecompLauncher install: the game's folder ({install}); RECOMPLAUNCHER_DATA itself (made if missing)
// when the binary isn't inside its parent. Empty: not a launcher install. recompdata stays the launcher's.
std::filesystem::path LauncherGameDir();
FILE* Fopen(const std::filesystem::path& p, const char* mode);
// Flushes `f` (C buffer and OS cache) to the disk: false on failure. Before replacing a file by rename.
bool SyncFile(FILE* f);
bool HasEnv(const char* name);
std::filesystem::path PathFromUtf8(const std::string& s);
std::filesystem::path FstName(const std::string& shift_jis);  // disc (Shift-JIS) name -> file name
// A file's name or path as UTF-8 text, to compare or show it. It never fails: a name in another encoding (a mod unpacked on
// Linux) is read as Shift-JIS, the disc's; what still cannot be read becomes U+FFFD. path::string() and wstring() throw.
std::string Utf8(const std::filesystem::path& p);
inline std::string LowerUtf8(const std::filesystem::path& p) {  // A-Z in lower case
    std::string s = Utf8(p);
    for (char& c : s)
        if (c >= 'A' && c <= 'Z')
            c = char(c + 32);
    return s;
}
const std::vector<std::string>& Args();  // command line, UTF-8, argv[0] included
void SetArgs(int argc, char** argv);      // POSIX: from main()

// Errors.
void ErrorBox(const char* title, const char* message);
void DebugOut(const char* line);
[[noreturn]] void ExitNow(int code);

// Windows' Sticky Keys and Filter Keys shortcuts (Shift five times, right Shift held): off while playing, and back
// as they were without the focus and on the way out. Nothing on POSIX. Notas: docs/notas_codigo.md#pc_controls
void BlockShiftShortcuts(bool block);

}  // namespace sh::plat
