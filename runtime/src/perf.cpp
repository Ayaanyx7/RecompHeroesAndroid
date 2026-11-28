// Frame-time monitor: writes perf.log next to the game with every hitch (a game or render frame
// longer than kSpikeMs) and a one-line summary for each second that dropped below 58 fps, with
// what happened in it (pipelines compiled, texture upload, REL linked, game mode). Cheap: two
// clock reads per frame, output only on hitches.
#include "runtime.h"

#include <atomic>
#include <cstdarg>
#include <chrono>
#include <cstdio>
#include <mutex>

struct AuroraStatsPerf { uint32_t queued, created, draws, merged, vert, uni, idx, stor, tex; };
extern "C" const AuroraStatsPerf* aurora_get_stats();

namespace sh {
namespace {
using Clock = std::chrono::steady_clock;
constexpr double kSpikeMs = 25.0;
const Clock::time_point g_t0 = Clock::now();
std::mutex g_mu;
FILE* g_file = nullptr;
std::atomic<uint32_t> g_last_created{0};
char g_rel[32] = "-";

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

// Game thread, once per guest frame (GXCopyDisp).
void PerfGameFrame() {
    static double last = 0;
    static Second sec;
    const double t = Now();
    if (last != 0) {
        const double ms = (t - last) * 1000.0;
        if (ms > kSpikeMs) {
            const uint32_t ms_ptr = Read32(0x8042C180u);
            Line("%8.2f juego  %6.1f ms | %s modo %u action %u", t, ms, g_rel, ms_ptr ? Read32(ms_ptr + 0x38u) : 99u,
                 Read32(0x8029C31Cu));
        }
        Track(sec, "juego ", t, ms, 0);
    }
    last = t;
}

// Render thread, once per presented frame.
void PerfPresent() {
    static double last = 0;
    static Second sec;
    const double t = Now();
    const AuroraStatsPerf* st = aurora_get_stats();
    const uint32_t created = st ? st->created : 0;
    const uint32_t pipes = created - g_last_created.exchange(created);
    if (last != 0) {
        const double ms = (t - last) * 1000.0;
        if (ms > kSpikeMs)
            Line("%8.2f render %6.1f ms | pipes=%u (%u) tex=%uKB draws=%u | %s", t, ms, pipes, st ? st->queued : 0,
                 st ? st->tex / 1024u : 0, st ? st->draws : 0, g_rel);
        Track(sec, "render", t, ms, pipes);
    }
    last = t;
}
}  // namespace sh
