// Baseline JPEG writer (JFIF, YCbCr 4:2:0, the standard Annex K tables scaled by quality like libjpeg):
// achievement screenshots (retroachievements.cpp). Same code on Windows and Linux.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <vector>

#include "platform.h"

namespace {

constexpr uint8_t kZig[64] = {0,  1,  8,  16, 9,  2,  3,  10, 17, 24, 32, 25, 18, 11, 4,  5,  12, 19, 26, 33, 40, 48,
                              41, 34, 27, 20, 13, 6,  7,  14, 21, 28, 35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23,
                              30, 37, 44, 51, 58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63};
constexpr uint8_t kLumQ[64] = {16, 11, 10, 16, 24,  40,  51,  61,  12, 12, 14, 19, 26,  58,  60,  55,
                               14, 13, 16, 24, 40,  57,  69,  56,  14, 17, 22, 29, 51,  87,  80,  62,
                               18, 22, 37, 56, 68,  109, 103, 77,  24, 35, 55, 64, 81,  104, 113, 92,
                               49, 64, 78, 87, 103, 121, 120, 101, 72, 92, 95, 98, 112, 100, 103, 99};
constexpr uint8_t kChrQ[64] = {17, 18, 24, 47, 99, 99, 99, 99, 18, 21, 26, 66, 99, 99, 99, 99, 24, 26, 56, 99, 99, 99,
                               99, 99, 47, 66, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99,
                               99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99};
constexpr uint8_t kDcLumBits[16] = {0, 1, 5, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0};
constexpr uint8_t kDcChrBits[16] = {0, 3, 1, 1, 1, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0};
constexpr uint8_t kDcVals[12] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11};
constexpr uint8_t kAcLumBits[16] = {0, 2, 1, 3, 3, 2, 4, 3, 5, 5, 4, 4, 0, 0, 1, 0x7d};
constexpr uint8_t kAcLumVals[162] = {
    0x01, 0x02, 0x03, 0x00, 0x04, 0x11, 0x05, 0x12, 0x21, 0x31, 0x41, 0x06, 0x13, 0x51, 0x61, 0x07, 0x22, 0x71, 0x14,
    0x32, 0x81, 0x91, 0xa1, 0x08, 0x23, 0x42, 0xb1, 0xc1, 0x15, 0x52, 0xd1, 0xf0, 0x24, 0x33, 0x62, 0x72, 0x82, 0x09,
    0x0a, 0x16, 0x17, 0x18, 0x19, 0x1a, 0x25, 0x26, 0x27, 0x28, 0x29, 0x2a, 0x34, 0x35, 0x36, 0x37, 0x38, 0x39, 0x3a,
    0x43, 0x44, 0x45, 0x46, 0x47, 0x48, 0x49, 0x4a, 0x53, 0x54, 0x55, 0x56, 0x57, 0x58, 0x59, 0x5a, 0x63, 0x64, 0x65,
    0x66, 0x67, 0x68, 0x69, 0x6a, 0x73, 0x74, 0x75, 0x76, 0x77, 0x78, 0x79, 0x7a, 0x83, 0x84, 0x85, 0x86, 0x87, 0x88,
    0x89, 0x8a, 0x92, 0x93, 0x94, 0x95, 0x96, 0x97, 0x98, 0x99, 0x9a, 0xa2, 0xa3, 0xa4, 0xa5, 0xa6, 0xa7, 0xa8, 0xa9,
    0xaa, 0xb2, 0xb3, 0xb4, 0xb5, 0xb6, 0xb7, 0xb8, 0xb9, 0xba, 0xc2, 0xc3, 0xc4, 0xc5, 0xc6, 0xc7, 0xc8, 0xc9, 0xca,
    0xd2, 0xd3, 0xd4, 0xd5, 0xd6, 0xd7, 0xd8, 0xd9, 0xda, 0xe1, 0xe2, 0xe3, 0xe4, 0xe5, 0xe6, 0xe7, 0xe8, 0xe9, 0xea,
    0xf1, 0xf2, 0xf3, 0xf4, 0xf5, 0xf6, 0xf7, 0xf8, 0xf9, 0xfa};
constexpr uint8_t kAcChrBits[16] = {0, 2, 1, 2, 4, 4, 3, 4, 7, 5, 4, 4, 0, 1, 2, 0x77};
constexpr uint8_t kAcChrVals[162] = {
    0x00, 0x01, 0x02, 0x03, 0x11, 0x04, 0x05, 0x21, 0x31, 0x06, 0x12, 0x41, 0x51, 0x07, 0x61, 0x71, 0x13, 0x22, 0x32,
    0x81, 0x08, 0x14, 0x42, 0x91, 0xa1, 0xb1, 0xc1, 0x09, 0x23, 0x33, 0x52, 0xf0, 0x15, 0x62, 0x72, 0xd1, 0x0a, 0x16,
    0x24, 0x34, 0xe1, 0x25, 0xf1, 0x17, 0x18, 0x19, 0x1a, 0x26, 0x27, 0x28, 0x29, 0x2a, 0x35, 0x36, 0x37, 0x38, 0x39,
    0x3a, 0x43, 0x44, 0x45, 0x46, 0x47, 0x48, 0x49, 0x4a, 0x53, 0x54, 0x55, 0x56, 0x57, 0x58, 0x59, 0x5a, 0x63, 0x64,
    0x65, 0x66, 0x67, 0x68, 0x69, 0x6a, 0x73, 0x74, 0x75, 0x76, 0x77, 0x78, 0x79, 0x7a, 0x82, 0x83, 0x84, 0x85, 0x86,
    0x87, 0x88, 0x89, 0x8a, 0x92, 0x93, 0x94, 0x95, 0x96, 0x97, 0x98, 0x99, 0x9a, 0xa2, 0xa3, 0xa4, 0xa5, 0xa6, 0xa7,
    0xa8, 0xa9, 0xaa, 0xb2, 0xb3, 0xb4, 0xb5, 0xb6, 0xb7, 0xb8, 0xb9, 0xba, 0xc2, 0xc3, 0xc4, 0xc5, 0xc6, 0xc7, 0xc8,
    0xc9, 0xca, 0xd2, 0xd3, 0xd4, 0xd5, 0xd6, 0xd7, 0xd8, 0xd9, 0xda, 0xe2, 0xe3, 0xe4, 0xe5, 0xe6, 0xe7, 0xe8, 0xe9,
    0xea, 0xf2, 0xf3, 0xf4, 0xf5, 0xf6, 0xf7, 0xf8, 0xf9, 0xfa};

struct Huff {
    uint16_t code[256] = {};
    uint8_t size[256] = {};
    Huff(const uint8_t* bits, const uint8_t* vals) {
        uint16_t c = 0;
        int k = 0;
        for (int len = 1; len <= 16; ++len) {
            for (int i = 0; i < bits[len - 1]; ++i, ++k) {
                code[vals[k]] = c++;
                size[vals[k]] = uint8_t(len);
            }
            c <<= 1;
        }
    }
};

struct Writer {
    std::vector<uint8_t> out;
    uint32_t acc = 0;
    int n = 0;
    void put(uint32_t bits, int len) {
        acc = (acc << len) | (bits & ((1u << len) - 1));
        n += len;
        while (n >= 8) {
            const uint8_t b = uint8_t(acc >> (n - 8));
            out.push_back(b);
            if (b == 0xFF)
                out.push_back(0);
            n -= 8;
        }
    }
    void flush() {
        if (n > 0)
            put(0x7F, 8 - n);
    }
};

void Block(Writer& w, const float* in, const uint8_t* q, int& dc, const Huff& hdc, const Huff& hac) {
    static float s_cos[8][8];
    static bool s_init = false;
    if (!s_init) {
        for (int x = 0; x < 8; ++x)
            for (int u = 0; u < 8; ++u)
                s_cos[x][u] = std::cos(float(2 * x + 1) * float(u) * 3.14159265f / 16.f) * (u == 0 ? 0.70710678f : 1.f);
        s_init = true;
    }
    float tmp[64], co[64];
    for (int y = 0; y < 8; ++y)
        for (int u = 0; u < 8; ++u) {
            float s = 0.f;
            for (int x = 0; x < 8; ++x)
                s += in[y * 8 + x] * s_cos[x][u];
            tmp[y * 8 + u] = s * 0.5f;
        }
    for (int u = 0; u < 8; ++u)
        for (int v = 0; v < 8; ++v) {
            float s = 0.f;
            for (int y = 0; y < 8; ++y)
                s += tmp[y * 8 + u] * s_cos[y][v];
            co[v * 8 + u] = s * 0.5f;
        }
    int z[64];
    for (int k = 0; k < 64; ++k)
        z[k] = int(std::lround(co[kZig[k]] / float(q[kZig[k]])));
    auto bits = [](int v, int& len) {
        int a = v < 0 ? -v : v;
        len = 0;
        while (a) {
            ++len;
            a >>= 1;
        }
        return uint32_t(v < 0 ? v - 1 : v);
    };
    int len;
    const int diff = z[0] - dc;
    dc = z[0];
    uint32_t b = bits(diff, len);
    w.put(hdc.code[len], hdc.size[len]);
    if (len)
        w.put(b, len);
    int run = 0;
    for (int k = 1; k < 64; ++k) {
        if (z[k] == 0) {
            ++run;
            continue;
        }
        while (run > 15) {
            w.put(hac.code[0xF0], hac.size[0xF0]);
            run -= 16;
        }
        b = bits(z[k], len);
        const int sym = (run << 4) | len;
        w.put(hac.code[sym], hac.size[sym]);
        w.put(b, len);
        run = 0;
    }
    if (run > 0)
        w.put(hac.code[0], hac.size[0]);
}

}  // namespace

namespace sh {

// rgba: w x h, 4 bytes a pixel (alpha ignored). quality 1..100.
bool SaveJpeg(const std::filesystem::path& path, const uint8_t* rgba, int w, int h, int quality) {
    if (rgba == nullptr || w <= 0 || h <= 0 || w > 65535 || h > 65535)
        return false;
    quality = std::clamp(quality, 1, 100);
    const int scale = quality < 50 ? 5000 / quality : 200 - quality * 2;
    uint8_t ql[64], qc[64];
    for (int i = 0; i < 64; ++i) {
        ql[i] = uint8_t(std::clamp((kLumQ[i] * scale + 50) / 100, 1, 255));
        qc[i] = uint8_t(std::clamp((kChrQ[i] * scale + 50) / 100, 1, 255));
    }
    static const Huff hdl(kDcLumBits, kDcVals), hdc(kDcChrBits, kDcVals), hal(kAcLumBits, kAcLumVals),
        hac(kAcChrBits, kAcChrVals);
    Writer wr;
    auto& o = wr.out;
    auto u16 = [&](int v) {
        o.push_back(uint8_t(v >> 8));
        o.push_back(uint8_t(v));
    };
    o.insert(o.end(), {0xFF, 0xD8, 0xFF, 0xE0, 0, 16, 'J', 'F', 'I', 'F', 0, 1, 1, 0, 0, 1, 0, 1, 0, 0});
    o.insert(o.end(), {0xFF, 0xDB});
    u16(2 + 2 * 65);
    o.push_back(0);
    for (int k = 0; k < 64; ++k)
        o.push_back(ql[kZig[k]]);
    o.push_back(1);
    for (int k = 0; k < 64; ++k)
        o.push_back(qc[kZig[k]]);
    o.insert(o.end(), {0xFF, 0xC0, 0, 17, 8});
    u16(h);
    u16(w);
    o.insert(o.end(), {3, 1, 0x22, 0, 2, 0x11, 1, 3, 0x11, 1});
    auto dht = [&](int cls, const uint8_t* bits, const uint8_t* vals) {
        int n = 0;
        for (int i = 0; i < 16; ++i)
            n += bits[i];
        o.insert(o.end(), {0xFF, 0xC4});
        u16(2 + 1 + 16 + n);
        o.push_back(uint8_t(cls));
        o.insert(o.end(), bits, bits + 16);
        o.insert(o.end(), vals, vals + n);
    };
    dht(0x00, kDcLumBits, kDcVals);
    dht(0x10, kAcLumBits, kAcLumVals);
    dht(0x01, kDcChrBits, kDcVals);
    dht(0x11, kAcChrBits, kAcChrVals);
    o.insert(o.end(), {0xFF, 0xDA, 0, 12, 3, 1, 0x00, 2, 0x11, 3, 0x11, 0, 63, 0});
    auto px = [&](int x, int y) {
        x = std::clamp(x, 0, w - 1);
        y = std::clamp(y, 0, h - 1);
        return rgba + (size_t(y) * size_t(w) + size_t(x)) * 4;
    };
    int dy = 0, dcb = 0, dcr = 0;
    float yb[64], cb[64], cr[64];
    for (int my = 0; my < h; my += 16)
        for (int mx = 0; mx < w; mx += 16) {
            for (int by = 0; by < 2; ++by)
                for (int bx = 0; bx < 2; ++bx) {
                    for (int y = 0; y < 8; ++y)
                        for (int x = 0; x < 8; ++x) {
                            const uint8_t* p = px(mx + bx * 8 + x, my + by * 8 + y);
                            yb[y * 8 + x] = 0.299f * p[0] + 0.587f * p[1] + 0.114f * p[2] - 128.f;
                        }
                    Block(wr, yb, ql, dy, hdl, hal);
                }
            for (int y = 0; y < 8; ++y)
                for (int x = 0; x < 8; ++x) {
                    float r = 0, g = 0, b = 0;
                    for (int j = 0; j < 2; ++j)
                        for (int i = 0; i < 2; ++i) {
                            const uint8_t* p = px(mx + x * 2 + i, my + y * 2 + j);
                            r += p[0], g += p[1], b += p[2];
                        }
                    r *= 0.25f, g *= 0.25f, b *= 0.25f;
                    cb[y * 8 + x] = -0.168736f * r - 0.331264f * g + 0.5f * b;
                    cr[y * 8 + x] = 0.5f * r - 0.418688f * g - 0.081312f * b;
                }
            Block(wr, cb, qc, dcb, hdc, hac);
            Block(wr, cr, qc, dcr, hdc, hac);
        }
    wr.flush();
    o.push_back(0xFF);
    o.push_back(0xD9);
    FILE* f = plat::Fopen(path, "wb");
    if (f == nullptr)
        return false;
    const bool ok = std::fwrite(o.data(), 1, o.size(), f) == o.size();
    std::fclose(f);
    return ok;
}

}  // namespace sh
