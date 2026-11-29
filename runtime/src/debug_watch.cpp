// Debug aid (SH_WATCH=<guest hex address>[,<len 1|2|4>]): hardware write watchpoint on a guest
// address, armed on the guest host thread once the game's Options screen is up. Each distinct
// writer is logged once with its recompiled function and generated source line (needs the PDB).
#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#include <dbghelp.h>

#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <map>

#include "runtime.h"

namespace sh {
namespace {
HANDLE g_thread = nullptr;
uint32_t g_addr = 0, g_len = 4;
bool g_armed = false;
constexpr int kRing = 256;
std::atomic<uint32_t> g_head{0};
uint64_t g_rip[kRing];
uint32_t g_tail = 0;
std::map<uint64_t, uint32_t> g_seen;

LONG CALLBACK Handler(EXCEPTION_POINTERS* e) {
    if (e->ExceptionRecord->ExceptionCode != EXCEPTION_SINGLE_STEP || (e->ContextRecord->Dr6 & 1) == 0)
        return EXCEPTION_CONTINUE_SEARCH;
    const uint32_t h = g_head.fetch_add(1);
    g_rip[h % kRing] = e->ContextRecord->Rip;
    e->ContextRecord->Dr6 = 0;
    return EXCEPTION_CONTINUE_EXECUTION;
}

void Arm() {
    CONTEXT c{};
    c.ContextFlags = CONTEXT_DEBUG_REGISTERS;
    if (SuspendThread(g_thread) == (DWORD)-1)
        return;
    if (GetThreadContext(g_thread, &c)) {
        c.Dr0 = reinterpret_cast<DWORD64>(g_base) + g_addr;
        const DWORD64 len = g_len == 1 ? 0 : g_len == 2 ? 1 : 3;
        c.Dr7 = 1 | (1ull << 16) | (len << 18);  // L0, write, length
        SetThreadContext(g_thread, &c);
    }
    ResumeThread(g_thread);
    Log("watch: armed on %08X len %u", g_addr, g_len);
}
}  // namespace

void DebugWatchInit() {
    const char* env = std::getenv("SH_WATCH");
    if (env == nullptr)
        return;
    g_addr = (uint32_t)std::strtoul(env, nullptr, 16);
    if (const char* c = std::strchr(env, ','))
        g_len = (uint32_t)std::atoi(c + 1);
    DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &g_thread, 0, FALSE,
                    DUPLICATE_SAME_ACCESS);
    AddVectoredExceptionHandler(1, Handler);
}

void DebugWatchFrame(bool options) {
    if (g_thread == nullptr)
        return;
    static const bool s_early = std::getenv("SH_WATCH_EARLY") != nullptr;  // arm on the first frame
    if (!g_armed && (options || s_early)) {
        g_armed = true;
        SymSetOptions(SYMOPT_LOAD_LINES | SYMOPT_UNDNAME);
        SymInitialize(GetCurrentProcess(), nullptr, TRUE);
        Arm();
    }
    const uint32_t head = g_head.load();
    for (; g_tail != head; ++g_tail) {
        const uint64_t rip = g_rip[g_tail % kRing];
        if (g_seen[rip]++ != 0)
            continue;
        alignas(SYMBOL_INFO) char buf[sizeof(SYMBOL_INFO) + 256];
        auto* si = reinterpret_cast<SYMBOL_INFO*>(buf);
        si->SizeOfStruct = sizeof(SYMBOL_INFO);
        si->MaxNameLen = 255;
        DWORD64 disp = 0;
        const char* name = SymFromAddr(GetCurrentProcess(), rip, &disp, si) ? si->Name : "?";
        IMAGEHLP_LINE64 line{};
        line.SizeOfStruct = sizeof line;
        DWORD ldisp = 0;
        const bool hasLine = SymGetLineFromAddr64(GetCurrentProcess(), rip, &ldisp, &line) != FALSE;
        Log("watch: write %08X by %s+0x%llX  %s:%lu  now=%08X", g_addr, name, (unsigned long long)disp,
            hasLine ? line.FileName : "", hasLine ? line.LineNumber : 0, Read32(g_addr & ~3u));
    }
}

}  // namespace sh
#else
#include "runtime.h"
// Linux: no hardware watchpoints (SH_WATCH is a Windows debug aid).
namespace sh {
void DebugWatchInit() {}
void DebugWatchFrame(bool) {}
}  // namespace sh
#endif
