// .pak reader shared by the game (custom_assets.cpp) and the small debug exes (debug_ui.cpp).
// Format, built by tools/make_pak.py, all little-endian:
//   "SHPK", u32 version, u32 count, then per file: u16 name length, name (UTF-8, '/' separators),
//   v1: u32 size, bytes
//   v2: u32 stored size, u32 original size, bytes (zstd frame when stored != original, else raw)
// The stored bytes are XOR-ed with a xorshift32 keystream seeded from the name (FNV-1a | 1).
#include "pak.h"

#include <zstd.h>

#include <cstring>

namespace sh {

bool ParsePak(const std::vector<uint8_t>& all, PakFiles& files) {
    auto u32 = [&](size_t o) { return uint32_t(all[o]) | all[o + 1] << 8 | all[o + 2] << 16 | uint32_t(all[o + 3]) << 24; };
    if (all.size() < 12 || std::memcmp(all.data(), "SHPK", 4) != 0)
        return false;
    const uint32_t version = u32(4);
    if (version != 1 && version != 2)
        return false;
    const size_t head = version == 2 ? 8 : 4;
    size_t o = 12;
    for (uint32_t i = 0, n = u32(8); i < n; i++) {
        if (o + 2 > all.size())
            return false;
        const size_t nlen = all[o] | all[o + 1] << 8;
        o += 2;
        if (o + nlen + head > all.size())
            return false;
        std::string name(reinterpret_cast<const char*>(&all[o]), nlen);
        o += nlen;
        const size_t size = u32(o);
        const size_t raw = version == 2 ? u32(o + 4) : size;
        o += head;
        if (o + size > all.size())
            return false;
        uint32_t x = 2166136261u;
        for (unsigned char c : name)
            x = (x ^ c) * 16777619u;
        x |= 1u;
        std::vector<uint8_t> data(all.begin() + o, all.begin() + o + size);
        for (uint8_t& b : data) {
            x ^= x << 13, x ^= x >> 17, x ^= x << 5;
            b ^= uint8_t(x);
        }
        o += size;
        if (raw != size) {
            std::vector<uint8_t> out(raw);
            const size_t got = ZSTD_decompress(out.data(), raw, data.data(), data.size());
            if (ZSTD_isError(got) || got != raw)
                return false;
            data = std::move(out);
        }
        files.emplace(std::move(name), std::move(data));
    }
    return true;
}

}  // namespace sh
