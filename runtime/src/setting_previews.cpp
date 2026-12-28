// PC settings > Triangle: what each value of a setting looks like, a picture or a clip. They are captures of the game, so
// they are not in the repository: previews\<key>\*.webm next to the exe, and without them the button does not show.
// Notas: docs/notas_codigo.md#setting_previews
#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <mutex>
#include <numeric>
#include <string>
#include <thread>
#include <vector>

#include <aurora/recomp_bridge.h>

#include "movie_source.h"
#include "platform.h"
#include "runtime.h"

extern "C" void aurora_preview_set_api(const AuroraPreviewApi* api);
namespace sh {
namespace {
struct Yuv {
    std::vector<uint8_t> y, cb, cr;  // no padding between rows
    int width = 0, height = 0;
    int ChromaWidth() const { return (width + 1) / 2; }

    void Take(const movie::VideoFrame& f) {
        const auto plane = [](std::vector<uint8_t>& out, const uint8_t* p, int stride, int w, int h) {
            out.resize(size_t(w) * h);
            for (int r = 0; r < h; ++r)
                std::memcpy(&out[size_t(r) * w], p + ptrdiff_t(r) * stride, size_t(w));
        };
        width = f.width, height = f.height;
        plane(y, f.y, f.y_stride, width, height);
        plane(cb, f.cb, f.c_stride, ChromaWidth(), (height + 1) / 2);
        plane(cr, f.cr, f.c_stride, ChromaWidth(), (height + 1) / 2);
    }
};

// A file with one or more values of a setting; its name says which. 0_1_2.webm: a frame of each in turn, so changing the
// value never moves the scene. One turn only: pictures. r60_120_240.webm: values 0, 1, 2 are frame rates. It has a frame
// for each different instant any of them shows, in order of time; a turn is a refresh at the last rate.
struct Track {
    std::filesystem::path path;
    std::vector<int> values, rates;
    movie::Source src;
    std::vector<Yuv> frames;           // the last turn; with rates, the last frames
    std::vector<int64_t> instants;     // of frames, with rates: in 1 / unit s
    int64_t unit = 1, next = 0;        // next: instant of the file's next frame
    size_t slot = 0;

    bool Open() {
        src.Close();
        next = 0;
        return src.Open(path, -1);
    }
    // The frames of the turn; false at the end of the file or to stop.
    bool Read(int turn, const std::atomic<bool>& stop) {
        movie::VideoFrame f;
        const auto next_frame = [&] { return !stop && src.NextVideo(f) && f.cb != nullptr && f.cr != nullptr; };
        if (!rates.empty()) {
            for (; next * rates.back() <= turn * unit; next = After(next)) {
                if (!next_frame())
                    return false;
                slot = (slot + 1) % frames.size();
                frames[slot].Take(f);
                instants[slot] = next;
            }
            return true;
        }
        for (Yuv& out : frames) {
            if (!next_frame())
                return false;
            out.Take(f);
        }
        return true;
    }
    const Yuv* At(size_t i, int turn) const {
        if (rates.empty())
            return &frames[i];
        const int64_t shown = int64_t(turn) * rates[i] / rates.back() * (unit / rates[i]);
        const auto it = std::find(instants.begin(), instants.end(), shown);
        return it != instants.end() ? &frames[size_t(it - instants.begin())] : nullptr;
    }
    double TurnsPerSecond() {
        const double fps = src.FrameRate() / (rates.empty() ? double(values.size()) : 1.0);
        return fps > 1.0 ? fps : 30.0;
    }
    // Values and buffers from the numbers of the name.
    void SetUp(std::vector<int> numbers, bool are_rates) {
        values = std::move(numbers);
        frames.resize(values.size());
        if (!are_rates)
            return;
        rates = values;
        size_t kept = 1;  // frames between the oldest one on screen (that of the lowest rate) and the newest
        for (size_t i = 0; i < rates.size(); ++i) {
            values[i] = int(i);
            unit = std::lcm(unit, int64_t(rates[i]));
            kept += size_t(rates[i] / rates[0]) + 1;
        }
        frames.resize(kept);
        instants.assign(kept, -1);
    }

private:
    int64_t After(int64_t t) const {
        int64_t first = INT64_MAX;
        for (int r : rates)
            first = std::min(first, (t / (unit / r) + 1) * (unit / r));
        return first;
    }
};

struct Session {
    std::string key;
    std::vector<std::unique_ptr<Track>> tracks;
    std::mutex mu;
    std::condition_variable cv;
    std::atomic<bool> stop{false};  // set under the mutex
    std::atomic<bool> ended{false};  // the worker
    int wanted = 0;              // value on screen
    std::vector<uint8_t> shown;  // its picture
    int shown_value = -1;
    bool failed = false;         // nothing to show, ever
    uint32_t w = 0, h = 0, serial = 0, taken = 0;
    std::thread worker;
    ~Session() {
        {
            std::lock_guard lk{mu};
            stop = true;
        }
        cv.notify_all();
        if (worker.joinable())
            worker.join();
    }
};
std::unique_ptr<Session> g_session;  // render thread

// A row of 4:2:0 chroma at full size, 9:3:3:1 between the four nearest samples (without it, the edges of coloured
// letters show steps).
void ChromaRow(const uint8_t* c, ptrdiff_t stride, int y, int w, int h, uint16_t* t, uint8_t* out) {
    const int cw = (w + 1) / 2, ch = (h + 1) / 2, near_y = y / 2, far_y = std::clamp(near_y + (y % 2 ? 1 : -1), 0, ch - 1);
    const uint8_t *a = c + near_y * stride, *b = c + far_y * stride;
    for (int x = 0; x < cw; ++x)
        t[x + 1] = uint16_t(3 * a[x] + b[x]);
    t[0] = t[1], t[cw + 1] = t[cw];
    for (int x = 0; x < w / 2; ++x) {
        out[2 * x] = uint8_t((3 * t[x + 1] + t[x] + 8) >> 4);
        out[2 * x + 1] = uint8_t((3 * t[x + 1] + t[x + 2] + 8) >> 4);
    }
    if (w % 2)
        out[w - 1] = uint8_t((3 * t[cw] + t[cw - 1] + 8) >> 4);
}

// BT.601, limited range: how they are made.
void ToRgba(const Yuv& f, std::vector<uint8_t>& out) {
    out.resize(size_t(f.width) * f.height * 4);
    std::vector<uint16_t> tmp(size_t(f.width) / 2 + 3);
    std::vector<uint8_t> cb(size_t(f.width)), cr(size_t(f.width));
    const auto u8 = [](int v) { return uint8_t(std::clamp((v + 128) >> 8, 0, 255)); };
    for (int y = 0; y < f.height; ++y) {
        const uint8_t* ly = f.y.data() + ptrdiff_t(y) * f.width;
        ChromaRow(f.cb.data(), f.ChromaWidth(), y, f.width, f.height, tmp.data(), cb.data());
        ChromaRow(f.cr.data(), f.ChromaWidth(), y, f.width, f.height, tmp.data(), cr.data());
        uint8_t* o = &out[size_t(y) * f.width * 4];
        for (int x = 0; x < f.width; ++x, o += 4) {
            const int l = 298 * (ly[x] - 16), b = cb[x] - 128, r = cr[x] - 128;
            o[0] = u8(l + 409 * r);
            o[1] = u8(l - 100 * b - 208 * r);
            o[2] = u8(l + 516 * b);
            o[3] = 255;
        }
    }
}

// The picture of the value asked for. False: to stop.
bool Show(Session& s, int turn, std::vector<uint8_t>& next) {
    int value = 0;
    {
        std::lock_guard lk{s.mu};
        if (s.stop)
            return false;
        value = s.wanted;
    }
    const Yuv* f = nullptr;
    for (const auto& t : s.tracks)
        for (size_t i = 0; i < t->values.size(); ++i)
            if (t->values[i] == value)
                f = t->At(i, turn);
    if (f != nullptr)
        ToRgba(*f, next);
    std::lock_guard lk{s.mu};
    if (f != nullptr) {
        s.shown.swap(next);
        s.w = uint32_t(f->width), s.h = uint32_t(f->height);
        ++s.serial;
    }
    s.shown_value = value;
    return !s.stop;
}

void Work(Session& s) {
    using clock = std::chrono::steady_clock;
    std::vector<uint8_t> next;
    // Until `due`, or for ever without it; another value asked for meanwhile is shown at once. False: to stop.
    const auto wait = [&](int turn, const clock::time_point* due) {
        for (;;) {
            {
                std::unique_lock lk{s.mu};
                const auto wake = [&] { return s.stop || s.wanted != s.shown_value; };
                if (due == nullptr)
                    s.cv.wait(lk, wake);
                else if (!s.cv.wait_until(lk, *due, wake))
                    return true;
                if (s.stop)
                    return false;
            }
            if (!Show(s, turn, next))
                return false;
        }
    };
    auto due = clock::now();
    if (s.tracks.empty())
        return;
    if (const char* ms = std::getenv("SH_PREVIEW_DELAY"); ms != nullptr) {  // tests: a slow disk
        std::unique_lock lk{s.mu};
        s.cv.wait_for(lk, std::chrono::milliseconds(std::atoi(ms)), [&] { return s.stop.load(); });
    }
    for (bool first = true;; first = false) {  // each time round the clips
        for (auto& t : s.tracks) {
            if (s.stop)
                return;
            if (!t->Open()) {
                Log("previews: %s no se puede abrir (%d)", plat::Utf8(t->path.filename()).c_str(), t->src.Error());
                return;
            }
        }
        const auto step = std::chrono::duration_cast<clock::duration>(
            std::chrono::duration<double>(1.0 / s.tracks[0]->TurnsPerSecond()));
        int turn = 0;
        for (;; ++turn) {
            if (!std::all_of(s.tracks.begin(), s.tracks.end(), [&](auto& t) { return t->Read(turn, s.stop); }))
                break;
            if (((turn != 0 || !first) && !wait(turn, &due)) || !Show(s, turn, next))
                return;
            due = std::max(due + step, clock::now());
        }
        if (turn == 0 || s.stop)
            return;
        if (turn == 1) {  // pictures
            for (auto& t : s.tracks)
                t->src.Close();
            wait(0, nullptr);
            return;
        }
    }
}

const std::filesystem::path& Root() {
    static const std::filesystem::path root = [] {
        const char* env = std::getenv("SH_PREVIEWS");
        return env != nullptr && *env != 0 ? std::filesystem::path(env) : plat::ResourceDir() / "previews";
    }();
    return root;
}

// The numbers of a file name: "0_1_2" or "r60_120". Empty: not one of these files.
std::vector<int> Numbers(const std::string& s) {
    std::vector<int> v;
    for (const char* p = s.c_str(); *p >= '0' && *p <= '9';) {
        char* end = nullptr;
        v.push_back(int(std::strtol(p, &end, 10)));
        if (*end == 0)
            return v;
        p = *end == '_' ? end + 1 : "";
    }
    return {};
}

bool RatesOk(const std::vector<int>& r) { return r[0] > 0 && r.back() <= 1000 && std::is_sorted(r.begin(), r.end()); }

// The files, found and read once when the game starts, on a thread of its own: a disk that is asleep takes seconds to
// answer, and the render thread must not wait for it. Reading them leaves them in the system's cache.
struct File {
    std::filesystem::path path;
    std::vector<int> numbers;
    bool rates;
};
using Index = std::map<std::string, std::vector<File>>;  // by setting
std::atomic<const Index*> g_index{nullptr};              // null: not ready. Never freed

void MakeIndex() {
    auto* const index = new Index;
    std::error_code ec;
    if (movie::Available())
        for (auto it = std::filesystem::recursive_directory_iterator(Root(), ec);
             !ec && it != std::filesystem::recursive_directory_iterator(); it.increment(ec)) {
            const auto utf8 = [](const std::filesystem::path& p) {  // string() throws with names outside the code page
                const auto s = p.u8string();
                return std::string(s.begin(), s.end());
            };
            const std::string name = utf8(it->path().stem());
            const bool rates = !name.empty() && name[0] == 'r';
            std::vector<int> numbers = Numbers(rates ? name.substr(1) : name);
            if (it->path().extension() == ".webm" && !numbers.empty() && (!rates || RatesOk(numbers)))
                (*index)[utf8(it->path().parent_path().filename())].push_back({it->path(), std::move(numbers), rates});
        }
    g_index = index;
    std::vector<char> buf(1 << 18);
    for (const auto& [key, files] : *index)
        for (const File& f : files) {
            std::ifstream in(f.path, std::ios::binary);
            while (in.read(buf.data(), std::streamsize(buf.size()))) {
            }
        }
}

std::vector<std::unique_ptr<Track>> Tracks(const char* key) {
    std::vector<std::unique_ptr<Track>> v;
    const Index* const index = g_index.load();
    if (index == nullptr)
        return v;
    if (const auto it = index->find(key); it != index->end())
        for (const File& f : it->second) {
            auto t = std::make_unique<Track>();
            t->SetUp(f.numbers, f.rates);
            t->path = f.path;
            v.push_back(std::move(t));
        }
    return v;
}

// The values of a setting that have a picture or clip, in order. -1: not known yet.
int Values(const char* key, int* out, int max) {
    if (g_index.load() == nullptr)
        return -1;
    std::vector<int> v;
    for (const auto& t : Tracks(key))
        v.insert(v.end(), t->values.begin(), t->values.end());
    std::sort(v.begin(), v.end());
    v.erase(std::unique(v.begin(), v.end()), v.end());
    const int n = std::min(int(v.size()), max);
    std::copy_n(v.begin(), n, out);
    return n;
}

// Closed sessions: one still reading its file is let go when it ends, not waited for.
void Close() {
    static std::vector<std::unique_ptr<Session>> s_closed;
    if (g_session != nullptr) {
        {
            std::lock_guard lk{g_session->mu};
            g_session->stop = true;
        }
        g_session->cv.notify_all();
        s_closed.push_back(std::move(g_session));
    }
    std::erase_if(s_closed, [](const auto& s) { return s->ended.load(); });
}

// The picture of a value now; false until it is ready, a null one if its file cannot be read. fresh: its pixels changed
// since the last call. They stay valid until the next one.
bool Frame(const char* key, int value, AuroraMenuImage* out, bool* fresh) {
    if (g_session == nullptr || g_session->key != key) {
        Close();
        auto s = std::make_unique<Session>();
        s->key = key;
        s->wanted = value;
        s->tracks = Tracks(key);
        Session* const raw = s.get();
        s->worker = std::thread([raw] {
            Work(*raw);
            std::lock_guard lk{raw->mu};
            raw->failed = raw->serial == 0;
            raw->ended = true;
        });
        g_session = std::move(s);
    }
    static std::vector<uint8_t> s_pixels;  // the caller's copy: the worker goes on
    Session& s = *g_session;
    std::unique_lock lk{s.mu};
    if (s.wanted != value) {
        s.wanted = value;
        s.cv.notify_all();
    }
    if (s.failed) {
        *out = {};
        *fresh = false;
        return true;
    }
    if (s.serial == 0 || s.shown_value != value)
        return false;
    *fresh = s.taken != s.serial;
    if (*fresh)
        s_pixels = s.shown;
    s.taken = s.serial;
    *out = {s_pixels.data(), s.w, s.h};
    return true;
}

constexpr AuroraPreviewApi kApi{Values, Frame, Close};
}  // namespace

void SettingPreviewsInit() {
    std::thread(MakeIndex).detach();
    aurora_preview_set_api(&kApi);
}
}  // namespace sh
