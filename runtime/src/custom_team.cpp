// Custom team (#91): the Speed / Fly / Power characters of player 1's team (Otros > Custom Team,
// or debugHeroes' pick), put in by the team constructor (wrap_fn_8009DFE0, at the end), and the
// HUD faces of the characters actually in the team.
//
// The stage HUD (sub_800C731C, wrapped in hle.cpp) loads game_disp<team><language>.one, whose
// texture dictionary only has the faces of its own team: the formation faces fchg_017 / 015 / 013
// (speed / fly / power, C8 64x64 with an RGB5A3 palette) and the lives portraits zanki_005 / 007 /
// 009 (zanki_d_ / zanki_r_ / zanki_c_ in the other teams; CMPR 64x64, Team Sonic's with mipmaps).
// They are the same in every language. With another team's character in a slot, its face would
// stay the team's usual one. After the HUD loads, the faces of the slots holding a character of
// another team are written over in guest memory with that character's own (read from that team's
// game_disp<team>.one): palette and texels for the formation face, level 0 of the portrait. The
// renderer keys its texture cache on content, so the new faces show from the next draw. The HUD
// reloads the file on every stage start, so it is done again each time. Boss stages add
// chrboss_disp<team>.one, the same faces as chrboss_013 / 011 / 009 (Team Sonic's are another
// version of them): replaced the same way.
#include "ppc_recomp_shared.h"
#include "runtime.h"

#include <algorithm>
#include <cstring>
#include <fstream>
#include <functional>
#include <iterator>
#include <string>
#include <vector>

namespace sh {
namespace {

constexpr uint32_t kTeams = 0x80303DC8u;  // team objects (lbl_80303DC8[4])
constexpr int kRoles = 3;                 // 0 speed, 1 fly, 2 power (player +0x9B4)
const char* const kTeamFile[4] = {"", "D", "R", "C"};
const char* const kZanki[4] = {"zanki_", "zanki_d_", "zanki_r_", "zanki_c_"};
const char* const kFaceName[kRoles] = {"fchg_017", "fchg_015", "fchg_013"};
const char* const kLivesNum[kRoles] = {"005", "007", "009"};
const char* const kBossName[kRoles] = {"chrboss_013", "chrboss_011", "chrboss_009"};

struct TeamFaces {
    bool ok = false;
    std::vector<uint8_t> palette[kRoles], texels[kRoles], lives[kRoles];
    std::vector<uint8_t> boss_palette[kRoles], boss_texels[kRoles];  // empty: same as the formation face
};
TeamFaces g_faces[4];
bool g_loaded = false;
int g_tries = 0;  // attempts left after a HUD load
// Since the last HUD load: slots done (team * 4 + role) and the copies written (later teams leave them).
std::vector<int> g_done;
std::vector<uint8_t*> g_written;

uint32_t Le32(const uint8_t* p) { return p[0] | p[1] << 8 | p[2] << 16 | uint32_t(p[3]) << 24; }
uint32_t Be32(const uint8_t* p) { return uint32_t(p[0]) << 24 | p[1] << 16 | p[2] << 8 | p[3]; }

// SEGA PRS, as the game's Expand2.
bool Prs(const uint8_t* s, const uint8_t* end, std::vector<uint8_t>& out) {
    uint32_t bits = 0, nbits = 0;
    bool bad = false;
    auto bit = [&]() -> uint32_t {
        if (nbits == 0) {
            if (s >= end) {
                bad = true;
                return 0;
            }
            bits = *s++;
            nbits = 8;
        }
        const uint32_t b = bits & 1u;
        bits >>= 1;
        --nbits;
        return b;
    };
    for (;;) {
        const uint32_t literal = bit();
        if (bad)
            return false;
        if (literal) {
            if (s >= end)
                return false;
            out.push_back(*s++);
            continue;
        }
        size_t off, len;
        const uint32_t long_copy = bit();
        if (bad)
            return false;
        if (long_copy) {
            if (s + 2 > end)
                return false;
            const uint32_t v = s[0] | uint32_t(s[1]) << 8;
            s += 2;
            if (v == 0)
                return true;
            off = 0x2000u - (v >> 3);
            len = v & 7u;
            if (len == 0) {
                if (s >= end)
                    return false;
                len = *s++ + 1u;
            } else {
                len += 2u;
            }
        } else {
            const uint32_t hi = bit();
            const uint32_t lo = bit();
            if (bad || s >= end)
                return false;
            len = (hi << 1 | lo) + 2u;
            off = 0x100u - *s++;
        }
        if (off == 0 || off > out.size())
            return false;
        for (size_t i = 0; i < len; ++i)
            out.push_back(out[out.size() - off]);
    }
}

// The texture dictionary (the .TXD) of files/<file>, decompressed.
bool LoadTxd(const std::string& file, std::vector<uint8_t>& txd) {
    const auto path = g_game_dir / "files" / file;
    std::ifstream f(path, std::ios::binary);
    if (!f)
        return false;
    const std::vector<uint8_t> d((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    constexpr size_t kNames = 0x18, kData = kNames + 0x40 * 256;
    for (size_t p = kData; p + 12 <= d.size();) {
        const uint32_t index = Le32(&d[p]), size = Le32(&d[p + 4]);
        p += 12;
        if (index >= 256 || size > d.size() - p)
            return false;
        const char* name = reinterpret_cast<const char*>(&d[kNames + 0x40 * index]);
        const size_t n = strnlen(name, 0x40);
        if (n > 4 && (std::strncmp(name + n - 4, ".TXD", 4) == 0 || std::strncmp(name + n - 4, ".txd", 4) == 0))
            return Prs(&d[p], &d[p] + size, txd);
        p += size;
    }
    return false;
}

// RenderWare texture dictionary (little-endian chunks), GameCube texture natives (big-endian
// fields): name at +0x18, width / height at +0x5C, GX format at +0x62; C8: RGB5A3 palette at
// +0x68 (256 entries), texel size at +0x268, texels from +0x26C; CMPR: size at +0x68, texels
// (level 0 first) from +0x6C.
const uint8_t* FindTexture(const std::vector<uint8_t>& txd, const std::string& name, size_t* size) {
    for (size_t p = 28; p + 24 <= txd.size();) {
        const uint32_t type = Le32(&txd[p]), chunk = Le32(&txd[p + 4]);
        if (chunk > txd.size() - p - 12)
            return nullptr;
        if (type == 0x15 && chunk > 0x26C + 24) {
            const uint8_t* s = &txd[p + 24];
            if (strnlen(reinterpret_cast<const char*>(s + 0x18), 32) == name.size() &&
                std::memcmp(s + 0x18, name.data(), name.size()) == 0) {
                *size = chunk - 12;
                return s;
            }
        }
        p += 12 + chunk;
    }
    return nullptr;
}

// C8 64x64 face (RGB5A3 palette).
bool LoadFace(const std::vector<uint8_t>& txd, const char* name, std::vector<uint8_t>& palette,
              std::vector<uint8_t>& texels) {
    size_t size = 0;
    const uint8_t* s = FindTexture(txd, name, &size);
    if (s == nullptr || s[0x62] != 9 || size < 0x26C + 4096 || Be32(s + 0x268) != 4096)
        return false;
    palette.assign(s + 0x68, s + 0x68 + 512);
    texels.assign(s + 0x26C, s + 0x26C + 4096);
    return true;
}

bool LoadFaces(int team, TeamFaces& out) {
    std::vector<uint8_t> txd, boss;
    if (!LoadTxd(std::string("game_disp") + kTeamFile[team] + ".one", txd))
        return false;
    const bool has_boss = LoadTxd(std::string("chrboss_disp") + kTeamFile[team] + ".one", boss);
    for (int r = 0; r < kRoles; ++r) {
        if (!LoadFace(txd, kFaceName[r], out.palette[r], out.texels[r]))
            return false;
        if (has_boss && LoadFace(boss, kBossName[r], out.boss_palette[r], out.boss_texels[r]) &&
            out.boss_palette[r] == out.palette[r] && out.boss_texels[r] == out.texels[r]) {
            out.boss_palette[r].clear();
            out.boss_texels[r].clear();
        }
        size_t size = 0;
        const uint8_t* s = FindTexture(txd, std::string(kZanki[team]) + kLivesNum[r], &size);
        if (s == nullptr || s[0x62] != 0xE || size < 0x6C + 2048 || Be32(s + 0x5C) != 0x00400040u)
            return false;
        out.lives[r].assign(s + 0x6C, s + 0x6C + 2048);  // level 0 (64x64 CMPR)
    }
    out.ok = true;
    return true;
}

// Every copy of `what` in MEM1.
std::vector<uint8_t*> FindAll(const std::vector<uint8_t>& what) {
    uint8_t* const mem = g_base + 0x80000000ull;
    uint8_t* const end = mem + (24u << 20);
    const std::boyer_moore_horspool_searcher search(what.begin(), what.end());
    std::vector<uint8_t*> at;
    for (uint8_t* p = mem;;) {
        p = std::search(p, end, search);
        if (p == end)
            break;
        at.push_back(p);
        p += what.size();
    }
    return at;
}

struct Job {
    const std::vector<uint8_t>* from;
    const std::vector<uint8_t>* to;
    int team, role;
    std::vector<uint8_t*> at;
};

// The jobs for one slot: team `own`'s face for `role` becomes team `src`'s.
void AddJobs(std::vector<Job>& jobs, int own_team, int src, int role) {
    const TeamFaces& own = g_faces[own_team];
    const TeamFaces& other = g_faces[src];
    if (!own.ok || !other.ok)
        return;
    jobs.push_back({&own.texels[role], &other.texels[role], own_team, role, {}});
    jobs.push_back({&own.palette[role], &other.palette[role], own_team, role, {}});
    jobs.push_back({&own.lives[role], &other.lives[role], own_team, role, {}});
    if (!own.boss_texels[role].empty()) {  // Team Sonic's boss HUD faces (another version)
        const auto& pal = other.boss_palette[role].empty() ? other.palette[role] : other.boss_palette[role];
        const auto& tex = other.boss_texels[role].empty() ? other.texels[role] : other.boss_texels[role];
        jobs.push_back({&own.boss_texels[role], &tex, own_team, role, {}});
        jobs.push_back({&own.boss_palette[role], &pal, own_team, role, {}});
    }  // other teams' boss faces are their formation faces: covered above
}

bool Contains(const std::vector<uint8_t>& what) {
    uint8_t* const mem = g_base + 0x80000000ull;
    uint8_t* const end = mem + (24u << 20);
    return std::search(mem, end, std::boyer_moore_horspool_searcher(what.begin(), what.end())) != end;
}

// One attempt; true when done (faces replaced, nothing to replace, or no faces to work with). Every
// team in the stage (the player's, and the rival in team battles, whose HUD shows its faces too):
// all copies are found before any is written, so two teams trading characters (a custom member and
// the rival team's stand-in) do not undo each other.
bool Apply() {
    const uint32_t player = Read32(kTeams);
    if (player < 0x80000000u || player >= 0x81800000u)
        return false;  // team not created yet
    struct Slot {
        int team, role, src;
    };
    std::vector<Slot> slots;
    int player_type = -1;
    for (uint32_t k = 0; k < 4; ++k) {
        const uint32_t team = Read32(kTeams + k * 4u);
        if (team < 0x80000000u || team >= 0x81800000u)
            continue;
        const uint32_t type = Read32(team + 0x34u);
        const int count = int(int8_t(ppc_ld8(g_base, team + 0x39u)));
        if (type > 3u || count <= 0 || count > 3)
            continue;
        if (k == 0)
            player_type = int(type);
        for (int i = 0; i < count; ++i) {
            const uint32_t p = Read32(team + 0x114u + uint32_t(i) * 4u);
            const int done_key = int(type) * 4 + i;
            if (std::find(g_done.begin(), g_done.end(), done_key) != g_done.end())
                continue;
            if (p < 0x80000000u || p >= 0x81800000u)
                continue;
            const uint32_t role = Read32(p + 0x9B4u);
            const int kind = int(int8_t(ppc_ld8(g_base, p + 0x761u))) % 12;
            if (role < uint32_t(kRoles) && kind >= 0 && kind / 3 != int(type)) {
                slots.push_back({int(type), int(role), kind / 3});
                g_done.push_back(done_key);
            }
        }
    }
    if (slots.empty() || player_type < 0)
        return false;  // nothing new (a rival team may still spawn: tried again for a while)
    if (!g_loaded) {
        g_loaded = true;
        for (int t = 0; t < 4; ++t)
            if (!LoadFaces(t, g_faces[t]))
                Log("equipo custom: sin caras de game_disp%s.one", kTeamFile[t]);
    }
    const TeamFaces& own = g_faces[player_type];
    if (!own.ok)
        return true;
    if (g_written.empty() && !Contains(own.texels[0]) && !Contains(own.texels[1]) && !Contains(own.texels[2])) {
        g_done.clear();
        return false;  // HUD faces not in memory yet (or 2P HUD, which has none: gives up later)
    }
    std::vector<Job> jobs;
    for (const Slot& s : slots)
        AddJobs(jobs, s.team, s.src, s.role);
    for (Job& j : jobs) {
        j.at = FindAll(*j.from);
        j.at.erase(std::remove_if(j.at.begin(), j.at.end(),
                                  [](uint8_t* p) {
                                      return std::find(g_written.begin(), g_written.end(), p) != g_written.end();
                                  }),
                   j.at.end());
    }
    for (const Job& j : jobs)
        for (uint8_t* p : j.at) {
            std::memcpy(p, j.to->data(), j.to->size());
            g_written.push_back(p);
        }
    for (const Slot& s : slots) {
        int n = 0;
        for (const Job& j : jobs)
            n += j.team == s.team && j.role == s.role ? int(j.at.size()) : 0;
        Log("equipo custom: equipo %d hueco %d con cara del equipo %d (%d copias)", s.team, s.role, s.src, n);
    }
    return false;
}

}  // namespace

void CustomTeamHudLoaded() {
    g_done.clear();
    g_written.clear();
    g_tries = 12;  // about 1.5 s
    if (Apply())
        g_tries = 0;
}

void CustomTeamFrame() {
    static uint32_t s_frame = 0;
    if (g_tries <= 0 || (++s_frame & 7u) != 0)
        return;
    --g_tries;
    if (Apply())
        g_tries = 0;
}

// ---- The members: the team table, while a team is built ----

namespace {
constexpr uint32_t kTable = 0x8024E404u;   // team table 0x8024E400 (16 B per team: count, speed / fly / power ids)
constexpr uint32_t kP1Team = 0x8029C54Cu;  // Action teams[0]: player 1's team
constexpr uint32_t kStage = 0x8029C33Cu;   // Action +0x2C: the stage being played
int g_override[3] = {-1, -1, -1};          // debugHeroes' pick (window / SH_DBG_TEAMKINDS)
}  // namespace

void CustomTeamOverride(const int kinds[3]) {
    for (int i = 0; i < 3; ++i)
        g_override[i] = kinds[i] >= 0 && kinds[i] < 12 ? kinds[i] : -1;
}

}  // namespace sh

// Team constructor (r5 player, r6 team), the only reader of the team table (with sub_8009D9D0,
// which it calls). Player 1's team gets the chosen Speed / Fly / Power characters (debugHeroes'
// pick, else the Otros > Custom Team setting; -1 = the team's own). Another team (the rival of
// the team battles, player 2) that holds a chosen character in the same slot gets player 1's
// team's usual member there instead: the same character twice in one stage crashes its loading
// (stages 17 and 20). The table is put back once the team is built, so menus and every other
// stage see the game's own.
PPC_EXTERN_FUNC(sub_8009DFE0_orig);
void wrap_fn_8009DFE0(PPCContext& ctx, uint8_t* base) {
    using namespace sh;
    int k[3];
    const bool dbg = g_override[0] >= 0 || g_override[1] >= 0 || g_override[2] >= 0;
    for (int i = 0; i < 3; ++i)
#ifdef SH_DEBUG_TOOLS
        k[i] = dbg ? g_override[i] : g_settings.custom_team[i] >= 0 && g_settings.custom_team[i] < 12 ? g_settings.custom_team[i] : -1;
#else
        // Stable release: custom teams off (debugHeroes only); the ini's custom_team_* is kept, unused.
        k[i] = dbg ? g_override[i] : -1;
#endif
    const uint32_t player = uint32_t(ctx.r[5]), team = uint32_t(ctx.r[6]);
    const uint32_t mine = player == 0 ? team : Read32(kP1Team);
#ifdef SH_DEBUG_TOOLS
    // debugHeroes' Super team (L1): Team Sonic built as on stage 24 (Metal Overlord).
    if (g_dbg_super && player == 0 && team == 0u) {
        const uint32_t st = Read32(kStage);
        Write32(kStage, 24u);
        sub_8009DFE0_orig(ctx, base);
        Write32(kStage, st);
        return;
    }
#endif
    // Final bosses (Egg Emperor 22, Metal Madness 23, Metal Overlord 24): a character of another
    // team is not created there (the team's member slot holds junk, 0x101E1) and the stage crashes
    // reading it (fn_8009C704, guest 0x10961). The game's own team there.
    const uint32_t stage = Read32(kStage);
    const bool super = stage >= 22u && stage <= 24u;
    if ((k[0] < 0 && k[1] < 0 && k[2] < 0) || super || team > 3u || mine > 3u || (player != 0 && team == mine)) {
        sub_8009DFE0_orig(ctx, base);
        return;
    }
    uint32_t saved[4][3];
    for (uint32_t t = 0; t < 4; ++t)
        for (uint32_t i = 0; i < 3; ++i)
            saved[t][i] = Read32(kTable + t * 16u + i * 4u);
    for (uint32_t i = 0; i < 3; ++i) {
        if (k[i] < 0)
            continue;
        if (player == 0)
            Write32(kTable + team * 16u + i * 4u, uint32_t(k[i]));
        else if (saved[team][i] == uint32_t(k[i]))
            Write32(kTable + team * 16u + i * 4u, saved[mine][i]);
    }
    Log("equipo custom: jugador %u equipo %u -> %u %u %u", player, team, Read32(kTable + team * 16u),
        Read32(kTable + team * 16u + 4u), Read32(kTable + team * 16u + 8u));
    sub_8009DFE0_orig(ctx, base);
    for (uint32_t t = 0; t < 4; ++t)
        for (uint32_t i = 0; i < 3; ++i)
            Write32(kTable + t * 16u + i * 4u, saved[t][i]);
}

// debugHeroes' Super team (L1, wrap_fn_8009DFE0): Team Sonic is built while the stage reads 24 (Metal
// Overlord): Super Sonic's model (playmodel ss), and the Sonic / Tails / Knuckles constructors
// (fn_80088ADC / fn_80072610 / fn_8007CC84) set their Super flag (+0x780 |= 0x8000: textures, aura).
namespace sh {
bool g_dbg_super = false;
}
