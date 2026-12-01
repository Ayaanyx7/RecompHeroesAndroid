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

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include "runtime.h"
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

bool DebugToolsStart() {
    int team = -1, stage = -1;
#ifdef _WIN32
    int argc = 0;
    wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    for (int i = 1; argv && i + 1 < argc; ++i) {
        if (_wcsicmp(argv[i], L"--team") == 0)
            team = _wtoi(argv[i + 1]);
        else if (_wcsicmp(argv[i], L"--stage") == 0)
            stage = _wtoi(argv[i + 1]);
        else if (_wcsicmp(argv[i], L"--lang") == 0)  // 0 en 1 de 2 fr 3 es 4 it, this run only
            g_settings.language = _wtoi(argv[i + 1]);
    }
    if (argv)
        LocalFree(argv);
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
    }
    if (team < 0)
        team = 0;
    if (stage < 0)
        stage = 2;
#endif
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
enum { VK_F3 = SDL_SCANCODE_F3, VK_F5 = SDL_SCANCODE_F5, VK_F6 = SDL_SCANCODE_F6, VK_F7 = SDL_SCANCODE_F7,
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

void BootIntoStage(PPCContext& ctx) {
    const uint32_t ms = Read32(kModeSwitchPtr);
    Call(ctx, kInitStageTeam, kManager);
    Call(ctx, kSetStageConnect, kManager, 0, uint32_t(g_stage));
    Call(ctx, kSetTeam, kManager, 0, uint32_t(g_team));
    // SH_DBG_TEAMKINDS="speed,fly,power": character ids (0 so 1 kn 2 ta 3 sh 4 om 5 ro 6 am 7 bi
    // 8 cr 9 es 10 ve 11 be) written over the team's row of the team table (0x8024E400, 16 bytes per
    // team: count, then speed / fly / power), read when the stage spawns the team (#91 experiment).
    if (const char* k = std::getenv("SH_DBG_TEAMKINDS"); k != nullptr && *k && g_team >= 0 && g_team < 4) {
        int id[3] = {-1, -1, -1};
        std::sscanf(k, "%d,%d,%d", &id[0], &id[1], &id[2]);
        for (int i = 0; i < 3; ++i)
            if (id[i] >= 0 && id[i] <= 11)
                Write32(0x8024E404u + uint32_t(g_team) * 16u + uint32_t(i) * 4u, uint32_t(id[i]));
        Log("dbg: team %d kinds -> %d %d %d", g_team, id[0], id[1], id[2]);
    }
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
    if (FILE* f = std::fopen(path->c_str(), "wb")) {
        const uint32_t hdr[6] = {0x52464853u, w, h, w * 4u, 0u, 0u};  // burst2png's SHFR format
        std::fwrite(hdr, 1, sizeof hdr, f);
        std::fwrite(rgba, 1, size_t(w) * h * 4u, f);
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

// Every frame (hook_GXCopyDisp). Boot: once the title/main menu runs, the stage and team picked at
// start are set up like the game's own debug stage select does (fn_800C7E34) and the menu exits
// into Action. F9 = pick another team / stage (any time). In a stage: F5 = stage clear, F6/F7 =
// previous/next hint line, F8 = same line again. F10 = hide the 2D, F3 = next save plays the
// emblem counter (any time).
// SH_DBG_HINTS=all cycles through every hint line (HintCycler); SH_DBG_CLEAR_FRAMES=<n> clears the
// stage n frames after it starts.
void DebugToolsFrame(PPCContext& ctx) {
    static const bool log = EnvInt("SH_DBG_LOG", 0) != 0;
    static bool booted = false;
    static int menuFrames = 0;
    const uint32_t state = Read32(kManager + 0x0Cu);
    const uint32_t ms = Read32(kModeSwitchPtr);
    const uint32_t mode = ms ? Read32(ms + 0x38u) : ~0u;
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
    if (!booted && g_stage > 0) {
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
