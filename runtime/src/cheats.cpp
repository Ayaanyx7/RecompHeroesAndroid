// Otros > Trucos: keyboard cheats, each one only while its toggle is on (settings cheat_f4 / _f12 /
// _f5 / _f10, all off by default). F4 free camera, F12 full Team Blast, F5 instant win, F10 hide the 2D.
#include <SDL3/SDL_gamepad.h>
#include <SDL3/SDL_keyboard.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "ppc_recomp_shared.h"
#include "runtime.h"
#ifdef SH_DEBUG_TOOLS
extern "C" double aurora_burst_elapsed();
#endif

extern "C" void aurora_set_fps_overlay(bool enabled);
#ifdef SH_DEBUG_TOOLS
extern "C" void aurora_pcmenu_request_open();
extern "C" bool aurora_pcmenu_is_open();
#endif

namespace sh {
std::atomic<bool> g_cheat_hide_ui{false};  // F10: the game's 2D and the FPS counter hidden (read by the render thread)

namespace {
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

#ifdef SH_DEBUG_TOOLS  // test aid (debugHeroes)
// Select on any pad opens the PC menu anywhere (the game goes on behind it, with a neutral pad). When let go, and
// only if the menu was closed when pressed: Select also closes it.
void SelectOpensPcMenu() {
    static bool held = false, open = false;
    bool now = false;
    int n = 0;
    if (SDL_JoystickID* pads = SDL_GetGamepads(&n); pads != nullptr) {
        for (int i = 0; i < n; ++i)
            if (SDL_Gamepad* pad = SDL_GetGamepadFromID(pads[i]); pad != nullptr)
                now |= SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_BACK);
        SDL_free(pads);
    }
    if (now && !held)
        open = aurora_pcmenu_is_open();
    if (!now && held && !open)
        aurora_pcmenu_request_open();
    held = now;
}
#endif

// Edge-triggered; SDL keeps the keyboard state of our focused window only.
bool KeyPressed(int sc) {
    static bool down[SDL_SCANCODE_COUNT];
    int n = 0;
    const bool* keys = SDL_GetKeyboardState(&n);
    bool now = keys != nullptr && sc < n && keys[sc];
#ifdef SH_DEBUG_TOOLS
    // Tests: SH_DBG_KEYS="t:F12;t:F5" presses those keys at t seconds of the SH_BURST clock (hidden window: no focus).
    static const char* const s_keys = std::getenv("SH_DBG_KEYS");
    for (const char* k = s_keys; k != nullptr; k = std::strchr(k, ';')) {
        k += *k == ';';
        double t = 0.0;
        char name[16];
        if (std::sscanf(k, "%lf:%15[^;]", &t, name) == 2 && SDL_GetScancodeFromName(name) == sc)
            now |= aurora_burst_elapsed() >= t && aurora_burst_elapsed() < t + 0.15;
    }
#endif
    const bool hit = now && !down[sc];
    down[sc] = now;
    return hit;
}

int EnvInt(const char* name, int def) {
    const char* v = std::getenv(name);
    return v != nullptr ? std::atoi(v) : def;
}

float ReadF(uint32_t ea) {
    const uint32_t b = Read32(ea);
    float f;
    std::memcpy(&f, &b, 4);
    return f;
}

constexpr uint32_t kManager = 0x8029C310u;
constexpr uint32_t kSetGoalAction = 0x80019898u;  // (Action, teamNo): stage clear (mode 5/7 only)
}  // namespace

namespace {
struct FreecamPad {
    uint16_t buttons = 0;
    float sx = 0, sy = 0, cx = 0, cy = 0, tl = 0, tr = 0;
};
struct Freecam {
    bool on = false, ready = false;  // ready: pose taken from the game's camera
    float pos[3] = {}, yaw = 0, pitch = 0;
    float rightSign = 1, upSign = 1;  // the game's camera frame axes against ours
    uint32_t frame = 0;
    FreecamPad pad;
    uint16_t lastButtons = 0;
} s_fc;
constexpr uint32_t kDefaultCamera = 0x8042C32Cu;      // MObject::pDefaultCamera
constexpr uint32_t kCameraTask = 0x8042C1F8u;         // camera task, +0x28 = the stage's RwCamera
constexpr uint32_t kFrameUpdateObjects = 0x8019E880u;  // RwFrameUpdateObjects
constexpr uint16_t kPadA = 0x100u, kPadZ = 0x10u, kPadR = 0x20u, kPadL = 0x40u, kPadX = 0x400u, kPadY = 0x800u;

float Axis(int v) {  // s8 stick -> -1..1 with a dead zone
    const float f = std::clamp(float(v) / 100.0f, -1.0f, 1.0f);
    return std::fabs(f) < 0.15f ? 0.0f : (f - std::copysign(0.15f, f)) / 0.85f;
}
void WriteF(uint32_t ea, float f) {
    uint32_t u;
    std::memcpy(&u, &f, 4);
    Write32(ea, u);
}
// View direction from yaw / pitch; side = upWorld x at (horizontal), up = at x side.
// Team leader: team +0x3A is the leader's role (0..2), +0x114 the members by role (the game's
// SearchTheNearestLeaderPlayer reads the same fields). 0 = no valid leader.
uint32_t TeamLeader(uint32_t team) {
    if (!IsGuestRam(team))
        return 0u;
    const int role = int(int8_t(ppc_ld8(g_base, team + 0x3Au)));
    if (role < 0 || role > 2)
        return 0u;
    const uint32_t lead = Read32(team + 0x114u + uint32_t(role) * 4u);
    return IsGuestRam(lead) && Read32(lead + 0x9B8u) == team ? lead : 0u;
}
// Free camera Y: the character player 1 controls (0x802AD070[0] is the team's Speed member whatever
// the formation; its +0x9B8 is the team).
uint32_t FreecamLeader() {
    const uint32_t base = Read32(0x802AD070u);
    return IsGuestRam(base) ? TeamLeader(Read32(base + 0x9B8u)) : 0u;
}

void FreecamAxes(float at[3], float side[3], float up[3]) {
    const float cp = std::cos(s_fc.pitch);
    at[0] = cp * std::sin(s_fc.yaw);
    at[1] = std::sin(s_fc.pitch);
    at[2] = cp * std::cos(s_fc.yaw);
    const float l = std::max(1e-6f, std::sqrt(at[0] * at[0] + at[2] * at[2]));
    side[0] = at[2] / l;
    side[1] = 0.0f;
    side[2] = -at[0] / l;
    up[0] = at[1] * side[2];
    up[1] = at[2] * side[0] - at[0] * side[2];
    up[2] = -at[1] * side[0];
}
void FreecamToggle(bool on) {
    s_fc.on = on;
    s_fc.ready = false;
    Log("cheat: freecam %s", on ? "on (pad 1 = camara, F4 sale; START pausa)" : "off");
}
// Once per displayed frame: inputs -> pose (time based, any frame rate).
void FreecamFrame() {
    using clock = std::chrono::steady_clock;
    static clock::time_point last = clock::now();
    const clock::time_point now = clock::now();
    const float dt = std::min(0.1f, std::chrono::duration<float>(now - last).count());
    last = now;
#ifdef SH_DEBUG_TOOLS  // test aids (debugHeroes)
    static int envWait = EnvInt("SH_DBG_FREECAM", 0);  // N: on N frames after the player exists
#endif
    static uint32_t lastPl = 0;
    const uint32_t pl = Read32(0x802AD070u);
    if (pl != lastPl) {  // new stage: the pose starts again from the game's view
        lastPl = pl;
        s_fc.ready = false;
        if (pl == 0u && s_fc.on)  // out of the stage (menus, results): give pad 1 back
            FreecamToggle(false);
    }
#ifdef SH_DEBUG_TOOLS  // test aids (debugHeroes)
    if (envWait > 0 && pl != 0u && --envWait == 0)
        FreecamToggle(true);
    // SH_DBG_START=stage,team,x,y,z[,angle[,mode]]: the stage start table (main.dol data, 4 teams x 0x1C per stage:
    // pos, angle, mode) gets that start for that stage/team (tests: begin at a spot of the stage).
    static const char* s_start = std::getenv("SH_DBG_START");
    if (s_start != nullptr && pl == 0u) {
        int st = -1, tm = 0, ang = -1, mode = -1;
        float v[3] = {};
        if (std::sscanf(s_start, "%d,%d,%f,%f,%f,%d,%d", &st, &tm, &v[0], &v[1], &v[2], &ang, &mode) >= 5 && tm >= 0 && tm < 4)
            for (uint32_t a = 0x8024F000u; a < 0x80251000u; a += 4u) {
                const uint32_t r = Read32(a + 0x10u);
                if (Read32(a) != (uint32_t)st || (r != 0x8000u && r != 0xFFFF8000u && r != 0u))
                    continue;
                const uint32_t e = a + 4u + 0x1Cu * (uint32_t)tm;
                for (int i = 0; i < 3; ++i)
                    WriteF(e + 4u * i, v[i]);
                if (ang >= 0)
                    Write32(e + 12u, (uint32_t)ang);
                if (mode >= 0)  // 2 = jump in from above (most stages), 0 = stand there
                    Write32(e + 20u, (uint32_t)mode);
                static bool logged = false;
                if (!logged) {
                    logged = true;
                    Log("cheat: start: etapa %d equipo %d en %.0f %.0f %.0f (tabla %08X)", st, tm, v[0], v[1], v[2], a);
                }
                break;
            }
    }
    if (s_start != nullptr && IsGuestRam(pl)) {
        static int t = 0;  // where the leader really is after the start
        if (++t == 1 || t == 60 || t == 180 || t == 360)
            Log("cheat: start: lider en %.0f %.0f %.0f (frame %d)", ReadF(pl + 0x708u), ReadF(pl + 0x70Cu),
                ReadF(pl + 0x710u), t);
    }
    // SH_DBG_SCORE=<frames>[,types]: that many game frames into the stage, fill the team's score popup
    // list (team object *0x80303DC8: 8 slots, +0x24C type -> score 0x8024EF18 [0 200 400 800 1000 2000],
    // +0x254 frames shown (cleared at 127), +0x25C member) with 1000 800 800 800 (HUD tests, #30).
    static const char* s_score = std::getenv("SH_DBG_SCORE");
    if (s_score != nullptr && IsGuestRam(pl)) {
        static int f = 0;
        if (++f == std::atoi(s_score)) {
            const uint32_t team = Read32(0x80303DC8u);
            const char* types = std::strchr(s_score, ',') ? std::strchr(s_score, ',') + 1 : "4333";
            if (IsGuestRam(team)) {
                for (uint32_t i = 0; i < 8u; ++i) {
                    const uint8_t ty = types[i] >= '1' && types[i] <= '5' ? uint8_t(types[i] - '0') : 0u;
                    ppc_st8(g_base, team + 0x24Cu + i, ty);
                    ppc_st8(g_base, team + 0x254u + i, 0u);
                    ppc_st8(g_base, team + 0x25Cu + i, uint8_t(i % 3u));
                    if (ty == 0u)
                        break;
                }
                Log("cheat: score: carteles %s en %08X", types, team);
            }
        }
    }
    // SH_DBG_POSLOG=1: leader position every game frame with the wall clock -> poslog.txt (speed tests: the same
    // run at 60 and at >60 fps must move the same per game frame and keep 60 game frames per second).
    static FILE* s_pos = EnvInt("SH_DBG_POSLOG", 0) != 0 ? std::fopen("poslog.txt", "w") : nullptr;
    if (s_pos != nullptr && IsGuestRam(pl)) {
        static const clock::time_point t0 = now;
        static uint32_t n = 0;
        std::fprintf(s_pos, "%u %.2f %.2f %.2f %.2f %08X\n", n++, std::chrono::duration<double, std::milli>(now - t0).count(),
                     ReadF(pl + 0x708u), ReadF(pl + 0x70Cu), ReadF(pl + 0x710u), Read32(0x8042CC7Cu));
        if ((n & 63u) == 0u)
            std::fflush(s_pos);
    }
#endif
    if (g_settings.cheat_f4 && KeyPressed(SDL_SCANCODE_F4))
        FreecamToggle(!s_fc.on);
    if (!s_fc.on || !s_fc.ready)
        return;
    const FreecamPad p = s_fc.pad;
    const uint16_t pressed = p.buttons & ~s_fc.lastButtons;
    s_fc.lastButtons = p.buttons;
    const float look = 2.2f * dt;  // rad/s at full C stick
    s_fc.yaw -= p.cx * look;
    s_fc.pitch = std::clamp(s_fc.pitch + p.cy * look, -1.55f, 1.55f);
    float speed = 450.0f * dt;  // units/s
    if (p.buttons & kPadZ)
        speed *= 4.0f;
    if (p.buttons & kPadA)
        speed *= 10.0f;  // turbo (South), stacks with Z
    if (p.buttons & kPadX)
        speed *= 0.25f;
    float at[3], side[3], up[3];
    FreecamAxes(at, side, up);
    const float rise = std::max(p.tr, (p.buttons & kPadR) ? 1.0f : 0.0f) -
                       std::max(p.tl, (p.buttons & kPadL) ? 1.0f : 0.0f);
    for (int i = 0; i < 3; ++i)  // side points to the screen's left (right-handed world)
        s_fc.pos[i] += speed * (at[i] * p.sy - side[i] * p.sx);
    s_fc.pos[1] += speed * rise;
    if (pressed & kPadY) {
        const uint32_t pl = FreecamLeader();
        if (IsGuestRam(pl)) {
            for (int i = 0; i < 3; ++i) {
                WriteF(pl + 0x708u + 4u * i, s_fc.pos[i]);
                WriteF(pl + 0x7C0u + 4u * i, 0.0f);  // speed vector: arrives standing still
            }
            Log("cheat: freecam: lider a %.0f %.0f %.0f", s_fc.pos[0], s_fc.pos[1], s_fc.pos[2]);
        }
    }
}
}  // namespace

bool CheatFreecamPad(uint16_t buttons, int sx, int sy, int cx, int cy, int tl, int tr) {
    if (!s_fc.on)
        return false;
    auto trig = [](int v) { return v < 30 ? 0.0f : std::min(1.0f, float(v - 30) / 170.0f); };
    s_fc.pad = FreecamPad{buttons, Axis(sx), Axis(sy), Axis(cx), Axis(cy), trig(tl), trig(tr)};
    return true;
}

void CheatFreecamApply(PPCContext& ctx, uint32_t camera) {
    if (!s_fc.on || camera == 0u)
        return;
    const uint32_t task = Read32(kCameraTask);  // the stage's camera, else the default one
    if (camera != (task != 0u ? Read32(task + 0x28u) : Read32(kDefaultCamera)))
        return;
    const uint32_t frame = Read32(camera + 4u);
    if (!IsGuestRam(frame))
        return;
    if (!s_fc.ready || frame != s_fc.frame) {  // start from the game's view (its frame's LTM)
        const uint32_t m = frame + 0x50u;
        const float r[3] = {ReadF(m), ReadF(m + 4u), ReadF(m + 8u)};
        const float u[3] = {ReadF(m + 0x10u), ReadF(m + 0x14u), ReadF(m + 0x18u)};
        const float a[3] = {ReadF(m + 0x20u), ReadF(m + 0x24u), ReadF(m + 0x28u)};
        for (int i = 0; i < 3; ++i)
            s_fc.pos[i] = ReadF(m + 0x30u + 4u * i);
        if (s_fc.pos[0] == 0.0f && s_fc.pos[1] == 0.0f && s_fc.pos[2] == 0.0f)
            return;  // not placed yet (stage start): the game's view this frame, the pose later
        s_fc.pitch = std::asin(std::clamp(a[1], -1.0f, 1.0f));
        s_fc.yaw = std::atan2(a[0], a[2]);
        float at[3], side[3], up[3];
        FreecamAxes(at, side, up);
        s_fc.rightSign = r[0] * side[0] + r[2] * side[2] >= 0.0f ? 1.0f : -1.0f;
        s_fc.upSign = u[0] * up[0] + u[1] * up[1] + u[2] * up[2] >= 0.0f ? 1.0f : -1.0f;
        s_fc.frame = frame;
        s_fc.ready = true;
        s_fc.lastButtons = 0xFFFFu;  // a START still held does not leave at once
#ifdef SH_DEBUG_TOOLS  // test aids (debugHeroes)
        // SH_DBG_FREECAM_POSE=x,y,z,yaw,pitch (degrees; pitch < 0 looks down): a fixed view instead of the
        // game's (with SH_DBG_FREECAM; the same frame in A/B captures).
        static const char* s_pose = std::getenv("SH_DBG_FREECAM_POSE");
        float pose[5];
        if (s_pose != nullptr &&
            std::sscanf(s_pose, "%f,%f,%f,%f,%f", &pose[0], &pose[1], &pose[2], &pose[3], &pose[4]) == 5) {
            for (int i = 0; i < 3; ++i)
                s_fc.pos[i] = pose[i];
            s_fc.yaw = pose[3] * 0.0174532925f;
            s_fc.pitch = std::clamp(pose[4] * 0.0174532925f, -1.55f, 1.55f);
        }
#endif
        Log("cheat: freecam: camara %08X frame %08X raiz %08X pos %.0f %.0f %.0f giro %.0f inclinacion %.0f ejes %+.0f %+.0f",
            camera, frame, Read32(frame + 0xA0u), s_fc.pos[0], s_fc.pos[1], s_fc.pos[2], s_fc.yaw * 57.29578f,
            s_fc.pitch * 57.29578f, s_fc.rightSign, s_fc.upSign);
    }
    float at[3], side[3], up[3];
    FreecamAxes(at, side, up);
    const uint32_t m = frame + 0x10u;  // modelling matrix (the camera frame is a root)
    for (int i = 0; i < 3; ++i) {
        WriteF(m + 4u * i, s_fc.rightSign * side[i]);
        WriteF(m + 0x10u + 4u * i, s_fc.upSign * up[i]);
        WriteF(m + 0x20u + 4u * i, at[i]);
        WriteF(m + 0x30u + 4u * i, s_fc.pos[i]);
    }
    Write32(m + 0xCu, (Read32(m + 0xCu) & ~0x20000u) | 3u);  // orthonormal, not identity
    Call(ctx, kFrameUpdateObjects, frame);
}

namespace {
// Rings, moon jump, endless flight: player 1's team, only while a stage the player plays runs (the
// player table is set and it is not a title demo: InitDemoData 0x8001468C's caller sets MODESWITCH
// flag 0x18 to 1, the menu host's Init 0x800A9ED4 clears it).
void PlayerCheats() {
    // Special Stage key (MODESWITCH +0x26: 0 = the team has it, 1 = not): a hit and a lost life do not take it
    // away (config/recomp.ini [patch] 2 and 3). Restart, leaving the stage and entering the Special Stage still do.
    g_ppc_patch_on[2] = g_ppc_patch_on[3] = g_settings.cheat_keepkey;
    if (!IsGuestRam(Read32(0x802AD070u)))
        return;
    const uint32_t ms = Read32(0x8042C180u);  // MODESWITCH*
    if (!IsGuestRam(ms) || PPC_HOST(g_base, ms)[0x18] != 0)
        return;
    // Special stages (the stage ids 40-49 and 80-89 of fn_80018EA8, the ones with a clock), only while
    // their clock (getGameTime 0x8042C2FB: min, sec, frame) runs: not on the results tally.
    // - Time: GetSpParam 0x803EA494 +0x1C is the time extension (frames); the HUD's clock is limit +
    //   extension - game time, so an extension equal to the elapsed time keeps it at the limit.
    // - Boost: the gauge lives in the stage40D REL (module 16): manager *(.bss +0x5B68), raw value per
    //   team at +t*0x14+0x10, kept between .rodata +0x11F8 (min) and +0x11FC (max); the level used for
    //   the boost is 2 only at exactly max. GetSpParam +0 is just the HUD's copy of it (rewritten each
    //   frame from the REL), so the REL value is the one set.
    if (g_settings.cheat_spboost || g_settings.cheat_sptime) {
        const uint32_t stage = Read32(kManager + 0x34u);
        const int id = IsGuestRam(stage) ? int32_t(Read32(stage + 4u)) : -1;
        const uint8_t* t = PPC_HOST(g_base, 0x8042C2FBu);
        const uint32_t now = uint32_t(int8_t(t[0]) * 3600 + int8_t(t[1]) * 60 + int8_t(t[2]));
        static uint32_t s_last = ~0u;
        const bool running = now != s_last;
        s_last = now;
        if (running && ((id >= 40 && id <= 49) || (id >= 80 && id <= 89))) {
            if (g_settings.cheat_sptime)
                Write32(0x803EA4B0u, now);
            const uint32_t bss = g_rel_sec[16][7], ro = g_rel_sec[16][5];
            const uint32_t gm = bss != 0u && ro != 0u ? Read32(bss + 0x5B68u) : 0u;
            if (g_settings.cheat_spboost && IsGuestRam(gm, 0x28u)) {
                const float max = ReadF(ro + 0x11FCu);
                for (uint32_t team = 0; team < 2u; ++team)
                    WriteF(gm + team * 0x14u + 0x10u, max);
            }
        }
    }
    if (g_settings.cheat_rings999)  // PARAM_RING::num[4] (setRingNum clamps to the same 999)
        for (uint32_t i = 0; i < 4u; ++i)
            if (Read32(0x80303D28u + i * 4u) != 999u)
                Write32(0x80303D28u + i * 4u, 999u);
    // Levels: TObjTeam +0x208, one byte per formation slot, 0-3 (a power core adds 1 in sub_80090790, the
    // only writer). Team table 0x80303DC8: 0 = player 1's; 1 is a player's only with 2 players
    // (MODESWITCH +0x1E), otherwise a rival team, which keeps its own levels.
    if (g_settings.cheat_maxlevel)
        for (uint32_t i = 0; i < (PPC_HOST(g_base, ms)[0x1E] != 0 ? 2u : 1u); ++i)
            if (const uint32_t team = Read32(0x80303DC8u + i * 4u); IsGuestRam(team, 0x300u))
                std::memset(PPC_HOST(g_base, team + 0x208u), 3, 3);
    const uint32_t pl = FreecamLeader();
    if (!IsGuestRam(pl, 0x1000u))
        return;
    // Moon jump: A held (the game's PADStatus of port 1, after the controls remap) while in the air (the
    // vertical speed +0x7C4 is exactly 0 on the ground): keep rising.
    if (g_settings.cheat_moonjump && (ppc_ld16(g_base, 0x8029C1D4u) & kPadA) != 0u) {
        const float vy = ReadF(pl + 0x7C4u);
        if (vy != 0.0f && vy < 2.5f)
            WriteF(pl + 0x7C4u, 2.5f);
    }
    // Endless flight: a Fly type leader (+0x9B4 == 1) flying (action +0x6F0 = 0x34, 0x29 taking off) keeps
    // its tiredness at 0 (+0xA5C, float: fn_80077224 adds the distance flown each frame; at 180 the
    // leader tires, action 0x35). The green gauge stays full.
    if (g_settings.cheat_flyinf && Read32(pl + 0x9B4u) == 1u) {
        const uint32_t act = Read32(pl + 0x6F0u) >> 16;
        if ((act == 0x34u || act == 0x29u) && ReadF(pl + 0xA5Cu) != 0.0f)
            WriteF(pl + 0xA5Cu, 0.0f);
    }
}
}  // namespace

// Once per game frame (hle.cpp).
void CheatsFrame(PPCContext& ctx) {
    // F12: player 1's Team Blast gauge full (the HUD then sets it ready)
    if (g_settings.cheat_f12 && KeyPressed(SDL_SCANCODE_F12)) {
        const uint32_t p1 = Read32(0x802AD070u), team = IsGuestRam(p1) ? Read32(p1 + 0x9B8u) : 0u;
        const uint32_t n = IsGuestRam(team) ? uint32_t(ppc_ld8(g_base, team + 0x38u)) : 0u;
        if (n < 4u && Read32(0x80303D84u + n * 4u) == 0u && Read32(0x80303D94u + n * 4u) != 0x42C80000u)
            Write32(0x80303D94u + n * 4u, 0x42C80000u);  // 100.0f
    }
    // F10: hide / show the game's 2D (HUD, stage title card, pause box) and the FPS counter.
    const bool hidden = g_cheat_hide_ui;
    if (!g_settings.cheat_f10)
        g_cheat_hide_ui = false;
    else if (KeyPressed(SDL_SCANCODE_F10))
        g_cheat_hide_ui = !g_cheat_hide_ui;
    if (g_cheat_hide_ui != hidden)
        aurora_set_fps_overlay(g_settings.show_fps && !g_cheat_hide_ui);
    // F5: stage clear, as reaching the goal.
    if (g_settings.cheat_f5 && KeyPressed(SDL_SCANCODE_F5))
        Call(ctx, kSetGoalAction, kManager, 0);
    // F4: free camera.
    if (!g_settings.cheat_f4 && s_fc.on)
        FreecamToggle(false);
    FreecamFrame();
    PlayerCheats();
#ifdef SH_DEBUG_TOOLS  // test aids (debugHeroes)
    SelectOpensPcMenu();
    // SH_DBG_FREEZE=N: N frames after the player exists the stage stops and only its drawing goes on (the game's own
    // mode 0x11: fn_8001B120 calls fn_80019F80 alone; mode 7 still moves the camera), so SH_SETAT can change a setting
    // over the very same frame (setting_previews.cpp's pictures). Drawing advances some state too (the sea's texture
    // offset, texture animations): from then on every frame starts from the same heap.
    if (static const int s_freeze = EnvInt("SH_DBG_FREEZE", 0); s_freeze > 0) {
        static int s_n = 0;
        // SH_DBG_FREEZE_AT=<frames of the stage's clock>: starts counting there (the same frame in every launch).
        static const uint32_t s_at = uint32_t(EnvInt("SH_DBG_FREEZE_AT", 0));
        const uint8_t* t = PPC_HOST(g_base, 0x8042C2FBu);  // min, sec, frame
        s_n = Read32(0x802AD070u) != 0u && (s_n > 0 || uint32_t(t[0] * 3600 + t[1] * 60 + t[2]) >= s_at) ? s_n + 1 : 0;
        if (s_n >= s_freeze)
            Write32(kManager + 0x0Cu, 0x11u);
        // The game's data and the heap, without the main thread's stack.
        static constexpr uint32_t kParts[][2] = {{0x80290000u, 0x80306000u}, {0x80460000u, 0x81400000u}};
        static std::vector<uint8_t> s_part[2];
        for (int i = 0; i < 2 && s_n >= s_freeze + 4; ++i) {
            if (s_n == s_freeze + 4)
                s_part[i].assign(PPC_HOST(g_base, kParts[i][0]), PPC_HOST(g_base, kParts[i][1]));
            else
                std::memcpy(PPC_HOST(g_base, kParts[i][0]), s_part[i].data(), s_part[i].size());
        }
        if (s_n == s_freeze)
            Log("cheat: congelado en el fotograma %d, lider en %.0f %.0f %.0f", s_n, ReadF(Read32(0x802AD070u) + 0x708u),
                ReadF(Read32(0x802AD070u) + 0x70Cu), ReadF(Read32(0x802AD070u) + 0x710u));
    }
    // SH_DBG_HOLD=<s>: the same for the menus. From then on (SH_BURST clock) every frame starts from the same heap and
    // game data, so the menu runs and draws the same frame over and over.
    static const char* const s_hold = std::getenv("SH_DBG_HOLD");
    if (s_hold != nullptr && aurora_burst_elapsed() >= std::atof(s_hold)) {
        static constexpr uint32_t kSpans[][2] = {{0x80290000u, 0x80306000u}, {0x80460000u, 0x81400000u}};
        static std::vector<uint8_t> s_mem[2];
        for (int i = 0; i < 2; ++i) {
            if (s_mem[i].empty())
                s_mem[i].assign(PPC_HOST(g_base, kSpans[i][0]), PPC_HOST(g_base, kSpans[i][1]));
            else
                std::memcpy(PPC_HOST(g_base, kSpans[i][0]), s_mem[i].data(), s_mem[i].size());
        }
    }
    // SH_DBG_RAMDUMP=f1,f2,...: guest RAM -> ram_<f>.bin at those game frames into the stage (RE by diff),
    // plus a line per 30 frames with the leader's type / position / speed.
    static const char* s_dump = std::getenv("SH_DBG_RAMDUMP");
    if (s_dump != nullptr) {
        static uint32_t f = 0;
        const uint32_t pl = FreecamLeader();
        if (IsGuestRam(pl, 0x1000u)) {
            ++f;
            if (f % 30u == 0u)
                Log("ramdump: f %u lider %08X tipo %u pos %.0f %.0f %.0f vel %.1f %.1f %.1f", f, pl,
                    Read32(pl + 0x9B4u), ReadF(pl + 0x708u), ReadF(pl + 0x70Cu), ReadF(pl + 0x710u),
                    ReadF(pl + 0x7C0u), ReadF(pl + 0x7C4u), ReadF(pl + 0x7C8u));
            for (const char* p = s_dump; *p != '\0';) {
                if (uint32_t(std::atoi(p)) == f) {
                    char name[32];
                    std::snprintf(name, sizeof name, "ram_%u.bin", f);
                    if (FILE* o = std::fopen(name, "wb")) {
                        std::fwrite(PPC_HOST(g_base, 0x80000000u), 1, kGuestRamSize, o);
                        std::fclose(o);
                        Log("ramdump: %s lider %08X", name, pl);
                    }
                }
                const char* c = std::strchr(p, ',');
                if (c == nullptr)
                    break;
                p = c + 1;
            }
        }
    }
#endif
}
}  // namespace sh
