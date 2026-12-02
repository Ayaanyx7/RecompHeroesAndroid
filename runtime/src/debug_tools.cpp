// Debug tools for testing, only in debugHeroes.exe (CMake target; SonicHeroes.exe never has them and
// tools/package.ps1 refuses one that does). Start: picker window or --team N --stage N [--lang N].
// Linux (debugHeroes, never packaged): no picker; --team/--stage or SH_DBG_TEAM / SH_DBG_STAGE,
// default team 0 (Sonic) stage 2 (Seaside Hill). F-keys read from SDL (only with window focus).
// Environment variables:
//   SH_DBG_STAGE=<id>  overrides the stage (ACTIONSTAGE_NUMBER: 2 Seaside Hill, 3 Ocean Palace, ...)
//   SH_DBG_TEAM=<n>    overrides the team (0 Sonic, 1 Dark, 2 Rose, 3 Chaotix)
//   SH_DBG_LOG=1       log the game manager's state changes
// Game manager (DOL object 0x8029C310, Exec sub_8001B120): +0x0C state (5 = in a stage),
// +0x28 index into the stage queue, +0x2C current stage, +0x3C.. stage queue (u32 ids, 0 = end).
#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#include <shellapi.h>
#else
#include <SDL3/SDL_keyboard.h>
#endif
#include <SDL3/SDL_gamepad.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <algorithm>
#include <cstring>
#include <iterator>
#include <string>
#include <vector>

#include "runtime.h"

namespace gxruntime::gxcore {
extern bool g_sub_watch;
extern std::uint32_t g_sub_changes;
}  // namespace gxruntime::gxcore

namespace sh {
namespace {
// Team members picked in the start / F9 window (Speed, Fly, Power): character ids, -1 = the team's own.
int g_dbg_kinds[3] = {-1, -1, -1};
}  // namespace
}  // namespace sh

#ifdef _WIN32
#include "debug_picker.inc"
#else
#include "platform.h"
#endif

extern "C" void aurora_pcmenu_set_debug(bool on);
extern "C" void aurora_set_fps_overlay(bool enabled);

namespace sh {
namespace {
constexpr uint32_t kManager = 0x8029C310u;

int g_team = 0, g_stage = -1;

int EnvInt(const char* name, int def) {
    const char* v = std::getenv(name);
    return v != nullptr && *v ? std::atoi(v) : def;
}
}  // namespace

// Movie player (#95): `--movie all|N|a,b,c` or SH_DBG_MOVIE: from the main menu, the prerendered
// videos (MOVIE_PLAY::MovieLists index 0-28) one after another, SH_DBG_MOVIE_LOOPS times, then quit.
// "all": the 22 files on the disc (list duplicates and the missing S1_Jp / TGS left out).
std::vector<int> g_movies;
size_t g_movie_next = 0;
bool g_movie_armed = false;

void ParseMovies(const std::string& spec) {
    static const int kAll[] = {0, 1, 2, 3, 4, 5, 6, 7, 9, 10, 12, 13, 14, 15, 17, 19, 20, 21, 22, 23, 24, 25};
    std::vector<int> one;
    if (spec == "all") {
        one.assign(std::begin(kAll), std::end(kAll));
    } else {
        for (const char* c = spec.c_str(); *c;) {
            const int m = std::atoi(c);
            if (m >= 0 && m <= 28)
                one.push_back(m);
            while (*c && *c != ',')
                ++c;
            if (*c)
                ++c;
        }
    }
    const char* l = std::getenv("SH_DBG_MOVIE_LOOPS");
    const int loops = l && *l ? std::max(1, std::atoi(l)) : 1;
    for (int i = 0; i < loops; ++i)
        g_movies.insert(g_movies.end(), one.begin(), one.end());
}

// Event player: `--event all|N|a,b` or SH_DBG_EVENT: the in-engine story cutscenes one after
// another (ACTION::Exec plays ExecTable's event for (stage, P1 team) in story mode; entry 0 is
// overwritten so each one, boss endings too, plays at its stage's start), then quit.
// SH_DBG_SHOTS=<dir>: two captures of each new subtitle line (e<event>_<n>_a/_b.raw).
struct StoryEvent {
    int team, event, stage;
};
constexpr StoryEvent kStoryEvents[] = {
    {0, 3, 4},    {0, 5, 6},    {0, 7, 8},    {0, 13, 12},  {0, 15, 14},  {0, 2, 16},   {0, 6, 18},
    {0, 8, 19},   {0, 14, 21},  {0, 16, 22},  {1, 101, 2},  {1, 103, 4},  {1, 105, 6},  {1, 107, 8},
    {1, 113, 12}, {1, 115, 14}, {1, 102, 16}, {1, 106, 18}, {1, 108, 19}, {1, 114, 21}, {1, 116, 22},
    {2, 203, 4},  {2, 205, 6},  {2, 207, 8},  {2, 213, 12}, {2, 215, 14}, {2, 202, 16}, {2, 206, 18},
    {2, 208, 19}, {2, 214, 21}, {2, 216, 22}, {3, 301, 2},  {3, 303, 4},  {3, 305, 6},  {3, 307, 36},
    {3, 313, 12}, {3, 315, 14}, {3, 302, 16}, {3, 306, 18}, {3, 308, 19}, {3, 314, 21}, {3, 316, 22},
};
std::vector<StoryEvent> g_events;
int g_ending = -1;  // SH_DBG_ENDING (EndingPlayer)
size_t g_event_next = 0;

void ParseEvents(const std::string& spec) {
    g_events.clear();
    if (spec == "all") {
        g_events.assign(std::begin(kStoryEvents), std::end(kStoryEvents));
        return;
    }
    for (const char* c = spec.c_str(); *c;) {
        const int n = std::atoi(c);
        for (const StoryEvent& e : kStoryEvents)
            if (e.event == n)
                g_events.push_back(e);
        while (*c && *c != ',')
            ++c;
        if (*c)
            ++c;
    }
}

bool DebugToolsStart() {
    int team = -1, stage = -1;
    if (const char* m = std::getenv("SH_DBG_MOVIE"); m != nullptr && *m)
        ParseMovies(m);
    if (const char* e = std::getenv("SH_DBG_EVENT"); e != nullptr && *e)
        ParseEvents(e);
    g_ending = std::clamp(EnvInt("SH_DBG_ENDING", -1), -1, 4);
#ifdef _WIN32
    int argc = 0;
    wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    for (int i = 1; argv && i + 1 < argc; ++i) {
        if (_wcsicmp(argv[i], L"--movie") == 0) {
            char buf[256];
            std::snprintf(buf, sizeof buf, "%ls", argv[i + 1]);
            g_movies.clear();
            ParseMovies(buf);
        }
        if (_wcsicmp(argv[i], L"--event") == 0) {
            char buf[256];
            std::snprintf(buf, sizeof buf, "%ls", argv[i + 1]);
            ParseEvents(buf);
        }
        if (_wcsicmp(argv[i], L"--team") == 0)
            team = _wtoi(argv[i + 1]);
        else if (_wcsicmp(argv[i], L"--stage") == 0)
            stage = _wtoi(argv[i + 1]);
        else if (_wcsicmp(argv[i], L"--lang") == 0)  // 0 en 1 de 2 fr 3 es 4 it, this run only
            g_settings.language = _wtoi(argv[i + 1]);
    }
    if (argv)
        LocalFree(argv);
    // The environment too (as on Linux): a test with only SH_DBG_TEAM / SH_DBG_STAGE set opened the
    // picker window on the main screen.
    if (team < 0)
        team = EnvInt("SH_DBG_TEAM", -1);
    if (stage < 0)
        stage = EnvInt("SH_DBG_STAGE", -1);
    if ((!g_movies.empty() || !g_events.empty() || g_ending >= 0) && (team < 0 || stage < 0))
        team = 0, stage = 0;  // movie / event / ending player: no picker
    if (team < 0 || stage < 0) {
        if (!DebugPicker(&team, &stage))
            return false;
    }
#else
    const std::vector<std::string>& args = plat::Args();
    for (size_t i = 1; i + 1 < args.size(); ++i) {
        if (args[i] == "--team")
            team = std::atoi(args[i + 1].c_str());
        else if (args[i] == "--stage")
            stage = std::atoi(args[i + 1].c_str());
        else if (args[i] == "--lang")
            g_settings.language = std::atoi(args[i + 1].c_str());
        else if (args[i] == "--movie") {
            g_movies.clear();
            ParseMovies(args[i + 1]);
        } else if (args[i] == "--event") {
            ParseEvents(args[i + 1]);
        }
    }
    if (team < 0)
        team = 0;
    if (stage < 0)
        stage = g_movies.empty() ? 2 : 0;
#endif
    if (!g_movies.empty()) {
        stage = 0;
        Log("dbg: movie player, %zu videos", g_movies.size());
    }
    if (g_ending >= 0) {
        stage = 0;  // booted by the ending player
        Log("dbg: ending player, story %d", g_ending);
    }
    if (!g_events.empty()) {
        stage = 0;  // booted by the event player
        gxruntime::gxcore::g_sub_watch = true;
        Log("dbg: event player, %zu events", g_events.size());
    }
    // The PC menu's info triangle (Help: the option's description, a slot for a future clip) is a
    // debugHeroes-only tool for now; pc_menu.cpp is shared with SonicHeroes.exe, hence a run flag.
    aurora_pcmenu_set_debug(true);
    g_team = EnvInt("SH_DBG_TEAM", team);
    g_stage = EnvInt("SH_DBG_STAGE", stage);
    Log("dbg: team %d stage %d", g_team, g_stage);
    return true;
}

namespace {
// ACTION Action (decomp src/game/action.cpp), the object at 0x8029C310.
constexpr uint32_t kSetTeam = 0x8001934Cu;          // (Action, player, team)
constexpr uint32_t kSetStageConnect = 0x8001936Cu;  // (Action, index, stage)
constexpr uint32_t kInitStageTeam = 0x8001938Cu;    // (Action): queue zeroed, teams = -1
constexpr uint32_t kSetPlayMode = 0x800191F8u;      // (Action, playMode 0 = 1P, gameRule)
constexpr uint32_t kSetGoalAction = 0x80019898u;    // (Action, teamNo): stage clear (mode 5/7 only)
constexpr uint32_t kSetModeSwitch = 0x8001F4E8u;    // (MODESWITCH*, index, value)
constexpr uint32_t kModeSwitchPtr = 0x8042C180u;    // MODESWITCH*: +0x38 mode (0/1/4 menus, 2 Action)
constexpr uint32_t kMenuHost = 0x80303EC8u;         // EasySelect: +4 = 5 makes the menu module exit
constexpr uint32_t kHintTask = 0x8042C610u;         // DispMessageTask* (in a stage)
constexpr uint32_t kHintShow = 0x8011137Cu;         // (task, variant (-1 any), lineId) -> 0 if busy
// Emblem counter (autosaveD fn_2_1CE4): after a save it plays when the save's emblem total
// (byte +0x22 of sub_80116D2C(0x803E774C)) differs from the snapshot u32 at 0x8042C348, which the
// menu module (fn_1_368C) and the counter itself (fn_2_233C) set to the total.
constexpr uint32_t kSaveData = 0x80116D2Cu;         // (0x803E774C) -> save data, +0x22 u8 emblems
constexpr uint32_t kSaveArg = 0x803E774Cu;
constexpr uint32_t kEmblemShown = 0x8042C348u;      // u32 emblem total last shown

// Calls a guest function with up to 3 arguments from inside a hook, keeping the caller's registers.
uint32_t Call(PPCContext& ctx, uint32_t fn, uint32_t a0, uint32_t a1 = 0, uint32_t a2 = 0) {
    PPCContext saved = ctx;
    ctx.r[3] = a0;
    ctx.r[4] = a1;
    ctx.r[5] = a2;
    ctx.lr = 0;
    CallGuest(ctx, fn);
    const uint32_t ret = uint32_t(ctx.r[3]);
    ctx = saved;
    return ret;
}

#ifdef _WIN32
bool Focused() {
    DWORD pid = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &pid);
    return pid == GetCurrentProcessId();
}

bool KeyPressed(int vk) {  // edge-triggered, only while our window has focus
    static bool down[256];
    const bool now = Focused() && (GetAsyncKeyState(vk) & 0x8000) != 0;
    const bool hit = now && !down[vk];
    down[vk] = now;
    return hit;
}
#else
// SDL keeps the keyboard state of the focused window only (events pumped by the render thread).
enum { VK_F2 = SDL_SCANCODE_F2, VK_F3 = SDL_SCANCODE_F3, VK_F5 = SDL_SCANCODE_F5, VK_F6 = SDL_SCANCODE_F6, VK_F7 = SDL_SCANCODE_F7,
       VK_F8 = SDL_SCANCODE_F8, VK_F9 = SDL_SCANCODE_F9, VK_F10 = SDL_SCANCODE_F10 };

bool KeyPressed(int sc) {  // edge-triggered
    static bool down[SDL_SCANCODE_COUNT];
    int n = 0;
    const bool* keys = SDL_GetKeyboardState(&n);
    const bool now = keys != nullptr && sc < n && keys[sc];
    const bool hit = now && !down[sc];
    down[sc] = now;
    return hit;
}

bool DebugPicker(int*, int*) { return false; }  // no picker on Linux (F9 does nothing)
#endif

// L1 of any controller (edge-triggered).
bool PadL1Pressed() {
    static bool down = false;
    bool now = false;
    int n = 0;
    if (SDL_JoystickID* ids = SDL_GetGamepads(&n)) {
        for (int i = 0; i < n && !now; ++i)
            if (SDL_Gamepad* g = SDL_GetGamepadFromID(ids[i]))
                now = SDL_GetGamepadButton(g, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER);
        SDL_free(ids);
    }
    const bool hit = now && !down;
    down = now;
    return hit;
}

// Sonic <-> Super Sonic in place (L1/F2). The first switch builds Super on the live object the way
// Sonic's constructor (sub_80088ADC) does it on stage 24: flag +0x780 0x8000, ss.TXD, the "ss" model
// (sub_8003F778), Super's animations (sub_8003F3D8), the super branch (aura) and the common tail
// (drawn clump +0x8E0, animation hierarchy sub_800F2224 at +0x8AC -> +0x8E4, bone bindings
// sub_8003C9D8). Every model-dependent field is then kept per form and later switches only swap the
// two snapshots: nothing is loaded twice.
namespace {
struct Span { uint32_t off, len; };
constexpr Span kForm[] = {
    {0x5D4u, 0x8u},                    // texture dictionary, model set
    {0x8E0u, 0x4u}, {0x8E4u, 0x4u},    // animation player: clump, hierarchy
    {0x8E8u, 0x4u}, {0x8ECu, 0x4u},
    {0xC0u, 0x64u}, {0x124u, 0x64u}, {0x188u, 0x64u},   // bone bindings (sub_8003C9D8)
    {0x1ECu, 0x64u}, {0x250u, 0x64u}, {0x318u, 0x64u},
    {0xA1Cu, 0x4u}, {0xA2Cu, 0x1Cu},   // aura colour and effect objects
    {0xA68u, 0x1Cu},                   // per-form extra clumps (normal) / aura data (super)
    {0xB10u, 0xCu},
};
constexpr uint32_t kFormWords = (0x8u + 0x10u + 6u * 0x64u + 0x4u + 0x1Cu + 0x1Cu + 0xCu) / 4u + 3u;  // + team 0x268..0x273
struct Form { bool valid = false; uint32_t w[kFormWords]; };
uint32_t s_pl = 0, s_mdl[2];
// Global animation table (sub_8003F3D8): 0x307 entries of 0x10 bytes at 0x802AD280, {id, character
// mask, animation, extra}, keyed by name. Super's ss_anm.one uses Sonic's names (sn_*.anm) with its own
// keyframes for its own skeleton (53 nodes), so with Sonic loaded its entries are skipped and Super
// would play Sonic's animations (mismatched skeleton: endless keyframe loop). Both versions are kept.
constexpr uint32_t kAnmTable = 0x802AD280u, kAnmCount = 0x307u;
std::vector<uint32_t> s_anm_idx;
std::vector<uint32_t> s_anm[2];

void LoadAnims(int form) {
    for (size_t k = 0; k < s_anm_idx.size(); ++k)
        for (uint32_t w = 0; w < 4; ++w)
            Write32(kAnmTable + s_anm_idx[k] * 0x10u + w * 4u, s_anm[form][k * 4 + w]);
}
Form s_form[2];

// RW compressed keyframes (0x18 bytes: prev, time, quat xyzw + translation xyz as 16-bit floats with
// a 4-bit exponent biased to 112, translation scaled by the animation's {offset, scalar} custom data).
float KfDec(uint16_t c) {
    if ((c & 0x7FFFu) == 0u)
        return 0.0f;
    const uint32_t b = (uint32_t(c) & 0x8000u) << 16 | ((((uint32_t(c) >> 11) & 0xFu) + 112u) << 23) | (uint32_t(c) & 0x7FFu) << 12;
    float f;
    std::memcpy(&f, &b, 4);
    return f;
}
uint16_t KfEnc(float f) {
    uint32_t b;
    std::memcpy(&b, &f, 4);
    int e = int((b >> 23) & 0xFFu);
    uint32_t m = ((b & 0x7FFFFFu) + 0x800u) >> 12;
    if (m == 0x800u) {
        m = 0u;
        ++e;
    }
    if (e < 112)
        return 0u;
    if (e > 127) {
        e = 127;
        m = 0x7FFu;
    }
    return uint16_t(((b >> 16) & 0x8000u) | uint32_t(e - 112) << 11 | m);
}
inline uint32_t Be32(const uint8_t* p) { return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3]; }
inline uint16_t Be16(const uint8_t* p) { return uint16_t(p[0] << 8 | p[1]); }
inline void PutBe32(uint8_t* p, uint32_t v) { p[0] = uint8_t(v >> 24); p[1] = uint8_t(v >> 16); p[2] = uint8_t(v >> 8); p[3] = uint8_t(v); }
inline void PutBe16(uint8_t* p, uint16_t v) { p[0] = uint8_t(v >> 8); p[1] = uint8_t(v); }
float ReadF(uint32_t ea) {
    const uint32_t b = Read32(ea);
    float f;
    std::memcpy(&f, &b, 4);
    return f;
}

// Sonic's animations on Super's skeleton (user request: Sonic's rainbow-ring tricks for Super). Both
// share nodes 0..32 and the 9 after the head quills (Sonic 48..56 = Super 44..52); Sonic's 15 quill
// nodes are dropped and Super's 11 spike nodes hold the pose of Super's idle first frame. The new
// keyframes keep RW order (one t0 key per node, one second key per node, then Sonic's order) and go
// to host-only ARAM; Super's own header for that animation is pointed at them, so the game's loader
// (sub_800F1970) uploads, fixes up and frees them like any other animation.
constexpr uint32_t kRetargetIds[] = {15u, 43u, 44u, 45u};  // sn_jump_b (def 0x37), sn_jump_tric_a/b/c (defs 5D-5F)
uint32_t s_aram_top = kAramHostBase;

bool RetargetAnim(uint32_t sonHdr, uint32_t sonAram, uint32_t supHdr, uint32_t idleHdr, uint32_t idleAram) {
    constexpr uint32_t N = 57u, M = 53u, K = 0x18u;
    const uint32_t ns = Read32(sonHdr + 4u);
    // interpInfo +4: interpolated key size (the loader's upload stride), +8: stored key size
    const uint32_t up = Read32(Read32(sonHdr) + 4u);
    if (Read32(Read32(sonHdr) + 8u) != K || Read32(Read32(supHdr) + 8u) != K || Read32(Read32(idleHdr) + 8u) != K || up < K || up > 0x40u ||
        Read32(supHdr + 0x10u) != 0u || ns < 2u * N || ns > 0x10000u) {
        Log("dbg: super: retarget cabecera %08X/%08X n %u k %u/%u/%u res %08X", sonHdr, supHdr, ns, Read32(Read32(sonHdr) + 8u),
            Read32(Read32(supHdr) + 8u), Read32(Read32(idleHdr) + 8u), Read32(supHdr + 0x10u));
        return false;
    }
    const uint8_t* src = AramPtr(sonAram, ns * K);
    const uint8_t* idle = AramPtr(idleAram, M * K);
    if (src == nullptr || idle == nullptr || Read32(idleHdr + 4u) < 2u * M) {
        Log("dbg: super: retarget aram %08X %08X", sonAram, idleAram);
        return false;
    }
    std::vector<int> node(ns), keep(ns, -1);
    for (uint32_t k = 0; k < ns; ++k) {
        // prev: byte offset relative to the key itself (the loader adds the key's address)
        const int32_t pv = int32_t(Be32(src + k * K + 0u)), pi = int32_t(k) + pv / int32_t(K);
        if (k < N)
            node[k] = int(k);
        else if (pv < 0 && pv % int32_t(K) == 0 && pi >= 0)
            node[k] = node[uint32_t(pi)];
        else {
            Log("dbg: super: retarget clave %u prev %08X", k, pv);
            return false;
        }
    }
    auto map = [](int s) { return s < 33 ? s : s >= 48 ? s - 4 : -1; };  // Sonic node -> Super node
    uint32_t nn = 2u * M;
    for (uint32_t k = 2u * N; k < ns; ++k)
        nn += map(node[k]) >= 0 ? 1u : 0u;
    const uint32_t size = (nn * up + 0x1Fu) & ~0x1Fu;  // what the loader will read
    if (s_aram_top + size > kAramHostBase + 0x00100000u)
        return false;
    uint8_t* dst = AramPtr(s_aram_top, size);
    std::memset(dst, 0, size);
    const uint32_t sc = Read32(sonHdr + 0x14u), ic = Read32(idleHdr + 0x14u);
    const float tEnd = ReadF(sonHdr + 0xCu);
    // first block: t0 per Super node; second block: second key per node; then Sonic's order
    uint32_t o = 0;
    for (uint32_t pass = 0; pass < 2u; ++pass)
        for (uint32_t j = 0; j < M; ++j, ++o) {
            uint8_t* d = dst + o * K;
            const int s = j < 33u ? int(j) : j >= 44u ? int(j) + 4 : -1;
            if (s >= 0) {
                const uint32_t k = pass * N + uint32_t(s);
                std::memcpy(d, src + k * K, K);
                keep[k] = int(o);
            } else {  // spike: Super idle t0 pose, held to the end
                std::memcpy(d, idle + j * K, K);
                PutBe32(d + 4u, 0u);
                if (pass == 1u) {
                    float t = tEnd;
                    uint32_t tb;
                    std::memcpy(&tb, &t, 4);
                    PutBe32(d + 4u, tb);
                }
                for (uint32_t a = 0; a < 3u; ++a) {
                    const float v = KfDec(Be16(d + 0x10u + a * 2u)) * ReadF(ic + 0xCu + a * 4u) + ReadF(ic + a * 4u);
                    const float sc_ = ReadF(sc + 0xCu + a * 4u);
                    PutBe16(d + 0x10u + a * 2u, sc_ != 0.0f ? KfEnc((v - ReadF(sc + a * 4u)) / sc_) : 0u);
                }
            }
            if (pass == 1u)  // t0 keys keep their stored prev
                PutBe32(d + 0u, uint32_t(-int32_t(M * K)));
        }
    for (uint32_t k = 2u * N; k < ns; ++k) {
        if (map(node[k]) < 0)
            continue;
        uint8_t* d = dst + o * K;
        std::memcpy(d, src + k * K, K);
        const int pk = keep[size_t(int32_t(k) + int32_t(Be32(src + k * K)) / int32_t(K))];
        if (pk < 0) {
            Log("dbg: super: retarget clave %u sin previa", k);
            return false;
        }
        PutBe32(d, uint32_t((pk - int(o)) * int(K)));
        keep[k] = int(o++);
    }
    if (o != nn)
        return false;
    Write32(supHdr + 0u, Read32(sonHdr + 0u));
    Write32(supHdr + 4u, nn);
    Write32(supHdr + 8u, Read32(sonHdr + 8u));
    Write32(supHdr + 0xCu, Read32(sonHdr + 0xCu));
    Write32(supHdr + 0x14u, sc);
    return true;
}

void SaveForm(uint32_t pl, Form& f) {
    uint32_t n = 0;
    for (const Span& s : kForm)
        for (uint32_t o = 0; o < s.len; o += 4u)
            f.w[n++] = Read32(pl + s.off + o);
    const uint32_t team = Read32(pl + 0x9B8u);
    for (uint32_t o = 0; o < 0xCu; o += 4u)
        f.w[n++] = team ? Read32(team + 0x268u + o) : 0u;
    f.valid = true;
}

void LoadForm(uint32_t pl, const Form& f) {
    uint32_t n = 0;
    for (const Span& s : kForm)
        for (uint32_t o = 0; o < s.len; o += 4u)
            Write32(pl + s.off + o, f.w[n++]);
    const uint32_t team = Read32(pl + 0x9B8u);
    for (uint32_t o = 0; o < 0xCu; o += 4u, ++n)
        if (team)
            Write32(team + 0x268u + o, f.w[n]);
}

// Super Sonic is built once, in the background, by the game's own constructor: sub_80088ADC on the
// live team with the stage spoofed to 24 (final story), exactly as a Super team is created. Its
// model-dependent data (model, textures, animations, hierarchy, bones, aura) is copied out as the
// "super" form and the hidden object is unhooked from the object tree (TObject: +0x10 parent, +0x14
// first child, +0x8 prev (circular), +0xC next) so it never runs or draws; its memory stays alive.
bool BuildSuper(PPCContext& ctx, uint32_t pl, Form& out) {
    const uint32_t team = Read32(pl + 0x9B8u);
    if (team == 0)
        return false;
    uint32_t glob[32], tf[3];
    for (uint32_t i = 0; i < 32; ++i)  // sub_8003EE58: per-slot player tables 0x802AD070..0x802AD0EF
        glob[i] = Read32(0x802AD070u + i * 4u);
    for (uint32_t i = 0; i < 3; ++i)
        tf[i] = Read32(team + 0x268u + i * 4u);
    std::vector<uint32_t> before(kAnmCount * 4u);
    for (uint32_t i = 0; i < kAnmCount * 4u; ++i)
        before[i] = Read32(kAnmTable + i * 4u);
    for (uint32_t i = 0; i < kAnmCount; ++i)  // Sonic's entries (mask bit 0) look unloaded to the loader
        if (before[i * 4u + 1u] & 1u)
            Write32(kAnmTable + i * 0x10u + 4u, 0u);
    const uint32_t stage = Read32(0x8029C33Cu);
    Write32(0x8029C33Cu, 24u);
    const uint32_t h = Call(ctx, 0x80088ADCu, team, Read32(pl + 0x760u) >> 24, 0u);
    Write32(0x8029C33Cu, stage);
    for (uint32_t i = 0; i < 32; ++i)
        Write32(0x802AD070u + i * 4u, glob[i]);
    s_anm_idx.clear();
    s_anm[0].clear();
    s_anm[1].clear();
    for (uint32_t i = 0; i < kAnmCount; ++i) {
        bool diff = (before[i * 4u + 1u] & 1u) != 0;
        for (uint32_t w = 0; w < 4 && !diff; ++w)
            diff = Read32(kAnmTable + i * 0x10u + w * 4u) != before[i * 4u + w];
        if (!diff)
            continue;
        s_anm_idx.push_back(i);
        for (uint32_t w = 0; w < 4; ++w) {
            s_anm[0].push_back(before[i * 4u + w]);
            s_anm[1].push_back(Read32(kAnmTable + i * 0x10u + w * 4u));
        }
        if (s_anm[1][s_anm[1].size() - 3] == 0u)  // not in ss_anm.one: keep Sonic's mask
            s_anm[1][s_anm[1].size() - 3] = before[i * 4u + 1u];
    }
    // Sonic animations Super has no version of would drive its skeleton with Sonic's keyframes
    // (crash): as Super they play Super's idle (id 0) instead.
    for (size_t k = 0; k < s_anm_idx.size(); ++k) {
        const uint32_t* b0 = &s_anm[0][k * 4];
        uint32_t* b1 = &s_anm[1][k * 4];
        if (b0[2] != 0u && b1[2] == b0[2] && !s_anm_idx.empty() && s_anm_idx[0] == 0u && s_anm[1][2] != s_anm[0][2]) {
            b1[2] = s_anm[1][2];
            b1[3] = s_anm[1][3];
        }
    }
    if (h != 0 && Read32(Read32(pl + 0x8E4u) + 4u) == 57u && Read32(Read32(h + 0x8E4u) + 4u) == 53u && !s_anm_idx.empty() &&
        s_anm_idx[0] == 0u) {
        s_aram_top = kAramHostBase;
        for (uint32_t id : kRetargetIds)
            for (size_t k = 0; k < s_anm_idx.size(); ++k) {
                if (s_anm_idx[k] != id)
                    continue;
                const uint32_t* b0 = &s_anm[0][k * 4];
                uint32_t* b1 = &s_anm[1][k * 4];
                if (b1[2] == b0[2] || b1[2] == s_anm[1][2] || !RetargetAnim(b0[2], b0[3], b1[2], s_anm[1][2], s_anm[1][3])) {
                    Log("dbg: super: anim %u sin adaptar", id);
                    break;
                }
                b1[3] = s_aram_top;
                s_aram_top += (Read32(b1[2] + 4u) * Read32(Read32(b1[2]) + 4u) + 0x1Fu) & ~0x1Fu;
                Log("dbg: super: anim %u de Sonic adaptada (%u claves)", id, Read32(b1[2] + 4u));
            }
    }
    LoadAnims(0);
    if (h == 0 || Read32(h + 0x5D8u) == 0)
        return false;
    // unhook from the parent's child list
    const uint32_t par = Read32(h + 0x10u), prev = Read32(h + 0x8u), next = Read32(h + 0xCu);
    if (par != 0) {
        const uint32_t head = Read32(par + 0x14u);
        if (head == h) {
            Write32(par + 0x14u, next);
            if (next != 0)
                Write32(next + 0x8u, prev);
        } else {
            Write32(prev + 0xCu, next);
            Write32((next != 0 ? next : head) + 0x8u, prev);
        }
    }
    Write32(h + 0x8u, h);
    Write32(h + 0xCu, 0u);
    Write32(h + 0x10u, 0u);
    SaveForm(h, out);
    // the super team pointers (written by the hidden constructor) instead of the restored ones
    const uint32_t m = Read32(h + 0x5D8u);
    const uint32_t n = kFormWords - 3u;
    out.w[n + 0] = Read32(m + 0x74u);  // team +0x268
    out.w[n + 1] = Read32(m + 0x6Cu);  // team +0x26C
    out.w[n + 2] = Read32(m + 0x7Cu);  // team +0x270
    for (uint32_t i = 0; i < 3; ++i)
        Write32(team + 0x268u + i * 4u, tf[i]);
    // pointers into the hidden object itself now belong to the live one
    for (uint32_t i = 0; i < kFormWords; ++i)
        if (out.w[i] >= h && out.w[i] < h + 0xB20u)
            out.w[i] = out.w[i] - h + pl;
    Log("dbg: super: Super Sonic construido en segundo plano (%08X: mdl %08X clump %08X jerarquia %08X, %u animaciones)", h, m,
        Read32(h + 0x8E0u), Read32(h + 0x8E4u), static_cast<unsigned>(s_anm_idx.size()));
    return true;
}
}  // namespace

bool SuperToggle(PPCContext& ctx) {
    uint32_t pl = 0;
    for (uint32_t i = 0; i < 12 && pl == 0; ++i) {
        const uint32_t p = Read32(0x802AD070u + i * 4u);
        if (p >= 0x80000000u && p < 0x81800000u && Read32(p + 0x9B4u) == 0u && Read32(0x8029C54Cu) == 0u)
            pl = p;
    }
    if (pl == 0)
        return false;
    // +0x760 = player slot (byte), +0x761 = model index (0 "so"; a custom team may put another
    // character in the speed slot, e.g. 3 "sh"): only the real Sonic is switched.
    const uint32_t idx = (Read32(pl + 0x760u) >> 16) & 0xFFu;
    if (idx != 0u) {
        Log("dbg: super: el lider no es Sonic (modelo %u)", idx);
        return true;
    }
    const uint32_t cur = Read32(pl + 0x5D8u);
    if (s_pl != pl || (cur != s_mdl[0] && cur != s_mdl[1])) {  // new stage / new object
        s_pl = pl;
        s_mdl[0] = s_mdl[1] = 0;
        s_form[0].valid = s_form[1].valid = false;
        s_anm_idx.clear();
    }
    const bool on = (Read32(pl + 0x780u) & 0x8000u) == 0;
    const int from = on ? 0 : 1, to = on ? 1 : 0;
    if (!s_form[to].valid && (!on || !BuildSuper(ctx, pl, s_form[1]))) {
        Log("dbg: super: no se pudo %s", on ? "construir Super Sonic" : "volver a Sonic");
        return true;
    }
    // The player's clumps are drawn through the RpWorld (their own render callback is empty): take the
    // current form's clumps out of the world (sub_8003CB38: +0x8E0 and +0x950) and put the new form's
    // in (sub_8003CB98), only when the current one was in it (RpClumpGetWorld sub_8015BD78).
    // +0xA90: Super's sparkle effect object, created and checked (sub_80017800) by the player's update
    // only while flag 0x8000 is set. Back to Sonic nothing would look after it and the pointer would go
    // stale: mark it dead (TObject +4 bit 0, as the game's kill-children does) and forget it.
    if (!on) {
        const uint32_t fx = Read32(pl + 0xA90u);
        if (fx >= 0x80000000u && fx < 0x81800000u && Call(ctx, 0x80017800u, fx) != 0u)
            Write16(fx + 4u, uint16_t(Read16(fx + 4u) | 1u));
        Write32(pl + 0xA90u, 0u);
    }
    const bool inWorld = Call(ctx, 0x8015BD78u, Read32(pl + 0x8E0u)) != 0u;
    if (inWorld)
        Call(ctx, 0x8003CB38u, pl);
    SaveForm(pl, s_form[from]);
    s_mdl[from] = cur;
    LoadForm(pl, s_form[to]);
    if (inWorld)
        Call(ctx, 0x8003CB98u, pl);
    // Animation keyframes live in ARAM (entry +0xC) and are uploaded on demand into the player's cache
    // (sub_800F1970: 14 s16 definition slots at +0x8AC+0x44, -1 = free, age bytes at +0x60; resident
    // when animation +0x10 != 0). Evict every slot the way the cache's own collector (sub_800F1084)
    // does, while the table still holds the old form: free the keyframe buffer (sub_800126C8), clear
    // +0x10, free the slot. The new form's animations get uploaded when played.
    {
        const uint32_t ap = pl + 0x8ACu, defs = Read32(ap + 0x30u);
        for (uint32_t i = 0; i < 14u; ++i) {
            const int16_t def = int16_t(Read16(ap + 0x44u + i * 2u));
            if (def >= 0 && defs != 0u) {
                const uint32_t id = uint32_t(int32_t(int16_t(Read16(defs + uint32_t(def) * 0x18u))));
                const uint32_t an = id < kAnmCount ? Read32(kAnmTable + id * 0x10u + 8u) : 0u;
                if (an >= 0x80000000u && an < 0x81800000u && Read32(an + 0x10u) != 0u) {
                    Call(ctx, 0x800126C8u, Read32(an + 0x10u));
                    Write32(an + 0x10u, 0u);
                }
            }
            Write16(ap + 0x44u + i * 2u, 0xFFFFu);
            ppc_st8(g_base, ap + 0x60u + i, 0u);
        }
    }
    LoadAnims(to);
    s_mdl[to] = Read32(pl + 0x5D8u);
    // The animation player (sub_800F2224, state s16 at +0x8AC) keeps blending on the hierarchy it
    // started with; state 0 makes it take the new clump's hierarchy and restart the current animation.
    // state 0 sets definition 0's animation without uploading it: upload it now (sub_800F1970, which
    // also rewrites the requested animation +0x8AE, kept).
    // The blend hierarchies' interpolators (+0x8E8/+0x8EC) still point at animations whose keyframes
    // were just freed: clear them as the player's own re-init does (sub_800F1EB8: interp +0 and +8).
    for (uint32_t off : {0x8E8u, 0x8ECu}) {
        const uint32_t hi = Read32(pl + off), ip = (hi >= 0x80000000u && hi < 0x81800000u) ? Read32(hi + 0x20u) : 0u;
        if (ip >= 0x80000000u && ip < 0x81800000u) {
            Write32(ip, 0u);
            Write32(ip + 8u, 0u);
        }
    }
    const uint32_t req = Read32(pl + 0x8ACu) & 0xFFFFu;
    Call(ctx, 0x800F1970u, pl + 0x8ACu, 0u);
    Write32(pl + 0x8ACu, req);
    Write32(pl + 0x780u, on ? Read32(pl + 0x780u) | 0x8000u : Read32(pl + 0x780u) & ~0x8000u);
    Log("dbg: super %s en vivo (sonic %08X, mdl %08X, clump %08X, jerarquia %08X)", on ? "on" : "off", pl,
        Read32(pl + 0x5D8u), Read32(pl + 0x8E0u), Read32(pl + 0x8E4u));
    return true;
}

void BootIntoStage(PPCContext& ctx) {
    const uint32_t ms = Read32(kModeSwitchPtr);
    Call(ctx, kInitStageTeam, kManager);
    Call(ctx, kSetStageConnect, kManager, 0, uint32_t(g_stage));
    Call(ctx, kSetTeam, kManager, 0, uint32_t(g_team));
    // Speed / Fly / Power members picked in the window (or SH_DBG_TEAMKINDS="speed,fly,power"; ids
    // 0 so 1 kn 2 ta 3 sh 4 om 5 ro 6 am 7 bi 8 cr 9 es 10 ve 11 be): put in by the team
    // constructor (custom_team.cpp), over the Otros > Custom Team setting while any is set (#91).
    int id[3] = {g_dbg_kinds[0], g_dbg_kinds[1], g_dbg_kinds[2]};
    if (const char* k = std::getenv("SH_DBG_TEAMKINDS"); k != nullptr && *k)
        std::sscanf(k, "%d,%d,%d", &id[0], &id[1], &id[2]);
    CustomTeamOverride(id);
    if (id[0] >= 0 || id[1] >= 0 || id[2] >= 0)
        Log("dbg: team %d kinds -> %d %d %d", g_team, id[0], id[1], id[2]);
    Call(ctx, kSetPlayMode, kManager, 0, 0);
    Call(ctx, kSetModeSwitch, ms, 0x27, 0);  // not story
    Call(ctx, kSetModeSwitch, ms, 0x18, 0);  // not a demo
    Call(ctx, kSetModeSwitch, ms, 0x28, 0);  // normal rules
    Write32(kMenuHost + 4u, 5u);
    Log("dbg: boot -> team %d stage %d", g_team, g_stage);
}

// F3 / SH_DBG_EMBLEM=1: the next autosave (clearing a stage, F5) plays the emblem counter, as after
// a first clear. Its count goes from total - 1 to the save's total.
void ArmEmblem(PPCContext& ctx) {
    const uint32_t save = Call(ctx, kSaveData, kSaveArg);
    const uint32_t total = save ? uint32_t(ppc_ld8(g_base, save + 0x22u)) : 0u;
    Write32(kEmblemShown, 0xFFFFFFFFu);  // never a total (u8), even after this clear adds one
    Log("dbg: emblem armed (save total %u)", total);
}

void ShowHint(PPCContext& ctx, int id) {
    const uint32_t task = Read32(kHintTask);
    if (task == 0) {
        Log("dbg: hint %d: no DispMessageTask", id);
        return;
    }
    const uint32_t r = Call(ctx, kHintShow, task, 0xFFFFFFFFu, uint32_t(id));
    Log("dbg: hint %d -> %u", id, r);
}

// Hint table of the current stage: *(task+0x80) -> {s16 id; s16 variant; u32 text; s16 len; s16 start}
// entries of 12 bytes, ended by id 0. variant = speaking character (-1 = any).
bool HintBusy(uint32_t task) { return Read32(task + 0x2Cu) != 0 || Read32(task + 0x58u) != 0xFFFFFFFFu; }

extern "C" void aurora_capture_next_frame(void (*cb)(void*, uint32_t, uint32_t, const uint8_t*), void* user);

void SaveShot(void* user, uint32_t w, uint32_t h, const uint8_t* rgba) {
    std::string* path = static_cast<std::string*>(user);
    // SH_DBG_SHOT_CROP=<percent>: only the rows from that height down (subtitles).
    static const int crop = std::clamp(EnvInt("SH_DBG_SHOT_CROP", 0), 0, 99);
    const uint32_t y0 = h * uint32_t(crop) / 100u;
    if (FILE* f = std::fopen(path->c_str(), "wb")) {
        const uint32_t hdr[6] = {0x52464853u, w, h - y0, w * 4u, 0u, 0u};  // burst2png's SHFR format
        std::fwrite(hdr, 1, sizeof hdr, f);
        std::fwrite(rgba + size_t(y0) * w * 4u, 1, size_t(w) * (h - y0) * 4u, f);
        std::fclose(f);
    }
    delete path;
}

void Shot(const char* name) {
    static const char* dir = std::getenv("SH_DBG_SHOTS");
    if (dir == nullptr)
        return;
    aurora_capture_next_frame(SaveShot, new std::string(std::string(dir) + "/" + name + ".raw"));
}

// SH_DBG_HINTS=all: every line of the stage's hint table, one after another (each waits for the
// previous to finish). SH_DBG_SHOTS=<dir>: two captures per line (h<id>_<variant>_a/_b.raw).
void HintCycler(PPCContext& ctx) {
    static int index = 0, phase = 0, timer = 0;
    static bool done = false;
    const uint32_t task = Read32(kHintTask);
    if (done || task == 0)
        return;
    const uint32_t table = Read32(task + 0x80u);
    const uint32_t e = table + uint32_t(index) * 12u;
    const int16_t id = int16_t(Read16(e)), var = int16_t(Read16(e + 2u));
    char name[64];
    switch (phase) {
        case 0:  // wait until idle, then show the next line
            if (id == 0) {
                Log("dbg: hints done (%d lines)", index);
                done = true;
                return;
            }
            if (HintBusy(task) || ++timer < 30)
                return;
            timer = 0;
            Log("dbg: hint #%d id %d variant %d -> %u", index, id, var,
                Call(ctx, kHintShow, task, uint32_t(int32_t(var)), uint32_t(int32_t(id))));
            phase = 1;
            return;
        case 1:
            if (++timer == 45) {
                std::snprintf(name, sizeof name, "h%03d_%d_a", id, var);
                Shot(name);
            } else if (timer == 150) {
                std::snprintf(name, sizeof name, "h%03d_%d_b", id, var);
                Shot(name);
            } else if (timer > 150 || (timer > 50 && !HintBusy(task))) {
                if (timer > 150 && HintBusy(task))
                    return;
                timer = 0;
                phase = 0;
                ++index;
            }
            return;
    }
}
}  // namespace

constexpr uint32_t kExecTable = 0x802895B8u;  // ACTION::Exec story events {team, event, stage, enabled}

void EventPlayer(PPCContext& ctx, uint32_t mode, uint32_t state, uint32_t ms) {
    enum Phase { kBoot, kWaitStart, kPlaying, kAfter };
    static Phase phase = kBoot;
    static int frames = 0, menuFrames = 0, lines = 0, shotA = -1, shotB = -1, shotC = -1;
    static uint32_t subSeen = 0;
    const bool menu = mode == 0u || mode == 1u || mode == 4u;
    if (phase == kBoot) {
        menuFrames = menu ? menuFrames + 1 : 0;
        if (menuFrames < EnvInt("SH_DBG_BOOT_FRAMES", 30))
            return;
        menuFrames = 0;
        if (g_event_next >= g_events.size()) {
            Log("dbg: events done (%zu)", g_events.size());
            std::fflush(nullptr);
            std::_Exit(0);
        }
        const StoryEvent& e = g_events[g_event_next];
        Write32(kExecTable + 0u, uint32_t(e.team));  // entry 0, the first match: this event, played at start
        Write32(kExecTable + 4u, uint32_t(e.event));
        Write32(kExecTable + 8u, uint32_t(e.stage));
        Write32(kExecTable + 12u, 1u);
        g_team = e.team;
        g_stage = e.stage;
        BootIntoStage(ctx);  // not story yet: from the menus story mode would play the story's video first
        Log("dbg: event %zu/%zu -> %d (team %d stage %d)", g_event_next + 1, g_events.size(), e.event, e.team,
            e.stage);
        phase = kWaitStart;
        frames = 0;
        return;
    }
    const StoryEvent& e = g_events[g_event_next];
    const int32_t cur = int32_t(Read32(ms + 0x40u));  // event playing (-1 none)
    ++frames;
    if (phase == kWaitStart) {
        static bool story = false;
        if (frames == 1)
            story = false;
        if (mode == 2u && !story) {  // in Action, before ACTION::subEnd (mode 1) creates the event manager
            Call(ctx, kSetModeSwitch, ms, 0x27, 1);
            story = true;
        }
        if (mode != 2u || state != 5u)
            frames = std::min(frames, 2);  // the limit below counts stage play only
        if (mode == 2u && cur == e.event) {
            Log("dbg: event %d start", e.event);
            phase = kPlaying;
            frames = lines = 0;
            shotA = shotB = shotC = -1;
            subSeen = gxruntime::gxcore::g_sub_changes;
        } else if (frames > 60 * 15) {
            Log("dbg: event %d did not start (mode %u action %u ev %d)", e.event, mode, state, cur);
            ++g_event_next;
            phase = kAfter;
            frames = 0;
        }
        return;
    }
    if (phase == kPlaying) {
        if (gxruntime::gxcore::g_sub_changes != subSeen) {  // a new subtitle line
            subSeen = gxruntime::gxcore::g_sub_changes;
            ++lines;
            shotA = frames + 3;
            shotB = frames + 40;
            shotC = frames + 100;
        }
        char name[64];
        if (frames == shotA) {
            std::snprintf(name, sizeof name, "e%03d_%02d_a", e.event, lines);
            Shot(name);
        } else if (frames == shotB) {
            std::snprintf(name, sizeof name, "e%03d_%02d_b", e.event, lines);
            Shot(name);
        } else if (frames == shotC) {
            std::snprintf(name, sizeof name, "e%03d_%02d_c", e.event, lines);
            Shot(name);
        }
        if (cur != e.event || frames > 60 * 60 * 5) {
            Log("dbg: event %d end after %.1f s, %d subtitle changes%s", e.event, frames / 60.0, lines,
                cur == e.event ? " (timeout)" : "");
            // Story off at once (#108): after a final boss event (214) the stage clears by itself and,
            // in story mode, the game goes on to the story's ending (autosave, ending video). After
            // ~30 events loaded in this artificial order the heap is too fragmented for the video's
            // work buffer: the game's own while(1) on a failed malloc (movieD +0x6D0) hangs it.
            Call(ctx, kSetModeSwitch, ms, 0x27, 0);
            ++g_event_next;
            phase = kAfter;
            frames = 0;
        }
        return;
    }
    // kAfter: leave the stage (Action exit mode, like F9), then boot the next event from the menus.
    if (mode == 2u && state == 5u && (frames == 30 || frames % 600 == 0)) {  // only from play (5)
        // Story off first: a story exit goes on to the next story step (its video, then a stage
        // REL the story table never set up: the game resets).
        Call(ctx, kSetModeSwitch, ms, 0x27, 0);
        Write32(kManager + 0x0Cu, 8u);
    }
    if (menu) {
        phase = kBoot;
        menuFrames = 0;
    }
}

// Ending player (#108): SH_DBG_ENDING=<story> (0 Sonic 1 Dark 2 Rose 3 Chaotix 4 Last). From the
// menus StoryManage {currentStory, seqStep} (0x8042C7E0) is put on the story's last video (its
// ending) and the menu exits in story mode: MAIN::Loop's setSpecialMode plays it in the movie module
// (mode 5) as the story would, then the staff roll step, then back to the menus. SH_DBG_ENDING_STAGE=1
// starts one step earlier, on the last stage (final boss) instead: clear it (SH_DBG_CLEAR_FRAMES=n)
// for the whole chain (StepStageSeq, autosave, video, credits). SH_DBG_ENDING_STEP=<i>: story table
// entry i instead (0 = the opening video). The game quits back in the menus.
constexpr uint32_t kStoryManage = 0x8042C7E0u;  // {s32 currentStory; s32 seqStep}
constexpr uint32_t kStoryInfo = 0x8028CA48u;    // [5] {STORY_TABLE* table; s32 ele}; entry {flag, type, data}

void EndingPlayer(PPCContext& ctx, uint32_t mode, uint32_t ms) {
    static int phase = 0, menuFrames = 0;
    const bool menu = mode == 0u || mode == 1u || mode == 4u;
    menuFrames = menu ? menuFrames + 1 : 0;
    if (phase == 1 && !menu) {
        phase = 2;  // left the menus: the story chain runs
        return;
    }
    if (phase == 2 && menuFrames >= EnvInt("SH_DBG_ENDING_QUIT", 600)) {
        Log("dbg: ending done, back in the menus (story %d step %d)", int32_t(Read32(kStoryManage)),
            int32_t(Read32(kStoryManage + 4u)));
        std::fflush(nullptr);
        std::_Exit(0);
    }
    if (phase != 0 || menuFrames < EnvInt("SH_DBG_BOOT_FRAMES", 30))
        return;
    const uint32_t table = Read32(kStoryInfo + uint32_t(g_ending) * 8u);
    const int ele = int32_t(Read32(kStoryInfo + uint32_t(g_ending) * 8u + 4u));
    int movie = -1, stage = -1;
    for (int i = 0; i < ele; ++i) {
        const uint32_t type = Read32(table + uint32_t(i) * 12u + 4u);
        if (type == 1u)
            movie = i;
        else if (type == 0u)
            stage = i;
    }
    bool fromStage = EnvInt("SH_DBG_ENDING_STAGE", 0) != 0 && stage >= 0;
    int step = fromStage ? stage : movie;
    if (const int s = EnvInt("SH_DBG_ENDING_STEP", -1); s >= 0 && s < ele) {  // any step of the story
        step = s;
        fromStage = Read32(table + uint32_t(s) * 12u + 4u) == 0u;
    }
    if (step < 0) {
        Log("dbg: ending %d: no step found", g_ending);
        std::_Exit(1);
    }
    Call(ctx, kInitStageTeam, kManager);
    if (fromStage)
        Call(ctx, kSetStageConnect, kManager, 0, Read32(table + uint32_t(step) * 12u + 8u));
    Call(ctx, kSetTeam, kManager, 0, uint32_t(g_ending == 4 ? 2 : g_ending));  // as SetStory
    Call(ctx, kSetPlayMode, kManager, 0, 0);
    Write32(kStoryManage, uint32_t(g_ending));
    Write32(kStoryManage + 4u, uint32_t(step));
    Call(ctx, kSetModeSwitch, ms, 0x18, 0);  // not a demo
    Call(ctx, kSetModeSwitch, ms, 0x28, 0);  // normal rules
    Call(ctx, kSetModeSwitch, ms, 0x26, 1);  // play the story's videos
    Call(ctx, kSetModeSwitch, ms, 0x27, 1);  // story: the menu exit goes through setSpecialMode
    Write32(kMenuHost + 4u, 5u);
    Log("dbg: ending %d -> step %d/%d (%s, data %d)", g_ending, step, ele, fromStage ? "stage" : "movie",
        int32_t(Read32(table + uint32_t(step) * 12u + 8u)));
    phase = 1;
}

// Every frame (hook_GXCopyDisp). Boot: once the title/main menu runs, the stage and team picked at
// start are set up like the game's own debug stage select does (fn_800C7E34) and the menu exits
// into Action. F9 = pick another team / stage (any time). In a stage: F5 = stage clear, F6/F7 =
// previous/next hint line, F8 = same line again. F10 = hide the 2D, F3 = next save plays the
// emblem counter (any time).
// SH_DBG_HINTS=all cycles through every hint line (HintCycler); SH_DBG_CLEAR_FRAMES=<n> clears the
// stage n frames after it starts.
// Movie player: each switch of the game mode (MODESWITCH index 0x30) becomes mode 5 with the next
// video (MoviePlaySub+4 = 0x803EC344, read by the movie module); after the last one the game quits.
void DebugModeSwitch(PPCContext& ctx) {
    if (!g_movie_armed || ctx.r[4] != 0x30u)
        return;
    if (g_movie_next >= g_movies.size()) {
        Log("dbg: movies done (%zu)", g_movies.size());
        std::fflush(nullptr);
        std::_Exit(0);
    }
    const int m = g_movies[g_movie_next++];
    Write32(0x803EC344u, uint32_t(m));
    Log("dbg: movie %zu/%zu -> %d (mode %u asked)", g_movie_next, g_movies.size(), m, ctx.r[5]);
    ctx.r[5] = 5u;
}

// Trick after a homing attack (sub_80081DC4, loc_800837F0): the game asks def 0x37 when the Super
// flag (+0x780 & 0x8000) is set and Sonic's pirouettes 0x5D/5E/5F (cycled by +0x639, incremented
// there) otherwise. Live Super asks Sonic's: the request (+0x8AE) is redirected the frame it appears.
void SuperTrickRedirect() {
    static uint8_t lastCnt = 0;
    static uint32_t lastPl = 0;
    const uint32_t pl = s_pl;
    if (pl < 0x80000000u || pl >= 0x81800000u || !s_form[1].valid || Read32(0x802AD070u) == 0u)
        return;
    const uint8_t cnt = ppc_ld8(g_base, pl + 0x639u);
    if (pl != lastPl) {
        lastPl = pl;
        lastCnt = cnt;
        return;
    }
    const bool fired = cnt != lastCnt;
    lastCnt = cnt;
    if (fired && (Read32(pl + 0x780u) & 0x8000u) != 0u && cnt != 0u && Read16(pl + 0x8AEu) == 0x37u)
        Write16(pl + 0x8AEu, uint16_t(0x5Du + (cnt - 1u) % 3u));
}

void DebugToolsFrame(PPCContext& ctx) {
    NoteGameBeat();
    SuperTrickRedirect();
    static const bool log = EnvInt("SH_DBG_LOG", 0) != 0;
    static bool booted = false;
    static int menuFrames = 0;
    static const bool superEnv = g_dbg_super = EnvInt("SH_DBG_SUPER", 0) != 0;  // tests: start as Super
    (void)superEnv;
    const uint32_t state = Read32(kManager + 0x0Cu);
    const uint32_t ms = Read32(kModeSwitchPtr);
    const uint32_t mode = ms ? Read32(ms + 0x38u) : ~0u;
    if (!g_movies.empty() && !g_movie_armed) {  // movie player: leave the main menu once
        static int mf = 0;
        mf = (mode == 0 || mode == 1 || mode == 4) ? mf + 1 : 0;
        if (mf >= EnvInt("SH_DBG_BOOT_FRAMES", 30)) {
            Call(ctx, kSetModeSwitch, ms, 0x27, 0);  // not story
            Call(ctx, kSetModeSwitch, ms, 0x18, 0);  // not a demo
            Call(ctx, kSetModeSwitch, ms, 0x28, 0);
            g_movie_armed = true;
            Write32(kMenuHost + 4u, 5u);
            Log("dbg: movie player armed");
        }
    }
    if (!g_events.empty())
        EventPlayer(ctx, mode, state, ms);
    if (g_ending >= 0)
        EndingPlayer(ctx, mode, ms);
    if (g_movie_armed && mode == 5u && g_movie_next > 0) {  // movie player: shots per subtitle line
        static size_t movie = ~size_t(0);
        static int frames = 0, lines = 0, shotA = -1, shotB = -1, shotC = -1;
        static uint32_t subSeen = 0;
        if (movie != g_movie_next) {
            movie = g_movie_next;
            frames = lines = 0;
            shotA = shotB = shotC = -1;
            subSeen = gxruntime::gxcore::g_sub_changes;
        }
        ++frames;
        if (gxruntime::gxcore::g_sub_changes != subSeen) {
            subSeen = gxruntime::gxcore::g_sub_changes;
            ++lines;
            shotA = frames + 3;
            shotB = frames + 40;
            shotC = frames + 100;
        }
        const int m = g_movies[g_movie_next - 1];
        char name[64];
        if (frames == shotA || frames == shotB || frames == shotC) {
            std::snprintf(name, sizeof name, "m%02d_%02d_%c", m, lines,
                          frames == shotA ? 'a' : frames == shotB ? 'b' : 'c');
            Shot(name);
        }
    }
    if (log) {
        static uint32_t last = ~0u, lastStage = ~0u, lastMode = ~0u;
        const uint32_t cur = Read32(kManager + 0x2Cu);
        if (state != last || cur != lastStage || mode != lastMode) {
            Log("dbg: mode %u action %u stage %u", mode, state, cur);
            last = state;
            lastStage = cur;
            lastMode = mode;
        }
    }
    // F10: hide / show the game's 2D (HUD, stage title card, pause box) and the FPS counter, to look
    // at the 3D alone. SH_DBG_HIDE_UI=1 starts with it hidden.
    static const bool hideInit = [] { g_dbg_hide_ui = EnvInt("SH_DBG_HIDE_UI", 0) != 0; return true; }();
    (void)hideInit;
    if (KeyPressed(VK_F10)) {
        g_dbg_hide_ui = !g_dbg_hide_ui;
        Log("dbg: F10 -> 2D %s", g_dbg_hide_ui ? "hidden" : "shown");
    }
    aurora_set_fps_overlay(g_settings.show_fps && !g_dbg_hide_ui);
    if (KeyPressed(VK_F3))
        ArmEmblem(ctx);
    if (log) {
        static uint32_t shown = ~0u;
        if (const uint32_t v = Read32(kEmblemShown); v != shown) {
            Log("dbg: emblem snapshot %u -> %u", shown, v);
            shown = v;
        }
    }
    // F9: pick another team / stage at any time. In a stage, Action is sent to its exit mode (8);
    // back in the menus the boot above runs again with the new choice.
    if (KeyPressed(VK_F9)) {
        int team = g_team, stage = g_stage;
        if (DebugPicker(&team, &stage)) {
            g_team = team;
            g_stage = stage;
            booted = false;
            menuFrames = 0;
            if (mode == 2u && state >= 2u)
                Write32(kManager + 0x0Cu, 8u);
            Log("dbg: F9 -> team %d stage %d (mode %u action %u)", g_team, g_stage, mode, state);
        }
        return;
    }
    // L1 (keyboard F2) in a stage: Sonic <-> Super Sonic in place (SuperToggle).
    if (state == 5u && g_events.empty() && g_movies.empty()) {
        const bool l1 = PadL1Pressed(), f2 = KeyPressed(VK_F2);
        // tests: toggle every N frames; -N = once, N frames after player 1 exists
        static int every = EnvInt("SH_DBG_SUPER_TOGGLE", 0), tick = 0;
        const bool timed = every > 0 ? ++tick % every == 0 : every < 0 && Read32(0x802AD070u) != 0u && ++tick == -every;
        if (l1 || f2 || timed) {
            if (!SuperToggle(ctx))
                Log("dbg: super: sin Sonic (lista %08X)", Read32(0x802AD070u));
            return;
        }
    }
    if (!booted && g_stage > 0 && g_events.empty()) {  // the event player boots on its own
        menuFrames = (mode == 0 || mode == 1 || mode == 4) ? menuFrames + 1 : 0;
        static const int wait = EnvInt("SH_DBG_BOOT_FRAMES", 30);
        if (menuFrames >= wait) {
            BootIntoStage(ctx);
            booted = true;
        }
        return;
    }
    if (state != 5u)
        return;
    // SH_DBG_DUMP=<frames in stage>: player 1's first character object (0xB20 bytes) to p1dump.bin.
    static int dumpAt = EnvInt("SH_DBG_DUMP", 0);
    if (dumpAt > 0 && --dumpAt == 0) {
        const uint32_t pl = Read32(0x802AD070u);
        if (FILE* f = std::fopen("p1dump.bin", "wb")) {
            std::fwrite(&pl, 4, 1, f);
            for (uint32_t o = 0; o < 0xB20u; o += 4) {
                const uint32_t v = Read32(pl + o);
                std::fwrite(&v, 4, 1, f);
            }
            std::fclose(f);
        }
        Log("dbg: p1 %08X volcado", pl);
    }
    static bool emblemEnv = EnvInt("SH_DBG_EMBLEM", 0) != 0;
    if (emblemEnv) {
        emblemEnv = false;
        ArmEmblem(ctx);
    }
    static int line = EnvInt("SH_DBG_HINT_FIRST", 0);
    if (KeyPressed(VK_F5)) {
        Call(ctx, kSetGoalAction, kManager, 0);
        Log("dbg: stage clear");
    }
    if (KeyPressed(VK_F6))
        ShowHint(ctx, line = line > 0 ? line - 1 : 0);
    if (KeyPressed(VK_F7))
        ShowHint(ctx, ++line);
    if (KeyPressed(VK_F8))
        ShowHint(ctx, line);
    static const bool all = [] {
        const char* v = std::getenv("SH_DBG_HINTS");
        return v != nullptr && std::strcmp(v, "all") == 0;
    }();
    if (all)
        HintCycler(ctx);
    static int clearAt = EnvInt("SH_DBG_CLEAR_FRAMES", 0);
    static int inStage = 0;
    if (clearAt > 0 && ++inStage == clearAt) {
        Call(ctx, kSetGoalAction, kManager, 0);
        Log("dbg: stage clear (auto)");
    }
    // SH_DBG_EXIT_FRAMES=<n>: leave the stage (Action mode 8) after n play frames, no re-boot.
    static int exitAt = EnvInt("SH_DBG_EXIT_FRAMES", 0);
    if (exitAt > 0 && inStage == 0 && clearAt == 0) {
        static int played = 0;
        if (++played == exitAt) {
            Write32(kManager + 0x0Cu, 8u);
            g_stage = 0;
            Log("dbg: stage exit (auto)");
        }
    }
}
}  // namespace sh
