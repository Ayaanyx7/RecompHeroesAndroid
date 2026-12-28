// Mods made for the PC release (Reloaded-II: ModConfig.json, dvdroot\\...): which of their files this game reads, and
// whether their voices are Japanese.
// Notas: docs/notas_codigo.md#pc_mods
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <functional>
#include <string>
#include <vector>

#include "bytes.h"
#include "platform.h"
#include "runtime.h"

namespace sh {
namespace {
// Part of a file, up to its end. The banks are mostly samples, not needed here.
std::vector<uint8_t> ReadPart(std::ifstream& in, uint64_t at, size_t size) {
    std::vector<uint8_t> b(size);
    in.clear();
    in.seekg(std::streamoff(at));
    in.read(reinterpret_cast<char*>(b.data()), std::streamsize(size));
    b.resize(size_t(in.gcount()));
    return b;
}

// Clip lengths in seconds, longest first, of the disc's bank (.mlt with one bank: "gcaxMPBW" samples at 0x50, then
// "gcaxMPBP" tables, one 0x50-byte record per clip up to the offset in their second word). It plays at 22050 Hz.
std::vector<float> DiscClips(const std::filesystem::path& file) {
    std::ifstream in(file, std::ios::binary);
    const std::vector<uint8_t> head = ReadPart(in, 0, 0x60);
    std::vector<float> clips;
    if (head.size() < 0x60 || std::memcmp(&head[0x50], "gcaxMPBW", 8) != 0)
        return clips;
    const std::vector<uint8_t> tables = ReadPart(in, 0x70ull + Be32(&head[0x5C]), 0x10000);
    if (tables.size() < 0x20)
        return clips;
    const size_t first = Be32(&tables[0]) & 0xFFFFFFu, last = Be32(&tables[4]) & 0xFFFFFFu;
    for (size_t o = first; o + 0x50 <= last && o + 4 <= tables.size(); o += 0x50)
        clips.push_back(float(Be32(&tables[o])) / 22050.f);
    std::sort(clips.begin(), clips.end(), std::greater<>());
    return clips;
}

// The same of a PC bank (.pac): count, table offset, data size; 16 bytes per clip {id, data offset}, then a WAVEFORMAT.
std::vector<float> PcClips(const std::filesystem::path& file) {
    std::ifstream in(file, std::ios::binary);
    const std::vector<uint8_t> head = ReadPart(in, 0, 0x10);
    std::vector<float> clips;
    if (head.size() < 0x10)
        return clips;
    const size_t count = Le32(&head[0]);
    const uint32_t size = Le32(&head[8]);
    if (count == 0 || count > 4096)
        return clips;
    const std::vector<uint8_t> table = ReadPart(in, Le32(&head[4]), (count + 1) * 16);
    if (table.size() < (count + 1) * 16)
        return clips;
    const uint32_t per_second = Le32(&table[count * 16 + 8]);
    if (per_second == 0)
        return clips;
    for (size_t i = 0; i < count; ++i) {
        const uint32_t at = Le32(&table[i * 16 + 4]);
        const uint32_t end = i + 1 < count ? Le32(&table[(i + 1) * 16 + 4]) : size;
        if (end < at)
            return {};
        clips.push_back(float(end - at) / float(per_second));
    }
    std::sort(clips.begin(), clips.end(), std::greater<>());
    return clips;
}

float Distance(const std::vector<float>& a, const std::vector<float>& b) {
    float d = 0.f;
    for (size_t i = 0; i < std::min(a.size(), b.size()); ++i)
        d += std::fabs(a[i] - b[i]);
    return d;
}
}  // namespace

// CRI's own formats are the same on every console; the rest of a PC mod (models, textures, collisions, texts) is laid
// out for the PC and would crash this game.
bool PcModFileWorks(const std::filesystem::path& file) {
    const std::string ext = plat::LowerUtf8(file.extension());
    return ext == ".adx" || ext == ".afs" || ext == ".sfd";
}

bool IsJapaneseBank(const std::filesystem::path& pac, const std::filesystem::path& game_dir) {
    if (plat::LowerUtf8(pac.filename()) != "bank3e.pac")
        return false;
    const std::vector<float> clips = PcClips(pac);
    const std::vector<float> jp = DiscClips(game_dir / "files" / "SE_VOICE_J.mlt");
    const std::vector<float> en = DiscClips(game_dir / "files" / "SE_VOICE_E.mlt");
    return clips.size() >= 100 && jp.size() >= 100 && en.size() >= 100 && Distance(clips, jp) < Distance(clips, en) * 0.8f;
}
}  // namespace sh
