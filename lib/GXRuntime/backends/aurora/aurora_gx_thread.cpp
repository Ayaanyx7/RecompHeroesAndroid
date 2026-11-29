// SPDX-License-Identifier: GPL-3.0-or-later
// Threaded GX: the game thread only appends FIFO bytes to chunks; the thread
// that owns the window (and WebGPU/SDL) parses them through the retail
// frontend + gxcore and presents. The game may run at most one frame ahead.
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#else
#include <pthread.h>
#endif

#include "aurora_backend_private.h"

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <condition_variable>
#include <cstdio>
#include <deque>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

extern "C" void aurora_backend_present_impl(void);

namespace gx_aurora {
namespace {

enum class GxEventType : std::uint8_t { Present, DisplayList, Sync, Fence };

struct GxEvent {
    std::size_t fifo_offset;
    GxEventType type;
    std::size_t data_offset;
    std::size_t data_size;
    std::uint64_t sync_id;
    void (*fence_cb)(std::uint32_t) = nullptr;
    std::int64_t issued_ns = 0;  // Fence: steady_clock time the game issued it (perf.log latency)
};

struct GxChunk {
    std::vector<std::uint8_t> fifo;
    std::vector<std::uint8_t> data;
    std::vector<GxEvent> events;
};

// Publish mid-frame once this much FIFO is buffered so parsing overlaps the
// game producing the rest of the frame. Small: RenderWare waits on draw-sync
// tokens (GXSetDrawSync + GXReadDrawSync spin) ~3 times per frame, and each
// wait lasts as long as the render thread needs to parse the unpublished
// backlog. 48 KB: 1.27 ms per wait (3.8 ms/frame of game-thread spinning in
// Seaside Hill); 8 KB: 0.11 ms (0.32 ms/frame), less total CPU too.
constexpr std::size_t kPublishBytes = 8 * 1024;
// SH_GX_PUBLISH_KB overrides the mid-frame publish size (tuning).
const std::size_t g_publish_bytes = [] {
    const char* v = std::getenv("SH_GX_PUBLISH_KB");
    const long kb = v ? std::strtol(v, nullptr, 10) : 0;
    return kb > 0 && kb <= 256 ? static_cast<std::size_t>(kb) * 1024u : kPublishBytes;
}();

std::mutex g_mutex;
std::condition_variable g_ready_cv;   // render thread waits for chunks
std::condition_variable g_space_cv;   // game thread waits for frames/syncs
std::deque<std::unique_ptr<GxChunk>> g_ready;
std::vector<std::unique_ptr<GxChunk>> g_free;
std::unique_ptr<GxChunk> g_cur;  // game-thread owned
int g_frames_in_flight = 0;
std::uint64_t g_sync_issued = 0;
std::uint64_t g_sync_done = 0;
bool g_game_done = false;
std::atomic<bool> g_active{false};
std::thread::id g_render_thread;
void (*g_present_callback)() = nullptr;
// perf.log: render-thread time split: GX parse+draw (feed), present (aurora end frame + swap).
double g_perf_ms[2] = {};
// perf.log: fences (GXSetDrawSync / GXDrawDone) completed, total and worst issue->done latency.
std::atomic<std::uint32_t> g_fence_count{0};
std::atomic<std::uint64_t> g_fence_total_us{0};
std::atomic<std::uint64_t> g_fence_max_us{0};

std::unique_ptr<GxChunk> take_free_locked() {
    if (!g_free.empty()) {
        auto c = std::move(g_free.back());
        g_free.pop_back();
        return c;
    }
    auto c = std::make_unique<GxChunk>();
    c->fifo.reserve(g_publish_bytes + 4096);
    return c;
}

void publish() {
    std::lock_guard lk(g_mutex);
    g_ready.push_back(std::move(g_cur));
    g_cur = take_free_locked();
    g_ready_cv.notify_one();
}

// The frontend records at most DOL_GX_RECOMP_MAX_TRACE_EVENTS events per
// flush (excess is dropped silently), so feed it in small pieces.
constexpr std::size_t kFeedPiece = 1024;

void feed_piece(const std::uint8_t* p, std::size_t n);

void feed(const std::uint8_t* p, std::size_t n) {
    while (n != 0) {
        const std::size_t k = n < kFeedPiece ? n : kFeedPiece;
        feed_piece(p, k);
        p += k;
        n -= k;
    }
}

void feed_piece(const std::uint8_t* p, std::size_t n) {
    if (n == 0 || g_shadow_frontend_failed)
        return;
    const std::span<const std::uint8_t> bytes(p, n);
    if (!g_shadow_frontend.write_fifo(bytes) || !g_shadow_frontend.flush(&g_core_sink)) {
        g_shadow_frontend_failed = true;
        std::fprintf(stderr,
                     "[gx-core] frontend rejected FIFO: %s (opcode=0x%02X offset=%llu); consumer=%s\n",
                     g_shadow_frontend.last_error() != nullptr ? g_shadow_frontend.last_error() : "none",
                     static_cast<unsigned>(g_shadow_frontend.last_error_opcode()),
                     static_cast<unsigned long long>(g_shadow_frontend.last_error_offset()),
                     g_core_sink.failure_reason() != nullptr ? g_core_sink.failure_reason() : "none");
    }
}

using PerfClock = std::chrono::steady_clock;
double ms_since(PerfClock::time_point t) { return std::chrono::duration<double, std::milli>(PerfClock::now() - t).count(); }

void process(GxChunk& c) {
    std::size_t pos = 0;
    for (const GxEvent& ev : c.events) {
        {
            const auto t = PerfClock::now();
            feed(c.fifo.data() + pos, ev.fifo_offset - pos);
            g_perf_ms[0] += ms_since(t);
        }
        pos = ev.fifo_offset;
        switch (ev.type) {
        case GxEventType::Present: {
            const auto t = PerfClock::now();
            aurora_backend_present_impl();
            g_perf_ms[1] += ms_since(t);
            if (g_present_callback)
                g_present_callback();
        }
            {
                std::lock_guard lk(g_mutex);
                --g_frames_in_flight;
            }
            g_space_cv.notify_all();
            break;
        case GxEventType::DisplayList:
            shadow_frontend_call_display_list(c.data.data() + ev.data_offset,
                                              static_cast<u32>(ev.data_size));
            break;
        case GxEventType::Fence: {
            if (ev.fence_cb)
                ev.fence_cb(static_cast<std::uint32_t>(ev.sync_id));
            const auto now = PerfClock::now().time_since_epoch();
            const std::uint64_t us =
                static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(now).count() -
                                           ev.issued_ns) / 1000u;
            g_fence_count.fetch_add(1, std::memory_order_relaxed);
            g_fence_total_us.fetch_add(us, std::memory_order_relaxed);
            std::uint64_t prev = g_fence_max_us.load(std::memory_order_relaxed);
            while (us > prev && !g_fence_max_us.compare_exchange_weak(prev, us, std::memory_order_relaxed)) {
            }
            break;
        }
        case GxEventType::Sync:
            {
                std::lock_guard lk(g_mutex);
                g_sync_done = ev.sync_id;
            }
            g_space_cv.notify_all();
            break;
        }
    }
    const auto t = PerfClock::now();
    feed(c.fifo.data() + pos, c.fifo.size() - pos);
    g_perf_ms[0] += ms_since(t);
}

}  // namespace

bool gx_thread_active() { return g_active.load(std::memory_order_relaxed); }

void gx_thread_write(u64 value, u8 size) {
    std::vector<std::uint8_t>& f = g_cur->fifo;
    std::uint8_t be[8];
    for (unsigned i = 0; i < size; ++i)
        be[i] = static_cast<std::uint8_t>(value >> ((size - 1u - i) * 8u));
    f.insert(f.end(), be, be + size);  // capacity reserved: no zero-fill, no realloc
    if (f.size() >= g_publish_bytes)
        publish();
}

void gx_thread_display_list(const void* data, u32 size) {
    GxChunk& c = *g_cur;
    const std::size_t off = c.data.size();
    c.data.insert(c.data.end(), static_cast<const std::uint8_t*>(data),
                  static_cast<const std::uint8_t*>(data) + size);
    c.events.push_back({c.fifo.size(), GxEventType::DisplayList, off, size, 0});
}

void gx_thread_present() {
    g_cur->events.push_back({g_cur->fifo.size(), GxEventType::Present, 0, 0, 0});
    {
        std::lock_guard lk(g_mutex);
        ++g_frames_in_flight;
    }
    publish();
    // Allow one frame in flight: the game builds frame N+1 while N renders.
    std::unique_lock lk(g_mutex);
    g_space_cv.wait(lk, [] { return g_frames_in_flight <= 1 || g_should_quit; });
}

void gx_thread_sync() {
    std::uint64_t id;
    {
        std::lock_guard lk(g_mutex);
        id = ++g_sync_issued;
    }
    g_cur->events.push_back({g_cur->fifo.size(), GxEventType::Sync, 0, 0, id});
    publish();
    std::unique_lock lk(g_mutex);
    g_space_cv.wait(lk, [id] { return g_sync_done >= id || g_should_quit; });
}

void gx_thread_fence(void (*cb)(std::uint32_t), std::uint32_t arg) {
    const std::int64_t ns =
        std::chrono::duration_cast<std::chrono::nanoseconds>(PerfClock::now().time_since_epoch()).count();
    g_cur->events.push_back({g_cur->fifo.size(), GxEventType::Fence, 0, 0, arg, cb, ns});
    publish();
}

}  // namespace gx_aurora

extern "C" {

void dol_aurora_gx_fence(void (*callback)(unsigned), unsigned arg) {
    if (gx_aurora::gx_thread_active() && std::this_thread::get_id() != gx_aurora::g_render_thread)
        gx_aurora::gx_thread_fence(reinterpret_cast<void (*)(std::uint32_t)>(callback), arg);
    else
        callback(arg);
}

void dol_aurora_set_present_callback(void (*callback)(void)) { gx_aurora::g_present_callback = callback; }

void dol_aurora_fence_perf_take(unsigned* count, double* total_ms, double* max_ms) {
    *count = gx_aurora::g_fence_count.exchange(0, std::memory_order_relaxed);
    *total_ms = static_cast<double>(gx_aurora::g_fence_total_us.exchange(0, std::memory_order_relaxed)) / 1000.0;
    *max_ms = static_cast<double>(gx_aurora::g_fence_max_us.exchange(0, std::memory_order_relaxed)) / 1000.0;
}

void dol_aurora_perf_take(double ms[2]) {
    for (int i = 0; i < 2; ++i) {
        ms[i] = gx_aurora::g_perf_ms[i];
        gx_aurora::g_perf_ms[i] = 0.0;
    }
}

bool dol_aurora_gx_threaded(void) { return gx_aurora::gx_thread_active(); }

void dol_aurora_gx_sync(void) {
    if (gx_aurora::gx_thread_active() && std::this_thread::get_id() != gx_aurora::g_render_thread)
        gx_aurora::gx_thread_sync();
}

int dol_aurora_run_threaded(int (*game_main)(void*), void* user, unsigned stack_size) {
    using namespace gx_aurora;
    g_render_thread = std::this_thread::get_id();
    {
        std::lock_guard lk(g_mutex);
        g_cur = take_free_locked();
    }
    g_active = true;
    int result = 0;
    struct Args {
        int (*fn)(void*);
        void* user;
        int* result;
    } args{game_main, user, &result};
    static constexpr auto kGameThread = [](Args* a) {
        *a->result = a->fn(a->user);
        {
            std::lock_guard lk(g_mutex);
            g_game_done = true;
        }
        g_ready_cv.notify_one();
    };
#ifdef _WIN32
    HANDLE game = CreateThread(
        nullptr, stack_size,
        [](LPVOID p) -> DWORD {
            kGameThread(static_cast<Args*>(p));
            return 0;
        },
        &args, STACK_SIZE_PARAM_IS_A_RESERVATION, nullptr);
    if (game == nullptr) {
        g_active = false;
        return game_main(user);
    }
#else
    pthread_t game;
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    if (stack_size != 0)
        pthread_attr_setstacksize(&attr, stack_size);
    const int err = pthread_create(
        &game, &attr,
        [](void* p) -> void* {
            kGameThread(static_cast<Args*>(p));
            return nullptr;
        },
        &args);
    pthread_attr_destroy(&attr);
    if (err != 0) {
        g_active = false;
        return game_main(user);
    }
#endif
    auto last_present = std::chrono::steady_clock::now();
    for (;;) {
        std::unique_ptr<GxChunk> c;
        {
            std::unique_lock lk(g_mutex);
            g_ready_cv.wait_for(lk, std::chrono::milliseconds(50),
                                [] { return !g_ready.empty() || g_game_done; });
            if (!g_ready.empty()) {
                c = std::move(g_ready.front());
                g_ready.pop_front();
            } else if (g_game_done) {
                break;
            }
        }
        if (!c) {
            // No frames (loading): keep the window responsive.
            if (std::chrono::steady_clock::now() - last_present > std::chrono::milliseconds(200))
                poll_events();
            if (g_should_quit)
                g_space_cv.notify_all();
            continue;
        }
        bool had_present = false;
        for (const GxEvent& ev : c->events)
            had_present |= ev.type == GxEventType::Present;
        process(*c);
        if (had_present)
            last_present = std::chrono::steady_clock::now();
        c->fifo.clear();
        c->data.clear();
        c->events.clear();
        {
            std::lock_guard lk(g_mutex);
            g_free.push_back(std::move(c));
        }
        if (g_should_quit)
            g_space_cv.notify_all();
    }
#ifdef _WIN32
    WaitForSingleObject(game, INFINITE);
    CloseHandle(game);
#else
    pthread_join(game, nullptr);
#endif
    g_active = false;
    return result;
}

}  // extern "C"
