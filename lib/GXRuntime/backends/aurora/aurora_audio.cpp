// SPDX-License-Identifier: GPL-3.0-or-later
#include "aurora_backend_private.h"
#include <SDL3/SDL_audio.h>
#include <SDL3/SDL_timer.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <atomic>
#include <chrono>
#include <cstdlib>

// SH_AUDIO_LOG=1: audio.log, one line per second: pushes, queue min/max, device starvation
// (bytes the device asked for that were not queued = audible gap / crackle).
namespace {
std::atomic<unsigned long long> g_starveBytes{0}, g_starveEvents{0}, g_pulls{0};
// How often the device really takes audio, in tenths of a ms (smoothed): the period it was asked
// for (WASAPI ~10 ms, SDL_HINT_AUDIO_DEVICE_SAMPLE_FRAMES 512 = 10.7 ms on Linux) or a bigger one
// when the system ignores the request (PipeWire set to 1024, PulseAudio, Bluetooth: 21+ ms).
std::atomic<int> g_pull_period_x10{0};
std::atomic<bool> g_pull_resumed{false};  // the next pull's gap spans a pause: not a period
FILE* g_audioLog = nullptr;
void SDLCALL audio_get_cb(void*, SDL_AudioStream*, int additional, int) {
    g_pulls.fetch_add(1, std::memory_order_relaxed);
    {  // device thread only
        static std::chrono::steady_clock::time_point s_prev{};
        static double s_avg = 0;
        const auto now = std::chrono::steady_clock::now();
        const double ms = std::chrono::duration<double, std::milli>(now - s_prev).count();
        s_prev = now;
        if (!g_pull_resumed.exchange(false, std::memory_order_relaxed) && ms > 1.0 && ms < 100.0) {
            s_avg = s_avg == 0 ? ms : s_avg + (ms - s_avg) * 0.05;
            g_pull_period_x10.store(static_cast<int>(s_avg * 10.0), std::memory_order_relaxed);
        }
    }
    if (additional > 0 && gx_aurora::g_audio_playing) {
        g_starveBytes.fetch_add(static_cast<unsigned>(additional), std::memory_order_relaxed);
        g_starveEvents.fetch_add(1, std::memory_order_relaxed);
    }
}
struct AudioStats {
    std::chrono::steady_clock::time_point t0{}, last{}, prev_push{};
    unsigned long long pushes = 0, bytes = 0;
    double max_gap_ms = 0;
    int qmin = 1 << 30, qmax = 0;
} g_as;
void audio_log_tick(int queued, int bytes) {
    static const bool on = std::getenv("SH_AUDIO_LOG") != nullptr;
    if (!on || gx_aurora::g_audio_stream == nullptr)
        return;
    const auto now = std::chrono::steady_clock::now();
    if (g_audioLog == nullptr) {
        g_audioLog = std::fopen("audio.log", "w");
        if (g_audioLog == nullptr)
            return;
        g_as.t0 = g_as.last = now;
    }
    if (g_as.prev_push != std::chrono::steady_clock::time_point{})
        g_as.max_gap_ms = std::max(g_as.max_gap_ms, std::chrono::duration<double, std::milli>(now - g_as.prev_push).count());
    g_as.prev_push = now;
    g_as.pushes++;
    g_as.bytes += static_cast<unsigned>(bytes);
    if (queued < g_as.qmin)
        g_as.qmin = queued;
    if (queued > g_as.qmax)
        g_as.qmax = queued;
    if (now - g_as.last >= std::chrono::seconds(1)) {
        const double t = std::chrono::duration<double>(now - g_as.t0).count();
        const double bps = gx_aurora::g_audio_sample_rate * 4.0 / 1000.0;
        std::fprintf(g_audioLog, "t=%.1f push=%llu gap_ms=%.0f in_ms=%.0f q_ms=%.0f..%.0f pulls=%llu pull_ms=%.1f starve=%llu starve_ms=%.1f\n",
                     t, g_as.pushes, g_as.max_gap_ms, g_as.bytes / bps, g_as.qmin / bps, g_as.qmax / bps, g_pulls.exchange(0),
                     g_pull_period_x10.load(std::memory_order_relaxed) / 10.0,
                     g_starveEvents.exchange(0), g_starveBytes.exchange(0) / bps);
        std::fflush(g_audioLog);
        const auto t0 = g_as.t0;
        g_as = AudioStats{};
        g_as.t0 = t0;
        g_as.prev_push = now;
        g_as.last = now;
    }
}
} // namespace

extern "C" {

void aurora_backend_audio_set_sample_rate(u32 sample_rate) {
    if (sample_rate != 48000)
        sample_rate = 32000;
    if (gx_aurora::g_audio_sample_rate == sample_rate)
        return;
    gx_aurora::g_audio_sample_rate = sample_rate;
    if (gx_aurora::g_audio_stream == nullptr)
        return;

    SDL_AudioSpec spec{};
    spec.format = SDL_AUDIO_S16;
    spec.channels = 2;
    spec.freq = static_cast<int>(gx_aurora::g_audio_sample_rate);
    if (!SDL_SetAudioStreamFormat(gx_aurora::g_audio_stream, &spec, nullptr))
        std::fprintf(stderr, "[audio] failed to set input rate %u: %s\n",
                     gx_aurora::g_audio_sample_rate, SDL_GetError());
    else if (gx_aurora::g_audio_queue_log)
        std::fprintf(stderr, "[audio-queue] input-rate=%u\n",
                     gx_aurora::g_audio_sample_rate);
}

unsigned dol_aurora_audio_device(void) {
    return gx_aurora::g_audio_stream != nullptr ? SDL_GetAudioStreamDevice(gx_aurora::g_audio_stream) : 0;
}

void aurora_backend_audio_push(const s16* samples, u32 frames) {
    if (gx_aurora::g_audio_stream == nullptr || samples == nullptr || frames == 0)
        return;
    const int bytes_per_second =
        static_cast<int>(gx_aurora::g_audio_sample_rate) * 2 * static_cast<int>(sizeof(s16));
    const int prebuffer_bytes = bytes_per_second * gx_aurora::g_audio_prebuffer_ms / 1000;
    const int max_queued_bytes = bytes_per_second * gx_aurora::g_audio_max_queue_ms / 1000;
    const int bytes = static_cast<int>(frames * 2u * sizeof(s16));
    gx_aurora::g_audio_push_count++;
    {  // SH_AUDIO_DUMP=<file>: raw s16 stereo PCM as pushed to SDL (crackle diagnostics)
        static FILE* s_dump = std::getenv("SH_AUDIO_DUMP") ? std::fopen(std::getenv("SH_AUDIO_DUMP"), "wb") : nullptr;
        if (s_dump) { std::fwrite(samples, 1, bytes, s_dump); std::fflush(s_dump); }
    }

    static SDL_AudioStream* s_cb_stream = nullptr;  // pulls measured (and logged) on every stream
    if (s_cb_stream != gx_aurora::g_audio_stream &&
        SDL_SetAudioStreamGetCallback(gx_aurora::g_audio_stream, audio_get_cb, nullptr))
        s_cb_stream = gx_aurora::g_audio_stream;

    int queued = SDL_GetAudioStreamQueued(gx_aurora::g_audio_stream);
    // The DSP makes samples on the real-time clock (DspUpdate); the device runs on its own clock.
    // Dynamic rate control keeps the queue near the middle of [prebuffer, max]: up to 0.5 % faster
    // or slower playback (inaudible), so clock drift never empties or overfills it.
    // Queue level kept = the audio's delay: low (Windows 30 ms), as the game makes a 5 ms block
    // every 5 ms; a stall longer than that empties it (see below: one short gap, never crackles).
    // At least one device period + 20 ms: a device taking bigger periods than asked for gets the
    // queue it needs (Linux 30 ms with 512-frame pulls; ~41 ms if it takes 1024), never less.
    const int pull_ms = (g_pull_period_x10.load(std::memory_order_relaxed) + 9) / 10;
    const int target_ms = std::max(gx_aurora::g_audio_target_ms, pull_ms + 20);
    const int target = std::clamp(bytes_per_second * target_ms / 1000, prebuffer_bytes, max_queued_bytes);
    {
        const int span = std::max(target, 1);
        const float err = std::clamp(static_cast<float>(queued - target) / static_cast<float>(span), -1.f, 1.f);
        const float ratio = 1.f + 0.005f * err;
        static float s_ratio = 1.f;
        if (std::fabs(ratio - s_ratio) > 0.0005f && SDL_SetAudioStreamFrequencyRatio(gx_aurora::g_audio_stream, ratio))
            s_ratio = ratio;
    }
    // Last resort, the queue past its limit anyway (SDL's silent disk/dummy drivers, a stalled
    // device): the block is dropped. The game never waits on audio (waiting here paced the whole
    // game to the device: videos at 10-20 fps).
    if (queued > max_queued_bytes) {
        gx_aurora::g_audio_throttle_count++;
        if (gx_aurora::g_audio_queue_log &&
            (gx_aurora::g_audio_throttle_count <= 8 || (gx_aurora::g_audio_throttle_count % 100) == 0))
            std::fprintf(stderr, "[audio-queue] drop push=%llu drops=%llu queued=%d max=%d\n",
                         gx_aurora::g_audio_push_count, gx_aurora::g_audio_throttle_count, queued,
                         max_queued_bytes);
        return;
    }

    const bool low_queue =
        queued >= 0 && queued < bytes_per_second / 100;
    if (gx_aurora::g_audio_queue_log &&
        (gx_aurora::g_audio_push_count <= 16 || (gx_aurora::g_audio_push_count % 4000) == 0 ||
         (low_queue && gx_aurora::g_audio_push_count - gx_aurora::g_audio_low_log_push >= 4000))) {
        if (low_queue)
            gx_aurora::g_audio_low_log_push = gx_aurora::g_audio_push_count;
        std::fprintf(stderr,
                     "[audio-queue] push=%llu queued_before=%d queued_after=%d "
                     "playing=%u throttles=%llu\n",
                     gx_aurora::g_audio_push_count, queued, queued + bytes,
                     gx_aurora::g_audio_playing ? 1u : 0u, gx_aurora::g_audio_throttle_count);
    }
    audio_log_tick(queued, bytes);
    // The device ran (nearly) dry: a slow frame or loading starved it. Playing on from an empty
    // queue keeps it near zero for a long time (the rate control refills it at 0.5 %: every device
    // pull comes up short, crackle after crackle). Pause and refill to the target level instead,
    // as at startup: one short gap, then the usual headroom at once.
    if (gx_aurora::g_audio_playing && queued >= 0 && queued < bytes_per_second / 250 /* 4 ms */) {
        if (SDL_PauseAudioStreamDevice(gx_aurora::g_audio_stream))
            gx_aurora::g_audio_playing = false;
    }
    if (!SDL_PutAudioStreamData(gx_aurora::g_audio_stream, samples, bytes))
        std::fprintf(stderr, "[audio] failed to queue samples: %s\n", SDL_GetError());
    else if (!gx_aurora::g_audio_playing && queued + bytes >= target) {
        g_pull_resumed.store(true, std::memory_order_relaxed);  // before: the first pull may come at once
        gx_aurora::g_audio_playing = true;                        // same: that pull may already come short
        if (!SDL_ResumeAudioStreamDevice(gx_aurora::g_audio_stream)) {
            gx_aurora::g_audio_playing = false;
            std::fprintf(stderr, "[audio] failed to start playback: %s\n", SDL_GetError());
        }
    }
}

} // extern "C"
