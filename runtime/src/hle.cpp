// Native replacements (hle_*) and hooks (hook_*, run before the original body).
#include "runtime.h"

extern "C" {
#include "gxruntime/aurora_backend.h"
#include "gxruntime/platform.h"
}

#include <atomic>
#include <cstdlib>
#include <vector>
#include <chrono>
#include <cstdio>
#include <cmath>
#include <cstring>
#include <string>

#include <windows.h>

using namespace sh;

namespace {

// printf-style formatting over the guest calling convention (ints r4.., doubles f1..).
std::string FormatGuest(PPCContext& ctx, uint32_t fmt_ea, int first_gpr) {
    const std::string fmt = ReadCString(fmt_ea, 4096);
    std::string out;
    int gpr = first_gpr, fpr = 1;
    auto next_int = [&]() -> uint32_t { return gpr <= 10 ? ctx.r[gpr++] : 0; };
    for (size_t i = 0; i < fmt.size(); i++) {
        if (fmt[i] != '%') {
            out += fmt[i];
            continue;
        }
        size_t j = i + 1;
        std::string spec = "%";
        while (j < fmt.size() && std::strchr("-+ #0123456789.", fmt[j]))
            spec += fmt[j++];
        int longs = 0;
        while (j < fmt.size() && (fmt[j] == 'l' || fmt[j] == 'h')) {
            longs += fmt[j] == 'l';
            j++;
        }
        if (j >= fmt.size())
            break;
        const char conv = fmt[j];
        char buf[512];
        switch (conv) {
        case 'd':
        case 'i':
            if (longs >= 2) {
                const uint32_t hi = next_int(), lo = next_int();
                std::snprintf(buf, sizeof(buf), (spec + "lld").c_str(), (long long)((uint64_t)hi << 32 | lo));
            } else {
                std::snprintf(buf, sizeof(buf), (spec + "d").c_str(), (int32_t)next_int());
            }
            out += buf;
            break;
        case 'u':
        case 'x':
        case 'X':
        case 'o':
            std::snprintf(buf, sizeof(buf), (spec + conv).c_str(), next_int());
            out += buf;
            break;
        case 'p':
            std::snprintf(buf, sizeof(buf), "%08X", next_int());
            out += buf;
            break;
        case 'c':
            out += (char)next_int();
            break;
        case 's':
            std::snprintf(buf, sizeof(buf), (spec + "s").c_str(), ReadCString(next_int(), 400).c_str());
            out += buf;
            break;
        case 'f':
        case 'F':
        case 'e':
        case 'E':
        case 'g':
        case 'G':
            std::snprintf(buf, sizeof(buf), (spec + conv).c_str(), fpr <= 8 ? ctx.f[fpr++] : 0.0);
            out += buf;
            break;
        case '%':
            out += '%';
            break;
        default:
            out += spec + conv;
            break;
        }
        i = j;
    }
    return out;
}

void LogGuestText(std::string text) {
    while (!text.empty() && (text.back() == '\n' || text.back() == '\r'))
        text.pop_back();
    if (!text.empty())
        Log("[game] %s", text.c_str());
}

}  // namespace

void hle_OSReport(PPCContext& ctx, uint8_t*) { LogGuestText(FormatGuest(ctx, ctx.r[3], 4)); }

void hle_DBPrintf(PPCContext& ctx, uint8_t*) { LogGuestText(FormatGuest(ctx, ctx.r[3], 4)); }

void hle_OSPanic(PPCContext& ctx, uint8_t*) {
    const std::string file = ReadCString(ctx.r[3]);
    const std::string msg = FormatGuest(ctx, ctx.r[5], 6);
    Fatal("game panic %s:%u: %s", file.c_str(), ctx.r[4], msg.c_str());
}

void hle_PPCHalt(PPCContext& ctx, uint8_t*) { Fatal("PPCHalt (lr=%s)", SymbolName(ctx.lr)); }

void hle_OSResetSystem(PPCContext& ctx, uint8_t*) {
    Log("OSResetSystem(reset=%u, code=%08X, force_menu=%u): exiting", ctx.r[3], ctx.r[4], ctx.r[5]);
    MemoryCardFlush();
    ClearCachesOnExit();
    ExitProcess(0);
}

void hle_ICFlashInvalidate(PPCContext&, uint8_t*) {}

namespace gxruntime::gxcore {
extern float g_perspective_x_scale;
}

// RenderWare camera frustum (fn_8019C9DC builds it, then calls fn_80199E98 for the bounding
// box of its 8 corners). In widescreen the renderer widens the horizontal field of view by
// 1 / g_perspective_x_scale, so objects culled against the 4:3 frustum vanish at the sides:
// widen the left/right planes (camera+0x94, 6 x {normal, dist, closest-corner bytes}) and
// the corners (camera+0x124) by the same factor before the box is computed.
void hook_fn_80199E98(PPCContext& ctx, uint8_t* base) {
    if (ctx.lr != 0x8019CA28u)
        return;
    const float xs = gxruntime::gxcore::g_perspective_x_scale;
    if (!(xs < 0.999f) || xs < 0.1f)
        return;
    const double k = 1.0 / xs;
    const uint32_t cam = ctx.r[3] - 0x10Cu;
    auto ldf = [&](uint32_t a) {
        const uint32_t v = ppc_ld32(base, a);
        float f;
        std::memcpy(&f, &v, 4);
        return (double)f;
    };
    auto stf = [&](uint32_t a, double d) {
        const float f = (float)d;
        uint32_t v;
        std::memcpy(&v, &f, 4);
        ppc_st32(base, a, v);
    };
    double n[6][4];
    for (int i = 0; i < 6; ++i)
        for (int c = 0; c < 4; ++c)
            n[i][c] = ldf(cam + 0x94u + i * 0x14u + c * 4u);
    auto dot3 = [](const double* a, const double* b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; };
    // Near/far: the antiparallel pair. The other four pair up so that each pair's normal sum
    // lies along the view axis; the horizontal pair is the wider (less antiparallel) one.
    int nearp = -1;
    for (int i = 0; i < 6 && nearp < 0; ++i)
        for (int j = i + 1; j < 6; ++j)
            if (dot3(n[i], n[j]) < -0.999) {
                nearp = i;
                break;
            }
    if (nearp < 0)
        return;
    int side[4], ns = 0;
    for (int i = 0; i < 6; ++i)
        if (i != nearp && dot3(n[i], n[nearp]) > -0.999 && ns < 4)
            side[ns++] = i;
    if (ns != 4)
        return;
    static const int pairing[3][4] = {{0, 1, 2, 3}, {0, 2, 1, 3}, {0, 3, 1, 2}};
    double best = -1;
    int bp = 0;
    for (int p = 0; p < 3; ++p) {
        double score = 0;
        for (int h = 0; h < 2; ++h) {
            const double* a = n[side[pairing[p][h * 2]]];
            const double* b = n[side[pairing[p][h * 2 + 1]]];
            const double s[3] = {a[0] + b[0], a[1] + b[1], a[2] + b[2]};
            const double len = std::sqrt(dot3(s, s));
            if (len > 1e-9)
                score += std::fabs(dot3(s, n[nearp])) / len;
        }
        if (score > best) {
            best = score;
            bp = p;
        }
    }
    int a0 = side[pairing[bp][0]], b0 = side[pairing[bp][1]];
    int a1 = side[pairing[bp][2]], b1 = side[pairing[bp][3]];
    if (dot3(n[a1], n[b1]) > dot3(n[a0], n[b0])) {
        std::swap(a0, a1);
        std::swap(b0, b1);
    }
    const int pr = a0, pl = b0;  // horizontal pair (which one is right does not matter)
    // Right axis and the camera position along it, from the two planes (both pass through it).
    double rx[3] = {n[pr][0] - n[pl][0], n[pr][1] - n[pl][1], n[pr][2] - n[pl][2]};
    const double rlen = std::sqrt(dot3(rx, rx));
    if (rlen < 1e-9)
        return;
    const double cr = (n[pr][3] - n[pl][3]) / rlen;
    for (double& v : rx)
        v /= rlen;
    // Closest-corner bytes follow the normal signs: learn the rule from the existing planes.
    int8_t pos_byte[3] = {-1, -1, -1};
    for (int i = 0; i < 6; ++i)
        for (int c = 0; c < 3; ++c)
            if (pos_byte[c] < 0 && std::fabs(n[i][c]) > 0.05) {
                const uint8_t bv = base[cam + 0x94u + i * 0x14u + 0x10u + c];
                pos_byte[c] = (int8_t)(n[i][c] > 0 ? bv : (bv ? 0 : 1));
            }
    static int s_logged = 0;
    if (s_logged < 3 && std::getenv("SH_CULL_LOG") && std::fabs(dot3(n[pr], n[pl]) - dot3(n[a1], n[b1])) > 0.01) {
        ++s_logged;
        Log("cull: k=%.3f near=%d horiz=%d/%d dot=%.3f vert dot=%.3f", k, nearp, pr, pl, dot3(n[pr], n[pl]),
            dot3(n[a1], n[b1]));
    }
    const double al = (1.0 + k) / 2.0, be = (k - 1.0) / 2.0;
    const int planes[2][2] = {{pr, pl}, {pl, pr}};
    for (const auto& pp : planes) {
        const double* p = n[pp[0]];
        const double* q = n[pp[1]];
        double m[4];
        for (int c = 0; c < 4; ++c)
            m[c] = al * p[c] + be * q[c];
        const double len = std::sqrt(dot3(m, m));
        if (len < 1e-9)
            return;
        const uint32_t pa = cam + 0x94u + pp[0] * 0x14u;
        for (int c = 0; c < 4; ++c)
            stf(pa + c * 4u, m[c] / len);
        for (int c = 0; c < 3; ++c)
            if (pos_byte[c] >= 0)
                base[pa + 0x10u + c] = (uint8_t)(m[c] > 0 ? pos_byte[c] : (pos_byte[c] ? 0 : 1));
    }
    for (int i = 0; i < 8; ++i) {
        const uint32_t ca = cam + 0x124u + i * 12u;
        double p[3] = {ldf(ca), ldf(ca + 4), ldf(ca + 8)};
        const double x = dot3(p, rx) - cr;
        for (int c = 0; c < 3; ++c)
            stf(ca + c * 4u, p[c] + (k - 1.0) * x * rx[c]);
    }
}

// GXCopyDisp: everything drawn for this frame is in the EFB; show it before the copy/clear.
uint32_t g_present_count = 0;
void hook_GXCopyDisp(PPCContext& ctx, uint8_t* base) {
    sh::PerfGameFrame();
    sh::NoteFrameDrawn();
    sh::SyncGameLanguage();
    sh::ApplyHudMode();  // every frame: the goal / results screen switches the HUD to plain 4:3
#ifdef SH_DEBUG_TOOLS
    sh::DebugToolsFrame(ctx);
#endif
    {  // Debug: SH_MEMDUMP_DIR=<dir> SH_MEMDUMP="s1,s2,..." writes MEM1 (24 MB) at those seconds.
        static const char* dir = std::getenv("SH_MEMDUMP_DIR");
        static const char* when = std::getenv("SH_MEMDUMP");
        static const auto t0 = std::chrono::steady_clock::now();
        static size_t next = 0;
        if (dir != nullptr && when != nullptr) {
            std::vector<double> ts;
            for (const char* c = when; *c;) { ts.push_back(std::atof(c)); while (*c && *c != ',') ++c; if (*c) ++c; }
            const double t = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
            if (next < ts.size() && t >= ts[next]) {
                char path[512];
                std::snprintf(path, sizeof path, "%s/mem_%02zu.bin", dir, next);
                if (FILE* f = std::fopen(path, "wb")) { std::fwrite(base + 0x80000000ull, 1, 24u << 20, f); std::fclose(f); }
                Log("memdump %zu at %.1fs", next, t);
                ++next;
            }
        }
    }
    // Test aid: SH_FULL_BLAST=1 keeps the Team Blast gauge full (float at 0x80303D94; collecting a
    // ring adds 1.0) so automated runs can capture the gauge-full HUD and its Z prompt.
    static const bool full = std::getenv("SH_FULL_BLAST") != nullptr;
    if (full)
        ppc_st32(base, 0x80303D94u, 0x42C80000u);  // 100.0
    g_present_count++;
    if (dol_platform_available()) {
        dol_platform_present();
        if (!dol_aurora_gx_threaded())  // threaded: runs on the render thread at present
        {
            PerfPresent();
            SettingsUpdateFrame();
        }
    }
}

// The GP finishes instantly: raise PE "finish" (delivered once GXDrawDone re-enables interrupts).
// Threaded GX: like the real GP, PE "finish"/token fire once the render thread has consumed
// every command written so far (the game then reuses that memory). The game thread is not
// blocked meanwhile: other guest threads (audio, streaming) keep running, as on hardware.
void hook_GXDrawDone(PPCContext&, uint8_t*) {
    dol_aurora_gx_fence([](unsigned) { GpuFenceDone(false, 0); }, 0);
}

void hook_GXSetDrawSync(PPCContext& ctx, uint8_t*) {
    dol_aurora_gx_fence([](unsigned token) { GpuFenceDone(true, (uint16_t)token); }, ctx.r[3] & 0xFFFFu);
}

// RealMode(fn): runs a BAT/memory-config routine with translation off. Native memory needs none.
void hle_RealMode(PPCContext&, uint8_t*) {}

namespace sh {
void RelLinked(uint32_t header, uint32_t bss);
void RelUnlinked(uint32_t header);
}

// OSLink(module, bss): record where each section of the module lives before the guest relocates it.
void hook_OSLink(PPCContext& ctx, uint8_t*) { sh::RelLinked(ctx.r[3], ctx.r[4]); }
void hook_OSUnlink(PPCContext& ctx, uint8_t*) { sh::RelUnlinked(ctx.r[3]); }


#include <set>
// Diagnostics (SH_TRACE_PC): who goes to sleep, and alarms being armed.
namespace {
std::atomic<uint64_t> g_last_draw_tb{0};
bool g_drawn_since_tick = true;
}
void sh::NoteFrameDrawn() {
    g_last_draw_tb.store(sh::TimebaseNow(), std::memory_order_relaxed);
    g_drawn_since_tick = true;
}

// Loading without a picture: menu loads advance one step per game frame, and the game's
// per-frame tick (fn_8001D718: perf, VIWaitForRetrace, pads) waits a VI retrace even when the
// frame drew nothing, so on PC, with instant disc reads, title -> menus, file select and team
// select froze 4-6 frames (~66-85 ms). A tick that follows an undrawn frame makes the next
// retrace fire at once; drawn frames keep the real 60 Hz. (Also speeding CRI's file server,
// adxm_fs_proc, measured worse.) SH_REAL_LOAD_PACING=1 keeps the console pacing.
static void FastUndrawnFrame(PPCContext& ctx) {
    static const bool off = std::getenv("SH_REAL_LOAD_PACING") != nullptr;
    constexpr uint32_t kRetraceQueue = 0x8042CC84u;  // VI retrace queue (VIWaitForRetrace)
    constexpr uint32_t kFrameTickRet = 0x8001D738u;  // fn_8001D718 -> VIWaitForRetrace return address
    if (off || ctx.r[3] != kRetraceQueue)
        return;
    const uint32_t vi_frame = Read32(ctx.r[1]);  // VIWaitForRetrace's frame -> its caller's return address
    if (vi_frame < 0x80000000u || vi_frame >= 0x81800000u)
        return;
    const uint32_t caller = Read32(vi_frame + 4u);
    bool fast = false;
    if (caller == kFrameTickRet) {
        fast = !g_drawn_since_tick;
        g_drawn_since_tick = false;
    }
    static unsigned s_run = 0;  // consecutive early retraces, bounded
    if (fast && s_run < 600u) {
        ++s_run;
        sh::RequestEarlyRetrace();
    } else if (!fast) {
        s_run = 0;
    }
}

// CRI's file server thread is `while (act) { VIWaitForRetrace(); SVM_ExecSvrFs(); }`: one I/O step
// (open, request, completion...) per vsync, paced for a real drive. Disc reads complete instantly
// here, so each file still cost several frames of waiting (boot: ~28 retraces on a static screen).
// Before that thread sleeps on the retrace, run a few more server steps; retraces are untouched.
// SH_REAL_LOAD_PACING=1 or SH_CRI_FS_PACED=1 keeps one step per vsync.
static void FastCriFileServer(PPCContext& ctx) {
    static const bool off = std::getenv("SH_REAL_LOAD_PACING") != nullptr || std::getenv("SH_CRI_FS_PACED") != nullptr;
    static const int steps = [] {
        const char* v = std::getenv("SH_CRI_FS_STEPS");
        return v ? std::atoi(v) : 6;
    }();
    constexpr uint32_t kRetraceQueue = 0x8042CC84u;
    constexpr uint32_t kFsProcRet = 0x8021AF00u;  // adxm_fs_proc -> VIWaitForRetrace return address
    constexpr uint32_t kExecSvrFs = 0x80221C1Cu;  // SVM_ExecSvrFs (svm_exec_server(4))
    if (off || ctx.r[3] != kRetraceQueue)
        return;
    const uint32_t vi_frame = Read32(ctx.r[1]);
    if (vi_frame < 0x80000000u || vi_frame >= 0x81800000u || Read32(vi_frame + 4u) != kFsProcRet)
        return;
    for (int i = 0; i < steps; ++i) {
        PPCContext saved = ctx;
        ctx.lr = 0;
        sh::CallGuest(ctx, kExecSvrFs);
        ctx = saved;
    }
}

void hook_OSSleepThread(PPCContext& ctx, uint8_t*) {
    FastUndrawnFrame(ctx);
    FastCriFileServer(ctx);
    static bool trace = std::getenv("SH_TRACE_PC") != nullptr;
    static std::set<uint64_t> seen;
    if (trace && seen.insert((uint64_t)ctx.lr << 32 | ctx.r[3]).second) {
        const uint32_t sp1 = Read32(ctx.r[1]);
        const uint32_t sp2 = sp1 ? Read32(sp1) : 0;
        Log("OSSleepThread(queue %08X) from %08X %s <- %08X <- %08X", ctx.r[3], ctx.lr, SymbolName(ctx.lr),
            sp1 ? Read32(sp1 + 4) : 0, sp2 ? Read32(sp2 + 4) : 0);
    }
}
void hook_OSSetAlarm(PPCContext& ctx, uint8_t*) {
    static bool trace = std::getenv("SH_TRACE_PC") != nullptr;
    static std::set<uint32_t> seen;
    if (trace && seen.insert(ctx.lr).second)
        Log("OSSetAlarm(ticks %08X%08X) from %s", ctx.r[5], ctx.r[6], SymbolName(ctx.lr));
}

