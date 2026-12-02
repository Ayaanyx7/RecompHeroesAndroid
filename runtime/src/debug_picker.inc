// debugHeroes.exe start window: pick a team and a stage, then the game boots straight into it.
// Included by debug_tools.cpp. The last choice is kept in debugHeroes.ini next to the executable.
#include <commctrl.h>

#include <cstdio>
#include <filesystem>
#include <iterator>
#include <string>

namespace sh {
namespace {
struct StageEntry {
    int id;
    const wchar_t* name;
};
// ACTIONSTAGE_NUMBER (decomp include/game/storyTable.h). 1 (grey test level) is left out: its
// stage00D.rel was linked against an older main.dol and cannot run.
// 0: no jump, the normal title / file select (a loaded save: autosave and the emblem counter, F3).
constexpr StageEntry kStages[] = {
    {0, L"Juego normal (título y partida guardada)"},
    {2, L"02 Seaside Hill"},        {3, L"03 Ocean Palace"},       {4, L"04 Grand Metropolis"},
    {5, L"05 Power Plant"},         {6, L"06 Casino Park"},        {7, L"07 BINGO Highway"},
    {8, L"08 Rail Canyon"},         {9, L"09 Bullet Station"},     {10, L"10 Frog Forest"},
    {11, L"11 Lost Jungle"},        {12, L"12 Hang Castle"},       {13, L"13 Mystic Mansion"},
    {14, L"14 Egg Fleet"},          {15, L"15 Final Fortress"},    {16, L"16 Jefe: Egg Hawk"},
    {17, L"17 Jefe: Team Battle 1"}, {18, L"18 Jefe: Robot Carnival"}, {19, L"19 Jefe: Egg Albatross"},
    {20, L"20 Jefe: Team Battle 2"}, {21, L"21 Jefe: Robot Storm"},  {22, L"22 Jefe: Egg Emperor"},
    {23, L"23 Jefe: Metal Madness"}, {24, L"24 Jefe: Metal Overlord"}, {26, L"26 Bonus 1"},
    {27, L"27 Bonus 2"},            {28, L"28 Bonus 3"},           {29, L"29 Special Stage 1"},
    {30, L"30 Special Stage 2"},    {31, L"31 Special Stage 3"},   {32, L"32 Special Stage 4"},
    {33, L"33 Special Stage 5"},    {34, L"34 Special Stage 6"},   {35, L"35 Special Stage 7"},
};
constexpr const wchar_t* kTeams[] = {L"Team Sonic", L"Team Dark", L"Team Rose", L"Team Chaotix"};
// Members by slot (custom team, #91): Default (the team's own), then the 4 characters of that type.
struct KindEntry {
    int id;
    const wchar_t* name;
};
constexpr const wchar_t* kSlotNames[3] = {L"Speed", L"Fly", L"Power"};
constexpr const wchar_t* kSlotKeys[3] = {L"speed", L"fly", L"power"};
constexpr KindEntry kSlotKinds[3][5] = {
    {{-1, L"Default"}, {0, L"Sonic"}, {3, L"Shadow"}, {6, L"Amy"}, {9, L"Espio"}},
    {{-1, L"Default"}, {2, L"Tails"}, {5, L"Rouge"}, {8, L"Cream"}, {11, L"Charmy"}},
    {{-1, L"Default"}, {1, L"Knuckles"}, {4, L"Omega"}, {7, L"Big"}, {10, L"Vector"}},
};

struct PickerState {
    HWND team = nullptr, stage = nullptr, kind[3] = {};
    int teamSel = 0, stageSel = 0, kindSel[3] = {};
    bool go = false;
};

std::filesystem::path PickerIni() {
    wchar_t buf[MAX_PATH];
    GetModuleFileNameW(nullptr, buf, MAX_PATH);
    return std::filesystem::path(buf).parent_path() / L"debugHeroes.ini";
}

LRESULT CALLBACK PickerProc(HWND w, UINT msg, WPARAM wp, LPARAM lp) {
    auto* st = reinterpret_cast<PickerState*>(GetWindowLongPtrW(w, GWLP_USERDATA));
    switch (msg) {
        case WM_COMMAND:
            if (LOWORD(wp) == IDOK || (HIWORD(wp) == LBN_DBLCLK && LOWORD(wp) == 101)) {
                st->teamSel = int(SendMessageW(st->team, LB_GETCURSEL, 0, 0));
                st->stageSel = int(SendMessageW(st->stage, LB_GETCURSEL, 0, 0));
                for (int i = 0; i < 3; ++i)
                    st->kindSel[i] = int(SendMessageW(st->kind[i], CB_GETCURSEL, 0, 0));
                st->go = st->teamSel >= 0 && st->stageSel >= 0;
                DestroyWindow(w);
            } else if (LOWORD(wp) == IDCANCEL) {
                DestroyWindow(w);
            }
            return 0;
        case WM_CLOSE:
            DestroyWindow(w);
            return 0;
    }
    return DefWindowProcW(w, msg, wp, lp);
}
}  // namespace

// Returns false when the window was closed without choosing (the game then does not start).
bool DebugPicker(int* team, int* stage) {
    const std::filesystem::path ini = PickerIni();
    *team = GetPrivateProfileIntW(L"debug", L"team", 0, ini.c_str());
    *stage = GetPrivateProfileIntW(L"debug", L"stage", 2, ini.c_str());
    int kinds[3];
    for (int i = 0; i < 3; ++i)
        kinds[i] = int(GetPrivateProfileIntW(L"debug", kSlotKeys[i], -1, ini.c_str()));

    INITCOMMONCONTROLSEX icc{sizeof(icc), ICC_STANDARD_CLASSES};
    InitCommonControlsEx(&icc);
    HINSTANCE inst = GetModuleHandleW(nullptr);
    WNDCLASSW wc{};
    wc.lpfnWndProc = PickerProc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
    wc.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(1));
    wc.lpszClassName = L"debugHeroesPicker";
    static bool registered = false;
    if (!registered)
        registered = RegisterClassW(&wc) != 0;

    const int W = 520, H = 460;
    // Topmost: F9 opens it over the running game. No WM_QUIT: the loop below ends with the window,
    // so the game's own message loop on this thread is untouched.
    HWND w = CreateWindowExW(WS_EX_TOPMOST, wc.lpszClassName, L"debugHeroes - equipo y mapa",
                             WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU, (GetSystemMetrics(SM_CXSCREEN) - W) / 2,
                             (GetSystemMetrics(SM_CYSCREEN) - H) / 2, W, H, nullptr, nullptr, inst, nullptr);
    PickerState st;
    SetWindowLongPtrW(w, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(&st));
    HFONT font = static_cast<HFONT>(GetStockObject(DEFAULT_GUI_FONT));
    auto make = [&](const wchar_t* cls, const wchar_t* text, DWORD style, int x, int y, int cw, int ch, int id) {
        HWND c = CreateWindowExW(cls == std::wstring(L"LISTBOX") ? WS_EX_CLIENTEDGE : 0, cls, text,
                                 WS_CHILD | WS_VISIBLE | style, x, y, cw, ch, w,
                                 reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), inst, nullptr);
        SendMessageW(c, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
        return c;
    };
    make(L"STATIC", L"Equipo", 0, 12, 10, 150, 18, 0);
    make(L"STATIC", L"Mapa (cualquier equipo en cualquier mapa)", 0, 180, 10, 300, 18, 0);
    st.team = make(L"LISTBOX", L"", WS_VSCROLL | LBS_NOTIFY | WS_TABSTOP, 12, 30, 155, 76, 100);
    make(L"STATIC", L"Miembros (solo en la fase)", 0, 12, 118, 160, 18, 0);
    for (int i = 0; i < 3; ++i) {
        make(L"STATIC", kSlotNames[i], 0, 12, 144 + i * 50, 155, 18, 0);
        st.kind[i] = make(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, 12, 162 + i * 50, 155, 200,
                          110 + i);
        int ksel = 0;
        for (int k = 0; k < 5; ++k) {
            SendMessageW(st.kind[i], CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(kSlotKinds[i][k].name));
            if (kSlotKinds[i][k].id == kinds[i])
                ksel = k;
        }
        SendMessageW(st.kind[i], CB_SETCURSEL, ksel, 0);
    }
    st.stage = make(L"LISTBOX", L"", WS_VSCROLL | LBS_NOTIFY | WS_TABSTOP, 180, 30, 315, 330, 101);
    make(L"BUTTON", L"Jugar", BS_DEFPUSHBUTTON | WS_TABSTOP, 300, 375, 95, 30, IDOK);
    make(L"BUTTON", L"Salir", WS_TABSTOP, 400, 375, 95, 30, IDCANCEL);
    for (const wchar_t* t : kTeams)
        SendMessageW(st.team, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(t));
    SendMessageW(st.team, LB_SETCURSEL, (*team >= 0 && *team < 4) ? *team : 0, 0);
    int sel = 0;
    for (int i = 0; i < int(std::size(kStages)); ++i) {
        SendMessageW(st.stage, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(kStages[i].name));
        if (kStages[i].id == *stage)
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
    *team = st.teamSel;
    *stage = kStages[st.stageSel].id;
    for (int i = 0; i < 3; ++i) {
        g_dbg_kinds[i] = st.kindSel[i] >= 0 && st.kindSel[i] < 5 ? kSlotKinds[i][st.kindSel[i]].id : -1;
        WritePrivateProfileStringW(L"debug", kSlotKeys[i], std::to_wstring(g_dbg_kinds[i]).c_str(), ini.c_str());
    }
    WritePrivateProfileStringW(L"debug", L"team", std::to_wstring(*team).c_str(), ini.c_str());
    WritePrivateProfileStringW(L"debug", L"stage", std::to_wstring(*stage).c_str(), ini.c_str());
    return true;
}
}  // namespace sh
