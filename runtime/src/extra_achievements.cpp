// Achievements card in EXTRA (upper right cell). Native like EXIT (native_menu.h):
// - main_menu_cards.cpp (after Expand2): MAIN.ANM gets a card cloned from CG Theater (main_202 /
//   main_203: CG Theater's art with its words replaced, in letters cut from the game's labels) and
//   the segment ach..achented;
// - wrap fn_1_4360 (EXTRA cursor, mode 8): Right from CG Theater / Up from Audio Room selects it,
//   A plays its decide segment then opens the achievements screen, B is the game's Back;
// - HD menu words: the card's 4x art (AchievementsReplace, the texture hook).
// Notas: docs/notas_codigo.md#extra_achievements
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <mutex>
#include <string>
#include <vector>

#include <xxhash.h>

#include "disc_assets.h"
#include "native_menu.h"
#include "ppc_recomp_shared.h"
#include "runtime.h"

#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#endif
#define STBTT_STATIC
#define STB_TRUETYPE_IMPLEMENTATION
#include "imstb_truetype.h"  // ImGui's stb_truetype (static here, as button_icons.cpp does)
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

extern "C" uint32_t aurora_pcmenu_take_sounds();

namespace sh {
void AchievementsOpenScreen();
bool SavePngFile(const std::filesystem::path& path, const std::vector<uint8_t>& rgba, uint32_t w, uint32_t h);  // custom_assets.cpp
}

namespace {
using namespace sh::menu;
using sh::disc::Tex;

constexpr uint32_t kSel = 0x1ACu;  // EXTRA cursor (sel[2])
constexpr uint32_t kSlot = 2;      // EXTRA's cursor slot
constexpr uint32_t kMode = 8;      // EXTRA's cursor mode
// Upper right: CG Theater (upper left) moved one column right, Audio Room's column (MAIN.ANM at 'cg').
constexpr CardSpec kAchCard{28, 29, {6, 8},
                            {"cg", "cged", "cgeded", "cgent", "cgented"},
                            {"ach", "ached", "acheded", "achent", "achented"},
                            298.0f, 0.0f, "main_202", "main_203"};

bool g_ach = false;           // the Achievements card has the cursor
bool g_open_pending = false;  // decide segment playing; open the screen when it ends

// HD menu words, per card (plain, lit): our 1x art and, built the first time the texture hook sees it
// with HD menu words ready (Fuente HD may be switched on later), its 4x version: CG Theater's 4x card
// with its word's box cleaned and our 4x word on top. The word layers (ach_plain / ach_lit) are fitted on
// the 1x art SH_ACH_DUMP writes (debugHeroes).
constexpr uint32_t kScale = 4;
const char* const kLayer[2] = {"ach_plain.png", "ach_lit.png"};
struct HdCard {
    std::vector<uint8_t> low;  // our 1x art
    uint32_t w = 0, h = 0;
    Tex src;                   // CG Theater's card
    uint64_t src_hash = 0;     // of its texels, as the HD words know it
    bool custom = false;       // the player's own art: left as it is
    bool built = false;
    std::vector<uint8_t> high;  // empty: none
};
std::mutex g_hd_mu;
HdCard g_hd[2];  // under g_hd_mu

// Straight-alpha "over" of `top` onto `dst` (same size).
void Over(std::vector<uint8_t>& dst, const std::vector<uint8_t>& top) {
    for (size_t i = 0; i + 3 < dst.size() && i + 3 < top.size(); i += 4) {
        const float a = top[i + 3] / 255.f;
        if (a <= 0.f)
            continue;
        const float b = dst[i + 3] / 255.f * (1.f - a), oa = a + b;
        for (int c = 0; c < 3; ++c)
            dst[i + c] = uint8_t(std::min(255.f, (top[i + c] * a + dst[i + c] * b) / oa + 0.5f));
        dst[i + 3] = uint8_t(std::min(255.f, oa * 255.f + 0.5f));
    }
}


// The game's own cursor move (fn_1_4058 + fn_1_4028: selection id and its highlight animation).
void GameSelect(PPCContext& ctx, uint8_t* base, uint32_t obj, uint32_t id) {
    sh::Write32(obj + kSel + 0x84u, id);
    SetSlotCell(ctx, base, obj, 2, id);
}

// ---- Button art ----

struct Font {
    std::vector<uint8_t> bytes;
    stbtt_fontinfo info{};
    bool ok = false;
};
const Font& LabelFont() {
    static const Font* f = [] {
        auto* t = new Font;
        for (const char* n : {"fonts/LiberationSans-Bold.ttf", "fonts/Nunito-Regular.ttf"})
            if (t->bytes.clear(), sh::PakFile(n, t->bytes) && !t->bytes.empty() &&
                stbtt_InitFont(&t->info, t->bytes.data(), stbtt_GetFontOffsetForIndex(t->bytes.data(), 0)) != 0) {
                t->ok = true;
                break;
            }
        return t;
    }();
    return *f;
}

// UTF-8 to code points.
std::vector<int> Codepoints(const char* s) {
    std::vector<int> out;
    for (const unsigned char* p = (const unsigned char*)s; *p;) {
        int c = *p++;
        if (c >= 0xC0 && *p) {
            const int n = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : 1;
            c &= 0x3F >> n;
            for (int i = 0; i < n && (*p & 0xC0) == 0x80; ++i)
                c = (c << 6) | (*p++ & 0x3F);
        }
        out.push_back(c);
    }
    return out;
}

// Coverage of `text` at cap height `cap` px, at most `maxw` px wide (squeezed like the game's long
// labels), into a w x h alpha map centred on (cx, cy).
std::vector<float> TextMask(const char* text, float cap, float maxw, float cx, float cy, uint32_t w, uint32_t h) {
    std::vector<float> m(size_t(w) * h, 0.f);
    const Font& f = LabelFont();
    if (!f.ok)
        return m;
    int hx0, hy0, hx1, hy1;
    stbtt_GetCodepointBox(&f.info, 'H', &hx0, &hy0, &hx1, &hy1);
    const float scale = cap / float(std::max(1, hy1 - hy0));
    const std::vector<int> cps = Codepoints(text);
    float adv = 0.f;
    for (size_t i = 0; i < cps.size(); ++i) {
        int a, lsb;
        stbtt_GetCodepointHMetrics(&f.info, cps[i], &a, &lsb);
        adv += a * scale;
        if (i + 1 < cps.size())
            adv += stbtt_GetCodepointKernAdvance(&f.info, cps[i], cps[i + 1]) * scale;
    }
    const float sx = adv > maxw ? maxw / adv : 1.f;
    float x = cx - adv * sx * 0.5f;
    const float baseline = cy + cap * 0.5f;
    for (size_t i = 0; i < cps.size(); ++i) {
        int x0, y0, x1, y1;
        const float fx = x - std::floor(x);
        stbtt_GetCodepointBitmapBoxSubpixel(&f.info, cps[i], scale * sx, scale, fx, 0.f, &x0, &y0, &x1, &y1);
        const int gw = x1 - x0, gh = y1 - y0;
        if (gw > 0 && gh > 0) {
            std::vector<unsigned char> bm(size_t(gw) * gh);
            stbtt_MakeCodepointBitmapSubpixel(&f.info, bm.data(), gw, gh, gw, scale * sx, scale, fx, 0.f, cps[i]);
            const int ox = int(std::floor(x)) + x0, oy = int(std::lround(baseline)) + y0;
            for (int yy = 0; yy < gh; ++yy)
                for (int xx = 0; xx < gw; ++xx) {
                    const int X = ox + xx, Y = oy + yy;
                    if (X >= 0 && Y >= 0 && X < int(w) && Y < int(h))
                        m[size_t(Y) * w + X] = std::max(m[size_t(Y) * w + X], bm[size_t(yy) * gw + xx] / 255.f);
                }
        }
        int a, lsb;
        stbtt_GetCodepointHMetrics(&f.info, cps[i], &a, &lsb);
        x += a * scale * sx;
        if (i + 1 < cps.size())
            x += stbtt_GetCodepointKernAdvance(&f.info, cps[i], cps[i + 1]) * scale * sx;
    }
    return m;
}

// Grows a coverage map by r px (the game's letters are heavier than the font's regular weight).
std::vector<float> Dilate(const std::vector<float>& m, uint32_t w, uint32_t h, float r) {
    std::vector<float> out(m.size(), 0.f);
    const int R = int(std::ceil(r));
    for (int y = 0; y < int(h); ++y)
        for (int x = 0; x < int(w); ++x) {
            float v = 0.f;
            for (int dy = -R; dy <= R; ++dy)
                for (int dx = -R; dx <= R; ++dx) {
                    const int X = x + dx, Y = y + dy;
                    if (X < 0 || Y < 0 || X >= int(w) || Y >= int(h))
                        continue;
                    const float d = std::sqrt(float(dx * dx + dy * dy));
                    const float k = std::clamp(r + 0.5f - d, 0.f, 1.f);
                    v = std::max(v, m[size_t(Y) * w + X] * k);
                }
            out[size_t(y) * w + x] = v;
        }
    return out;
}

// ---- The game's own letters ----
// The Audio Room category labels (ADV_AUDIO.TXD audio_y_030/038/042/046: white words on transparent,
// one set per language folder) use the menu buttons' typeface at the buttons' size. Split into
// letters by their bright columns (the dark drop shadow joins neighbours) and matched to the known
// words, the five languages give enough letters for every label; rows are aligned on kBase.
constexpr int kBase = 22;  // baseline row of a glyph
constexpr int kGap = 2;    // px between letters (measured on all five languages)
struct Glyph {
    int cp = 0, w = 0, h = 0;
    std::vector<float> m;  // white coverage, w x h
};
const std::vector<Glyph>& Letters() {
    static const std::vector<Glyph>* g = [] {
        auto* out = new std::vector<Glyph>;
        struct Src {
            const char* dir;
            const char* words[4];
        };
        static const Src kSrc[] = {
            {"E", {"Theme Song", "Stage BGM", "Event BGM", "Others"}},
            {"S", {"Canci\xC3\xB3n oficial", "BGM de la etapa", "BGM del evento", "Otros"}},
            {"F", {"Chanson officielle", "BGM de l'\xC3\xA9tape", "BGM de l'\xC3\xA9preuve", "Autres"}},
            {"G", {"Offizielles Lied", "BGM der Ebene", "BGM des Ereignisses", "Sonstige"}},
            {"I", {"Brano ufficiale", "BGM Quadro", "BGM Evento", "Altro"}},
        };
        static const char* const kTex[4] = {"audio_y_030", "audio_y_038", "audio_y_042", "audio_y_046"};
        auto have = [&](int cp) {
            return std::any_of(out->begin(), out->end(), [&](const Glyph& q) { return q.cp == cp; });
        };
        for (const Src& s : kSrc) {
            const auto one = sh::disc::ReadAll(sh::g_game_dir / "files" / "advertise" / s.dir / "adv_audio.one");
            std::vector<uint8_t> txd;
            if (one.empty() || !sh::disc::OneFile(one, "ADV_AUDIO.TXD", txd))
                continue;
            for (int i = 0; i < 4; ++i) {
                Tex t;
                if (!sh::disc::TxdTexture(txd, kTex[i], t) || t.w == 0 || int(t.h) < kBase + 3)
                    continue;
                std::vector<int> cps;
                for (int c : Codepoints(s.words[i]))
                    if (c != ' ')
                        cps.push_back(c);
                auto cov = [&](uint32_t x, uint32_t y) {
                    const uint8_t* p = &t.rgba[(size_t(y) * t.w + x) * 4];
                    return float(p[0]) * float(p[3]) / 65025.f;
                };
                auto lit = [&](uint32_t x) {
                    for (uint32_t y = 0; y < t.h; ++y)
                        if (cov(x, y) > 100.f / 255.f)
                            return true;
                    return false;
                };
                std::vector<std::pair<uint32_t, uint32_t>> segs;
                for (uint32_t x = 0; x < t.w;) {
                    if (!lit(x)) {
                        ++x;
                        continue;
                    }
                    const uint32_t a = x;
                    while (x < t.w && lit(x))
                        ++x;
                    segs.emplace_back(a, x);
                }
                if (segs.size() != cps.size())
                    continue;
                // Baseline of this word: the commonest bottom row of its letters.
                std::vector<int> bots;
                for (auto [a, b] : segs) {
                    int bot = 0;
                    for (uint32_t y = 0; y < t.h; ++y)
                        for (uint32_t x = a; x < b; ++x)
                            if (cov(x, y) > 0.4f)
                                bot = int(y);
                    bots.push_back(bot);
                }
                int base = bots[0], best = 0;
                for (int b : bots)
                    if (const int n = int(std::count(bots.begin(), bots.end(), b)); n > best)
                        best = n, base = b;
                for (size_t k = 0; k < segs.size(); ++k) {
                    if (have(cps[k]))
                        continue;
                    Glyph gl;
                    gl.cp = cps[k], gl.w = int(segs[k].second - segs[k].first), gl.h = int(t.h);
                    gl.m.assign(size_t(gl.w) * gl.h, 0.f);
                    for (int y = 0; y < gl.h; ++y) {
                        const int sy = y - (kBase - base);
                        if (sy >= 0 && sy < int(t.h))
                            for (int x = 0; x < gl.w; ++x)
                                gl.m[size_t(y) * gl.w + x] = cov(segs[k].first + uint32_t(x), uint32_t(sy));
                    }
                    out->push_back(std::move(gl));
                }
            }
        }
        // è: é with its accent (the rows above the x-height) mirrored.
        if (!have(0xE8))
            for (const Glyph& q : *out)
                if (q.cp == 0xE9) {
                    Glyph e = q;
                    e.cp = 0xE8;
                    for (int y = 0; y < std::min(e.h, kBase - 12); ++y)
                        std::reverse(e.m.begin() + ptrdiff_t(y) * e.w, e.m.begin() + ptrdiff_t(y + 1) * e.w);
                    out->push_back(std::move(e));
                    break;
                }
        sh::Log("logros: %zu letras del juego", out->size());
        return out;
    }();
    return *g;
}

// `text` in the game's letters into a w x h map, centred on cx with its baseline on row `base`.
// False if a letter is missing.
bool GameWord(const char* text, float cx, int base, uint32_t w, uint32_t h, std::vector<float>& m) {
    const std::vector<Glyph>& gl = Letters();
    std::vector<const Glyph*> word;
    int width = 0;
    for (int c : Codepoints(text)) {
        auto it = std::find_if(gl.begin(), gl.end(), [&](const Glyph& q) { return q.cp == c; });
        if (it == gl.end())
            return false;
        width += (word.empty() ? 0 : kGap) + it->w;
        word.push_back(&*it);
    }
    m.assign(size_t(w) * h, 0.f);
    int x = int(std::lround(cx - 0.5f * float(width)));
    const int oy = base - kBase;
    for (const Glyph* q : word) {
        for (int y = 0; y < q->h; ++y)
            for (int xx = 0; xx < q->w; ++xx) {
                const int X = x + xx, Y = oy + y;
                if (X >= 0 && Y >= 0 && X < int(w) && Y < int(h))
                    m[size_t(Y) * w + X] = std::max(m[size_t(Y) * w + X], q->m[size_t(y) * q->w + xx]);
            }
        x += q->w + kGap;
    }
    return !word.empty();
}

bool IsLetter(const uint8_t* p) {  // the label's grey / white letters on the blue bar
    const int mx = std::max({p[0], p[1], p[2]}), mn = std::min({p[0], p[1], p[2]});
    return p[3] > 128 && mn > 100 && mx - mn < 60;
}

// The game's button art with its words replaced by `text`.
bool MakeButton(const Tex& src, const char* text, std::vector<uint8_t>& out) {
    const uint32_t w = src.w, h = src.h;
    out = src.rgba;
    int x0 = int(w), x1 = -1, y0 = int(h), y1 = -1;
    for (uint32_t y = 0; y < h; ++y)
        for (uint32_t x = 12; x + 12 < w; ++x)
            if (IsLetter(&src.rgba[(size_t(y) * w + x) * 4])) {
                x0 = std::min(x0, int(x)), x1 = std::max(x1, int(x));
                y0 = std::min(y0, int(y)), y1 = std::max(y1, int(y));
            }
    if (x1 < x0 || y1 < y0)
        return false;
    // Letter colour (mean of the letter pixels) and the bar under them (a column left of the words).
    float col[3] = {0, 0, 0};
    int n = 0;
    for (int y = y0; y <= y1; ++y)
        for (int x = x0; x <= x1; ++x) {
            const uint8_t* p = &src.rgba[(size_t(y) * w + x) * 4];
            if (IsLetter(p) && std::min({p[0], p[1], p[2]}) > 150)
                col[0] += p[0], col[1] += p[1], col[2] += p[2], ++n;
        }
    if (n > 0)
        col[0] /= n, col[1] /= n, col[2] /= n;
    const int ex0 = std::max(12, x0 - 4), ex1 = std::min(int(w) - 13, x1 + 4);
    const int ey0 = std::max(0, y0 - 3), ey1 = std::min(int(h) - 1, y1 + 3);
    const int ref = std::max(10, ex0 - 3);
    for (int y = ey0; y <= ey1; ++y)
        for (int x = ex0; x <= ex1; ++x)
            std::memcpy(&out[(size_t(y) * w + x) * 4], &src.rgba[(size_t(y) * w + ref) * 4], 4);
    // Our words on the same baseline and centre: the game's letters, else (no Audio Room art) a
    // font with a dark drop shadow.
    const float cx = 0.5f * float(x0 + x1 + 1), cy = 0.5f * float(y0 + y1 + 1);
    std::vector<float> m;
    const bool game = GameWord(text, cx, y1, w, h, m);
    if (!game)
        m = Dilate(TextMask(text, float(y1 - y0 + 1) * 0.92f, float(w) - 48.f, cx, cy, w, h), w, h, 0.35f);
    for (int pass = game ? 1 : 0; pass < 2; ++pass)
        for (uint32_t y = 0; y < h; ++y)
            for (uint32_t x = 0; x < w; ++x) {
                const int sx = pass == 0 ? int(x) - 1 : int(x), sy = pass == 0 ? int(y) - 1 : int(y);
                if (sx < 0 || sy < 0)
                    continue;
                const float a = m[size_t(sy) * w + sx] * (pass == 0 ? 0.55f : 1.f);
                if (a <= 0.f)
                    continue;
                uint8_t* d = &out[(size_t(y) * w + x) * 4];
                const float c[3] = {pass == 0 ? 0.f : col[0], pass == 0 ? 0.f : col[1], pass == 0 ? 0.f : col[2]};
                for (int k = 0; k < 3; ++k)
                    d[k] = uint8_t(std::lround(d[k] * (1.f - a) + c[k] * a));
            }
    return true;
}

const char* Label(int lang) {
    switch (lang) {
    case 3: return "Logros";
    case 2: return "Succ\xC3\xA8s";
    case 4: return "Erfolge";
    case 5: return "Obiettivi";
    default: return "Achievements";
    }
}

}  // namespace

namespace sh {
bool AchievementsCard(MainCardArt& out) {
    const int lang = GuestLanguage();
    static const char* const kDir[7] = {"J", "E", "F", "S", "G", "I", "K"};
    const char* dir = kDir[std::clamp(lang, 0, 6)];
    auto one = disc::ReadAll(g_game_dir / "files" / "advertise" / dir / "adv_mainmenu.one");
    if (one.empty())
        one = disc::ReadAll(g_game_dir / "files" / "advertise" / "E" / "adv_mainmenu.one");
    std::vector<uint8_t> txd;
    if (one.empty() || !disc::OneFile(one, "ADV_MAINMENU.TXD", txd)) {
        Log("logros: sin adv_mainmenu.one (%s)", dir);
        return false;
    }
    // main_081 / main_084: CG Theater plain / lit, the card's source.
    Tex src[2];
    std::vector<uint8_t> texels[2];
    if (!disc::TxdTexels(txd, "main_081", src[0], texels[0]) || !disc::TxdTexels(txd, "main_084", src[1], texels[1])) {
        Log("logros: texturas del menu EXTRA no encontradas");
        return false;
    }
    static const char* const kCustom[2] = {"achievements_button.png", "achievements_button_on.png"};
    HdCard hd[2];
#ifdef SH_DEBUG_TOOLS
    const char* dump = std::getenv("SH_ACH_DUMP");  // tests: the 1x art of the card's words
#else
    constexpr const char* dump = nullptr;
#endif
    for (int i = 0; i < 2; ++i) {
        const bool custom = CustomLoad(kCustom[i], out.rgba[i], out.w[i], out.h[i]);
        if (custom) {
            Log("custom: %s (%ux%u)", kCustom[i], out.w[i], out.h[i]);
        } else if (MakeButton(src[i], Label(lang), out.rgba[i])) {
            out.w[i] = src[i].w, out.h[i] = src[i].h;
        } else {
            return false;
        }
        if (dump != nullptr && !custom)
            SavePngFile(std::filesystem::path(dump) / kLayer[i], out.rgba[i], out.w[i], out.h[i]);
        hd[i].low = out.rgba[i], hd[i].w = out.w[i], hd[i].h = out.h[i], hd[i].custom = custom;
        hd[i].src_hash = XXH3_64bits(texels[i].data(), texels[i].size());
        hd[i].src = std::move(src[i]);
    }
    {
        std::lock_guard<std::mutex> lock(g_hd_mu);
        for (int i = 0; i < 2; ++i)
            g_hd[i] = std::move(hd[i]);
    }
    out.spec = &kAchCard;
    return true;
}

bool AchievementsReplace(uint32_t w, uint32_t h, const uint8_t* rgba, std::vector<uint8_t>& out, uint32_t& out_w,
                         uint32_t& out_h) {
    if (!MenuWordsReady())
        return false;
    std::lock_guard<std::mutex> lock(g_hd_mu);
    for (int k = 0; k < 2; ++k) {
        HdCard& c = g_hd[k];
        if (c.custom || c.w != w || c.h != h || c.low.size() != size_t(w) * h * 4 ||
            std::memcmp(rgba, c.low.data(), c.low.size()) != 0)
            continue;
        if (!c.built) {
            c.built = true;
            std::vector<uint8_t> layer;
            uint32_t lw = 0, lh = 0;
            if (MenuWordsLayer(kLayer[k], layer, lw, lh) && lw == c.src.w * kScale && lh == c.src.h * kScale &&
                MenuWordsParts(c.src_hash, c.src.w, c.src.h, c.src.rgba.data(), &c.high, nullptr) &&
                c.high.size() == layer.size())
                Over(c.high, layer);
            else
                c.high.clear();
            Log("logros: tarjeta %s de EXTRA en HD: %s", k == 0 ? "normal" : "iluminada", c.high.empty() ? "no" : "si");
        }
        if (c.high.empty())
            return false;
        out = c.high;
        out_w = w * kScale;
        out_h = h * kScale;
        return true;
    }
    return false;
}

void AchievementsMenuMode(uint32_t obj, uint32_t mode) {
    static uint32_t s_obj = 0;
    if (obj != s_obj || (mode != kMode && mode != 1u)) {  // 1: the decide segment playing
        s_obj = obj;
        g_ach = false;
        g_open_pending = false;
    }
}
}  // namespace sh

namespace {
}  // namespace

// fn_1_4360: EXTRA menu selection (mode 8), with the Achievements card upper right.
PPC_EXTERN_FUNC(sub_9000444C_orig);
void wrap_fn_1_4360(PPCContext& ctx, uint8_t* base) {
    const uint32_t lr = ctx.lr;
    const uint32_t obj = ctx.r[3];
    const uint32_t lab = sh::MainMenuCardLabels(obj, sh::kMainCardAch);  // ach, ached, acheded, achent, achented
    if (lab == 0) {
        g_ach = false;
        g_open_pending = false;
        sub_9000444C_orig(ctx, base);
        ctx.lr = lr;
        return;
    }
    {
        GuestFrame frame(ctx);
        // The achievements screen's sounds (it is open over this menu), with the game's own menu
        // sounds: cursor, decide, back.
        if (const uint32_t snd = aurora_pcmenu_take_sounds()) {
            if (snd & 1u)
                PlaySe(ctx, base, kSeCursor);
            if (snd & 2u)
                PlaySe(ctx, base, kSeDecide);
            if (snd & 4u)
                PlaySe(ctx, base, kSeBack);
        }
        if (g_open_pending) {  // decide segment over; SetMode(8) put the slot back on the game's cell
            g_open_pending = false;
            if (g_ach)
                SetSlotKeys(ctx, base, obj, kSlot, lab, lab + 1u, lab + 2u);
            sh::AchievementsOpenScreen();
        }
        const uint32_t cell = sh::Read32(obj + kSel + 0x84u);
        if (!g_ach) {
            if ((cell == 0 && PadDir(ctx, base, kRight)) || (cell == 1 && PadDir(ctx, base, kUp))) {
                g_ach = true;
                PlaySe(ctx, base, kSeCursor);
                SetSlotKeys(ctx, base, obj, kSlot, lab, lab + 1u, lab + 2u);
                ctx.lr = lr;
                return;
            }
        } else {
            const bool left = PadDir(ctx, base, kLeft);
            if (left || PadDir(ctx, base, kDown)) {
                g_ach = false;
                PlaySe(ctx, base, kSeCursor);
                GameSelect(ctx, base, obj, left ? 0u : 1u);
            } else {
                TickSlot(ctx, base, obj, kSlot);
                switch (PadButton(ctx, base)) {
                case kBack:
                    g_ach = false;
                    PlaySe(ctx, base, kSeBack);
                    GameSelect(ctx, base, obj, cell);
                    ctx.r[3] = obj;
                    sub_90004028(ctx, base);  // fn_1_3F3C: back to the main menu
                    break;
                case kDecide:
                    PlaySe(ctx, base, kSeDecide);
                    PlayDecide(obj, lab + 3u, lab + 4u, kMode);
                    g_open_pending = true;
                    break;
                default:
                    break;
                }
            }
            ctx.lr = lr;
            return;
        }
    }
    ctx.r[3] = obj;
    sub_9000444C_orig(ctx, base);
    ctx.lr = lr;
}
