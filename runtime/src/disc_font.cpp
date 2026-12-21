// The achievements popup's lettering (see disc_font.h): the disc's sonic_e.prs glyphs, the hand corrections
// the user approved letter by letter, and the accented letters (and ñ, ¡, ¿, ç) composed from the font's own
// pieces. Same result, pixel for pixel, as the prototype it comes from (scaling and rotation as PIL's NEAREST).
#include "disc_font.h"
#include "disc_assets.h"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <cstring>
#include <initializer_list>
#include <string>

namespace sh {
#ifdef SH_DEBUG_TOOLS
bool SavePngFile(const std::filesystem::path& path, const std::vector<uint8_t>& rgba, uint32_t w, uint32_t h);  // custom_assets.cpp
#endif
namespace {

// A grey image (0..255): a glyph, or one of its pieces.
struct Gray {
    int w = 0, h = 0;
    std::vector<uint8_t> p;
    Gray() = default;
    Gray(int w_, int h_) : w(w_), h(h_), p(size_t(std::max(w_, 0)) * std::max(h_, 0), 0) {}
    uint8_t At(int x, int y) const { return x >= 0 && y >= 0 && x < w && y < h ? p[size_t(y) * w + x] : 0; }
    uint8_t& Px(int x, int y) { return p[size_t(y) * w + x]; }
};

struct Box {
    int l = 0, t = 0, r = 0, b = 0;
    bool ok = false;
};

// Bounding box of the pixels >= thr (1: any ink; 128: the solid part).
Box BBox(const Gray& g, int thr) {
    Box bb{g.w, g.h, 0, 0, false};
    for (int y = 0; y < g.h; ++y)
        for (int x = 0; x < g.w; ++x)
            if (g.At(x, y) >= thr) {
                bb.l = std::min(bb.l, x), bb.t = std::min(bb.t, y);
                bb.r = std::max(bb.r, x + 1), bb.b = std::max(bb.b, y + 1);
                bb.ok = true;
            }
    return bb;
}

Gray Crop(const Gray& g, const Box& bb) {  // outside the image: empty
    if (!bb.ok)
        return g;
    Gray o(bb.r - bb.l, bb.b - bb.t);
    for (int y = 0; y < o.h; ++y)
        for (int x = 0; x < o.w; ++x)
            o.Px(x, y) = g.At(bb.l + x, bb.t + y);
    return o;
}

void Put(Gray& dst, const Gray& src, int x0, int y0) {  // the brighter of both, pixel by pixel
    for (int y = 0; y < src.h; ++y)
        for (int x = 0; x < src.w; ++x)
            if (x0 + x >= 0 && y0 + y >= 0 && x0 + x < dst.w && y0 + y < dst.h)
                dst.Px(x0 + x, y0 + y) = std::max(dst.Px(x0 + x, y0 + y), src.At(x, y));
}

Gray FlipX(const Gray& g) {
    Gray o(g.w, g.h);
    for (int y = 0; y < g.h; ++y)
        for (int x = 0; x < g.w; ++x)
            o.Px(x, y) = g.At(g.w - 1 - x, y);
    return o;
}

int Coord(double v) { return v < 0.0 ? -1 : int(v); }  // PIL's nearest sampling

// Narrower, nearest neighbour, as PIL's resize: source x of column x at (x + 0.5) * w / nw, summed step by step.
Gray ResizeW(const Gray& g, int nw) {
    Gray o(nw, g.h);
    const double step = double(g.w) / nw;
    double xo = step * 0.5;
    for (int x = 0; x < nw; ++x, xo += step) {
        const int xi = Coord(xo);
        if (xi >= 0 && xi < g.w)
            for (int y = 0; y < g.h; ++y)
                o.Px(x, y) = g.At(xi, y);
    }
    return o;
}

// Half a turn around (adv / 2, 12.5), as PIL's rotate(180, center=...): what falls outside the cell is lost.
Gray Turn(const Gray& g, int adv) {
    Gray o(g.w, g.h);
    for (int y = 0; y < g.h; ++y) {
        const int sy = Coord(25.0 - (y + 0.5));
        for (int x = 0; x < g.w; ++x) {
            const int sx = Coord(double(adv) - (x + 0.5));
            if (sx >= 0 && sx < g.w && sy >= 0 && sy < g.h)
                o.Px(x, y) = g.At(sx, sy);
        }
    }
    return o;
}

int FloorDiv2(int v) { return v >= 0 ? v / 2 : -((-v + 1) / 2); }

struct Glyph {
    Gray im;
    int adv = 0;
    bool present = false;
};

// ---- Hand corrections (letter by letter, approved by the user). Metrics of the font itself: caps rows 6-19,
// stems 4 px (left x1-4, right x10-13); lowercase x-height rows 10-19, stems 3 px (left x1-3, right x9-11).
// Levels: 0 empty, 1 '.', 2 '+', 3 '#'.
using Grid = std::array<std::array<uint8_t, 24>, 24>;
using Rows = std::initializer_list<int>;

std::vector<int> Range(int a, int b, std::vector<int> v = {}) {  // a .. b - 1, after v
    for (int i = a; i < b; ++i)
        v.push_back(i);
    return v;
}

template <class R>
void Fill(Grid& g, int x, const R& rows) {  // stem one column wider to the left: x solid, x-1 its edge
    for (int y : rows) {
        g[y][x] = 3;
        if (g[y][x - 1] == 0)
            g[y][x - 1] = 1;
    }
}

template <class R>
void Thin(Grid& g, int x, const R& rows) {  // stem one column narrower on its left: x becomes the edge
    for (int y : rows) {
        g[y][x] = 1;
        // the stem's old grey edge goes, unless it is part of a row's edge going on to its left
        // (under the s's middle bar, over the j's hook): then it stays, light
        if (g[y][x - 1] == 1 || g[y][x - 1] == 2)
            g[y][x - 1] = x >= 2 && g[y][x - 2] != 0 ? 1 : 0;
    }
}

template <class R>
void Edge(Grid& g, int x, const R& rows) {
    for (int y : rows)
        if (g[y][x] == 0)
            g[y][x] = 1;
}

// Rows drawn by the user, from row y0 (levels as text: '_' 0, '.' 1, '+' 2, '#' 3).
void Drawn(Grid& g, int y0, std::initializer_list<const char*> lines) {
    static constexpr char kLevels[] = "_.+#";
    int i = 0;
    for (const char* line : lines) {
        for (int x = 0; line[x] != '\0'; ++x)
            g[y0 + i][x] = uint8_t(std::strchr(kLevels, line[x]) - kLevels);
        ++i;
    }
}

void Halo(Grid& g) {  // the font's outer edge: every empty pixel beside ink ('+' or '#', 4 neighbours) light grey
    Grid ink{};
    for (int y = 0; y < 24; ++y)
        for (int x = 0; x < 24; ++x)
            ink[y][x] = g[y][x] >= 2;
    static const int kDir[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
    for (int y = 0; y < 24; ++y)
        for (int x = 0; x < 24; ++x) {
            if (g[y][x] != 0)
                continue;
            for (const auto& d : kDir) {
                const int nx = x + d[0], ny = y + d[1];
                if (nx >= 0 && ny >= 0 && nx < 24 && ny < 24 && ink[ny][nx]) {
                    g[y][x] = 1;
                    break;
                }
            }
        }
}

void ClipTop(Grid& g, int r) {  // row r out of the letter: only the edge over the row below stays
    for (int x = 0; x < 24; ++x)
        g[r][x] = g[r + 1][x] == 3 ? 1 : 0;
}

void DelRow(Grid& g, int r) {  // row r out, the rows above it one lower
    for (int y = r; y > 0; --y)
        g[y] = g[y - 1];
    g[0].fill(0);
}

void DupCol(Grid& g, int x) {  // column x twice (the glyph one wider)
    for (auto& row : g) {
        for (int i = 23; i > x; --i)
            row[i] = row[i - 1];
    }
}

// True if the letter has corrections (applied to g); extra advance in adv_add.
bool Fix(int c, Grid& g, int& adv_add) {
    switch (c) {
        // caps: right stems x11-13 -> x10-13
        case 'B': Fill(g, 10, Rows{9, 10, 15, 16}); break;
        case 'G': Fill(g, 10, Rows{14, 15, 16}); break;
        case 'H': Fill(g, 10, Range(14, 20, Range(6, 11))); break;
        case 'N': Fill(g, 10, Range(6, 12)); break;
        case 'P': Fill(g, 10, Rows{9, 10, 11}); break;
        case 'R': Fill(g, 10, Range(16, 20)); break;
        case 'U': Fill(g, 10, Range(6, 16)); break;
        // caps over row 5
        case 'A':
        case 'E':
        case 'K':
        case 'Q':
        case 'Z': ClipTop(g, 5); break;
        case 'J':  // stem x9-12, no grey edges
            ClipTop(g, 5);
            Edge(g, 8, Range(6, 15));
            Edge(g, 13, Range(6, 18));
            break;
        case 'M':  // both stems 3 -> 4 (a column more in each)
            DupCol(g, 2);
            DupCol(g, 15);
            adv_add = 2;
            break;
        // lowercase: right stems x8-11 -> x9-11
        case 'a': Thin(g, 8, Rows{12, 13, 16, 17}); break;
        case 'd': Thin(g, 8, Rows{6, 7, 8, 9, 13, 14, 15, 16}); break;
        case 'h': Thin(g, 8, Range(13, 20)); break;
        case 'u': Thin(g, 8, Range(10, 17)); break;
        case 'q': Thin(g, 8, Rows{13, 14, 15, 19, 20}); break;
        case 's':  // as the user drew it (2026-12-20): lower stem x8-10 + '+' (the upper one mirrored), right edge
                   // on the bars' x10, the middle and bottom bars' right ends rounded
            Drawn(g, 14, {"_#########+__", "_+#########__", "_......+###__", ".......+###__", ".##########__",
                          ".#########+__", "...........__"});
            Halo(g);
            break;
        case 'j': Thin(g, 3, Range(10, 19, {6, 7})); break;
        case 't': Thin(g, 7, Rows{6, 7, 8, 9, 13, 14, 15, 16}); break;
        case 'e': DelRow(g, 12); break;  // top one row over the x-height: a counter row out, the top one lower
        case '9': Fill(g, 10, Rows{9, 10}); break;
        default: return false;
    }
    return true;
}

// ---- Accented letters: base + accent, both from the font.
struct Accented {
    uint8_t code;
    char base, accent;  // accent: '\'' acute, '`' grave, '^' circumflex, ':' diaeresis, '~' tilde
};
constexpr Accented kAccented[] = {
    {0xE1, 'a', '\''}, {0xE0, 'a', '`'}, {0xE2, 'a', '^'}, {0xE4, 'a', ':'}, {0xE3, 'a', '~'},
    {0xE9, 'e', '\''}, {0xE8, 'e', '`'}, {0xEA, 'e', '^'}, {0xEB, 'e', ':'},
    {0xED, 'i', '\''}, {0xEC, 'i', '`'}, {0xEE, 'i', '^'}, {0xEF, 'i', ':'},
    {0xF3, 'o', '\''}, {0xF2, 'o', '`'}, {0xF4, 'o', '^'}, {0xF6, 'o', ':'}, {0xF5, 'o', '~'},
    {0xFA, 'u', '\''}, {0xF9, 'u', '`'}, {0xFB, 'u', '^'}, {0xFC, 'u', ':'},
    {0xF1, 'n', '~'},
    {0xFD, 'y', '\''}, {0xFF, 'y', ':'},
    {0xC1, 'A', '\''}, {0xC0, 'A', '`'}, {0xC2, 'A', '^'}, {0xC4, 'A', ':'}, {0xC3, 'A', '~'},
    {0xC9, 'E', '\''}, {0xC8, 'E', '`'}, {0xCA, 'E', '^'}, {0xCB, 'E', ':'},
    {0xCD, 'I', '\''}, {0xCC, 'I', '`'}, {0xCE, 'I', '^'}, {0xCF, 'I', ':'},
    {0xD3, 'O', '\''}, {0xD2, 'O', '`'}, {0xD4, 'O', '^'}, {0xD6, 'O', ':'}, {0xD5, 'O', '~'},
    {0xDA, 'U', '\''}, {0xD9, 'U', '`'}, {0xDB, 'U', '^'}, {0xDC, 'U', ':'},
    {0xD1, 'N', '~'},
};

struct Font {
    std::array<Glyph, 256> g;   // corrected
    Gray acute, grave, circ, diae, tilde, comma;

    const Gray& Accent(char a) const {
        switch (a) {
            case '\'': return acute;
            case '`': return grave;
            case '^': return circ;
            case ':': return diae;
            default: return tilde;
        }
    }

    // A letter of the atlas (its 24 x 24 picture and advance); false if the font has none.
    bool Compose(int c, Gray& im, int& adv) const {
        if (g[c].present && BBox(g[c].im, 1).ok) {
            im = g[c].im, adv = g[c].adv;
            return true;
        }
        for (const Accented& a : kAccented) {
            if (a.code != c)
                continue;
            const Glyph& b = g[uint8_t(a.base)];
            if (!b.present)
                return false;
            im = b.im, adv = b.adv;
            if (a.base == 'i')  // dotless
                for (int y = 0; y < 9; ++y)
                    for (int x = 0; x < 24; ++x)
                        im.Px(x, y) = 0;
            const Gray& acc = Accent(a.accent);
            Box bb = BBox(im, 128);
            if (!bb.ok)
                bb = BBox(im, 1);
            const int top = a.base >= 'A' && a.base <= 'Z' ? 5 : 9;
            Put(im, acc, FloorDiv2(bb.l + bb.r - acc.w), std::max(0, top - 1 - acc.h));
            return true;
        }
        if (c == 0xA1 || c == 0xBF) {  // ¡ ¿: ! ? upside down
            const Glyph& b = g[c == 0xA1 ? '!' : '?'];
            if (!b.present)
                return false;
            im = Turn(b.im, b.adv), adv = b.adv;
            return true;
        }
        if (c == 0xE7 || c == 0xC7) {  // ç Ç: the comma under the c
            const Glyph& b = g[c == 0xE7 ? 'c' : 'C'];
            if (!b.present)
                return false;
            im = b.im, adv = b.adv;
            const Box bb = BBox(im, 128);
            if (!bb.ok)
                return false;
            Put(im, comma, FloorDiv2(bb.l + bb.r - comma.w), bb.b);
            return true;
        }
        return false;
    }
};

Gray Piece(const Glyph& gl, int top = -1, int bottom = -1) {
    Gray p = Crop(gl.im, top < 0 ? BBox(gl.im, 1) : Box{0, top, 24, bottom, true});
    return Crop(p, BBox(p, 1));
}

bool Load(const std::filesystem::path& game_dir, Font& f) {
    const auto raw = disc::ReadAll(game_dir / "files" / "advertise" / "sonic_e.prs");
    std::vector<uint8_t> d;
    if (raw.empty() || !disc::Prs(raw.data(), raw.size(), d) || d.size() < 0x100)
        return false;
    // Header 0x100; entries of 0x10 + 24 x 24 at 2 bits: u16 code, +9 advance, +16 bitmap (MSB first).
    constexpr size_t kStride = 0x10 + 24 * 24 * 2 / 8;
    const size_t n = (d.size() - 0x100) / kStride;
    for (size_t i = 0; i < n; ++i) {
        const uint8_t* e = d.data() + 0x100 + i * kStride;
        const unsigned code = e[0] | (unsigned(e[1]) << 8);
        if (code > 0xFF)
            continue;
        Glyph& gl = f.g[code];
        gl.present = true;
        gl.adv = e[9];
        gl.im = Gray(24, 24);
        for (int b = 0; b < 24 * 24 * 2; b += 2)
            gl.im.p[b / 2] = uint8_t(((e[16 + b / 8] >> (6 - b % 8)) & 3) * 85);
    }
    if (!f.g['`'].present || !f.g['i'].present || !f.g['~'].present || !f.g[','].present)
        return false;
    // Accent pieces, from the uncorrected font.
    f.grave = Piece(f.g['`']);
    f.acute = FlipX(f.grave);
    const Gray dot = Piece(f.g['i'], 5, 9);
    f.tilde = Piece(f.g['~']);
    for (int x = 0; x < f.tilde.w && f.tilde.h > 0; ++x)  // ñ: the disc's '~' has one solid pixel over its bar
        if (f.tilde.Px(x, 0) >= 170)
            f.tilde.Px(x, 0) = 85;
    {  // ^: acute and grave side by side, 3/4 as wide
        const int w = f.acute.w + f.grave.w - 1;
        Gray o(w, std::max(f.acute.h, f.grave.h));
        Put(o, f.acute, 0, 0);
        Put(o, f.grave, f.acute.w - 1, 0);
        f.circ = ResizeW(o, std::max(1, w * 3 / 4));
    }
    f.diae = Gray(dot.w * 2 + 2, dot.h);  // two dots of the i
    Put(f.diae, dot, 0, 0);
    Put(f.diae, dot, dot.w + 2, 0);
    // Hand corrections.
    for (Glyph& gl : f.g) {
        if (!gl.present)
            continue;
        const int c = int(&gl - f.g.data());
        Grid grid;
        for (int y = 0; y < 24; ++y)
            for (int x = 0; x < 24; ++x)
                grid[y][x] = uint8_t(gl.im.Px(x, y) / 85);
        int adv_add = 0;
        if (!Fix(c, grid, adv_add))
            continue;
        for (int y = 0; y < 24; ++y)
            for (int x = 0; x < 24; ++x)
                gl.im.Px(x, y) = uint8_t(grid[y][x] * 85);
        gl.adv += adv_add;
    }
    f.comma = Piece(f.g[',']);
    return true;
}

}  // namespace

bool BuildSonicFontAtlas(const std::filesystem::path& game_dir, std::vector<uint8_t>& rgba, uint32_t& w, uint32_t& h) {
    Font f;
    if (!Load(game_dir, f))
        return false;
    w = 384, h = 385;
    rgba.assign(size_t(w) * h * 4, 0);
    auto px = [&](int x, int y) { return rgba.data() + (size_t(y) * w + x) * 4; };
    for (int cp = 32; cp < 256; ++cp) {
        if (cp == ' ') {  // the font's own space: advance only
            if (f.g[cp].present) {
                uint8_t* p = px(cp, 384);
                p[0] = uint8_t(std::min(f.g[cp].adv, 255)), p[3] = 255;
            }
            continue;
        }
        Gray im;
        int adv = 0;
        if (!f.Compose(cp, im, adv))
            continue;
        const int cw = std::min(24, adv);  // the cell holds the letter up to its advance
        const int x0 = (cp % 16) * 24, y0 = (cp / 16) * 24;
        for (int y = 0; y < 24; ++y)
            for (int x = 0; x < 24; ++x) {
                uint8_t* p = px(x0 + x, y0 + y);
                p[0] = p[1] = p[2] = 255;
                p[3] = x < cw ? im.At(x, y) : 0;
            }
        uint8_t* p = px(cp, 384);
        p[0] = uint8_t(std::min(adv, 255)), p[3] = 255;
    }
#ifdef SH_DEBUG_TOOLS
    if (const char* dump = std::getenv("SH_DUMP_SONIC_FONT"); dump != nullptr && *dump != '\0')
        SavePngFile(dump, rgba, w, h);
#endif
    return true;
}

}  // namespace sh
