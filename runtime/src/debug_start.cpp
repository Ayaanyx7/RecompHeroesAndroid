// debugHeroes only: straight into any stage with any team. Without arguments a window asks for them (the last choice
// is kept in debugHeroes.ini); F9 opens it again at any time.
// Notas: docs/notas_codigo.md#debug_start
#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#endif
#include <SDL3/SDL_keyboard.h>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <iterator>
#include <string>
#include <vector>

#include "platform.h"
#include "ppc_recomp_shared.h"
#include "runtime.h"

namespace sh {
namespace {
// ACTION Action (decomp src/game/action.cpp).
constexpr uint32_t kManager = 0x8029C310u;          // +0xC action, +0x2C stage
constexpr uint32_t kSetTeam = 0x8001934Cu;          // (Action, player, team)
constexpr uint32_t kSetStageConnect = 0x8001936Cu;  // (Action, index, stage)
constexpr uint32_t kInitStageTeam = 0x8001938Cu;    // (Action): queue zeroed, teams = -1
constexpr uint32_t kSetPlayMode = 0x800191F8u;      // (Action, playMode 0 = 1P, gameRule)
constexpr uint32_t kSetModeSwitch = 0x8001F4E8u;    // (MODESWITCH*, index, value)
constexpr uint32_t kModeSwitchPtr = 0x8042C180u;    // MODESWITCH*: +0x38 mode (0 / 1 / 4 menus, 2 Action)
constexpr uint32_t kMenuHost = 0x80303EC8u;         // EasySelect: +4 = 5 makes the menu module exit
constexpr uint32_t kStageModules = 0x80240B10u;     // {s32 id, char* module}, ended by -1

int g_team = 0, g_stage = 0;  // stage 0: the normal game
// --stage 2,6,9 with SH_DBG_STAGE_SECS=<s>: one after another, that long each (memory and load times).
std::vector<int> g_tour;
double g_tour_secs = 0.0;

void Call(PPCContext& ctx, uint32_t fn, uint32_t a0, uint32_t a1 = 0, uint32_t a2 = 0) {
    const PPCContext saved = ctx;
    ctx.r[3] = a0;
    ctx.r[4] = a1;
    ctx.r[5] = a2;
    ctx.lr = 0;
    CallGuest(ctx, fn);
    ctx = saved;
}

bool StageExists(int stage) {
    if (stage == 1)  // the grey test level: its module was linked against an older main.dol and can't run
        return false;
    for (uint32_t e = kStageModules; IsGuestRam(e, 8u); e += 8u) {
        const int32_t id = int32_t(Read32(e));
        if (id == -1 || id == stage)
            return id == stage;
    }
    return false;
}

void Boot(PPCContext& ctx) {
    if (!StageExists(g_stage)) {
        Log("debug_start: no stage %d", g_stage);
        return;
    }
    const uint32_t ms = Read32(kModeSwitchPtr);
    // Bobsled Race (26-28) only has 2P starts: with one team the game looks for its start for ever.
    const bool bobsled = g_stage >= 26 && g_stage <= 28;
    Call(ctx, kInitStageTeam, kManager);
    Call(ctx, kSetStageConnect, kManager, 0, uint32_t(g_stage));
    Call(ctx, kSetTeam, kManager, 0, uint32_t(g_team));
    if (bobsled)
        Call(ctx, kSetTeam, kManager, 1, uint32_t((g_team + 1) % 4));
    Call(ctx, kSetPlayMode, kManager, bobsled ? 1 : 0, 0);
    Call(ctx, kSetModeSwitch, ms, 0x27, 0);  // not story
    Call(ctx, kSetModeSwitch, ms, 0x18, 0);  // not a demo
    Call(ctx, kSetModeSwitch, ms, 0x28, 0);  // normal rules
    Write32(kMenuHost + 4u, 5u);
    Log("debug_start: team %d stage %d", g_team, g_stage);
}

#ifdef _WIN32
struct StageEntry {
    int id;
    const wchar_t* name;
};
constexpr StageEntry kStages[] = {
    {0, L"Juego normal (título y partida guardada)"},
    {2, L"02 Seaside Hill"},         {3, L"03 Ocean Palace"},        {4, L"04 Grand Metropolis"},
    {5, L"05 Power Plant"},          {6, L"06 Casino Park"},         {7, L"07 BINGO Highway"},
    {8, L"08 Rail Canyon"},          {9, L"09 Bullet Station"},      {10, L"10 Frog Forest"},
    {11, L"11 Lost Jungle"},         {12, L"12 Hang Castle"},        {13, L"13 Mystic Mansion"},
    {14, L"14 Egg Fleet"},           {15, L"15 Final Fortress"},     {16, L"16 Jefe: Egg Hawk"},
    {17, L"17 Jefe: Team Battle 1"}, {18, L"18 Jefe: Robot Carnival"}, {19, L"19 Jefe: Egg Albatross"},
    {20, L"20 Jefe: Team Battle 2"}, {21, L"21 Jefe: Robot Storm"},  {22, L"22 Jefe: Egg Emperor"},
    {23, L"23 Jefe: Metal Madness"}, {24, L"24 Jefe: Metal Overlord"}, {26, L"26 Bobsled Race: Seaside (2J)"},
    {27, L"27 Bobsled Race: City (2J)"}, {28, L"28 Bobsled Race: Casino (2J)"}, {29, L"29 Special Stage 1"},
    {30, L"30 Special Stage 2"},     {31, L"31 Special Stage 3"},    {32, L"32 Special Stage 4"},
    {33, L"33 Special Stage 5"},     {34, L"34 Special Stage 6"},    {35, L"35 Special Stage 7"},
};
constexpr const wchar_t* kTeams[] = {L"Team Sonic", L"Team Dark", L"Team Rose", L"Team Chaotix"};

struct Picker {
    HWND team = nullptr, stage = nullptr;
    int team_sel = 0, stage_sel = 0;
    bool go = false;
};

LRESULT CALLBACK PickerProc(HWND w, UINT msg, WPARAM wp, LPARAM lp) {
    auto* st = reinterpret_cast<Picker*>(GetWindowLongPtrW(w, GWLP_USERDATA));
    if (msg == WM_COMMAND && st != nullptr) {
        if (LOWORD(wp) == IDOK || HIWORD(wp) == LBN_DBLCLK) {
            st->team_sel = int(SendMessageW(st->team, LB_GETCURSEL, 0, 0));
            st->stage_sel = int(SendMessageW(st->stage, LB_GETCURSEL, 0, 0));
            st->go = st->team_sel >= 0 && st->stage_sel >= 0;
            DestroyWindow(w);
        } else if (LOWORD(wp) == IDCANCEL) {
            DestroyWindow(w);
        }
        return 0;
    }
    return DefWindowProcW(w, msg, wp, lp);
}

// False: closed without choosing. No WM_QUIT: the loop ends with the window, the game's own is untouched.
bool Pick() {
    const std::wstring ini = (plat::ExeDir() / "debugHeroes.ini").wstring();
    const HINSTANCE inst = GetModuleHandleW(nullptr);
    WNDCLASSW wc{};
    wc.lpfnWndProc = PickerProc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
    wc.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(1));
    wc.lpszClassName = L"debugHeroesPicker";
    static const bool registered = RegisterClassW(&wc) != 0;
    (void)registered;
    constexpr int kW = 520, kH = 460;
    HWND w = CreateWindowExW(WS_EX_TOPMOST, wc.lpszClassName, L"debugHeroes: equipo y fase",
                             WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU, (GetSystemMetrics(SM_CXSCREEN) - kW) / 2,
                             (GetSystemMetrics(SM_CYSCREEN) - kH) / 2, kW, kH, nullptr, nullptr, inst, nullptr);
    if (w == nullptr)
        return false;
    Picker st;
    SetWindowLongPtrW(w, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(&st));
    const auto make = [&](const wchar_t* cls, const wchar_t* text, DWORD style, int x, int y, int cw, int ch, int id) {
        HWND c = CreateWindowExW(0, cls, text, WS_CHILD | WS_VISIBLE | style, x, y, cw, ch, w,
                                 reinterpret_cast<HMENU>(INT_PTR(id)), inst, nullptr);
        SendMessageW(c, WM_SETFONT, reinterpret_cast<WPARAM>(GetStockObject(DEFAULT_GUI_FONT)), TRUE);
        return c;
    };
    make(L"STATIC", L"Equipo", 0, 12, 10, 150, 18, 0);
    make(L"STATIC", L"Fase (cualquier equipo en cualquier fase)", 0, 180, 10, 300, 18, 0);
    constexpr DWORD kList = WS_BORDER | WS_VSCROLL | LBS_NOTIFY | WS_TABSTOP;
    st.team = make(L"LISTBOX", L"", kList, 12, 30, 155, 76, 100);
    st.stage = make(L"LISTBOX", L"", kList, 180, 30, 315, 330, 101);
    make(L"BUTTON", L"Jugar", BS_DEFPUSHBUTTON | WS_TABSTOP, 300, 375, 95, 30, IDOK);
    make(L"BUTTON", L"Salir", WS_TABSTOP, 400, 375, 95, 30, IDCANCEL);
    const int team = int(GetPrivateProfileIntW(L"debug", L"team", 0, ini.c_str()));
    const int stage = int(GetPrivateProfileIntW(L"debug", L"stage", 2, ini.c_str()));
    for (const wchar_t* t : kTeams)
        SendMessageW(st.team, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(t));
    SendMessageW(st.team, LB_SETCURSEL, team >= 0 && team < 4 ? team : 0, 0);
    int sel = 0;
    for (int i = 0; i < int(std::size(kStages)); ++i) {
        SendMessageW(st.stage, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(kStages[i].name));
        if (kStages[i].id == stage)
            sel = i;
    }
    SendMessageW(st.stage, LB_SETCURSEL, sel, 0);
    ShowWindow(w, SW_SHOW);
    SetForegroundWindow(w);
    SetFocus(st.stage);
    MSG m;
    while (IsWindow(w) && GetMessageW(&m, nullptr, 0, 0) > 0) {
        if (IsDialogMessageW(w, &m))
            continue;
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
    if (!st.go)
        return false;
    g_team = st.team_sel;
    g_stage = kStages[st.stage_sel].id;
    WritePrivateProfileStringW(L"debug", L"team", std::to_wstring(g_team).c_str(), ini.c_str());
    WritePrivateProfileStringW(L"debug", L"stage", std::to_wstring(g_stage).c_str(), ini.c_str());
    return true;
}
#else
bool Pick() { return false; }  // Linux: --team / --stage only
#endif

void SetStages(const char* list) {
    g_tour.clear();
    for (const char* p = list; *p != 0;) {
        char* end = nullptr;
        g_tour.push_back(int(std::strtol(p, &end, 10)));
        p = *end == ',' && end != p ? end + 1 : "";
    }
}

bool PickKeyPressed() {
    static bool down = false;
    int n = 0;
    const bool* keys = SDL_GetKeyboardState(&n);
    const bool now = keys != nullptr && SDL_SCANCODE_F9 < n && keys[SDL_SCANCODE_F9];
    const bool hit = now && !down;
    down = now;
    return hit;
}
}  // namespace

bool DebugStart() {
    int team = -1;
    if (const char* e = std::getenv("SH_DBG_TEAM"); e != nullptr && *e)
        team = std::atoi(e);
    if (const char* e = std::getenv("SH_DBG_STAGE"); e != nullptr && *e)
        SetStages(e);
    const std::vector<std::string>& args = plat::Args();
    for (size_t i = 1; i + 1 < args.size(); ++i) {
        if (args[i] == "--team")
            team = std::atoi(args[i + 1].c_str());
        else if (args[i] == "--stage")
            SetStages(args[i + 1].c_str());
    }
    if (!g_tour.empty() || team >= 0) {
        g_team = team >= 0 && team < 4 ? team : 0;
        g_stage = g_tour.empty() ? 2 : g_tour.front();
        if (!g_tour.empty())
            g_tour.erase(g_tour.begin());
        if (const char* e = std::getenv("SH_DBG_STAGE_SECS"); e != nullptr)
            g_tour_secs = std::atof(e);
        return true;
    }
#ifdef _WIN32
    // A hidden test must never open a window on the player's screen.
    for (const char* e : {"SH_WINDOW_RECT", "SH_BURST", "SH_PADKEYS", "SH_SKIP_INTRO"})
        if (std::getenv(e) != nullptr)
            return true;
    return Pick();
#else
    return true;
#endif
}

void DebugStartFrame(PPCContext& ctx) {
    static bool booted = false;
    static int menu_frames = 0;
    const uint32_t ms = Read32(kModeSwitchPtr);
    const uint32_t mode = IsGuestRam(ms, 0x40u) ? Read32(ms + 0x38u) : ~0u;
    const bool in_stage = mode == 2u && Read32(kManager + 0x0Cu) >= 2u;
    const auto go = [&] {
        booted = false;
        menu_frames = 0;
        if (in_stage)
            Write32(kManager + 0x0Cu, 8u);  // out of it, then in again from the menus
    };
    if (PickKeyPressed()) {
        if (Pick() && g_stage > 0)
            go();
        return;
    }
    using Clock = std::chrono::steady_clock;
    static Clock::time_point entered{};
    if (!booted || !in_stage)
        entered = Clock::now();
    else if (!g_tour.empty() && g_tour_secs > 0.0 &&
             std::chrono::duration<double>(Clock::now() - entered).count() >= g_tour_secs) {
        g_stage = g_tour.front();
        g_tour.erase(g_tour.begin());
        go();
        return;
    }
    if (booted || g_stage <= 0)
        return;
    const bool menus = (mode == 0u || mode == 1u || mode == 4u) && g_rel_sec[1][2] != 0u;  // advertiseD loaded
    menu_frames = menus ? menu_frames + 1 : 0;
    if (menu_frames >= 30) {
        booted = true;
        Boot(ctx);
    }
}
}  // namespace sh
