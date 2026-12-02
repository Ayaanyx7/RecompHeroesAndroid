// Frame-time monitor: writes perf.log next to the game with every hitch (a game or render frame
// longer than kSpikeMs) and a one-line summary for each second that dropped below 58 fps, with
// what happened in it (pipelines compiled, texture upload, REL linked, game mode). Cheap: two
// clock reads per frame, output only on hitches.
#include "runtime.h"

#include <algorithm>
#include <atomic>
#include <cstdarg>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#else
#include <time.h>
#endif

struct AuroraStatsPerf { uint32_t queued, created, draws, merged, vert, uni, idx, stor, tex; };
extern "C" const AuroraStatsPerf* aurora_get_stats();
extern "C" void sh_texture_perf_take(unsigned* count, double ms[3]);
extern "C" void dol_aurora_perf_take(double ms[2]);
extern "C" void dol_aurora_fence_perf_take(unsigned* count, double* total_ms, double* max_ms);
extern "C" void sh_pipeline_perf_take(unsigned* count, double* totalMs, double* maxMs);
extern "C" unsigned sh_uber_draws_take();  // draws drawn with the ubershader (hybrid mode)

namespace sh {
namespace {
// CPU seconds used by the calling thread / the whole process (perf.log SH_PERF_AVG).
void CpuSeconds(double& thread_s, double& process_s) {
#ifdef _WIN32
    FILETIME c, e, k, u;
    auto sec = [](const FILETIME& f) { return ((uint64_t(f.dwHighDateTime) << 32) | f.dwLowDateTime) * 1e-7; };
    thread_s = GetThreadTimes(GetCurrentThread(), &c, &e, &k, &u) ? sec(k) + sec(u) : 0.0;
    process_s = GetProcessTimes(GetCurrentProcess(), &c, &e, &k, &u) ? sec(k) + sec(u) : 0.0;
#else
    timespec ts;
    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &ts);
    thread_s = ts.tv_sec + ts.tv_nsec * 1e-9;
    clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &ts);
    process_s = ts.tv_sec + ts.tv_nsec * 1e-9;
#endif
}
using Clock = std::chrono::steady_clock;
constexpr double kSpikeMs = 25.0;
const Clock::time_point g_t0 = Clock::now();
std::mutex g_mu;
FILE* g_file = nullptr;
std::atomic<uint32_t> g_last_created{0};
char g_rel[32] = "-";
double g_menu_ms = 0;  // SettingsUpdateFrame (PC menu, previews) of the previous present

double Now() { return std::chrono::duration<double>(Clock::now() - g_t0).count(); }

FILE* File() {
    if (g_file == nullptr) {
        g_file = std::fopen("perf.log", "w");
        if (g_file != nullptr)
            std::fprintf(g_file, "# t(s) hilo ms | pipes=compilados en el frame (en cola) tex=KB subidos | rel modo\n");
    }
    return g_file;
}

void Line(const char* fmt, ...) {
    std::lock_guard lock{g_mu};
    FILE* f = File();
    if (f == nullptr)
        return;
    va_list ap;
    va_start(ap, fmt);
    std::vfprintf(f, fmt, ap);
    va_end(ap);
    std::fputc('\n', f);
    std::fflush(f);
}

struct Second {
    double start = 0, worst = 0;
    int frames = 0, hitches = 0;
    uint32_t pipes = 0;
};

void Track(Second& s, const char* who, double t, double ms, uint32_t pipes) {
    if (s.start == 0)
        s.start = t;
    ++s.frames;
    s.pipes += pipes;
    if (ms > s.worst)
        s.worst = ms;
    if (ms > kSpikeMs)
        ++s.hitches;
    if (t - s.start >= 1.0) {
        const double fps = s.frames / (t - s.start);
        if (fps < 58.0 || s.hitches > 0)
            Line("%8.2f %s seg: %.0f fps, peor %.1f ms, %d tirones, pipes %u | %s", t, who, fps, s.worst, s.hitches,
                 s.pipes, g_rel);
        s = Second{};
        s.start = t;
    }
}
}  // namespace

void PerfRel(const char* what, const char* name) {
    std::snprintf(g_rel, sizeof g_rel, "%s", name);
    Line("%8.2f ---- %s %s", Now(), what, name);
}

double g_game_last = 0;
int g_stall_dumps = 0;

// Game thread idle loop: true when no guest frame for 30 ms, then every 100 ms of the same stall
// (5 dumps at most) so a long wait shows how it evolves. Logs the stall length as a header.
bool PerfStallCheck() {
    if (g_game_last == 0 || g_stall_dumps >= 5)
        return false;
    const double ms = (Now() - g_game_last) * 1000.0;
    if (ms < 30.0 + 100.0 * g_stall_dumps)
        return false;
    ++g_stall_dumps;
    Line("%8.2f parada %.0f ms sin frame del juego, todos los hilos dormidos:", Now(), ms);
    return true;
}

void PerfText(const char* text) { Line("%8.2f        %s", Now(), text); }

double PerfSeconds() { return Now(); }

// Game thread, once per guest frame (GXCopyDisp).
void PerfGameFrame() {
    static double last = 0;
    static Second sec;
    const double t = Now();
    if (last != 0) {
        const double ms = (t - last) * 1000.0;
        // VI retraceCount (r13-0x60E4, bumped by the VI interrupt): a long frame spanning several
        // retraces with no GXCopyDisp = the game waiting on VI itself (VIWaitForRetrace loops).
        const uint32_t retrace = Read32(0x80432D60u - 0x60E4u);
        static uint32_t last_retrace = 0;
        static double last_idle = 0;
        const double idle = GuestIdleSeconds();
        uint32_t dvd_reads = 0;
        double dvd_ms = 0;
        DvdPerfTake(&dvd_reads, &dvd_ms);
        unsigned fences = 0;
        double fence_ms = 0, fence_max = 0;
        dol_aurora_fence_perf_take(&fences, &fence_ms, &fence_max);
        if (ms > kSpikeMs) {
            const uint32_t ms_ptr = Read32(0x8042C180u);
            Line("%8.2f juego  %6.1f ms | retraces %u | ocioso %.1f ms | dvd %u lect %.1f ms | vallas %u %.1f ms (peor %.1f) | %s modo %u action %u",
                 t, ms, retrace - last_retrace, (idle - last_idle) * 1000.0, dvd_reads, dvd_ms, fences, fence_ms,
                 fence_max, g_rel, ms_ptr ? Read32(ms_ptr + 0x38u) : 99u, Read32(0x8029C31Cu));
        }
        // SH_PERF_FENCES=1: every 60 guest frames, fence count and issue->done latency (steady state).
        static const bool fence_log = std::getenv("SH_PERF_FENCES") != nullptr;
        if (fence_log) {
            static unsigned acc_n = 0, acc_frames = 0;
            static double acc_ms = 0, acc_max = 0;
            acc_n += fences;
            acc_ms += fence_ms;
            if (fence_max > acc_max)
                acc_max = fence_max;
            if (++acc_frames == 60) {
                Line("%8.2f vallas 60 frames: %u, total %.1f ms, media %.3f ms, peor %.2f | %s", t, acc_n, acc_ms,
                     acc_n ? acc_ms / acc_n : 0.0, acc_max, g_rel);
                acc_n = acc_frames = 0;
                acc_ms = acc_max = 0;
            }
        }
        // SH_PERF_AVG=1: every second, the game thread's average busy time per frame (frame time
        // minus guest idle), to compare screens on slow CPUs (Steam Deck story select).
        static const bool avg_log = std::getenv("SH_PERF_AVG") != nullptr;
        if (avg_log) {
            static double a_start = 0, a_busy = 0, a_max = 0;
            static unsigned a_n = 0;
            const double busy = ms - (idle - last_idle) * 1000.0;
            a_busy += busy;
            a_max = busy > a_max ? busy : a_max;
            ++a_n;
            if (a_start == 0)
                a_start = t;
            if (t - a_start >= 1.0) {
                static double last_th = 0, last_pr = 0, last_t = 0;
                double th, pr;
                CpuSeconds(th, pr);
                const double span = last_t ? t - last_t : 0.0;
                Line("%8.2f media  juego %u frames, ocupado %.2f ms (peor %.2f) | cpu hilo %.0f%% proceso %.0f%% | %s", t,
                     a_n, a_busy / a_n, a_max, span > 0 ? (th - last_th) * 100.0 / span : 0.0,
                     span > 0 ? (pr - last_pr) * 100.0 / span : 0.0, g_rel);
                last_th = th;
                last_pr = pr;
                last_t = t;
                a_start = t;
                a_busy = a_max = 0;
                a_n = 0;
            }
        }
        last_retrace = retrace;
        last_idle = idle;
        Track(sec, "juego ", t, ms, 0);
    }
    last = t;
    g_game_last = t;
    g_stall_dumps = 0;
}

void PerfMenuMs(double ms) { g_menu_ms += ms; }

uint32_t PipelinesQueued() {
    const AuroraStatsPerf* st = aurora_get_stats();
    return st ? st->queued : 0;
}

// Render thread, once per presented frame.
void PerfPresent() {
    static double last = 0;
    static Second sec;
    const double t = Now();
    const AuroraStatsPerf* st = aurora_get_stats();
    const uint32_t created = st ? st->created : 0;
    const uint32_t pipes = created - g_last_created.exchange(created);
    unsigned ntex = 0;
    double tms[3] = {};
    sh_texture_perf_take(&ntex, tms);
    double rms[2] = {};
    dol_aurora_perf_take(rms);
    const double menu = g_menu_ms;
    g_menu_ms = 0;
    // Burst wall time: from the queue leaving 0 until it drains (frame resolution).
    static double q_start = 0;
    static uint32_t q_peak = 0;
    const uint32_t queued = st ? st->queued : 0;
    if (queued != 0) {
        if (q_start == 0)
            q_start = t;
        if (queued > q_peak)
            q_peak = queued;
    } else if (q_start != 0) {
        Line("%8.2f pipes  cola vaciada: pico %u, %.0f ms | %s", t, q_peak, (t - q_start) * 1000.0, g_rel);
        q_start = 0;
        q_peak = 0;
    }
    // Pipeline compiles finished (queue -> ready), flushed every 0.5 s while any land.
    static unsigned pn = 0, uber_draws = 0;
    static double ptotal = 0, pmax = 0, pstart = 0;
    uber_draws += sh_uber_draws_take();
    {
        unsigned n = 0;
        double total = 0, mx = 0;
        sh_pipeline_perf_take(&n, &total, &mx);
        if (n != 0) {
            if (pn == 0)
                pstart = t;
            pn += n;
            ptotal += total;
            if (mx > pmax)
                pmax = mx;
        }
        if (pn != 0 && t - pstart >= 0.5) {
            Line("%8.2f pipes  %u listos en %.0f ms | media %.1f ms, peor %.1f ms | cola %u | uber %u draws | %s", t,
                 pn, (t - pstart) * 1000.0, ptotal / pn, pmax, st ? st->queued : 0, uber_draws, g_rel);
            pn = 0;
            uber_draws = 0;
            ptotal = pmax = 0;
        }
    }
    if (last != 0) {
        const double ms = (t - last) * 1000.0;
        if (ms > kSpikeMs)
            Line("%8.2f render %6.1f ms | pipes=%u (%u) tex=%uKB draws=%u | texnuevas=%u decode %.1f repl %.1f subida %.1f | parse %.1f present %.1f menu %.1f ms | %s",
                 t, ms, pipes, st ? st->queued : 0, st ? st->tex / 1024u : 0, st ? st->draws : 0, ntex, tms[0], tms[1],
                 tms[2], rms[0], rms[1], menu, g_rel);
        Track(sec, "render", t, ms, pipes);
        static const bool avg_log = std::getenv("SH_PERF_AVG") != nullptr;
        if (avg_log) {
            static double a_start = 0, a_parse = 0, a_present = 0, a_menu = 0, a_max = 0;
            static unsigned a_n = 0, a_draws = 0, a_long = 0, a_short = 0;
            // Frame staging buffers (GPU-mapped, fixed size): peak use this second, % of capacity
            // (verts 24 MB, uniforms 12 MB, indices 8 MB, storage 8 MB). Near 100 = draws dropped.
            static double b_v = 0, b_u = 0, b_i = 0, b_s = 0;
            if (st) {
                b_v = std::max(b_v, st->vert * 100.0 / 25165824.0);
                b_u = std::max(b_u, st->uni * 100.0 / 12582912.0);
                b_i = std::max(b_i, st->idx * 100.0 / 8388608.0);
                b_s = std::max(b_s, st->stor * 100.0 / 8388608.0);
            }
            {  // pacing at 60 on a 180 Hz display: presents not 3 refreshes apart (judder)
                static long long s_slot = -1;
                const long long slot = static_cast<long long>(t * 180.0);
                a_long += (s_slot >= 0 && slot - s_slot != 3) ? 1u : 0u;
                s_slot = slot;
            }
            a_short += (ms < 14.0 || ms > 19.4) ? 1u : 0u;  // interval off 16.7 by >2.7 ms
            a_parse += rms[0];
            a_present += rms[1];
            a_menu += menu;
            a_max = rms[0] + rms[1] > a_max ? rms[0] + rms[1] : a_max;
            a_draws += st ? st->draws : 0;
            ++a_n;
            if (a_start == 0)
                a_start = t;
            if (t - a_start >= 1.0) {
                Line("%8.2f media  render %u presents (judder180 %u, off %u), parse %.2f present %.2f menu %.2f ms (peor %.2f), draws %u | buf v%.0f%% u%.0f%% i%.0f%% s%.0f%% | %s",
                     t, a_n, a_long, a_short, a_parse / a_n, a_present / a_n, a_menu / a_n, a_max, a_draws / a_n, b_v,
                     b_u, b_i, b_s, g_rel);
                b_v = b_u = b_i = b_s = 0;
                a_start = t;
                a_parse = a_present = a_menu = a_max = 0;
                a_n = a_draws = a_long = a_short = 0;
            }
        }
    }
    last = t;
}
}  // namespace sh
