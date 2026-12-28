// Disc reads served from the exported game/ directory: disc offsets are mapped back to the
// files they came from through the disc's own FST (game/sys/fst.bin).
#include "bytes.h"
#include "disc_assets.h"
#include "runtime.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <compare>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <list>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "platform.h"

namespace sh {
namespace {
std::atomic<uint32_t> g_dvd_opens{0}, g_dvd_reads{0};
std::atomic<uint64_t> g_dvd_open_us{0}, g_dvd_seek_us{0}, g_dvd_us{0};

struct DiscFile {
    uint64_t offset;
    uint32_t size;
    std::filesystem::path path;
    bool special_bank = false;  // se_s40_tbl.bin
};

std::vector<DiscFile> g_files;  // sorted by offset

// Special stage sound table (#51): 12-byte entries {u16 id, ..., +5 3D range in hundreds, 0 = 400}.
// The Chao ship flies 300-900 units ahead, so at the default range its voices are silent, on the
// disc too. Option chao_voices: range 2000 for those voices.
void WidenChaoRange(uint8_t* data, uint64_t pos, uint32_t length) {
    for (uint64_t entry = (pos + 11) / 12 * 12; entry + 12 <= pos + length; entry += 12) {
        uint8_t* e = data + (entry - pos);
        const unsigned id = (e[0] << 8) | e[1];
        if ((id == 0x7800 || (id >= 0x7808 && id <= 0x7813)) && e[5] == 0)
            e[5] = 20;
    }
}

struct OpenFile {
    const DiscFile* file;
    FILE* fp;
};
std::list<OpenFile> g_open;  // LRU of open handles

// FST names are Shift-JIS; the exporter wrote them as Unicode file names.
std::filesystem::path FstName(const std::string& name) { return plat::FstName(name); }


FILE* Handle(const DiscFile* file) {
    for (auto it = g_open.begin(); it != g_open.end(); ++it) {
        if (it->file == file) {
            g_open.splice(g_open.begin(), g_open, it);
            return it->fp;
        }
    }
    const double t0 = PerfSeconds();
    FILE* fp = plat::Fopen(file->path, "rb");
    const double open_ms = (PerfSeconds() - t0) * 1000.0;
    g_dvd_opens.fetch_add(1, std::memory_order_relaxed);
    g_dvd_open_us.fetch_add((uint64_t)(open_ms * 1000.0), std::memory_order_relaxed);
    static const bool s_log = std::getenv("SH_DVD_LOG") != nullptr;  // debug: disc files opened
    if (s_log)
        Log("dvd open %s %.1f ms", plat::Utf8(file->path).c_str(), open_ms);
    if (open_ms > 10.0) {  // perf.log: slow opens (antivirus scan on open, cold disk)
        char line[512];
        std::snprintf(line, sizeof line, "dvd    abrir %.1f ms %s (%u KB)", open_ms, plat::Utf8(file->path.filename()).c_str(),
                      file->size / 1024u);
        PerfText(line);
    }
    if (!fp)
        return nullptr;
    g_open.push_front({file, fp});
    if (g_open.size() > 16) {
        std::fclose(g_open.back().fp);
        g_open.pop_back();
    }
    return fp;
}

}  // namespace

std::filesystem::path g_game_dir;

// perf.log: disc work since the last call: opens, seeks and reads, each its count and time.
void DvdPerfTake(DvdPerf* out) {
    out->opens = g_dvd_opens.exchange(0, std::memory_order_relaxed);
    out->open_ms = (double)g_dvd_open_us.exchange(0, std::memory_order_relaxed) / 1000.0;
    out->seek_ms = (double)g_dvd_seek_us.exchange(0, std::memory_order_relaxed) / 1000.0;
    out->reads = g_dvd_reads.exchange(0, std::memory_order_relaxed);
    out->read_ms = (double)g_dvd_us.exchange(0, std::memory_order_relaxed) / 1000.0;
}

namespace {
std::vector<uint8_t> g_fst;                      // disc FST, mod files patched in
std::vector<std::filesystem::path> g_override;   // per FST entry: mod file serving it
std::vector<bool> g_off_disc;                    // per FST entry: that file has no place on the disc, only its name
std::map<std::string, std::filesystem::path> g_by_name;  // lower-case disc file name -> host file, mods included

void Put32(uint8_t* p, uint32_t v) {
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);
    p[3] = (uint8_t)v;
}

// Voices in an .afs (0: not one). The game asks for them by number.
uint32_t AfsCount(const std::filesystem::path& file) {
    std::ifstream in(file, std::ios::binary);
    uint8_t h[8] = {};
    in.read(reinterpret_cast<char*>(h), sizeof h);
    return in && h[0] == 'A' && h[1] == 'F' && h[2] == 'S' ? uint32_t(h[4] | h[5] << 8 | h[6] << 16) | uint32_t(h[7]) << 24 : 0;
}

// The place of each mod file in the FST the game sees: past the end of the disc, one after another. A disc position is 32 bits
// of bytes, so there is room up to 4 GB. The player of videos opens them by name (DvdHostPath): they go last, smallest first,
// and one with no room left still plays; only Sofdec, its fallback, would read the original.
void PlaceMods(const std::vector<uint64_t>& sizes, uint64_t disc_end) {
    constexpr uint64_t kAlign = 0x8000u, kEnd = 0xFFFF0000u, kMaxSize = 0x7FFFFFFFu;  // the game's file sizes are signed
    struct File {
        bool video;
        uint64_t size;
        uint32_t entry;
        auto operator<=>(const File&) const = default;
    };
    std::vector<File> files;
    for (uint32_t i = 0; i < g_override.size(); i++)
        if (!g_override[i].empty())
            files.push_back({plat::LowerUtf8(g_override[i].extension()) == ".sfd", sizes[i], i});
    std::sort(files.begin(), files.end());
    g_off_disc.assign(g_override.size(), false);
    uint64_t next = (disc_end + kAlign - 1) / kAlign * kAlign;
    for (const File& f : files) {
        if (f.size <= kMaxSize && next + f.size <= kEnd) {
            Put32(&g_fst[f.entry * 12 + 4], (uint32_t)next);
            Put32(&g_fst[f.entry * 12 + 8], (uint32_t)f.size);
            next += (f.size / kAlign + 1) * kAlign;  // an empty file has its own place too
            continue;
        }
        Log("mods: %s (%llu MB) no cabe en el disco, %s", plat::Utf8(g_override[f.entry].filename()).c_str(),
            (unsigned long long)(f.size >> 20), f.video ? "se abre por su nombre" : "se usa el del juego");
        if (f.video)
            g_off_disc[f.entry] = true;
        else
            g_override[f.entry].clear();
    }
}

// Disc file mods: every file under mods\<mod>\ whose path ends like a disc file (files\...,
// <anything>\files\..., or the bare disc path) replaces that file, at any size (PlaceMods). Code (main.dol, .rel modules) is
// recompiled into the executable and cannot be swapped; Dolphin texture packs (tex1_*) are not
// disc files. Of a mod made for the PC release only the files that are the same on both are used; if
// its voices are Japanese, the disc's Japanese short voices and mouths go with them, and its title
// logo if the mod changes the title (japanese.cpp).
void ApplyFileMods(const std::filesystem::path& game_dir, const std::filesystem::path& mods_dir) {
    std::error_code ec;
    if (!std::filesystem::is_directory(mods_dir, ec) || g_fst.size() < 12)
        return;
    const uint32_t count = Be32(&g_fst[8]);
    if ((uint64_t)count * 12 > g_fst.size())
        return;
    const char* strings = (const char*)g_fst.data() + count * 12;
    const size_t strings_size = g_fst.size() - count * 12;
    std::map<std::string, uint32_t> by_path;  // lower-case disc path ("files/x/y") -> entry
    uint64_t disc_end = 0x57058000ull;          // GameCube disc size
    struct Dir {
        std::string path;
        uint32_t end;
    };
    std::vector<Dir> stack{{"", count}};
    for (uint32_t i = 1; i < count; i++) {
        while (stack.size() > 1 && i >= stack.back().end)
            stack.pop_back();
        const uint8_t* e = &g_fst[i * 12];
        const uint32_t name_off = Be32(e) & 0x00FFFFFFu;
        if (name_off >= strings_size)
            return;
        const std::string name = plat::LowerUtf8(FstName(strings + name_off));
        const std::string path = stack.back().path.empty() ? name : stack.back().path + "/" + name;
        if (e[0] != 0) {
            stack.push_back({path, Be32(e + 8)});
        } else {
            by_path[path] = i;
            disc_end = std::max<uint64_t>(disc_end, (uint64_t)Be32(e + 4) + Be32(e + 8));
        }
    }
    const std::vector<std::filesystem::path> mods = ModsEnabled(mods_dir);  // later mods win
    g_override.assign(count, {});
    std::vector<uint64_t> sizes(count);
    bool japanese = false, japanese_logo = false;
    for (const auto& mod : mods) {
        const ModContents& contents = ModRead(mod);
        const bool pc = contents.pc;
        bool voices = false, title = false;  // of the PC release: Japanese voices, its own title
        const std::string mod_name = plat::Utf8(mod.filename());
        int replaced = 0, skipped = 0;
        for (const auto& file : contents.files) {
            const std::string fname = plat::LowerUtf8(file.filename());
            if (fname.rfind("tex1_", 0) == 0)
                continue;
            if (pc && !PcModFileWorks(file)) {
                if (fname == "bank3e.pac")
                    japanese = voices = IsJapaneseBank(file, game_dir);
                title |= fname == "adv_title_us.one";
                ++skipped;
                continue;
            }
            std::vector<std::string> parts;
            for (const auto& part : file.lexically_relative(mod))
                parts.push_back(plat::LowerUtf8(part));
            uint32_t entry = 0;
            for (size_t k = 0; k < parts.size() && entry == 0; k++) {
                std::string key;
                for (size_t j = k; j < parts.size(); j++)
                    key += (j > k ? "/" : "") + parts[j];
                if (auto f = by_path.find(key); f != by_path.end())
                    entry = f->second;
            }
            if (entry == 0)
                continue;
            const std::string ext = plat::LowerUtf8(file.extension());
            if (ext == ".rel" || ext == ".dol") {
                Log("mod \"%s\": %s es codigo recompilado, no se puede sustituir", mod_name.c_str(), fname.c_str());
                continue;
            }
            const auto size = std::filesystem::file_size(file, ec);
            if (ec) {
                Log("mod \"%s\": %s no se puede leer, se ignora", mod_name.c_str(), fname.c_str());
                continue;
            }
            if (pc && ext == ".afs" && AfsCount(file) != AfsCount(game_dir / "files" / "SH_VOICE_E.afs")) {
                Log("mod \"%s\": %s no tiene las voces de este juego, se ignora", mod_name.c_str(), fname.c_str());
                continue;
            }
            g_override[entry] = file;
            sizes[entry] = size;
            replaced++;
        }
        if (replaced)
            Log("mod \"%s\": %d archivos del disco", mod_name.c_str(), replaced);
        if (title)
            japanese_logo = voices;
        if (pc)
            Log("mod \"%s\": de la version de PC, %d archivos que solo valen alli", mod_name.c_str(), skipped);
    }
    if (japanese)
        Log("mods: voces en japones");
    SetJapaneseMod(japanese, japanese && japanese_logo);
    PlaceMods(sizes, disc_end);
}
}  // namespace

bool DvdPrepare(const std::filesystem::path& game_dir, const std::filesystem::path& mods_dir, bool mods) {
    g_fst.clear();
    g_override.clear();
    g_off_disc.clear();
    g_fst = disc::ReadAll(game_dir / "sys" / "fst.bin");
    if (g_fst.empty())
        return false;
    if (mods)
        ApplyFileMods(game_dir, mods_dir);
    return true;
}

const std::vector<uint8_t>& DvdFst() { return g_fst; }

namespace {
// The menus' files (advertise\<language>\*.one, advertise\*.one, the 2P menu's mte_gcn.mtd and
// null.dff) read once in the background a few seconds after start: the first time a menu opens
// them, the open no longer waits on a cold disk / the antivirus scan (entering 2P: a 15 ms open
// inside a 35-75 ms load frame). Only the OS cache keeps them; nothing is held here.
void PrefetchMenus() {
    std::thread([] {
        std::this_thread::sleep_for(std::chrono::seconds(3));
        static const char* const kLang[5] = {"E", "G", "F", "S", "I"};  // 0 en, 1 de, 2 fr, 3 es, 4 it
        const std::filesystem::path files = g_game_dir / "files";
        std::vector<std::filesystem::path> list;
        std::error_code ec;
        for (const auto& dir : {files / "advertise" / kLang[std::clamp(g_settings.language, 0, 4)], files / "advertise"})
            for (const auto& e : std::filesystem::directory_iterator(dir, ec))
                if (e.is_regular_file(ec) && e.path().extension() == ".one")
                    list.push_back(e.path());
        list.push_back(files / "mte_gcn.mtd");
        list.push_back(files / "null.dff");
        std::vector<char> buf(1u << 20);
        size_t total = 0;
        const double t0 = PerfSeconds();
        for (const auto& p : list) {
            std::ifstream f(p, std::ios::binary);
            while (f.read(buf.data(), std::streamsize(buf.size())) || f.gcount() > 0) {
                total += size_t(f.gcount());
                if (!f)
                    break;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        Log("dvd: menus precargados (%zu archivos, %zu KB, %.0f ms)", list.size(), total / 1024u,
            (PerfSeconds() - t0) * 1000.0);
    }).detach();
}
}  // namespace

bool DvdInit(const std::filesystem::path& game_dir) {
    g_game_dir = game_dir;
    g_files.clear();
    g_by_name.clear();
    const auto sys = game_dir / "sys";
    const std::vector<uint8_t> boot = disc::ReadAll(sys / "boot.bin");
    if (g_fst.empty() && !DvdPrepare(game_dir, {}, false))
        return false;
    const std::vector<uint8_t>& fst = g_fst;
    if (boot.size() < 0x440)
        return false;
    const uint32_t dol_off = Be32(&boot[0x420]);
    const uint32_t fst_off = Be32(&boot[0x424]);
    auto add_sys = [&](uint64_t off, const char* name) {
        const auto p = sys / name;
        std::error_code ec;
        const auto size = std::filesystem::file_size(p, ec);
        if (!ec)
            g_files.push_back({off, (uint32_t)size, p});
    };
    add_sys(0, "boot.bin");
    add_sys(0x440, "bi2.bin");
    add_sys(0x2440, "apploader.img");
    add_sys(dol_off, "main.dol");
    add_sys(fst_off, "fst.bin");

    // FST: 12-byte entries, then the string table.
    if (fst.size() < 12)
        return false;
    const uint32_t count = Be32(&fst[8]);
    if ((uint64_t)count * 12 > fst.size())
        return false;
    const char* strings = (const char*)fst.data() + count * 12;
    const size_t strings_size = fst.size() - count * 12;
    struct Dir {
        std::filesystem::path path;
        uint32_t end;
    };
    std::vector<Dir> stack{{game_dir / "files", count}};
    for (uint32_t i = 1; i < count; i++) {
        while (stack.size() > 1 && i >= stack.back().end)
            stack.pop_back();
        const uint8_t* e = &fst[i * 12];
        const uint32_t name_off = Be32(e) & 0x00FFFFFFu;
        const bool dir = e[0] != 0;
        if (name_off >= strings_size)
            return false;
        const std::string name(strings + name_off);
        const auto path = stack.back().path / FstName(name);
        if (dir) {
            stack.push_back({path, Be32(e + 8)});
            continue;
        }
        const auto& host = DvdEntryFromMod(i) ? g_override[i] : path;
        g_files.push_back({Be32(e + 4), Be32(e + 8), DvdEntryFromMod(i) && g_off_disc[i] ? path : host,
                           name == "se_s40_tbl.bin"});
        g_by_name.emplace(plat::LowerUtf8(FstName(name)), host);  // some names repeat: the first one
    }
    std::sort(g_files.begin(), g_files.end(),
              [](const DiscFile& a, const DiscFile& b) { return a.offset < b.offset; });
    Log("disc: %zu files mapped", g_files.size());
    PrefetchMenus();
    return true;
}

// Host file of a disc file, by name ("E0000_GC.sfd", any case; mods included). Empty if none.
std::filesystem::path DvdHostPath(const std::string& name) {
    const auto file = g_by_name.find(plat::LowerUtf8(FstName(name).filename()));
    return file != g_by_name.end() ? file->second : std::filesystem::path();
}

bool DvdFromMod(const std::string& name) {
    const std::filesystem::path file = DvdHostPath(name);
    return !file.empty() && std::find(g_override.begin(), g_override.end(), file) != g_override.end();
}

bool DvdEntryFromMod(uint32_t entry) { return entry < g_override.size() && !g_override[entry].empty(); }

namespace {
std::string g_read_chain;  // SH_DVD_LOG=3: guest call chain that asked for the read in progress

int LogReads() {
    static const int s_level = [] {
        const char* v = std::getenv("SH_DVD_LOG");
        return v && v[0] >= '2' ? v[0] - '0' : 0;
    }();
    return s_level;
}

// Guest call chain (LR, then saved return addresses). Game thread.
std::string GuestChain() {
    std::string chain = std::string(" <- ") + SymbolName(g_ctx.lr);
    uint32_t sp = g_ctx.r[1];
    for (int k = 0; k < 18 && IsGuestRam(sp); k++) {
        const uint32_t next = Read32(sp);
        if (!next || !IsGuestRam(next))
            break;
        chain += " <- ";
        chain += SymbolName(Read32(next + 4));
        sp = next;
    }
    return chain + " [hilo " + std::to_string(Read32(0x800000E4u)) + "]";
}

bool Read(uint64_t offset, uint8_t* dst, uint32_t length) {
    // SH_DVD_DELAY_MS=<n>[:<name>] (tests): a slow card / disc, every read (of the files whose name has that) takes n ms more.
    static const char* const s_delay = std::getenv("SH_DVD_DELAY_MS");
    static const char* const s_delay_name = s_delay ? std::strchr(s_delay, ':') : nullptr;
    while (length) {
        auto it = std::upper_bound(g_files.begin(), g_files.end(), offset,
                                   [](uint64_t o, const DiscFile& f) { return o < f.offset; });
        const DiscFile* file = nullptr;
        if (it != g_files.begin()) {
            const DiscFile& f = *std::prev(it);
            if (offset < f.offset + f.size)
                file = &f;
        }
        if (!file) {
            // Padding between files reads as zero.
            const uint64_t next = it == g_files.end() ? offset + length : it->offset;
            const uint32_t n = (uint32_t)std::min<uint64_t>(length, next - offset);
            if (n == 0)
                return false;
            std::memset(dst, 0, n);
            dst += n;
            offset += n;
            length -= n;
            continue;
        }
        const uint32_t n = (uint32_t)std::min<uint64_t>(length, file->offset + file->size - offset);
        FILE* fp = Handle(file);
        const double t0 = PerfSeconds();
#ifndef _WIN32
#define _fseeki64 fseeko
#endif
        if (!fp || _fseeki64(fp, (int64_t)(offset - file->offset), SEEK_SET) != 0)
            return false;
        const double t_seek = PerfSeconds();
        if (std::fread(dst, 1, n, fp) != n)
            return false;
        const double t_read = PerfSeconds();
        if (s_delay && (!s_delay_name || plat::Utf8(file->path.filename()).find(s_delay_name + 1) != std::string::npos))
            std::this_thread::sleep_for(std::chrono::milliseconds(std::atoi(s_delay)));
        if (file->special_bank && g_settings.chao_voices)
            WidenChaoRange(dst, offset - file->offset, n);
        const double read_ms = (t_read - t_seek) * 1000.0;
        if (LogReads())
            Log("dvd read %.4f %s +%llX %u%s", t0, plat::Utf8(file->path.filename()).c_str(),
                (unsigned long long)(offset - file->offset), n, g_read_chain.c_str());
        g_dvd_reads.fetch_add(1, std::memory_order_relaxed);
        g_dvd_us.fetch_add((uint64_t)(read_ms * 1000.0), std::memory_order_relaxed);
        g_dvd_seek_us.fetch_add((uint64_t)((t_seek - t0) * 1000000.0), std::memory_order_relaxed);
        if (const double ms = read_ms; ms > 10.0) {
            char line[512];
            std::snprintf(line, sizeof line, "dvd    leer %.1f ms %s (%u KB)", ms, plat::Utf8(file->path.filename()).c_str(),
                          n / 1024u);
            PerfText(line);
        }
        dst += n;
        offset += n;
        length -= n;
    }
    return true;
}

// The drive, on its own thread: one command at a time, as on the console. The game waits for a read only while it is as
// good as instant, so a slow disk (one that sleeps, a card, the antivirus scan on open) delays the data, never a frame.
// Notas: docs/notas_codigo.md#dvd-drive
constexpr std::chrono::milliseconds kInstant{1};
struct {
    std::mutex mutex;  // of all below
    std::condition_variable change;
    DvdState state = DvdState::Idle;
    bool waiting = false;  // the game is, for this read
    uint64_t offset = 0;
    uint8_t* out = nullptr;
    uint32_t length = 0;
} g_drive;

void DriveThread(void*) {
    std::unique_lock lock(g_drive.mutex);
    for (;;) {
        g_drive.change.wait(lock, [] { return g_drive.state == DvdState::Reading; });
        lock.unlock();
        const bool ok = Read(g_drive.offset, g_drive.out, g_drive.length);  // not written while it reads
        lock.lock();
        g_drive.state = ok ? DvdState::Done : DvdState::Failed;
        if (g_drive.waiting)
            g_drive.change.notify_all();
        else
            WakeIdle();
    }
}

DvdState TakeRead() {
    const DvdState state = g_drive.state;
    if (state != DvdState::Reading)
        g_drive.state = DvdState::Idle;
    return state;
}
}  // namespace

DvdState DvdStartRead(uint64_t offset, void* out, uint32_t length) {
    static const bool s_started = (plat::StartThread("disc", DriveThread, nullptr), true);
    (void)s_started;
    DvdCancelRead();
    if (LogReads() >= 3)
        g_read_chain = GuestChain();
    std::unique_lock lock(g_drive.mutex);
    g_drive.offset = offset;
    g_drive.out = static_cast<uint8_t*>(out);
    g_drive.length = length;
    g_drive.state = DvdState::Reading;
    g_drive.waiting = true;
    g_drive.change.notify_all();
    g_drive.change.wait_for(lock, kInstant, [] { return g_drive.state != DvdState::Reading; });
    g_drive.waiting = false;
    return TakeRead();
}

DvdState DvdTakeRead() {
    std::lock_guard lock(g_drive.mutex);
    return TakeRead();
}

void DvdCancelRead() {
    std::unique_lock lock(g_drive.mutex);
    g_drive.waiting = true;
    g_drive.change.wait(lock, [] { return g_drive.state != DvdState::Reading; });
    g_drive.waiting = false;
    TakeRead();
}

}  // namespace sh
