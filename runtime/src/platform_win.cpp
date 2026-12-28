// Windows side of the platform layer. See platform.h.
#include "platform.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <io.h>
#include <shellapi.h>

#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <iterator>

namespace sh::plat {

// One pagefile-backed section mapped into two placeholders of the reservation. Placeholders are
// split at their start only (as Microsoft's ring-buffer sample does).
uint8_t* ReserveGuest(uint32_t ram) {
    using VirtualAlloc2Fn = PVOID(WINAPI*)(HANDLE, PVOID, SIZE_T, ULONG, ULONG, MEM_EXTENDED_PARAMETER*, ULONG);
    using MapViewOfFile3Fn = PVOID(WINAPI*)(HANDLE, HANDLE, PVOID, ULONG64, SIZE_T, ULONG, ULONG,
                                            MEM_EXTENDED_PARAMETER*, ULONG);
    const HMODULE kb = GetModuleHandleW(L"kernelbase.dll");
    const auto alloc2 = kb ? (VirtualAlloc2Fn)GetProcAddress(kb, "VirtualAlloc2") : nullptr;
    const auto map3 = kb ? (MapViewOfFile3Fn)GetProcAddress(kb, "MapViewOfFile3") : nullptr;
    if (!alloc2 || !map3)
        return nullptr;
    const HANDLE section = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, ram, nullptr);
    if (!section)
        return nullptr;
    auto* base = (uint8_t*)alloc2(nullptr, nullptr, 0x100000000ull, MEM_RESERVE | MEM_RESERVE_PLACEHOLDER,
                                  PAGE_NOACCESS, nullptr, 0);
    bool ok = base != nullptr;
    uint64_t at = 0;  // start of the placeholder still holding the rest of the reservation
    for (const uint64_t view : {0x80000000ull, 0xC0000000ull}) {
        if (ok && view > at)  // the gap before the view: a placeholder of its own
            ok = VirtualFree(base + at, view - at, MEM_RELEASE | MEM_PRESERVE_PLACEHOLDER) != 0;
        if (ok)  // the view's range, then the section into it
            ok = VirtualFree(base + view, ram, MEM_RELEASE | MEM_PRESERVE_PLACEHOLDER) != 0 &&
                 map3(section, GetCurrentProcess(), base + view, 0, ram, MEM_REPLACE_PLACEHOLDER, PAGE_READWRITE,
                      nullptr, 0) != nullptr;
        at = view + ram;
    }
    CloseHandle(section);  // the views keep it
    return ok ? base : nullptr;
}

void* FiberFromThread() { return ConvertThreadToFiber(nullptr); }
void* FiberCreate(size_t stack_size, void (*entry)(void*), void* param) {
    return CreateFiberEx(64 * 1024, stack_size, FIBER_FLAG_FLOAT_SWITCH, (LPFIBER_START_ROUTINE)entry, param);
}
void FiberSwitch(void* fiber) { SwitchToFiber(fiber); }
void FiberDelete(void* fiber) { DeleteFiber(fiber); }

uint64_t Ticks() {
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    return (uint64_t)t.QuadPart;
}
uint64_t TickFreq() {
    LARGE_INTEGER f;
    QueryPerformanceFrequency(&f);
    return (uint64_t)f.QuadPart;
}

static HANDLE IdleEvent() {
    static HANDLE e = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    return e;
}
// Game thread only. Arming a high-resolution timer is a costly syscall (NtSetTimerEx ~6 % of the game
// thread's samples in levels, most of its idle overhead): when a fence wake (IdleWake) ended the last
// wait, the timer is still pending, and if it fires no later than the new deadline it is reused. An
// earlier wake is harmless (the callers re-check and wait again); never a later one.
void IdleWait(uint64_t ns) {
    static HANDLE timer = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,
                                                 TIMER_ALL_ACCESS);
    static const uint64_t freq = TickFreq();
    static uint64_t armed_until = 0;  // QPC tick the pending timer fires at (0 = none pending)
    if (!timer)
        return;
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    const uint64_t t = (uint64_t)now.QuadPart;
    const uint64_t want = t + (uint64_t)((double)ns * (double)freq * 1e-9);
    if (armed_until <= t || armed_until > want) {
        LARGE_INTEGER due;
        due.QuadPart = -(LONGLONG)(ns / 100);
        if (!SetWaitableTimer(timer, &due, 0, nullptr, nullptr, FALSE)) {
            armed_until = 0;
            return;
        }
        armed_until = want;
    }
    const HANDLE handles[2] = {timer, IdleEvent()};
    if (WaitForMultipleObjects(2, handles, FALSE, 5) != WAIT_OBJECT_0 + 1)
        armed_until = 0;  // the timer fired (auto-reset) or the wait failed
}
void IdleWake() { SetEvent(IdleEvent()); }

namespace {
struct ThreadStart {
    std::string name;
    void (*fn)(void*);
    void* arg;
};
}  // namespace

void StartThread(const char* name, void (*fn)(void*), void* arg) {
    auto* s = new ThreadStart{name ? name : "", fn, arg};
    HANDLE h = CreateThread(
        nullptr, 0,
        [](LPVOID p) -> DWORD {
            auto* s = static_cast<ThreadStart*>(p);
            if (!s->name.empty())
                SetThreadName(s->name.c_str());
            s->fn(s->arg);
            delete s;
            return 0;
        },
        s, 0, nullptr);
    if (h)
        CloseHandle(h);
}

void SetThreadName(const char* name) {
    wchar_t w[64];
    const int n = MultiByteToWideChar(CP_UTF8, 0, name, -1, w, (int)std::size(w));
    if (n > 0)
        SetThreadDescription(GetCurrentThread(), w);
}
void LowerThreadPriority() { SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL); }
void SleepMs(unsigned ms) { Sleep(ms); }
void TimerResolution1ms() {
    timeBeginPeriod(1);
    // Windows 11 throttles a minimized or fully occluded window's process (EcoQoS: slower cores,
    // and timeBeginPeriod ignored, so 1 ms sleeps become 15.6 ms). Minimized, the game thread's
    // frame went from 4 to 12 ms and presents lost the display rhythm (#86). Opt out of both.
    PROCESS_POWER_THROTTLING_STATE state{};
    state.Version = PROCESS_POWER_THROTTLING_CURRENT_VERSION;
    state.ControlMask = 0x1u /*EXECUTION_SPEED*/ | 0x4u /*IGNORE_TIMER_RESOLUTION*/;
    state.StateMask = 0;  // controlled bits off: no throttling, timer resolution honoured
    SetProcessInformation(GetCurrentProcess(), ProcessPowerThrottling, &state, sizeof state);
}
unsigned long ThreadId() { return GetCurrentThreadId(); }

// Started by RecompLauncher: RECOMPLAUNCHER set, or a launcher install (see LauncherGameDir).
bool FromRecompLauncher() {
    const wchar_t* v = _wgetenv(L"RECOMPLAUNCHER");
    return (v != nullptr && *v != L'\0' && std::wcscmp(v, L"0") != 0) || !LauncherGameDir().empty();
}
std::filesystem::path LauncherGameDir() {
    static const std::filesystem::path dir = [] {
        std::error_code ec;
        const std::filesystem::path exe = ResourceDir();
        const wchar_t* d = _wgetenv(L"RECOMPLAUNCHER_DATA");
        if (d == nullptr || *d == L'\0')  // the exe started by hand inside a launcher install: same files
            return std::filesystem::is_directory(exe / L"recompdata", ec) ? exe : std::filesystem::path();
        std::filesystem::path p = std::filesystem::absolute(d, ec);  // a relative value: from the start folder
        if (ec)
            p = d;
        if (p.filename().empty())  // trailing separator
            p = p.parent_path();
        // {data} = {install}/recompdata: the game's folder when our exe is in it (the usual case).
        const std::filesystem::path install = p.parent_path();
        const auto rel = std::filesystem::weakly_canonical(exe, ec).lexically_relative(
            std::filesystem::weakly_canonical(install, ec));
        if (!install.empty() && !rel.empty() && *rel.begin() != L"..")
            return install;
        std::filesystem::create_directories(p, ec);  // any other layout: everything in {data}
        return p;
    }();
    return dir;
}
std::filesystem::path ResourceDir() {
    wchar_t buf[MAX_PATH * 4];
    GetModuleFileNameW(nullptr, buf, (DWORD)std::size(buf));
    return std::filesystem::path(buf).parent_path();
}
std::filesystem::path ExeDir() {
    if (auto d = LauncherGameDir(); !d.empty())
        return d;
    return ResourceDir();
}
std::filesystem::path UserDataDir() {
    if (auto d = LauncherGameDir(); !d.empty())
        return d / "cache" / "shaders";  // custom_assets' CacheDir is cache/generated beside it
    const std::filesystem::path home = DataHome();
    return home.empty() ? home : home / UserDataName();
}
const char* UserDataName() {
    static const char* const name = [] {
        constexpr const char* kNow = "HeroesRecomp";
        constexpr const char* kOld = "Sonic Heroes";  // up to 0.9.82
        if (!LauncherGameDir().empty())  // RecompLauncher: nothing outside the game's folder, the old one stays
            return kNow;
        const std::filesystem::path home = DataHome();
        std::error_code ec;
        if (home.empty() || std::filesystem::exists(home / kNow, ec) || !std::filesystem::exists(home / kOld, ec))
            return kNow;
        std::filesystem::rename(home / kOld, home / kNow, ec);
        return ec ? kOld : kNow;
    }();
    return name;
}
std::filesystem::path DataHome() {
    const wchar_t* appdata = _wgetenv(L"APPDATA");
    return appdata != nullptr ? std::filesystem::path(appdata) : std::filesystem::path();
}
FILE* Fopen(const std::filesystem::path& p, const char* mode) {
    wchar_t wmode[8];
    size_t i = 0;
    for (; mode[i] && i + 1 < std::size(wmode); i++)
        wmode[i] = (wchar_t)mode[i];
    wmode[i] = 0;
    return _wfopen(p.c_str(), wmode);
}

// A drive that cannot flush (some network / virtual drives: ERROR_INVALID_FUNCTION,
// ERROR_NOT_SUPPORTED) still gets the file: best effort there, or the card would never be saved.
bool SyncFile(FILE* f) {
    if (std::fflush(f) != 0)
        return false;
    if (FlushFileBuffers((HANDLE)_get_osfhandle(_fileno(f))) != 0)
        return true;
    const DWORD err = GetLastError();
    return err == ERROR_INVALID_FUNCTION || err == ERROR_NOT_SUPPORTED;
}
bool HasEnv(const char* name) { return GetEnvironmentVariableA(name, nullptr, 0) != 0; }
std::filesystem::path PathFromUtf8(const std::string& s) {
    return std::filesystem::path(std::u8string(s.begin(), s.end()));
}
std::string Utf8(const std::filesystem::path& p) {
    const std::wstring& w = p.native();
    std::string s((size_t)WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), s.data(), (int)s.size(), nullptr, nullptr);
    return s;
}
std::filesystem::path FstName(const std::string& name) {
    const int n = MultiByteToWideChar(932, 0, name.data(), (int)name.size(), nullptr, 0);
    std::wstring w(n > 0 ? n : 0, L' ');
    if (n > 0)
        MultiByteToWideChar(932, 0, name.data(), (int)name.size(), w.data(), n);
    return std::filesystem::path(w);
}

const std::vector<std::string>& Args() {
    static const std::vector<std::string> args = [] {
        std::vector<std::string> out;
        int argc = 0;
        wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc);
        for (int i = 0; argv && i < argc; i++) {
            const int n = WideCharToMultiByte(CP_UTF8, 0, argv[i], -1, nullptr, 0, nullptr, nullptr);
            std::string s(n > 1 ? n - 1 : 0, '\0');
            if (n > 1)
                WideCharToMultiByte(CP_UTF8, 0, argv[i], -1, s.data(), n, nullptr, nullptr);
            out.push_back(std::move(s));
        }
        if (argv)
            LocalFree(argv);
        return out;
    }();
    return args;
}
void SetArgs(int, char**) {}

void ErrorBox(const char* title, const char* message) {
    MessageBoxA(nullptr, message, title, MB_ICONERROR | MB_OK);
}
void DebugOut(const char* line) {
    OutputDebugStringA(line);
    OutputDebugStringA("\n");
}
void ExitNow(int code) {
    BlockShiftShortcuts(false);
    ExitProcess((UINT)code);
}

// Only a shortcut that is on, of a feature that is not in use, is touched and given back. Not saved in the user's
// profile: signing out of Windows restores it whatever happens.
void BlockShiftShortcuts(bool block) {
    static STICKYKEYS s_sticky{sizeof(STICKYKEYS)};
    static FILTERKEYS s_filter{sizeof(FILTERKEYS)};
    static std::atomic<bool> s_sticky_off{false}, s_filter_off{false};
    if (!block) {
        if (s_sticky_off.exchange(false))
            SystemParametersInfoW(SPI_SETSTICKYKEYS, sizeof s_sticky, &s_sticky, 0);
        if (s_filter_off.exchange(false))
            SystemParametersInfoW(SPI_SETFILTERKEYS, sizeof s_filter, &s_filter, 0);
        return;
    }
    if (!s_sticky_off && SystemParametersInfoW(SPI_GETSTICKYKEYS, sizeof s_sticky, &s_sticky, 0) &&
        (s_sticky.dwFlags & (SKF_STICKYKEYSON | SKF_HOTKEYACTIVE)) == SKF_HOTKEYACTIVE) {
        STICKYKEYS off = s_sticky;
        off.dwFlags &= ~(SKF_HOTKEYACTIVE | SKF_CONFIRMHOTKEY);
        s_sticky_off = SystemParametersInfoW(SPI_SETSTICKYKEYS, sizeof off, &off, 0) != 0;
    }
    if (!s_filter_off && SystemParametersInfoW(SPI_GETFILTERKEYS, sizeof s_filter, &s_filter, 0) &&
        (s_filter.dwFlags & (FKF_FILTERKEYSON | FKF_HOTKEYACTIVE)) == FKF_HOTKEYACTIVE) {
        FILTERKEYS off = s_filter;
        off.dwFlags &= ~(FKF_HOTKEYACTIVE | FKF_CONFIRMHOTKEY);
        s_filter_off = SystemParametersInfoW(SPI_SETFILTERKEYS, sizeof off, &off, 0) != 0;
    }
}

}  // namespace sh::plat
