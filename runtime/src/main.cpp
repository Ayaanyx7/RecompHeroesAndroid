// Sonic Heroes - native PC runtime entry point.
//
// Boots the recompiled main.dol against the game data exported from the user's own disc into
// game/ (next to the executable), the way the console's IPL and apploader would.
#include <algorithm>
#include <chrono>
#include <cwchar>
#include <cstdlib>
#include "runtime.h"

#include "ppc_config.h"

extern "C" {
#include "gxruntime/aurora_backend.h"
#include "gxruntime/platform.h"
}

#include <windows.h>
#include <dbghelp.h>
#include <shellapi.h>

#include <csignal>
#include <exception>

#include <cstdio>
#include <cstring>
#include <fstream>
#include <mutex>
#include <vector>

namespace sh {
extern "C" int aurora_get_backend(void);

namespace {

FILE* g_log = nullptr;
std::mutex g_log_mutex;

uint32_t Be32(const uint8_t* p) { return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }

std::filesystem::path ExeDir() {
    wchar_t buf[MAX_PATH * 4];
    GetModuleFileNameW(nullptr, buf, (DWORD)std::size(buf));
    return std::filesystem::path(buf).parent_path();
}

bool ReadFileBytes(const std::filesystem::path& p, std::vector<uint8_t>* out) {
    std::ifstream f(p, std::ios::binary);
    if (!f)
        return false;
    out->assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
    return true;
}

uint64_t Fnv1a(const std::vector<uint8_t>& bytes) {
    uint64_t h = 0xcbf29ce484222325ull;
    for (uint8_t b : bytes) {
        h ^= b;
        h *= 0x100000001b3ull;
    }
    return h;
}

bool LoadDol(const std::vector<uint8_t>& dol) {
    if (dol.size() < 0x100)
        return false;
    const uint8_t* h = dol.data();
    for (uint32_t i = 0; i < 18; i++) {
        const uint32_t off = Be32(h + i * 4), addr = Be32(h + 0x48 + i * 4), size = Be32(h + 0x90 + i * 4);
        if (!size)
            continue;
        uint8_t* dst = GuestPtr(addr, size);
        if (!dst || (uint64_t)off + size > dol.size())
            return false;
        std::memcpy(dst, h + off, size);
    }
    const uint32_t bss = Be32(h + 0xD8), bss_size = Be32(h + 0xDC);
    if (uint8_t* p = GuestPtr(bss, bss_size)) {
        // BSS overlaps the small data sections in the DOL; only clear what no section covers.
        for (uint32_t a = bss; a < bss + bss_size; a += 4) {
            bool covered = false;
            for (uint32_t i = 7; i < 18 && !covered; i++) {
                const uint32_t sa = Be32(h + 0x48 + i * 4), ss = Be32(h + 0x90 + i * 4);
                covered = ss && a >= sa && a < sa + ss;
            }
            if (!covered)
                std::memset(p + (a - bss), 0, 4);
        }
    }
    return true;
}

bool SetupBoot(const std::filesystem::path& game) {
    std::vector<uint8_t> boot, bi2;
    const std::vector<uint8_t>& fst = DvdFst();
    if (!ReadFileBytes(game / "sys" / "boot.bin", &boot) || boot.size() < 0x440 || fst.empty() ||
        !ReadFileBytes(game / "sys" / "bi2.bin", &bi2))
        return false;
    std::memcpy(GuestPtr(0x80000000u, 0x20), boot.data(), 0x20);  // disc ID block
    Write32(0x80000020u, 0x0D15EA5Eu);  // booted from disc
    Write32(0x80000024u, 1);
    Write32(0x80000028u, kMem1Size);
    Write32(0x8000002Cu, 0x00000003u);  // retail console
    const uint32_t fst_size = (uint32_t)fst.size();
    const uint32_t fst_addr = (0x81800000u - fst_size) & ~31u;
    const uint32_t bi2_addr = (fst_addr - (uint32_t)bi2.size()) & ~31u;
    std::memcpy(GuestPtr(fst_addr, fst_size), fst.data(), fst_size);
    std::memcpy(GuestPtr(bi2_addr, (uint32_t)bi2.size()), bi2.data(), bi2.size());
    Write32(0x80000030u, 0);         // arena low: from the DOL
    Write32(0x80000034u, bi2_addr);  // arena high
    Write32(0x80000038u, fst_addr);
    Write32(0x8000003Cu, Be32(&boot[0x42C]));
    Write32(0x800000CCu, 0);  // NTSC
    Write32(0x800000D0u, 0x01000000u);  // ARAM
    Write32(0x800000F0u, kMem1Size);
    Write32(0x800000F4u, bi2_addr);
    Write32(0x800000F8u, 162000000u);  // bus clock
    Write32(0x800000FCu, 486000000u);  // CPU clock
    return true;
}

bool ResolveGuest(void*, u32 address, u32 size, DolGuestAddressSpace space, DolGuestResourceKind,
                  const void** data, u32* available) {
    uint32_t phys;
    if (space == DOL_GUEST_ADDRESS_PHYSICAL || address < 0x80000000u)
        phys = address & 0x3FFFFFFFu;
    else
        phys = address & 0x3FFFFFFFu;
    if (phys >= kMem1Size)
        return false;
    *data = g_base + 0x80000000u + phys;
    *available = kMem1Size - phys;
    (void)size;
    return true;
}

// Call stack of the current thread into the log (abort / terminate: no exception record).
void LogStack() {
    void* frames[48];
    const USHORT n = CaptureStackBackTrace(1, 48, frames, nullptr);
    HANDLE proc = GetCurrentProcess();
    static const bool sym_ok = [proc] {
        SymSetOptions(SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS);
        return SymInitialize(proc, nullptr, TRUE) != FALSE;
    }();
    alignas(SYMBOL_INFO) char buf[sizeof(SYMBOL_INFO) + 256];
    auto* sym = reinterpret_cast<SYMBOL_INFO*>(buf);
    for (USHORT i = 0; i < n; i++) {
        sym->SizeOfStruct = sizeof(SYMBOL_INFO);
        sym->MaxNameLen = 255;
        DWORD64 disp = 0;
        HMODULE mod = nullptr;
        GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           (LPCWSTR)frames[i], &mod);
        char mod_name[MAX_PATH] = "?";
        if (mod)
            GetModuleFileNameA(mod, mod_name, MAX_PATH);
        const char* base = std::strrchr(mod_name, '\\');
        if (sym_ok && SymFromAddr(proc, (DWORD64)frames[i], &disp, sym))
            Log("  #%u %s!%s+0x%llX", i, base ? base + 1 : mod_name, sym->Name, (unsigned long long)disp);
        else
            Log("  #%u %s+0x%llX", i, base ? base + 1 : mod_name,
                (unsigned long long)((uint8_t*)frames[i] - (uint8_t*)mod));
    }
}

void OnAbort(int) {
    Log("CRASH: abort() en hilo %lu", GetCurrentThreadId());
    LogStack();
    if (g_log)
        std::fflush(g_log);
}

void OnTerminate() {
    const char* what = "(sin excepcion)";
    std::string msg;
    if (auto e = std::current_exception()) {
        try {
            std::rethrow_exception(e);
        } catch (const std::exception& ex) {
            msg = ex.what();
            what = msg.c_str();
        } catch (...) {
            what = "(excepcion desconocida)";
        }
    }
    Log("CRASH: std::terminate: %s", what);
    std::abort();
}

LONG WINAPI CrashFilter(EXCEPTION_POINTERS* info) {
    const auto* rec = info->ExceptionRecord;
    uint64_t guest = 0;
    if (rec->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && rec->NumberParameters >= 2)
        guest = rec->ExceptionInformation[1] - (uint64_t)g_base;
    Log("CRASH: exe+0x%llX", (unsigned long long)((uint8_t*)rec->ExceptionAddress - (uint8_t*)GetModuleHandleW(nullptr)));
    Log("CRASH: code %08lX at %p, access %llX (guest %08llX); lr=%s r1=%08X", rec->ExceptionCode,
        rec->ExceptionAddress, (unsigned long long)(rec->NumberParameters >= 2 ? rec->ExceptionInformation[1] : 0),
        (unsigned long long)guest, SymbolName(g_ctx.lr), g_ctx.r[1]);
    if (g_log)
        std::fflush(g_log);
    return EXCEPTION_CONTINUE_SEARCH;
}

}  // namespace

void Log(const char* fmt, ...) {
    char buf[2048];
    va_list args;
    va_start(args, fmt);
    std::vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);
    std::lock_guard<std::mutex> lock(g_log_mutex);
    if (g_log) {
        std::fprintf(g_log, "%s\n", buf);
        std::fflush(g_log);
    }
    std::fprintf(stderr, "%s\n", buf);
    OutputDebugStringA(buf);
    OutputDebugStringA("\n");
}

void Fatal(const char* fmt, ...) {
    char buf[2048];
    va_list args;
    va_start(args, fmt);
    std::vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);
    Log("FATAL: %s", buf);
    MessageBoxA(nullptr, buf, "Sonic Heroes", MB_ICONERROR | MB_OK);
    ExitProcess(1);
}

}  // namespace sh

using namespace sh;

static int RunGame();

// Aurora's static main library expects this symbol; the Windows entry point below is used.
static int RunGameImpl();
static int RunGame() {
    try {
        return RunGameImpl();
    } catch (const std::exception& e) {
        Fatal("unhandled exception: %s", e.what());
    }
}

extern "C" int aurora_main(int, char**) { return RunGame(); }

// clear_cache_on_exit: the caches are still open while the game exits, so a hidden helper deletes
// them a moment after this process is gone.
void sh::ClearCachesOnExit() {
    static bool done = false;
    if (done || !g_settings.clear_cache_on_exit)
        return;
    done = true;
    const wchar_t* appdata = _wgetenv(L"APPDATA");
    if (appdata == nullptr)
        return;
    const std::wstring dir = std::wstring(appdata) + L"\\Sonic Heroes\\";
    std::wstring cmd = L"cmd.exe /c ping -n 3 127.0.0.1 >nul & del /f /q \"" + dir + L"pipeline_cache.db*\" \"" +
                       dir + L"dawn_cache.db*\"";
    STARTUPINFOW si{};
    si.cb = sizeof si;
    PROCESS_INFORMATION pi{};
    if (CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW | DETACHED_PROCESS, nullptr,
                       nullptr, &si, &pi)) {
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    }
}

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) { return RunGame(); }

extern "C" void sh_gpu_process_events();

// --precompile (started hidden by the launcher after installing): opens the renderer only, lets
// the pipeline thread compile the bundled seed list (initial_pipeline_cache.db) into the GPU
// shader cache, prints "done total" progress lines on stdout and exits. The first real launch
// then loads the compiled shaders instead of building them while the menus wait.
static int RunPrecompile() {
    SettingsLoad(ExeDir() / "SonicHeroes.ini");
    AuroraBackendConfig cfg{};
    cfg.app_name = "Sonic Heroes";
    cfg.window_width = 640;
    cfg.window_height = 360;
    cfg.vsync = false;
    cfg.start_fullscreen = false;
    cfg.msaa = g_settings.msaa;  // same MSAA variants the game will ask for
    char arg0[] = "SonicHeroes";
    char* argv[] = {arg0, nullptr};
    if (!dol_aurora_initialize(1, argv, &cfg)) {
        Log("precompile: no se pudo abrir el renderer");
        return 1;
    }
    const HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
    const auto t0 = std::chrono::steady_clock::now();
    uint32_t peak = 0, last_done = UINT32_MAX;
    for (;;) {
        sh_gpu_process_events();
        const uint32_t queued = PipelinesQueued();
        peak = (std::max)(peak, queued);
        const uint32_t done = peak - queued;
        if (done != last_done && out != nullptr && out != INVALID_HANDLE_VALUE) {
            char line[48];
            const int n = std::snprintf(line, sizeof line, "%u %u\n", done, peak);
            DWORD written = 0;
            WriteFile(out, line, (DWORD)n, &written, nullptr);
            last_done = done;
        }
        const double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        if (queued == 0 || secs > 300.0)
            break;
        Sleep(15);
    }
    Log("precompile: %u pipelines en %.1f s", peak,
        std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count());
    dol_aurora_shutdown();
    return 0;
}

static int RunGameImpl() {
    const auto exe_dir = ExeDir();
    if (std::wcsstr(GetCommandLineW(), L" --precompile") != nullptr) {
        g_log = _wfopen((exe_dir / "precompile.log").c_str(), L"w");
        return RunPrecompile();
    }
#ifdef SH_DEBUG_TOOLS
    g_log = _wfopen((exe_dir / "debugHeroes.log").c_str(), L"w");  // own log: can run beside the game
#else
    g_log = _wfopen((exe_dir / "SonicHeroes.log").c_str(), L"w");
#endif
    SetUnhandledExceptionFilter(CrashFilter);
    std::signal(SIGABRT, OnAbort);
    std::set_terminate(OnTerminate);
    AddVectoredExceptionHandler(1, [](EXCEPTION_POINTERS* info) -> LONG {
        if (info->ExceptionRecord->ExceptionCode == EXCEPTION_ACCESS_VIOLATION)
            CrashFilter(info);
        return EXCEPTION_CONTINUE_SEARCH;
    });

    std::filesystem::path game = exe_dir / "game";
    bool show_launcher = false;  // --launcher: preview the launcher art
    {
        int argc = 0;
        wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc);
        for (int i = 1; argv && i < argc; i++) {
            if (_wcsicmp(argv[i], L"--launcher") == 0)
                show_launcher = true;
            else if (argv[i][0] == L'-' && argv[i][1] == L'-') {
                // other --flags take a value (debugHeroes: --team N / --stage N)
                if (i + 1 < argc && argv[i + 1][0] != L'-')
                    i++;
            }
            else
                game = std::filesystem::path(argv[i]);
        }
        if (argv)
            LocalFree(argv);
    }
    SettingsLoad(exe_dir / "SonicHeroes.ini");
    if (show_launcher || !std::filesystem::exists(game / "sys" / "main.dol")) {
        if (!RunInstaller(game) && !std::filesystem::exists(game / "sys" / "main.dol"))
            return 0;
    }
#ifdef SH_DEBUG_TOOLS
    if (!DebugToolsStart())  // debugHeroes.exe: team / stage picker
        return 0;
#endif

    std::vector<uint8_t> dol;
    if (!ReadFileBytes(game / "sys" / "main.dol", &dol))
        Fatal("Can't read main.dol");
    if (dol.size() != PPC_CONFIG_DOL_SIZE || Fnv1a(dol) != PPC_CONFIG_DOL_HASH)
        Fatal("game/sys/main.dol doesn't match the executable this build was recompiled from.");

    if (!MemoryInit())
        Fatal("Can't reserve guest memory");
    MachineInit();
    FuncTableInit();
    ThreadsInit();
    if (!LoadDol(dol))
        Fatal("main.dol is malformed");
    if (!DvdPrepare(game, exe_dir / "mods", g_settings.mods))
        Fatal("Can't read game/sys/fst.bin");
    if (!SetupBoot(game))
        Fatal("game/sys is incomplete");
    if (!DvdInit(game))
        Fatal("Can't map the disc file system");

    // clear_cache_on_exit (ini): the shader / pipeline caches in %APPDATA%\Sonic Heroes are deleted
    // when the game closes, and at start too (in case it was killed), so every run is a first run.
    if (g_settings.clear_cache_on_exit) {
        if (const wchar_t* appdata = _wgetenv(L"APPDATA")) {
            std::error_code ec;
            const std::filesystem::path dir = std::filesystem::path(appdata) / L"Sonic Heroes";
            for (const wchar_t* base : {L"pipeline_cache.db", L"dawn_cache.db"})
                for (const wchar_t* ext : {L"", L"-wal", L"-shm"})
                    std::filesystem::remove(dir / (std::wstring(base) + ext), ec);
        }
        std::atexit(ClearCachesOnExit);
        Log("caches: se borran al cerrar (clear_cache_on_exit)");
    }
    AuroraBackendConfig cfg{};
    cfg.app_name = "Sonic Heroes";
    cfg.window_width = g_settings.window_width;
    cfg.window_height = g_settings.window_height;
    // The game paces itself on the emulated 60 Hz retrace. A blocking host vsync inside the frame
    // halves the frame rate, so the swap chain uses a non-blocking tear-free mode (mailbox)
    // unless the user forces classic vsync.
    cfg.vsync = g_settings.vsync;
    cfg.start_fullscreen = g_settings.fullscreen;
    cfg.msaa = g_settings.msaa;
    cfg.backend = g_settings.renderer;
    cfg.force_untextured = GetEnvironmentVariableA("SH_UNTEXTURED", nullptr, 0) != 0;
    cfg.graphics_logging = GetEnvironmentVariableA("SH_GFX_LOG", nullptr, 0) != 0;
    char arg0[] = "SonicHeroes";
    char* argv[] = {arg0, nullptr};
    if (!dol_aurora_initialize(1, argv, &cfg))
        Fatal("Can't initialize the renderer (WebGPU)");
    {
        static const char* const kNames[] = {"auto", "d3d11", "d3d12", "metal", "vulkan", "opengl", "opengles", "webgpu", "null"};
        const int b = aurora_get_backend();
        Log("renderer: %s (pedido %s)", b >= 0 && b < 9 ? kNames[b] : "?", kNames[g_settings.renderer & 7]);
    }
    ModsMenuInit(exe_dir / "mods");
    if (g_settings.mods) {
        ModsLoadTextures(exe_dir / "mods");
        ModsLoadCheats(exe_dir / "mods", dol);
    }
    SettingsApplyRenderer();  // after the mods: the PC Settings art picks its HD title by them
    dol_platform_set_guest_address_resolver(ResolveGuest, nullptr);
    dol_platform_pad_init();

    SetMemoryCardPath(ExeDir() / "saves" / "MemoryCardA.raw");
    DevicesInit();
    Log("booting %08X", PPC_CONFIG_ENTRY);
    // Threaded GX (default): the game runs on its own thread and only queues GX FIFO bytes;
    // this thread (window/WebGPU owner) parses, renders and presents in parallel.
    // SH_GX_SINGLE_THREAD=1 keeps the old single-thread path.
    if (GetEnvironmentVariableA("SH_GX_SINGLE_THREAD", nullptr, 0) == 0) {
        dol_aurora_set_present_callback([] {
            PerfPresent();
            const auto t = std::chrono::steady_clock::now();
            SettingsUpdateFrame();
            PerfMenuMs(std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t).count());
        });
        SetThreadDescription(GetCurrentThread(), L"render");
        StartProfiler("render");  // this thread renders from here on
        dol_aurora_run_threaded(
            [](void*) -> int {
                ThreadsInit();  // this thread becomes the guest's fiber host
                SetThreadDescription(GetCurrentThread(), L"game");
                StartProfiler();
                try {
                    CallGuest(g_ctx, PPC_CONFIG_ENTRY);
                } catch (const std::exception& e) {
                    Fatal("unhandled exception: %s", e.what());
                }
                return 0;
            },
            nullptr, 16u << 20);
    } else {
        StartProfiler();
        CallGuest(g_ctx, PPC_CONFIG_ENTRY);
    }
    Log("entry point returned");
    dol_aurora_shutdown();
    return 0;
}
