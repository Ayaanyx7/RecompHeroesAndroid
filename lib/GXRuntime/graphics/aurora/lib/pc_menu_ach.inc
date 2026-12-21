// ---- Achievements screen (EXTRA > Achievements): the RetroAchievements set, casual only ----
// Drawn in the menu's frame (backdrop, band, title, Back prompt) like the Co-op menu; data from the
// runtime (retroachievements.cpp) through AuroraAchApi. Signed out: a sign-in form typed on the
// keyboard (drawn here on the foreground list, text taken from ImGui's character queue); signed in:
// the list (badge, title, description, points, progress), the selected one's full text below it.
std::atomic<const AuroraAchApi*> g_achApi{nullptr};
std::atomic<bool> g_achRequest{false};
std::atomic<bool> g_achLiveReq{false};  // that request over the running game (it could not pause)
// Hold D-pad up on an unlock's popup (runtime retroachievements.cpp): the popup up (its id, 0 none),
// the hold (0..1) and whether it can open the screen now (the hint shown), the one to open there.
std::atomic<uint32_t> g_achPopupShown{0};
std::atomic<float> g_achHoldP{0.f};
std::atomic<bool> g_achHoldOk{false};
std::atomic<uint32_t> g_achDetailReq{0};
bool g_achMode = false;
int g_achSel = 0;
// Filter (0 all, 1 unlocked, 2 locked) and order (0 the set's; 1 / 2 rarity, rarest / commonest
// first; 3 / 4 points, most / fewest first): g_achOrder = the list's indices shown, rebuilt when the
// list, the filter or the order changes.
int g_achFilter = 0;
// Order: rarity [0] and points [1], each on its own (0 off, 1 its first way: rarest / most points
// first, 2 the other way) and both at once; the one pressed last leads, the other breaks its ties.
int g_achSortDir[2] = {0, 0}, g_achSortMain = 0;
// Detail view of one achievement (A or a click on the selected row): its card (badge, title,
// points) flies from the row to the top, the list fades; A again shows the unlock photo full screen.
int g_achDetail = -1;            // index in the set, -1 none
int g_achAvOpen = 0;             // openings of the screen (the account picture is looked up on each)
double g_achDetailT = -10.0;     // opened (or closing) at
bool g_achDetailOut = false;     // closing
int g_achDetailRow = 0;          // its row in the list: the flight starts and ends where that row is now
bool g_achDesc = false;          // the selected one's description box over the list's last 2 rows
bool g_achHd = false;            // Fuente HD on (set each frame by the menu)
int g_achHudFilter = 1;          // HUD filter (0 original, 1 bilinear, 2 scale2x)
// The description box's title in the game's lettering (ArchangelFont with Fuente HD); defined with the popup's.
float ach_desc_title(ImDrawList* dl, ImVec2 at, float tx, const std::string& title, float maxW, float al);
float g_achListY0 = 372.f;       // the list's top (layout), as last drawn
bool g_achFull = false, g_achFullOut = false;
double g_achFullT = -10.0;
std::vector<int> g_achOrder;
uint64_t g_achOrderKey = ~0ull;
float g_achScroll = 0.f, g_achScrollT = 0.f, g_achSelY = 0.f;
std::string g_achUser, g_achPass;
int g_achField = 0;           // sign-in form: 0 user, 1 password
bool g_achTextOn = false;     // SDL text input started for the form
double g_achLogoutT = -10.0;  // sign out armed (pressed again within 3 s)
// Sign-in form, right column: its page (0 RetroAchievements and where to read more, 1 the GameCube
// game's page this port shares, 2 casual mode), the last turn (-1 back, 1 on: the page slides in
// from that side) and when.
constexpr int kAchPages = 3;
int g_achPage = 0;
int g_achPageDir = 0;
double g_achPageT = -10.0;

enum : int32_t { kAchSignedOut = 0, kAchLoggingIn, kAchLoading, kAchReady, kAchError, kAchUnknown, kAchOff };
constexpr float kAchPitch = 108.f;  // list row height (layout px)
constexpr int kAchRows = 5;         // rows on screen

// Unlock screenshots: the next game frame (EFB readback, no menu or toast on it) goes to the runtime,
// which writes the JPEG and the thumbnail on a worker thread. Every frame, menu open or not.
std::mutex g_achShotMutex;
std::vector<uint32_t> g_achShotQueue;  // ids from aurora_ach_request_shot (any thread)
double g_achShotT = 0.0;
void ach_shot_pump(double now) {
  if (g_achShotId == 0) {
    if (g_cap == Cap::Arm || g_cap == Cap::Wait)
      return;  // the menu's backdrop is using the readback
    {
      std::lock_guard lk{g_achShotMutex};
      if (g_achShotQueue.empty())
        return;
      g_achShotId = g_achShotQueue.front();
      g_achShotQueue.erase(g_achShotQueue.begin());
    }
    g_achShotT = now;
    aurora_request_framebuffer_readback();
    return;
  }
  const uint8_t* px = nullptr;
  uint32_t w = 0, h = 0;
  if (aurora_take_framebuffer_readback(&px, &w, &h) && px != nullptr && w >= 16 && h >= 16) {
    if (const AuroraAchApi* api = g_achApi.load(); api != nullptr && api->shot != nullptr) {
      std::vector<uint8_t> src(px, px + size_t(w) * h * 4);
      std::thread([api, src = std::move(src), w, h, id = g_achShotId] { api->shot(src.data(), w, h, id); }).detach();
    }
    g_achShotId = 0;
  } else {
    aurora_pump_framebuffer_readback();
    if (now - g_achShotT > 2.0)
      g_achShotId = 0;  // no readback on this surface format: no photo
  }
}

AuroraAchStatus ach_status() {
  AuroraAchStatus st{};
  if (const AuroraAchApi* a = g_achApi.load(); a != nullptr && a->status != nullptr)
    a->status(&st);
  return st;
}

void ach_wipe() {
  std::fill(g_achPass.begin(), g_achPass.end(), '\0');
  g_achPass.clear();
}

void ach_text_input(bool on) {
  if (on == g_achTextOn)
    return;
  g_achTextOn = on;
  if (SDL_Window* w = SDL_GetKeyboardFocus(); w != nullptr) {
    if (on)
      SDL_StartTextInput(w);
    else
      SDL_StopTextInput(w);
  }
}

// The shown indices for the current list, filter and order.
const std::vector<int>& ach_order(const AuroraAchStatus& st) {
  const uint64_t key = (uint64_t(st.serial) << 8) | (uint64_t(st.count & 0xFFFF) << 40) |
                       uint64_t(g_achFilter * 32 + g_achSortMain * 9 + g_achSortDir[0] * 3 + g_achSortDir[1]);
  if (key == g_achOrderKey)
    return g_achOrder;
  g_achOrderKey = key;
  g_achOrder.clear();
  const AuroraAchApi* api = g_achApi.load();
  if (api == nullptr || api->item == nullptr)
    return g_achOrder;
  struct E {
    int i;
    float rarity;
    uint32_t points;
  };
  std::vector<E> e;
  for (int i = 0; i < st.count; ++i) {
    AuroraAchItem it{};
    if (!api->item(i, &it))
      continue;
    if ((g_achFilter == 1 && it.unlocked == 0) || (g_achFilter == 2 && it.unlocked != 0))
      continue;
    e.push_back({i, it.rarity < 0.f ? 101.f : it.rarity, it.points});
  }
  if (g_achSortDir[0] != 0 || g_achSortDir[1] != 0) {
    const int keys[2] = {g_achSortMain, 1 - g_achSortMain};
    std::stable_sort(e.begin(), e.end(), [&keys](const E& x, const E& y) {
      for (const int k : keys) {
        const int d = g_achSortDir[k];
        if (d == 0)
          continue;
        if (k == 0 && x.rarity != y.rarity)
          return d == 1 ? x.rarity < y.rarity : x.rarity > y.rarity;
        if (k == 1 && x.points != y.points)
          return d == 1 ? x.points > y.points : x.points < y.points;
      }
      return false;
    });
  }
  for (const E& x : e)
    g_achOrder.push_back(x.i);
  return g_achOrder;
}


float ease_in_out(float t) {  // cubic, soft at both ends
  t = clamp01(t);
  return t < 0.5f ? 4.f * t * t * t : 1.f - std::pow(-2.f * t + 2.f, 3.f) * 0.5f;
}
// 0 list .. 1 detail, with the open / close animation (0.5 s).
float ach_detail_f(double now) {
  if (g_achDetail < 0)
    return 0.f;
  const float t = static_cast<float>(now - g_achDetailT) / 0.5f;
  if (g_achDetailOut) {
    if (t >= 1.f) {
      g_achDetail = -1;
      g_achDetailOut = false;
      return 0.f;
    }
    return ease_in_out(1.f - t);
  }
  return ease_in_out(t);
}
float ach_full_f(double now) {
  if (!g_achFull)
    return 0.f;
  const float t = static_cast<float>(now - g_achFullT) / 0.35f;
  if (g_achFullOut) {
    if (t >= 1.f) {
      g_achFull = g_achFullOut = false;
      return 0.f;
    }
    return ease_in_out(1.f - t);
  }
  return ease_in_out(t);
}
// instant: already open (from an unlock's popup: the screen opens on it, no flight from its row).
void ach_open_detail(int index, int row, double now, bool instant = false) {
  g_achDetail = index;
  g_achDetailT = instant ? now - 0.5 : now;
  g_achDetailOut = false;
  g_achDetailRow = row;
  snd(2);
}
void ach_close_detail(double now) {
  const float f = ach_detail_f(now);  // reverse from where it is
  g_achDetailT = now - 0.5 * (1.0 - f);
  g_achDetailOut = true;
  snd(4);
}
bool ach_detail_has_shot() {
  const AuroraAchApi* api = g_achApi.load();
  AuroraAchItem it{};
  return g_achDetail >= 0 && api != nullptr && api->item != nullptr && api->item(g_achDetail, &it) && it.has_shot != 0;
}
void ach_set_sort(int box) {  // box 0 rarity, 1 points: first press its first way, then flips; it leads
  g_achSortDir[box] = g_achSortDir[box] == 1 ? 2 : 1;  // the other box keeps its own
  g_achSortMain = box;
  g_achSel = 0;
  g_achScroll = g_achScrollT = g_achSelY = 0.f;
  snd(1);
}

// The screen in the open menu's place (PC Settings > Logros > Ver logros: Back returns there).
bool g_achFromSettings = false;
void ach_enter() {
  g_achMode = true;
  g_achSel = 0;
  g_achDetail = -1;
  g_achDetailOut = g_achFull = g_achFullOut = false;
  g_achDesc = false;
  g_achScroll = g_achScrollT = g_achSelY = 0.f;
  g_achField = g_achUser.empty() ? 0 : 1;
  g_achLogoutT = -10.0;
  g_achPage = g_achPageDir = 0;
  g_achPageT = -10.0;
  ++g_achAvOpen;  // the account picture is looked up again on every opening
}

void ach_begin(const AuroraRecompMenu* mp) {
  ach_enter();
  g_achFromSettings = false;
  g_catTarget = 0;
  g_row = 0;
  g_confirmArmed = false;
  open_menu(mp);  // no sound: the game played its decide on the EXTRA card
}

void ach_end() {
  g_achMode = false;
  g_achFromSettings = false;
  g_achDetailReq = 0;
  ach_wipe();
  ach_text_input(false);
}

void ach_submit() {
  const AuroraAchApi* a = g_achApi.load();
  if (a == nullptr || a->login == nullptr || g_achUser.empty() || g_achPass.empty())
    return;
  a->login(g_achUser.c_str(), g_achPass.c_str());
  ach_wipe();
  snd(2);
}

// Turns the sign-in form's right column by d pages (round, as the PC Settings sections), or to
// page `to` when given.
void ach_page(int d, double now, int to = -1) {
  const int next = to >= 0 ? to : (g_achPage + d + kAchPages) % kAchPages;
  if (next == g_achPage)
    return;
  g_achPageDir = to >= 0 ? (to > g_achPage ? 1 : -1) : d;
  g_achPage = next;
  g_achPageT = now;
  snd(1);
}

void ach_utf8(std::string& s, unsigned c) {
  if (c < 0x80) {
    s.push_back(static_cast<char>(c));
  } else if (c < 0x800) {
    s.push_back(static_cast<char>(0xC0 | (c >> 6)));
    s.push_back(static_cast<char>(0x80 | (c & 0x3F)));
  } else if (c < 0x10000) {
    s.push_back(static_cast<char>(0xE0 | (c >> 12)));
    s.push_back(static_cast<char>(0x80 | ((c >> 6) & 0x3F)));
    s.push_back(static_cast<char>(0x80 | (c & 0x3F)));
  }
}
void ach_pop_utf8(std::string& s) {
  while (!s.empty() && (static_cast<unsigned char>(s.back()) & 0xC0) == 0x80)
    s.pop_back();
  if (!s.empty())
    s.pop_back();
}

// Keys of the open screen. Back closes it (Backspace only outside the form: there it erases).
void ach_input(const AuroraRecompMenu* mp, double now, const std::function<void()>& start_close) {
  (void)mp;
  const AuroraAchStatus st = ach_status();
  ImGuiIO& io = ImGui::GetIO();
  const bool form = st.state == kAchSignedOut;
  ach_text_input(form);
  // Full-screen photo, then the detail view: A / Back step back one level.
  const bool backKey = pressed({ImGuiKey_Escape, pad_back_key(), ImGuiKey_GamepadBack, ImGuiKey_Backspace}, false);
  const bool aKey = pressed({ImGuiKey_GamepadFaceDown, ImGuiKey_Enter, ImGuiKey_KeypadEnter, ImGuiKey_Space}, false);
  if (g_achFull) {
    if (!g_achFullOut && (backKey || aKey)) {
      g_achFullOut = true;
      g_achFullT = now - 0.35 * (1.0 - ach_full_f(now));
      snd(4);
    }
    return;
  }
  if (g_achDetail >= 0) {
    if (!g_achDetailOut) {
      if (backKey)
        ach_close_detail(now);
      else if (aKey && ach_detail_has_shot()) {
        g_achFull = true;
        g_achFullOut = false;
        g_achFullT = now;
        snd(2);
      }
    }
    return;
  }
  if (g_achDesc && !form && pressed({ImGuiKey_Escape, pad_back_key(), ImGuiKey_GamepadBack, ImGuiKey_Backspace}, false)) {
    g_achDesc = false;  // Back closes the description box first
    snd(4);
    return;
  }
  if (pressed({ImGuiKey_Escape, pad_back_key(), ImGuiKey_GamepadBack, ImGuiKey_F1},
              false) ||
      (!form && pressed({ImGuiKey_Backspace}, false))) {
    if (g_achFromSettings) {  // back to PC Settings, on its Ver logros row
      ach_end();
      snd(4);
    } else {
      start_close();  // finish_close ends the screen (it stays drawn while the menu fades)
    }
    return;
  }
  if (form) {
    // The right column's pages: LB / RB, or Left / Right on the keyboard (Q and E are typed into the
    // fields, which have no caret to move).
    if (pressed({menu_l1(), ImGuiKey_LeftArrow}, false))
      ach_page(-1, now);
    if (pressed({menu_r1(), ImGuiKey_RightArrow}, false))
      ach_page(1, now);
    std::string& f = g_achField == 0 ? g_achUser : g_achPass;
    const bool ctrl = io.KeyCtrl;
    for (const ImWchar c : io.InputQueueCharacters)
      if (c >= 32 && c != 127 && f.size() < 120 && !ctrl)
        ach_utf8(f, c);
    if (pressed({ImGuiKey_Backspace}))
      ach_pop_utf8(f);
    if (ctrl && pressed({ImGuiKey_V}, false))
      if (char* clip = SDL_GetClipboardText(); clip != nullptr) {
        for (const char* p = clip; *p != 0 && f.size() < 120; ++p)
          if (static_cast<unsigned char>(*p) >= 32)
            f.push_back(*p);
        SDL_free(clip);
      }
    if (pressed({ImGuiKey_Tab, ImGuiKey_DownArrow, ImGuiKey_UpArrow}, false)) {
      g_achField ^= 1;
      snd(1);
    }
    if (pressed({ImGuiKey_Enter, ImGuiKey_KeypadEnter}, false)) {
      if (g_achField == 0 && !g_achUser.empty()) {
        g_achField = 1;
        snd(1);
      } else {
        ach_submit();
      }
    }
    return;
  }
  if (st.state != kAchReady || st.count <= 0)
    return;
  // Filter: [FACE2]; order: [SHL] rarity, [SHR] points (menu buttons, pc_menu_rich.inc: what the bar
  // shows is what is read). Back at the top.
  if (menu_pressed("FACE2")) {
    g_achFilter = (g_achFilter + 1) % 3;
    g_achSel = 0;
    g_achScroll = g_achScrollT = g_achSelY = 0.f;
    snd(1);
  }
  if (menu_pressed("SHL"))
    ach_set_sort(0);
  if (menu_pressed("SHR"))
    ach_set_sort(1);
  // Opened from an unlock's popup: the screen opens on that achievement's detail, already open (its
  // row under it, all shown, for the way back to the list), once the list has been laid out (its rows'
  // places known: where the detail goes back to).
  if (const uint32_t want = g_achDetailReq.load(); want != 0 && g_achFilter != 0) {
    g_achFilter = 0;
    g_achSel = 0;
    g_achScroll = g_achScrollT = g_achSelY = 0.f;
    return;
  }
  const std::vector<int>& order = ach_order(st);
  const int n = static_cast<int>(order.size()), before = g_achSel;
  if (n <= 0)
    return;
  if (const uint32_t want = g_achDetailReq.load(); want != 0) {
    g_achDetailReq = 0;
    const AuroraAchApi* api = g_achApi.load();
    AuroraAchItem it{};
    for (int i = 0; api != nullptr && api->item != nullptr && i < n; ++i)
      if (api->item(order[static_cast<size_t>(i)], &it) && it.id == want) {
        g_achSel = i;
        g_achScroll = g_achScrollT = std::clamp(static_cast<float>(i) - 1.f, 0.f, static_cast<float>(std::max(0, n - kAchRows)));
        g_achSelY = static_cast<float>(i);
        ach_open_detail(order[static_cast<size_t>(i)], i, now, true);
        return;
      }
  }
  if (aKey && g_achSel >= 0 && g_achSel < n) {
    ach_open_detail(order[static_cast<size_t>(g_achSel)], g_achSel, now);
    return;
  }
  if (pressed({ImGuiKey_GamepadDpadUp, ImGuiKey_GamepadLStickUp, ImGuiKey_UpArrow, ImGuiKey_W}))
    g_achSel = (g_achSel + n - 1) % n;
  if (pressed({ImGuiKey_GamepadDpadDown, ImGuiKey_GamepadLStickDown, ImGuiKey_DownArrow, ImGuiKey_S}))
    g_achSel = (g_achSel + 1) % n;
  if (pressed({ImGuiKey_PageUp}))
    g_achSel = std::max(0, g_achSel - kAchRows);
  if (pressed({ImGuiKey_PageDown}))
    g_achSel = std::min(n - 1, g_achSel + kAchRows);
  if (pressed({ImGuiKey_Home}, false))
    g_achSel = 0;
  if (pressed({ImGuiKey_End}, false))
    g_achSel = n - 1;
  if (io.MouseWheel != 0.f)
    g_achSel = std::clamp(g_achSel - static_cast<int>(io.MouseWheel), 0, n - 1);
  g_achSel = std::clamp(g_achSel, 0, n - 1);
  if (g_achSel != before)
    snd(1);
  // The selected one's description under the list: north (Y / triangle, I).
  if (menu_pressed("NORTH")) {
    g_achDesc = !g_achDesc;
    snd(g_achDesc ? 2 : 4);
  }
  // Sign out: START (any pad) or Supr, twice within 3 s.
  if (menu_pressed("LOGOUT")) {
    if (now - g_achLogoutT < 3.0) {
      if (const AuroraAchApi* a = g_achApi.load(); a != nullptr && a->logout != nullptr)
        a->logout();
      g_achLogoutT = -10.0;
      g_achField = 0;
      snd(4);
    } else {
      g_achLogoutT = now;
      snd(1);
    }
  }
}

// s, cut with "..." to at most maxw pixels at scale k.
std::string ach_fit(const char* s, float k, float maxw) {
  std::string t(s);
  if (text_w(t.c_str(), k) <= maxw)
    return t;
  while (!t.empty() && text_w((t + "...").c_str(), k) > maxw)
    ach_pop_utf8(t);
  while (!t.empty() && t.back() == ' ')
    t.pop_back();
  return t + "...";
}

// Keeps the first maxL of wrapped lines, the last one holding the rest of the text cut with "..."
// to maxw (screen px).
void ach_clip_lines(std::vector<std::string>& lines, size_t maxL, float k, float maxw) {
  if (maxL == 0 || lines.size() <= maxL)
    return;
  std::string rest = lines[maxL - 1];
  for (size_t j = maxL; j < lines.size(); ++j)
    rest += " " + lines[j];
  lines.resize(maxL);
  lines.back() = ach_fit(rest.c_str(), k, maxw);
}

// Busy / error message in the middle of the body.
void ach_message(ImDrawList* dl, const Layout& L, float a, double now, const char* line1, const char* line2, bool dots) {
  auto P = [&](float x, float y) { return ImVec2(L.o.x + x * L.s, L.o.y + y * L.s); };
  const float s = L.s, k = 1.7f * s, k2 = 1.25f * s;
  std::string t = line1;
  if (dots)
    t.append(static_cast<size_t>(static_cast<int>(now * 3.0) % 4), '.');
  const float cx = P(L.bw * 0.5f, 0).x;
  text(dl, ImVec2(cx - text_w(line1, k) * 0.5f, P(0, 560.f).y - mid_off(k)), k, rgba(255, 255, 255, a), t.c_str());
  if (line2 != nullptr && *line2 != 0) {
    const std::vector<std::string> lines = wrap(line2, k2, (L.bw - 400.f) * s);
    float y = P(0, 620.f).y;
    for (const std::string& l : lines) {
      text(dl, ImVec2(cx - text_w(l.c_str(), k2) * 0.5f, y), k2, rgba(255, 190, 170, a), l.c_str());
      y += line_h(k2);
    }
  }
}

// ---- Kimberley words (numbers, PUNTOS / POINTS): glyphs of menu/ach_font.png, tinted ----
#include "pc_menu_ach_font.inc"

const AchGlyph* kim_glyph(char c) {
  if (c >= 'a' && c <= 'z')
    c = static_cast<char>(c - 'a' + 'A');
  for (const AchGlyph& g : kAchGlyphs)
    if (g.c == c)
      return &g;
  return nullptr;
}

// Width of s with glyph cells h pixels tall.
float kim_w(const char* s, float h) {
  const float sc = h / kAchFontH;
  float w = 0.f;
  for (const char* c = s; *c != 0; ++c)
    if (const AchGlyph* g = kim_glyph(*c))
      w += (g->adv + 4.f) * sc;
  return w;
}

// s with its cells' top-left at p, h pixels tall (the caps are ~half of it, centred).
void kim_text(ImDrawList* dl, ImVec2 p, float h, ImU32 col, const char* s) {
  const Tex& t = image("ach_font");
  if (t.state != 2)
    return;
  const float sc = h / kAchFontH;
  float x = p.x;
  for (const char* c = s; *c != 0; ++c) {
    const AchGlyph* g = kim_glyph(*c);
    if (g == nullptr)
      continue;
    const float x0 = x - (kAchFontPad - g->l) * sc;
    dl->AddImage(t.id, ImVec2(x0, p.y), ImVec2(x0 + g->w * sc, p.y + h), ImVec2(g->x / kAchFontW, 0.f),
                 ImVec2((g->x + g->w) / kAchFontW, 1.f), col);
    x += (g->adv + 4.f) * sc;
  }
}

// ---- Sign-in screen: RetroAchievements logo and form on the left, what RA is on the right ----
// The right column runs in Kimberley (menu/kim_text.png, pre-rendered), the form in the
// menu's Nunito. Text marks: {ra} = "RetroAchievements" in its two colours, [N|...] = link N (opens
// the browser, external-link icon after it), *...* = accent.
#include "pc_menu_kim_text.inc"

// Next code point of UTF-8 s (moves s past it).
unsigned ach_cp(const char*& s) {
  const auto* p = reinterpret_cast<const unsigned char*>(s);
  unsigned c = *p++;
  const int extra = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
  c &= extra == 3 ? 0x07u : extra == 2 ? 0x0Fu : extra == 1 ? 0x1Fu : 0x7Fu;
  for (int i = 0; i < extra && (*p & 0xC0) == 0x80; ++i)
    c = (c << 6) | (*p++ & 0x3Fu);
  s = reinterpret_cast<const char*>(p);
  return c;
}

const KimGlyph* kimt_glyph(unsigned cp) {
  const KimGlyph* e = std::end(kKimGlyphs);
  const KimGlyph* g = std::lower_bound(std::begin(kKimGlyphs), e, cp, [](const KimGlyph& x, unsigned c) { return x.cp < c; });
  return g != e && g->cp == cp ? g : nullptr;
}

float kimt_kern(unsigned a, unsigned b) {
  const KimKern* e = std::end(kKimKern);
  const KimKern* k = std::lower_bound(std::begin(kKimKern), e, std::make_pair(a, b), [](const KimKern& x, const std::pair<unsigned, unsigned>& v) {
    return x.a < v.first || (x.a == v.first && x.b < v.second);
  });
  return k != e && k->a == a && k->b == b ? k->k : 0.f;
}

// Width of s in Kimberley, em = em screen px (kerned).
float kimt_w(const char* s, float em) {
  const float sc = em / kKimEm;
  float w = 0.f;
  unsigned prev = 0;
  while (*s != 0) {
    const unsigned c = ach_cp(s);
    if (c == ' ' || c == 0xA0)
      w += kKimSpace * sc;
    else if (const KimGlyph* g = kimt_glyph(c))
      w += (g->adv + (prev != 0 ? kimt_kern(prev, c) : 0.f)) * sc;
    prev = c;
  }
  return w;
}

// s in Kimberley with its line top at p (the subtitles' dark offset shadow under it).
void kimt_text(ImDrawList* dl, ImVec2 p, float em, ImU32 col, const char* s) {
  const Tex& t = image("kim_text");
  const float alpha = static_cast<float>((col >> IM_COL32_A_SHIFT) & 0xFF) / 255.f;
  if (t.state != 2 || alpha <= 0.f)
    return;
  const float sc = em / kKimEm, so = std::max(1.f, em * 0.05f);
  for (int pass = 0; pass < 2; ++pass) {
    const ImU32 c = pass == 0 ? rgba(0, 0, 8, 0.7f * alpha) : col;
    float x = p.x + (pass == 0 ? so : 0.f);
    const float y = p.y + (pass == 0 ? so : 0.f);
    unsigned prev = 0;
    for (const char* q = s; *q != 0;) {
      const unsigned cp = ach_cp(q);
      if (cp == ' ' || cp == 0xA0) {
        x += kKimSpace * sc;
      } else if (const KimGlyph* g = kimt_glyph(cp)) {
        x += prev != 0 ? kimt_kern(prev, cp) * sc : 0.f;
        const ImVec2 a(x + g->ox * sc, y + g->oy * sc);
        dl->AddImage(t.id, a, ImVec2(a.x + g->w * sc, a.y + g->h * sc), ImVec2(g->x / kKimAtlasW, g->y / kKimAtlasH),
                     ImVec2((g->x + g->w) / kKimAtlasW, (g->y + g->h) / kKimAtlasH), c);
        x += g->adv * sc;
      }
      prev = cp;
    }
  }
}

// The external-link mark: a box open at its top right corner, an arrow leaving through it.
// o: bottom-left on the baseline; sz: its height (screen px).
void ach_ext_icon(ImDrawList* dl, ImVec2 o, float sz, ImU32 col) {
  const float th = std::max(1.2f, sz * 0.13f), x0 = o.x, y1 = o.y, x1 = o.x + sz * 0.82f, y0 = o.y - sz * 0.82f;
  const ImVec2 box[] = {ImVec2(x0 + sz * 0.36f, y0), ImVec2(x0, y0), ImVec2(x0, y1), ImVec2(x1, y1), ImVec2(x1, y1 - sz * 0.36f)};
  dl->AddPolyline(box, 5, col, ImDrawFlags_None, th);
  const ImVec2 tip(o.x + sz, o.y - sz), from(o.x + sz * 0.38f, o.y - sz * 0.38f);
  dl->AddLine(from, tip, col, th);
  dl->AddLine(tip, ImVec2(tip.x - sz * 0.42f, tip.y), col, th);
  dl->AddLine(tip, ImVec2(tip.x, tip.y + sz * 0.42f), col, th);
}

// Sign up, the site, FAQ, Docs, Forums, casual mode (RA's ruling on recomps), the GameCube game's
// page (the set this port unlocks).
constexpr const char* kRaUrl[] = {"https://retroachievements.org/createaccount.php", "https://retroachievements.org/",
                                  "https://docs.retroachievements.org/general/faq", "https://docs.retroachievements.org/",
                                  "https://retroachievements.org/forum.php",
                                  "https://retroachievements.org/forums/topic/38675?comment=453458",
                                  "https://retroachievements.org/game/6313"};
constexpr int kRaCasualLink = 5;

// One font of the rich text: Kimberley (em screen px) or the menu's Nunito (k as text()).
struct RaFont {
  bool kim;
  float size;
  float w(const char* s) const { return kim ? kimt_w(s, size) : text_w(s, size); }
  float pitch() const { return kim ? (kKimAsc + kKimDesc) * size / kKimEm * 1.04f : line_h(size) * 1.08f; }
  float base() const {  // line top -> baseline
    if (kim)
      return kKimAsc * size / kKimEm;
    return g_f != nullptr ? (g_f->base - g_f->top) * size : im_size(size) * 0.8f;
  }
  float cap() const {  // capital height
    if (kim) {
      const KimGlyph* h = kimt_glyph('H');
      return h != nullptr ? (h->h - 4.f) * size / kKimEm : size * 0.7f;
    }
    return g_f != nullptr ? (g_f->base - g_f->cap) * size : im_size(size) * 0.62f;
  }
  void draw(ImDrawList* dl, ImVec2 p, ImU32 col, const char* s) const {
    if (kim)
      kimt_text(dl, p, size, col, s);
    else
      text(dl, p, size, col, s);
  }
};

struct RaPiece {
  std::string s;
  int style = 0;  // 0 text, 1 Retro blue, 2 Achievements gold, 3 accent
  int link = -1;
  bool icon = false;  // the external-link mark closing a link
  float w = 0.f;
};
struct RaWord {
  std::vector<RaPiece> p;
  float w = 0.f;
};

// Marked text -> words (pieces measured with f).
std::vector<RaWord> ra_words(const char* m, const RaFont& f) {
  std::vector<RaWord> out;
  RaWord cur;
  std::string run;
  int link = -1;
  bool accent = false;
  auto flush = [&] {
    if (!run.empty())
      cur.p.push_back({run, accent ? 3 : 0, link});
    run.clear();
  };
  auto end_word = [&] {
    flush();
    if (!cur.p.empty())
      out.push_back(std::move(cur));
    cur = {};
  };
  for (const char* c = m; *c != 0;) {
    if (*c == ' ') {
      end_word();
      ++c;
    } else if (std::strncmp(c, "{ra}", 4) == 0) {
      flush();
      cur.p.push_back({"Retro", 1, link});
      cur.p.push_back({"Achievements", 2, link});
      c += 4;
    } else if (*c == '[' && c[1] >= '0' && c[1] <= '9' && c[2] == '|') {
      flush();
      link = c[1] - '0';
      c += 3;
    } else if (*c == ']' && link >= 0) {
      flush();
      cur.p.push_back({"", 0, link, true});
      link = -1;
      ++c;
    } else if (*c == '*') {
      flush();
      accent = !accent;
      ++c;
    } else {
      run.push_back(*c++);
    }
  }
  end_word();
  const float isz = f.cap() * 0.92f;
  for (RaWord& w : out) {
    for (RaPiece& p : w.p) {
      p.w = p.icon ? isz * 1.28f : f.w(p.s.c_str());
      w.w += p.w;
    }
  }
  return out;
}

// Lines of words (indices) within maxw.
std::vector<std::vector<size_t>> ra_lines(const std::vector<RaWord>& words, const RaFont& f, float maxw) {
  std::vector<std::vector<size_t>> lines(1);
  const float sp = f.w(" ");
  float x = 0.f;
  for (size_t i = 0; i < words.size(); ++i) {
    const float need = (lines.back().empty() ? 0.f : sp) + words[i].w;
    if (!lines.back().empty() && x + need > maxw) {
      lines.emplace_back();
      x = 0.f;
      lines.back().push_back(i);
      x = words[i].w;
      continue;
    }
    lines.back().push_back(i);
    x += need;
  }
  return lines;
}

// One link's place on screen (for hover and click).
struct RaHit {
  ImVec2 a, b;
  int link;
};

// Draws marked text m from top y in [x0, x1] (left-aligned, or centred on the column), alpha a.
// Collects the links' boxes in hits; `hot` = link under the mouse (drawn lit). Returns the height.
float ra_paragraph(ImDrawList* dl, const char* m, const RaFont& f, float x0, float x1, float y, bool centre, float a,
                   int hot, std::vector<RaHit>* hits) {
  const std::vector<RaWord> words = ra_words(m, f);
  const auto lines = ra_lines(words, f, x1 - x0);
  const float sp = f.w(" "), pitch = f.pitch(), base = f.base(), isz = f.cap() * 0.92f;
  const float ul = std::max(1.f, f.cap() * 0.08f);
  for (const auto& line : lines) {
    float lw = 0.f;
    for (size_t j = 0; j < line.size(); ++j)
      lw += words[line[j]].w + (j > 0 ? sp : 0.f);
    float x = centre ? (x0 + x1) * 0.5f - lw * 0.5f : x0;
    for (size_t j = 0; j < line.size(); ++j) {
      const RaWord& w = words[line[j]];
      for (size_t q = 0; q < w.p.size(); ++q) {
        const RaPiece& p = w.p[q];
        const bool lit = p.link >= 0 && p.link == hot;
        ImU32 col;
        if (p.link == kRaCasualLink)
          col = lit ? rgba(255, 150, 150, a) : rgba(255, 40, 40, a);
        else if (p.style == 1)
          col = rgba(16, 102, 221, a);
        else if (p.style == 2)
          col = rgba(204, 154, 0, a);
        else if (p.link >= 0)
          col = lit ? rgba(215, 236, 255, a) : rgba(125, 190, 255, a);
        else if (p.style == 3)
          col = rgba(255, 205, 40, a);
        else
          col = rgba(224, 224, 224, a);
        const ImU32 lineCol = p.link == kRaCasualLink ? col : lit ? rgba(215, 236, 255, a) : rgba(125, 190, 255, a);
        if (p.icon)
          ach_ext_icon(dl, ImVec2(x + isz * 0.3f, y + base), isz, lineCol);
        else
          f.draw(dl, ImVec2(x, y), col, p.s.c_str());
        if (p.link >= 0) {
          // Underline (on through the space when the next word goes on with the same link).
          float ue = x + (p.icon ? isz * 0.15f : p.w);
          const bool next = q + 1 == w.p.size() && j + 1 < line.size() && !words[line[j + 1]].p.empty() &&
                            words[line[j + 1]].p.front().link == p.link;
          if (!p.icon) {
            if (next)
              ue += sp;
            const float uy = y + base + ul * 2.2f;
            dl->AddRectFilled(ImVec2(x, uy), ImVec2(ue, uy + (lit ? ul * 1.6f : ul)), lineCol);
          }
          if (hits != nullptr)
            hits->push_back({ImVec2(x, y), ImVec2(x + p.w + (next ? sp : 0.f), y + pitch), p.link});
        }
        x += p.w;
      }
      x += sp;
    }
    y += pitch;
  }
  return pitch * static_cast<float>(lines.size());
}

// Height of marked text m wrapped to w.
float ra_height(const char* m, const RaFont& f, float w) {
  return f.pitch() * static_cast<float>(ra_lines(ra_words(m, f), f, w).size());
}

// The link under the mouse (last frame's boxes), -1 none; its click opens the browser.
std::vector<RaHit> g_raHits;
int ra_hot_link(bool click) {
  const ImVec2 m = ImGui::GetIO().MousePos;
  for (const RaHit& h : g_raHits) {
    if (m.x >= h.a.x && m.x < h.b.x && m.y >= h.a.y && m.y < h.b.y) {
      ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
      if (click && h.link >= 0 && h.link < static_cast<int>(std::size(kRaUrl))) {
        SDL_OpenURL(kRaUrl[h.link]);
        snd(2);
      }
      return h.link;
    }
  }
  return -1;
}

// RetroAchievements logo (the RA mark, then the word in its two cuts: the small "pixel" art up to
// ~1.2 screen px per layout px, the large art above) at layout (x, y), `h` its height.
float ach_ra_logo(ImDrawList* dl, const Layout& L, float x, float y, float a, bool draw) {
  const float s = L.s;
  const Tex& icon = image("ra_icon");
  const bool px = s <= 1.2f;
  const Tex& r = image(px ? "ra_retro_px" : "ra_retro");
  const Tex& ac = image(px ? "ra_ach_px" : "ra_ach");
  // Layout sizes: the pixel art's own (140 x 48, 366 x 49), the mark 63 tall.
  const float ih = 63.f, iw = ih * 256.f / 141.f, gap = 14.f, rw = 140.f, rh = 48.f, aw = 366.f, ah = 49.f;
  const float total = iw + gap + rw + 2.f + aw;
  if (!draw)
    return total;
  auto P = [&](float lx, float ly) { return ImVec2(std::round(L.o.x + lx * s), std::round(L.o.y + ly * s)); };
  const ImU32 c = rgba(255, 255, 255, a);
  if (icon.state == 2)
    dl->AddImage(icon.id, P(x, y), P(x + iw, y + ih), ImVec2(0, 0), ImVec2(1, 1), c);
  const float wx = x + iw + gap, wy = y + (ih - ah) * 0.5f;
  if (r.state == 2)
    dl->AddImage(r.id, P(wx, wy), P(wx + rw, wy + rh), ImVec2(0, 0), ImVec2(1, 1), c);
  // Achievements sits 1 px lower in its art than Retro (49 vs 48 tall, same letters): lifted so the
  // two words share their outline's top and baseline.
  if (ac.state == 2)
    dl->AddImage(ac.id, P(wx + rw + 2.f, wy - 1.f), P(wx + rw + 2.f + aw, wy - 1.f + ah), ImVec2(0, 0), ImVec2(1, 1), c);
  return total;
}

// A box framed like the game's own message windows (2P mode's "connect the second controller"):
// blue edge, white band, blue line and a short blue glow into the fill, round corners. Black fill.
// a, b = screen corners, s = layout scale.
void ach_frame_box(ImDrawList* dl, ImVec2 a, ImVec2 b, float s, float al) {
  const float r = 18.f * s;
  auto box = [&](float in, ImU32 col) {
    const float d = in * s;
    dl->AddRectFilled(ImVec2(a.x + d, a.y + d), ImVec2(b.x - d, b.y - d), col, std::max(0.f, r - d));
  };
  box(0.f, rgba(0, 0, 255, al));
  box(3.f, rgba(255, 255, 255, al));
  box(9.f, rgba(0, 0, 255, al));
  box(12.f, rgba(0, 0, 0, al));
  for (int i = 0; i < 3; ++i) {  // the glow: blue strokes just inside the line, fading
    const float d = (12.f + 0.75f + 1.5f * static_cast<float>(i)) * s;
    dl->AddRect(ImVec2(a.x + d, a.y + d), ImVec2(b.x - d, b.y - d), rgba(0, 0, 255, al * (0.55f - 0.17f * static_cast<float>(i))),
                std::max(0.f, r - d), 0, 1.5f * s);
  }
}

// Sign-in screen, in the centred 4:3 part of the layout (where the game's own menus are, with or
// without side bars): two columns of one width with a line between them at the area's centre, the
// form on the left, on the right what RetroAchievements is and the port's notes, a page at a time.
// Layout px.
void ach_form(ImDrawList* dl, const Layout& L, const AuroraAchStatus& st, double now, float a, bool click) {
  auto P = [&](float x, float y) { return ImVec2(L.o.x + x * L.s, L.o.y + y * L.s); };
  const float s = L.s;
  const float cx0 = (L.bw - 1440.f) * 0.5f, mid = cx0 + 720.f, edge = 40.f;  // 4:3 area, its centre, margins
  const float x0 = cx0 + edge, x1 = mid - edge, rx0 = mid + edge, rx1 = cx0 + 1440.f - edge, lc = (x0 + x1) * 0.5f;
  const float lw = x1 - x0;
  const ImVec2 mouse = ImGui::GetIO().MousePos;
  auto in_box = [&](ImVec2 p, ImVec2 q) { return mouse.x >= p.x && mouse.x < q.x && mouse.y >= p.y && mouse.y < q.y; };
  std::vector<RaHit> hits;
  const int hot = ra_hot_link(click);
  const bool use = click && hot < 0;  // a click that is not on a link

  // Logo, centred over the form.
  const float logoW = ach_ra_logo(dl, L, 0.f, 0.f, a, false);
  ach_ra_logo(dl, L, lc - logoW * 0.5f, 268.f, a, true);

  for (int i = 0; i < 2; ++i) {
    const float y = 400.f + i * 155.f;
    const char* lab = T(i == 0 ? "Usuario" : "Contraseña");
    const float kl = 1.3f * s, kv = 1.6f * s;
    text(dl, P(x0, y), kl, rgba(200, 215, 255, a), lab);
    const ImVec2 ba = P(x0, y + 40.f), bb = P(x1, y + 112.f);
    const bool focus = g_achField == i;
    if (use && in_box(ba, bb) && !focus) {
      g_achField = i;
      snd(1);
    }
    // Square boxes, no border: the fill shows the focus.
    dl->AddRectFilled(ba + ImVec2(4.f * s, 5.f * s), bb + ImVec2(4.f * s, 5.f * s), rgba(0, 0, 0, 0.3f * a));
    dl->AddRectFilled(ba, bb, focus ? rgba(30, 60, 170, 0.75f * a) : rgba(0, 0, 18, 0.6f * a));
    const std::string& v = i == 0 ? g_achUser : g_achPass;
    std::string shown = i == 0 ? v : std::string(std::min<size_t>(v.size(), 64), '*');
    const float inner = bb.x - ba.x - 48.f * s;
    while (!shown.empty() && text_w(shown.c_str(), kv) > inner)  // long text: its end stays in view
      shown.erase(0, 1);
    const ImVec2 tp(ba.x + 22.f * s, (ba.y + bb.y) * 0.5f - mid_off(kv));
    text(dl, tp, kv, rgba(255, 255, 255, a), shown.c_str());
    if (focus && std::fmod(now, 1.0) < 0.55) {
      const float cx = tp.x + text_w(shown.c_str(), kv) + 3.f * s;
      dl->AddRectFilled(ImVec2(cx, ba.y + 16.f * s), ImVec2(cx + 3.f * s, bb.y - 16.f * s), rgba(255, 255, 255, a));
    }
  }
  // No account yet: the sign-up page.
  ra_paragraph(dl, T("¿No tienes cuenta? [0|Regístrate]"), RaFont{false, 0.95f * s}, P(x0, 0).x, P(x1, 0).x,
               P(0, 684.f).y, true, a, hot, &hits);
  // Sign-in button: the word in capitals on the PC Settings centre tab's red box and shadow. Until
  // both fields are filled it looks like a side tab (darker red, word at half brightness); under the
  // mouse its red lightens.
  {
    const char* t = T("ENTRAR");
    const float k = 1.9f * s;
    const bool ready = !g_achUser.empty() && !g_achPass.empty();
    const float w = text_w(t, k) + 72.f * s;
    const ImVec2 ba(P(lc, 0).x - w * 0.5f, P(0, 728.f).y), bb(ba.x + w, P(0, 796.f).y);
    const bool over = in_box(ba, bb);
    if (over && ready)
      ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    Rgb box = ready ? kTabRed : kTabRedSide;
    if (ready && over)
      box = {box.r + (255 - box.r) / 5, box.g + (255 - box.g) / 5, box.b + (255 - box.b) / 5};
    dl->AddRectFilled(ba + ImVec2(4.f * s, 5.f * s), bb + ImVec2(4.f * s, 5.f * s), rgba(0, 0, 0, 0.35f * a));
    dl->AddRectFilled(ba, bb, rgba(box.r, box.g, box.b, a));
    const int tint = ready ? 255 : 128;
    text(dl, ImVec2((ba.x + bb.x) * 0.5f - text_w(t, k) * 0.5f, (ba.y + bb.y) * 0.5f - mid_off(k)), k,
         rgba(tint, tint, tint, a), t);
    if (use && over)
      ach_submit();
  }
  // Server answer (wrong password...), then what is kept, a little smaller; both within the column.
  float y = 816.f;
  const float km = 1.15f * s, kn = 1.0f * s, nw = lw * s;
  if (st.msg[0] != 0) {
    for (const std::string& l : wrap(st.msg, km, nw)) {
      text(dl, ImVec2(P(lc, 0).x - text_w(l.c_str(), km) * 0.5f, P(0, y).y), km, rgba(255, 150, 130, a), l.c_str());
      y += line_h(km) / s;
    }
    y += 6.f;
  }
  for (const std::string& l : wrap(T("No se guardan contraseñas ni datos, solo el token de sesión."), kn, nw)) {
    text(dl, ImVec2(P(lc, 0).x - text_w(l.c_str(), kn) * 0.5f, P(0, y).y), kn, rgba(200, 212, 245, 0.9f * a), l.c_str());
    y += line_h(kn) / s;
  }

  // The line between the columns, from the logo's top to the form's last line.
  const float top = 268.f, bot = std::max(850.f, y + 8.f);
  {
    const float lx = std::round(P(mid, 0).x), hw = std::max(1.f, std::round(s));
    dl->AddRectFilled(ImVec2(lx - hw, P(0, top).y), ImVec2(lx + hw, P(0, bot).y), rgba(200, 215, 255, 0.4f * a));
  }

  // Right column: a box framed like the game's message windows with one page at a time (what
  // RetroAchievements is and where to read more, the GameCube game's page this port shares, casual
  // mode), orbs for the pages between the keys that turn them (LB / RB, Left / Right on the
  // keyboard; clicks on keys and orbs too). One text size for every page, the largest that fits.
  {
    const ImVec2 b0 = P(mid + 24.f, top), b1 = P(cx0 + 1440.f - 24.f, bot);
    ach_frame_box(dl, b0, b1, s, a);
    const char* const pages[kAchPages][2] = {
        {T("{ra} es una plataforma gratuita y comunitaria."),
         T("Para saber más, visita la [1|web de {ra}], las [2|preguntas frecuentes], la [3|documentación] y los [4|foros].")},
        {T("HeroesRecomp usa la [6|página del juego original de GameCube] en {ra}, así que desbloquear logros aquí es lo mismo que hacerlo en cualquier otra plataforma o emulador compatible, como Dolphin."),
         nullptr},
        {T("HeroesRecomp solo admite el [5|modo casual], según las normas de RA para logros en recompilaciones. Para desbloquear en modo hardcore hace falta una plataforma compatible y aprobada (Dolphin)."),
         nullptr},
    };
    const float pad = 44.f * s, rowH = 52.f * s;  // frame + margin; the page row
    const ImVec2 t0(b0.x + pad, b0.y + pad), t1(b1.x - pad, b1.y - pad - rowH - 12.f * s);
    const float tw = t1.x - t0.x;
    RaFont f{true, 30.f * s};
    auto page_h = [&](int pg) {
      float h = 0.f;
      for (int i = 0; i < 2 && pages[pg][i] != nullptr; ++i)
        h += (i > 0 ? f.pitch() * 0.85f : 0.f) + ra_height(pages[pg][i], f, tw);
      return h;
    };
    for (int it = 0; it < 10; ++it) {
      float worst = 0.f;
      for (int pg = 0; pg < kAchPages; ++pg)
        worst = std::max(worst, page_h(pg));
      if (worst <= t1.y - t0.y)
        break;
      f.size *= 0.96f;
    }
    // The page, sliding in from the side it was turned to (as the PC Settings rows do).
    const float e = ease_out(static_cast<float>(now - g_achPageT) / 0.22f);
    const float dx = static_cast<float>(g_achPageDir) * 90.f * s * (1.f - e);
    float py = (t0.y + t1.y) * 0.5f - page_h(g_achPage) * 0.5f;
    dl->PushClipRect(ImVec2(b0.x + 12.f * s, b0.y + 12.f * s), ImVec2(b1.x - 12.f * s, b1.y - 12.f * s), true);
    for (int i = 0; i < 2 && pages[g_achPage][i] != nullptr; ++i)
      py += ra_paragraph(dl, pages[g_achPage][i], f, t0.x + dx, t1.x + dx, py, true, a * e, hot, &hits) + f.pitch() * 0.85f;
    dl->PopClipRect();
    // Page row: [key] o o o [key], the current page's orb lit.
    const float cy = b1.y - pad - rowH * 0.5f, cx = (b0.x + b1.x) * 0.5f, step = 32.f * s;
    for (int i = 0; i < kAchPages; ++i) {
      const ImVec2 c(cx + (static_cast<float>(i) - (kAchPages - 1) * 0.5f) * step, cy);
      const bool cur = i == g_achPage;
      if (cur)
        dl->AddCircleFilled(c, 10.f * s, rgba(0, 0, 255, a));
      dl->AddCircleFilled(c, (cur ? 7.f : 6.f) * s, rgba(255, 255, 255, (cur ? 1.f : 0.35f) * a));
      if (!cur && in_box(ImVec2(c.x - step * 0.5f, cy - rowH * 0.5f), ImVec2(c.x + step * 0.5f, cy + rowH * 0.5f))) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        if (use)
          ach_page(0, now, i);
      }
    }
    for (int side = 0; side < 2; ++side) {
      const float kh = 46.f * s, ox = static_cast<float>(kAchPages) * step * 0.5f + 52.f * s;
      const ImVec2 c(cx + (side ? ox : -ox), cy);
      const float w = g_promptStyle == 0 ? ctl::key_icon(dl, side ? SDL_SCANCODE_RIGHT : SDL_SCANCODE_LEFT, c, kh, a)
                                         : help_icon(dl, side ? "SHR" : "SHL", c, kh, a, false);
      if (in_box(ImVec2(c.x - w * 0.5f - 10.f * s, cy - rowH * 0.5f), ImVec2(c.x + w * 0.5f + 10.f * s, cy + rowH * 0.5f))) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        if (use)
          ach_page(side ? 1 : -1, now);
      }
    }
  }
  g_raHits = std::move(hits);
}

// "YYYY-MM-DD HH:MM:SS" (the runtime's unlock date) in the language's order: dd/mm/yy, mm/dd/yy
// (English), dd.mm.yy (German).
std::string ach_date(const char* when) {
  int y = 0, mo = 0, d = 0, h = 0, mi = 0, se = 0;
  if (std::sscanf(when, "%d-%d-%d %d:%d:%d", &y, &mo, &d, &h, &mi, &se) != 6)
    return when;
  char b[48];
  if (g_lang == 0)
    std::snprintf(b, sizeof b, "%02d/%02d/%02d %02d:%02d:%02d", mo, d, y % 100, h, mi, se);
  else
    std::snprintf(b, sizeof b, g_lang == 1 ? "%02d.%02d.%02d %02d:%02d:%02d" : "%02d/%02d/%02d %02d:%02d:%02d", d, mo,
                  y % 100, h, mi, se);
  return b;
}

// A slanted bar (parallelogram leaning right) from a to b, `f` of it filled.
void ach_bar(ImDrawList* dl, ImVec2 a, ImVec2 b, float f, float slant, ImU32 back, ImU32 fill) {
  dl->AddQuadFilled(ImVec2(a.x + slant, a.y), ImVec2(b.x, a.y), ImVec2(b.x - slant, b.y), ImVec2(a.x, b.y), back);
  if (f <= 0.f)
    return;
  const float xe = a.x + slant + (b.x - a.x - slant) * std::clamp(f, 0.f, 1.f);
  dl->AddQuadFilled(ImVec2(a.x + slant, a.y), ImVec2(xe, a.y), ImVec2(xe - slant, b.y), ImVec2(a.x, b.y), fill);
}

// Sort icon: three straight bars flush right, longest at the top when `desc` (most first).
void ach_sort_icon(ImDrawList* dl, ImVec2 rightTop, float h, bool desc, ImU32 col) {
  const float bh = std::max(1.f, h * 0.16f), gap = (h - 3.f * bh) * 0.5f, w = h * 1.1f;
  for (int i = 0; i < 3; ++i) {
    const float len = w * (desc ? 1.f - 0.3f * i : 0.4f + 0.3f * i);
    const float y = rightTop.y + i * (bh + gap);
    dl->AddRectFilled(ImVec2(rightTop.x - len, y), ImVec2(rightTop.x, y + bh), col);
  }
}

// One achievement's card, row `top` of the list: background `bg`, badge, title, below it the unlock
// date or the progress (alpha `ex`), the share of players (alpha `ex`) and the points at the right.
// The detail view flies the same card up: `ex` fades the date line and the share out, `tc` (0..1)
// moves the title to the card's middle and lets it use the share's room.
void ach_card(ImDrawList* dl, const Layout& L, const AuroraAchApi* api, const AuroraAchItem& it, float x0, float x1,
              float top, ImU32 bg, float a, float ex, float tc) {
  auto P = [&](float x, float y) { return ImVec2(L.o.x + x * L.s, L.o.y + y * L.s); };
  const float s = L.s;
  const ImVec2 ra = P(x0, top + 5.f), rb = P(x1, top + kAchPitch - 5.f);
  dl->AddRectFilled(ra, rb, bg);
  // Badge (RetroAchievements' own art; the locked one is its grey version). No frame, tick or
  // rounding: the colours tell unlocked from locked.
  const bool locked = it.unlocked == 0;
  const float bs = 80.f;
  const ImVec2 ia = P(x0 + 14.f, top + (kAchPitch - bs) * 0.5f), ib = ia + ImVec2(bs * s, bs * s);
  const Tex& t = api->badge == nullptr ? Tex{3}
                                       : request("ach|" + std::to_string(it.id) + (locked ? "|l" : "|u"),
                                                 [api, id = it.id, locked](AuroraMenuImage* o) { return api->badge(id, locked, o); });
  if (t.state == 2)
    dl->AddImage(t.id, ia, ib, ImVec2(0, 0), ImVec2(1, 1), rgba(255, 255, 255, a));
  else
    dl->AddRectFilled(ia, ib, rgba(20, 30, 80, 0.8f * a));
  // Points (right, Kimberley: the number, PUNTOS below it), the share of players who have it at
  // their left; title (white unlocked, grey locked), below it the unlock date or the progress.
  char pts[24];
  std::snprintf(pts, sizeof pts, "%u", it.points);
  const float hp = 58.f * s, hu = 30.f * s;
  const float pr = rb.x - 26.f * s;
  const float pw = std::max(kim_w(pts, hp), kim_w(T("PUNTOS"), hu));
  const float pcx = pr - pw * 0.5f;
  // Locked: grey, no colour. The number sits close over PUNTOS, the pair centred in the row.
  kim_text(dl, ImVec2(pcx - kim_w(pts, hp) * 0.5f, P(0, top + 12.f).y), hp, locked ? rgba(150, 155, 165, a) : rgba(255, 215, 60, a),
           pts);
  kim_text(dl, ImVec2(pcx - kim_w(T("PUNTOS"), hu) * 0.5f, P(0, top + 55.f).y), hu,
           locked ? rgba(150, 155, 165, a) : rgba(215, 222, 245, 0.9f * a), T("PUNTOS"));
  const float rp = pr - pw;  // left edge of the points column
  float rl = rp;             // left edge of the share
  if (it.rarity >= 0.f) {
    char rar[24];
    std::snprintf(rar, sizeof rar, it.rarity < 10.f ? "%.1f %%" : "%.0f %%", it.rarity);
    if (g_lang != 0)
      for (char* c = rar; *c != 0; ++c)
        if (*c == '.')
          *c = ',';
    const float kr = 1.15f * s;
    rl -= 26.f * s + text_w(rar, kr);
    if (ex > 0.f)
      text(dl, ImVec2(rl, P(0, top + kAchPitch * 0.5f).y - mid_off(kr)), kr, rgba(170, 185, 225, 0.9f * ex), rar);
  }
  const float tx = ib.x + 22.f * s, tmax = rl + (rp - rl) * tc - 30.f * s - tx, tTop = rp - 30.f * s - tx;
  const float kt = 1.5f * s, kd = 1.12f * s;
  const auto tcolA = [&](float al) { return locked ? rgba(150, 158, 178, al) : rgba(255, 255, 255, al); };
  const float tmid = P(0, top + kAchPitch * 0.5f).y;
  // A title too long for the card's top room: in the detail view (no date line under it) it gets two
  // lines, the last cut with "..."; it fades in over the one-line cut as the card flies.
  std::vector<std::string> two;
  if (tc > 0.f && text_w(it.title, kt) > tTop) {
    two = wrap(it.title, kt, tTop);
    ach_clip_lines(two, 2, kt, tTop);
  }
  const float one = two.size() >= 2 ? a * (1.f - tc) : a;
  if (one > 0.f)
    text(dl, ImVec2(tx, P(0, top + 36.f + (kAchPitch * 0.5f - 36.f) * tc).y - mid_off(kt)), kt, tcolA(one),
         ach_fit(it.title, kt, tmax).c_str());
  if (two.size() >= 2) {
    const float lh = line_h(kt);
    text(dl, ImVec2(tx, tmid - lh * 0.5f - mid_off(kt)), kt, tcolA(a * tc), two[0].c_str());
    text(dl, ImVec2(tx, tmid + lh * 0.5f - mid_off(kt)), kt, tcolA(a * tc), two[1].c_str());
  }
  if (ex <= 0.f)
    return;
  if (!locked && it.when[0] != 0) {
    const std::string w = std::string(T("Conseguido")) + ": " + ach_date(it.when);
    text(dl, ImVec2(tx, P(0, top + 74.f).y - mid_off(kd)), kd, rgba(255, 215, 70, ex), w.c_str());
  } else if (it.percent >= 0.f && it.progress[0] != 0) {  // measured progress: text and a short bar
    const float qw = 160.f * s;
    text(dl, ImVec2(tx, P(0, top + 74.f).y - mid_off(kd)), kd, rgba(170, 220, 255, ex), it.progress);
    const float qx = tx + text_w(it.progress, kd) + 16.f * s;
    ach_bar(dl, ImVec2(qx, P(0, top + 70.f).y), ImVec2(qx + qw, P(0, top + 79.f).y), it.percent / 100.f, 6.f * s,
            rgba(120, 120, 128, 0.55f * ex), rgba(255, 205, 40, ex));
  }
}

// The account picture: looked up again each time the screen opens (g_achAvOpen); the one on screen
// stays until the new one is in, then its texture takes the new pixels in place (same picture: no
// visible change). The runtime keeps it in memory only (nothing on disk).
struct AchAvatar {
  ImTextureID id = 0;
  uint32_t w = 0, h = 0;
  std::string user;  // whose picture is on screen
};
AchAvatar g_achAv;
std::mutex g_achAvMutex;
bool g_achAvBusy = false, g_achAvReady = false, g_achAvOk = false;  // under g_achAvMutex
AuroraMenuImage g_achAvIm{};                                        // under g_achAvMutex
std::string g_achAvFor;                                             // under g_achAvMutex
int g_achAvDone = 0;  // the opening last looked up for

void ach_avatar_update(const AuroraAchApi* api, const AuroraAchStatus& st) {
  std::lock_guard lk{g_achAvMutex};
  if (g_achAvReady) {  // its pixels stay valid in the runtime until the next lookup
    g_achAvReady = g_achAvBusy = false;
    if (g_achAvOk && g_achAvIm.rgba != nullptr && g_achAvIm.width > 0 && g_achAvIm.height > 0) {
      if (g_achAv.id == 0 || g_achAv.w != g_achAvIm.width || g_achAv.h != g_achAvIm.height ||
          !aurora_imgui_update_texture(g_achAv.id, g_achAvIm.width, g_achAvIm.height, g_achAvIm.rgba))
        g_achAv.id = aurora_imgui_add_texture(g_achAvIm.width, g_achAvIm.height, g_achAvIm.rgba);
      g_achAv.w = g_achAvIm.width, g_achAv.h = g_achAvIm.height;
      g_achAv.user = g_achAvFor;
    }
  }
  // Again on each opening, and when another account signs in on the open screen.
  if (g_achAvBusy || (g_achAvDone == g_achAvOpen && g_achAvFor == st.user) || api == nullptr || api->avatar == nullptr ||
      st.user[0] == 0)
    return;
  g_achAvDone = g_achAvOpen;
  g_achAvBusy = true;
  g_achAvFor = st.user;
  std::thread([api] {
    AuroraMenuImage im{};
    const bool ok = api->avatar(&im);  // blocking: download and decode
    std::lock_guard lk2{g_achAvMutex};
    g_achAvIm = im;
    g_achAvOk = ok;
    g_achAvReady = true;
  }).detach();
}

void ach_list(ImDrawList* dl, const Layout& L, int style, double now, float a, float dt, bool click) {
  auto P = [&](float x, float y) { return ImVec2(L.o.x + x * L.s, L.o.y + y * L.s); };
  const float s = L.s;
  const AuroraAchApi* api = g_achApi.load();
  const AuroraAchStatus st = ach_status();
  g_achListY0 = L.listY0;
  if (a <= 0.01f)
    return;
  switch (st.state) {
  case kAchSignedOut:
    ach_form(dl, L, st, now, a, click);
    return;
  case kAchLoggingIn:
    ach_message(dl, L, a, now, T("Iniciando sesión"), nullptr, true);
    return;
  case kAchLoading:
    ach_message(dl, L, a, now, T("Cargando logros"), nullptr, true);
    return;
  case kAchError:
    ach_message(dl, L, a, now, T("No se pudo conectar con RetroAchievements."), st.msg, false);
    return;
  case kAchUnknown:
    ach_message(dl, L, a, now, T("Este juego no está en RetroAchievements."), st.msg, false);
    return;
  case kAchOff:
    ach_message(dl, L, a, now, T("RetroAchievements está desactivado."), T("Actívalo en Opciones PC > Logros."), false);
    return;
  default:
    break;
  }
  const float x0 = L.nameX - 34.f, x1 = L.sbX0 - 22.f;
  // ---- Header: unlocked / total (left), points (right), both in Kimberley; a slanted bar of the
  // share unlocked (yellow on grey) ----
  {
    const ImVec2 ha = P(x0, 236.f), hb = P(x1, 322.f);  // loose on the backdrop: no card behind
    char left[48], right[96];
    std::snprintf(left, sizeof left, "%u / %u", st.unlocked, st.total);
    std::snprintf(right, sizeof right, "%u / %u %s", st.points, st.points_total, T("PUNTOS"));
    const float kh = 46.f * s, ty = P(0, 214.f).y;
    kim_text(dl, ImVec2(ha.x, ty), kh, rgba(255, 220, 90, a), left);
    kim_text(dl, ImVec2(hb.x - kim_w(right, kh), ty), kh, rgba(255, 220, 90, a), right);
    const float f = st.total > 0 ? static_cast<float>(st.unlocked) / static_cast<float>(st.total) : 0.f;
    ach_bar(dl, P(x0, 266.f), P(x1, 277.f), f, 10.f * s, rgba(120, 120, 128, 0.55f * a), rgba(255, 205, 40, a));
  }
  // ---- Filter (left) and order (right) under the bar: boxes like the rows (no border, no
  // rounding), the active one lit; clickable. Filter: its face button first, loose and big. Order:
  // each box holds its shoulder button (the controller's own art, as the menu's tabs: LB / RB, L1 /
  // R1, L / R, Q / E), its name and its direction icon. ----
  {
    const float kf = 1.1f * s, by0 = 296.f, by1 = 340.f, pad = 18.f;
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    const float yc = P(0, (by0 + by1) * 0.5f).y;
    const ImU32 boxOff = rgba(0, 0, 12, 0.5f * a), boxOn = rgba(40, 90, 210, 0.55f * a);
    const ImU32 txtOff = rgba(170, 185, 225, 0.9f * a), txtOn = rgba(255, 255, 255, a);
    auto hit = [&](ImVec2 ba, ImVec2 bb) {
      return click && mouse.x >= ba.x && mouse.x < bb.x && mouse.y >= ba.y && mouse.y < bb.y;
    };
    const float gapB = 6.f * s;
    // Filter: its button ([FACE2]: the pad's, or the key cap on the keyboard), no box, big.
    float x = P(x0, 0).x;
    {
      const float hk = 40.f * s, wk = help_icon(dl, "FACE2", ImVec2(), hk, a, true);
      help_icon(dl, "FACE2", ImVec2(x + wk * 0.5f, yc), hk, a, false);
      x += wk + 14.f * s;
    }
    const char* const fl[3] = {T("Todos"), T("Completados"), T("Sin completar")};
    for (int i = 0; i < 3; ++i) {
      const float w = text_w(fl[i], kf) + 2.f * pad * s;
      const ImVec2 ba(x, P(0, by0).y), bb(x + w, P(0, by1).y);
      dl->AddRectFilled(ba, bb, i == g_achFilter ? boxOn : boxOff);
      text(dl, ImVec2(x + pad * s, yc - mid_off(kf)), kf, i == g_achFilter ? txtOn : txtOff, fl[i]);
      if (hit(ba, bb) && i != g_achFilter) {
        g_achFilter = i;
        g_achSel = 0;
        g_achScroll = g_achScrollT = g_achSelY = 0.f;
        snd(1);
      }
      x += w + gapB;
    }
    // Order: Rarity ([SHL]), Points ([SHR]), each button inside its box (36 px in the 44 px box);
    // none lit = the game's order.
    const float bh = 36.f * s, gapI = 10.f * s;
    auto shoulder = [&](float bx, bool right, bool measure) {  // returns its width
      const char* tok = right ? "SHR" : "SHL";
      const float w = help_icon(dl, tok, ImVec2(), bh, a, true);
      if (!measure)
        help_icon(dl, tok, ImVec2(bx + w * 0.5f, yc), bh, a, false);
      return w;
    };
    const char* const sl[2] = {T("Rareza"), T("Puntos")};
    const float ih = 18.f * s, iw = ih * 1.1f;
    float w2[2], total = 0.f;
    for (int i = 0; i < 2; ++i)
      total += (w2[i] = 14.f * s + shoulder(0.f, i == 1, true) + gapI + text_w(sl[i], kf) + 12.f * s + iw + pad * s) + gapB;
    x = P(x1, 0).x - total + gapB;
    for (int i = 0; i < 2; ++i) {
      const bool on = g_achSortDir[i] != 0;
      const ImU32 col = on ? txtOn : txtOff;
      const ImVec2 ba(x, P(0, by0).y), bb(x + w2[i], P(0, by1).y);
      dl->AddRectFilled(ba, bb, on ? boxOn : boxOff);
      const float tx = x + 14.f * s + shoulder(x + 14.f * s, i == 1, false) + gapI;
      text(dl, ImVec2(tx, yc - mid_off(kf)), kf, col, sl[i]);
      ach_sort_icon(dl, ImVec2(bb.x - pad * s, yc - ih * 0.5f), ih, !on || g_achSortDir[i] == 1, col);
      if (hit(ba, bb))
        ach_set_sort(i);
      x += w2[i] + gapB;
    }
  }
  const std::vector<int>& order = ach_order(st);
  const int n = static_cast<int>(order.size());
  if (n <= 0) {
    const char* none = T("Ningún logro con este filtro.");
    const float k = 1.3f * s;
    text(dl, ImVec2((P(x0, 0).x + P(x1, 0).x) * 0.5f - text_w(none, k) * 0.5f, P(0, L.listY0 + 160.f).y), k,
         rgba(200, 210, 240, a), none);
    return;
  }
  g_achSel = std::clamp(g_achSel, 0, n - 1);
  {
    // With the description box over the last 2 rows the cursor stops at the 3rd: the list scrolls past its end.
    const float hide = g_achDesc ? 2.f : 0.f;
    const float maxFirst = static_cast<float>(std::max(0, n - kAchRows)) + hide;
    float target = g_achScrollT;
    if (static_cast<float>(g_achSel) < target + 1.f)
      target = static_cast<float>(g_achSel) - 1.f;
    if (static_cast<float>(g_achSel) > target + kAchRows - 2.f - hide)
      target = static_cast<float>(g_achSel) - kAchRows + 2.f + hide;
    g_achScrollT = std::clamp(target, 0.f, maxFirst);
    const float k = 1.f - std::exp(-dt / 0.06f);
    g_achScroll += (g_achScrollT - g_achScroll) * k;
    g_achSelY += (static_cast<float>(g_achSel) - g_achSelY) * k;
  }
  // ---- Rows ----
  const float listY0 = L.listY0, listY1 = L.listY0 + kAchPitch * kAchRows;
  const float pulse = 0.5f + 0.5f * std::sin(static_cast<float>(now) * 4.f);
  const ImVec2 mouse = ImGui::GetIO().MousePos;
  dl->PushClipRect(ImVec2(0.f, P(0, listY0 - 4.f).y), ImVec2(P(x1 + 8.f, 0).x, P(0, listY1 + 4.f).y), true);
  const int first = std::max(0, static_cast<int>(g_achScroll) - 1), last = std::min(n - 1, static_cast<int>(g_achScroll) + kAchRows + 1);
  for (int i = first; i <= last; ++i) {
    AuroraAchItem it{};
    if (api == nullptr || api->item == nullptr || !api->item(order[static_cast<size_t>(i)], &it))
      continue;
    const float top = listY0 + kAchPitch * (static_cast<float>(i) - g_achScroll);
    const ImVec2 ra = P(x0, top + 5.f), rb = P(x1, top + kAchPitch - 5.f);
    const bool on = i == g_achSel;
    if (click && mouse.x >= ra.x && mouse.x < rb.x && mouse.y >= ra.y && mouse.y < rb.y && mouse.y >= P(0, listY0).y &&
        mouse.y < P(0, listY1).y) {
      if (on) {
        ach_open_detail(order[static_cast<size_t>(i)], i, now);
      } else {
        g_achSel = i;
        snd(1);
      }
    }
    // The one in the detail view is in flight: ach_detail draws its card.
    if (g_achDetail >= 0 && order[static_cast<size_t>(i)] == g_achDetail)
      continue;
    ach_card(dl, L, api, it, x0, x1, top, on ? rgba(40, 90, 210, (0.42f + 0.08f * pulse) * a) : rgba(0, 0, 12, 0.5f * a), a,
             a, 0.f);
  }
  dl->PopClipRect();
  // ---- The selected one's description (north): a box over the list's last 2 rows, the rest still seen ----
  if (g_achDesc && g_achSel >= 0 && g_achSel < n) {
    AuroraAchItem it{};
    if (api != nullptr && api->item != nullptr && api->item(order[static_cast<size_t>(g_achSel)], &it)) {
      const ImVec2 ba = P(x0, listY1 - kAchPitch * 2.f + 5.f), bb = P(x1, listY1 - 5.f);
      dl->AddRectFilled(ba, bb, rgba(6, 14, 64, 0.96f * a), 10.f * s);
      dl->AddRect(ba, bb, rgba(255, 215, 60, 0.9f * a), 10.f * s, 0, 3.f * s);
      const float pad = 22.f * s, w = bb.x - ba.x - pad * 2.f, kt = 1.3f * s, kd = 1.2f * s;
      float y = ba.y + pad * 0.7f;
      const float capsBot = ach_desc_title(dl, ImVec2(ba.x + pad, y + 4.f * s), 1.6f * s, it.title, w, a);
      if (capsBot > 0.f) {
        y = capsBot + 20.f * s;
      } else {
        text(dl, ImVec2(ba.x + pad, y), kt, rgba(255, 215, 60, a), ach_fit(it.title, kt, w).c_str());
        y += line_h(kt) * 1.15f;
      }
      std::vector<std::string> lines = wrap(it.desc, kd, w);
      const size_t maxL = static_cast<size_t>(std::max(1.f, std::floor((bb.y - pad * 0.5f - y) / (line_h(kd) * 1.1f))));
      ach_clip_lines(lines, maxL, kd, w);
      for (const std::string& l : lines) {
        text(dl, ImVec2(ba.x + pad, y), kd, rgba(236, 241, 255, a), l.c_str());
        y += line_h(kd) * 1.1f;
      }
    }
  }
  // ---- Scroll bar (as the options list's) ----
  {
    const ImVec2 ta = P(L.sbX0, listY0), tb = P(L.sbX1, listY1);
    dl->AddRectFilled(ta, tb, rgba(12, 25, 116, 0.78f * a));
    const float vis = static_cast<float>(kAchRows) / static_cast<float>(std::max(kAchRows, n));
    const float maxFirst = static_cast<float>(std::max(0, n - kAchRows));
    const float pos = maxFirst > 0.f ? std::clamp(g_achScroll / maxFirst, 0.f, 1.f) : 0.f;
    const float inset = 4.f * s, th = std::max((tb.y - ta.y - inset * 2.f) * vis, 60.f * s);
    const float y0 = ta.y + inset + (tb.y - ta.y - inset * 2.f - th) * pos;
    dl->AddRectFilled(ImVec2(ta.x + inset, y0), ImVec2(tb.x - inset, y0 + th), rgba(55, 73, 204, a));
  }
  // ---- The account, under the list (description and photo only in the detail view): its RA
  // picture in the badges' column, the name in the titles' column with how to sign out after it,
  // below the name its casual points (Kimberley, as the rows' points) ----
  {
    const float av = 84.f;
    const float ay = std::min(listY1 + 22.f, 1062.f - av);
    const ImVec2 aa = P(x0 + 14.f, ay), ab = aa + ImVec2(av * s, av * s);
    ach_avatar_update(api, st);
    if (g_achAv.id != 0 && g_achAv.user == st.user)
      dl->AddImage(g_achAv.id, aa, ab, ImVec2(0, 0), ImVec2(1, 1), rgba(255, 255, 255, a));
    else
      dl->AddRectFilled(aa, ab, rgba(20, 30, 80, 0.8f * a));
    const float tx = P(x0 + 14.f + 80.f + 22.f, 0).x;  // the rows' title column
    const float kn = 1.45f * s, ko = 1.1f * s, yName = P(0, ay + 22.f).y;
    text(dl, ImVec2(tx, yName - mid_off(kn)), kn, rgba(255, 255, 255, a), st.user);
    const bool armed = now - g_achLogoutT < 3.0;
    const std::string out = armed ? std::string(T("Pulsa otra vez para cerrar sesión"))
                                  : std::string("(") + "[LOGOUT] " + T("Cerrar sesión") + ")   [NORTH] " +
                                        T(g_achDesc ? "Ocultar descripción" : "Mostrar descripción");
    rich_text(dl, ImVec2(tx + text_w(st.user, kn) + 24.f * s, yName - mid_off(ko)), ko,
              armed ? rgba(255, 220, 90, a) : rgba(170, 185, 225, 0.85f * a), out);
    // Points with the language's thousands separator (1,234 English, 1 234 French, 1.234 the rest).
    std::string num = std::to_string(st.user_points);
    for (int i = static_cast<int>(num.size()) - 3; i > 0; i -= 3)
      num.insert(static_cast<size_t>(i), g_lang == 0 ? "," : g_lang == 2 ? " " : ".");
    const float hn = 40.f * s, hc = 24.f * s, yb = P(0, ay + av - 4.f).y;  // their bottom
    kim_text(dl, ImVec2(tx, yb - hn), hn, rgba(255, 215, 60, a), num.c_str());
    kim_text(dl, ImVec2(tx + kim_w(num.c_str(), hn) + 12.f * s, yb - hc), hc, rgba(215, 222, 245, 0.9f * a), T("PUNTOS CASUAL"));
  }
}

// Fits a w x h picture into the box a..b keeping its shape (black bars around it).
void ach_fit_rect(ImVec2 a, ImVec2 b, float w, float h, ImVec2& oa, ImVec2& ob) {
  const float bw = b.x - a.x, bh = b.y - a.y;
  const float k = std::min(bw / std::max(w, 1.f), bh / std::max(h, 1.f));
  const ImVec2 c((a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f);
  oa = ImVec2(c.x - w * k * 0.5f, c.y - h * k * 0.5f);
  ob = ImVec2(c.x + w * k * 0.5f, c.y + h * k * 0.5f);
}
ImVec2 ach_lerp(ImVec2 a, ImVec2 b, float t) { return ImVec2(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t); }

// The detail view: the row's card flown up to the top (where the counters and bar were), then the
// whole description, the status and the share of players on the left, the unlock photo (16:9 box,
// black bars when needed) on the right; A shows the photo full screen.
void ach_detail(ImDrawList* dl, const Layout& L, double now, float a, float dv, bool click) {
  const AuroraAchApi* api = g_achApi.load();
  AuroraAchItem it{};
  if (g_achDetail < 0 || api == nullptr || api->item == nullptr || !api->item(g_achDetail, &it))
    return;
  auto P = [&](float x, float y) { return ImVec2(L.o.x + x * L.s, L.o.y + y * L.s); };
  const float s = L.s;
  const float x0 = L.nameX - 34.f, x1 = L.sbX0 - 22.f;
  const bool locked = it.unlocked == 0;
  // The row's card (badge, title, points) moved straight up (same size, same x) to where the counters
  // and the bar were: its highlight turns into the plain card, the date line and the share fade out
  // (the left column shows them) and the title moves to the card's middle.
  const float from = g_achListY0 + kAchPitch * (static_cast<float>(g_achDetailRow) - g_achScroll);  // its row, now
  const float top = from + (196.f - from) * dv;
  const float u = 1.f - dv, pulse = 0.5f + 0.5f * std::sin(static_cast<float>(now) * 4.f);
  const ImU32 bg = rgba(static_cast<int>(40.f * u), static_cast<int>(90.f * u), static_cast<int>(12.f + 198.f * u),
                        (0.5f + (0.42f + 0.08f * pulse - 0.5f) * u) * a);
  ach_card(dl, L, api, it, x0, x1, top, bg, a, a * u, dv);
  // The rest fades in once the title is nearly there.
  const float c = a * clamp01((dv - 0.55f) / 0.45f);
  if (c <= 0.01f)
    return;
  // Columns: texts from the badge's left edge (lx); the photo (16:9, 40 % of the width) flush with
  // the rows' right margin, a wide gap between them. Reading order on the left: what to do (the
  // description), whether it is done (status), then the figures (points, share of players).
  const float lx = x0 + 14.f, rx = x1 - 14.f, w = rx - lx;
  const float pw = w * 0.40f, ph = pw * 9.f / 16.f, px = rx - pw;
  const float colW = px - w * 0.07f - lx;
  const float y0 = 350.f;
  float y = y0;
  // Description: as many lines as leave room for the status and the share above the bottom (kBottom),
  // the last one cut with "..." when it is longer (sets allow 255 characters).
  const float kl = 1.0f * s, kv = 1.5f * s, hn = 80.f * s, hc = 28.f * s;
  const float statusH = 46.f + line_h(kl) / s + 4.f + line_h(kv) / s + 50.f, shareH = (hn * 0.78f + hc) / s;
  constexpr float kBottom = 1000.f;
  const float kd = 1.5f * s, stepD = line_h(kd) / s * 1.14f;
  {
    std::vector<std::string> lines = wrap(it.desc, kd, colW * s);
    const size_t maxL = static_cast<size_t>(std::max(1.f, std::floor((kBottom - statusH - shareH - y0) / stepD)));
    ach_clip_lines(lines, maxL, kd, colW * s);
    for (const std::string& l : lines) {
      text(dl, P(lx, y), kd, rgba(236, 241, 255, c), l.c_str());
      y += stepD;
    }
  }
  // Status: a small label over its value.
  y += 46.f;
  const ImU32 labelCol = rgba(140, 160, 205, 0.95f * c);
  if (!locked) {
    text(dl, P(lx, y), kl, labelCol, T("Conseguido"));
    y += line_h(kl) / s + 4.f;
    text(dl, P(lx, y), kv, rgba(255, 215, 70, c), it.when[0] != 0 ? ach_date(it.when).c_str() : "");
  } else if (it.progress[0] != 0) {
    text(dl, P(lx, y), kl, labelCol, T("Progreso"));
    y += line_h(kl) / s + 4.f;
    text(dl, P(lx, y), kv, rgba(236, 241, 255, c), it.progress);
    const float bx = P(lx, 0).x + text_w(it.progress, kv) + 20.f * s, by = P(0, y).y + line_h(kv) * 0.5f;
    ach_bar(dl, ImVec2(bx, by - 5.f * s), ImVec2(bx + 220.f * s, by + 5.f * s), std::max(0.f, it.percent) / 100.f, 6.f * s,
            rgba(120, 120, 128, 0.55f * c), rgba(255, 205, 40, c));
  } else {
    text(dl, P(lx, y), kl, labelCol, T("Estado"));
    y += line_h(kl) / s + 4.f;
    text(dl, P(lx, y), kv, rgba(165, 172, 192, c), T("Sin conseguir"));
  }
  y += line_h(kv) / s + 50.f;
  // Share of players: Kimberley number centred over a Kimberley caption, as the card's points; at
  // their right a bar filled by the share.
  if (it.rarity >= 0.f) {
    char rar[24];
    std::snprintf(rar, sizeof rar, it.rarity < 10.f ? "%.1f %%" : "%.0f %%", it.rarity);
    if (g_lang != 0)
      for (char* q = rar; *q != 0; ++q)
        if (*q == '.')
          *q = ',';
    const float yn = P(0, y).y, x = P(lx, 0).x;
    const float wn = kim_w(rar, hn), wc = kim_w(T("DE LOS JUGADORES"), hc), wp = std::max(wn, wc);
    kim_text(dl, ImVec2(x + (wp - wn) * 0.5f, yn), hn, rgba(236, 241, 255, c), rar);
    kim_text(dl, ImVec2(x + (wp - wc) * 0.5f, yn + hn * 0.78f), hc, rgba(200, 208, 230, 0.9f * c), T("DE LOS JUGADORES"));
    const float bx0 = x + wp + 40.f * s, bx1 = std::min(P(lx + colW, 0).x, bx0 + 320.f * s);
    const float by = yn + shareH * s * 0.5f;
    if (bx1 - bx0 > 60.f * s)
      ach_bar(dl, ImVec2(bx0, by - 6.f * s), ImVec2(bx1, by + 6.f * s), it.rarity / 100.f, 6.f * s,
              rgba(120, 120, 128, 0.55f * c), rgba(236, 241, 255, c));
  }
  // The photo.
  const ImVec2 pa = P(px, y0), pb = P(rx, y0 + ph);
  dl->AddRectFilled(pa, pb, rgba(0, 0, 0, 0.85f * c));
  const Tex* photo = nullptr;
  if (it.has_shot != 0 && api->photo_full != nullptr) {
    const Tex& ph2 = request("achf|" + std::to_string(it.id), [api, id = it.id](AuroraMenuImage* o) { return api->photo_full(id, o); });
    if (ph2.state == 2)
      photo = &ph2;
  }
  if (photo != nullptr) {
    ImVec2 qa, qb;
    ach_fit_rect(pa, pb, photo->w, photo->h, qa, qb);
    dl->AddImage(photo->id, qa, qb, ImVec2(0, 0), ImVec2(1, 1), rgba(255, 255, 255, c));
    const std::string hint = std::string("[A] ") + T("Pantalla completa");
    const float kh = 1.1f * s;
    rich_text(dl, ImVec2((pa.x + pb.x - rich_w(hint, kh)) * 0.5f, pb.y + 14.f * s), kh, rgba(170, 185, 225, 0.9f * c), hint);
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    if (click && dv >= 1.f && !g_achFull && mouse.x >= pa.x && mouse.x < pb.x && mouse.y >= pa.y && mouse.y < pb.y) {
      g_achFull = true;
      g_achFullOut = false;
      g_achFullT = now;
      snd(2);
    }
  } else {
    // "No screenshot": wrapped to the box (any language), each line centred, the block centred.
    const char* none = it.has_shot != 0 ? "" : T("Sin captura del logro");
    const float kn = 1.2f * s, lh = line_h(kn);
    const std::vector<std::string> nl = wrap(none, kn, (pb.x - pa.x) - 32.f * s);
    float ny = (pa.y + pb.y) * 0.5f - lh * 0.5f * static_cast<float>(nl.size() - 1) - mid_off(kn);
    for (const std::string& ln : nl) {
      text(dl, ImVec2((pa.x + pb.x) * 0.5f - text_w(ln.c_str(), kn) * 0.5f, ny), kn, rgba(150, 158, 178, c), ln.c_str());
      ny += lh;
    }
  }
  // Full screen: the photo grows from its box to the whole screen over black.
  const float fv = ach_full_f(now);
  if (fv > 0.f && photo != nullptr) {
    const ImVec2 ds = ImGui::GetIO().DisplaySize;
    dl->AddRectFilled(ImVec2(0, 0), ds, rgba(0, 0, 0, 0.94f * fv * a));
    ImVec2 qa, qb, fa, fb;
    ach_fit_rect(pa, pb, photo->w, photo->h, qa, qb);
    ach_fit_rect(ImVec2(0, 0), ds, photo->w, photo->h, fa, fb);
    dl->AddImage(photo->id, ach_lerp(qa, fa, fv), ach_lerp(qb, fb, fv), ImVec2(0, 0), ImVec2(1, 1), rgba(255, 255, 255, a));
    if (click && fv >= 1.f && !g_achFullOut) {
      g_achFullOut = true;
      g_achFullT = now;
      snd(4);
    }
  }
}

void ach_body(ImDrawList* dl, const AuroraRecompMenu& m, const Layout& L, double now, float cA, float dt, bool click) {
  (void)m;
  const float e = ease_out(static_cast<float>(now - g_openTime - 0.12) / 0.28f);
  const float a = cA * e;
  const float dv = ach_detail_f(now);
  ach_list(dl, L, prompt_style(m), now, a * (1.f - dv), dt, click && dv <= 0.f);
  // From its first frame (dv still 0): the list hides that row, the detail draws its card.
  if (g_achDetail >= 0)
    ach_detail(dl, L, now, a, dv, click && dv >= 1.f);
}

// ---- Unlock popup (aurora_ach_unlock_popup): the game's own main menu button (adv_mainmenu main_007,
// "OPTIONS" unselected, from the player's disc: menu_assets.cpp "mm_button") cut in nine around its word
// and stretched: its tab holds "Achievement Unlocked!" in Kimberley, silver in diagonal bands that move;
// the bar holds the badge, the title (Kimberley, blue with a white stroke; scrolls after 1.5 s when it
// does not fit) and the description (Nunito). One size for every unlock; the set's longest description
// fits it. At the bottom centre, ~6 s, one at a time. ----
struct AchPopup {
  uint32_t id = 0;
  std::string title, desc;
  double t0 = -1.0;   // first frame drawn
  double dur = 7.0;
  bool gone = false;  // its achievement opened in the screen (hold D-pad up): off at once
  uint32_t se = 0u;  // its sounds already asked for (g_achStamp bits)
  int style = 0;     // PC Settings > Logros > its style (kAchFull...), taken when it comes up: a change waits for the next
};
std::atomic<uint32_t> g_achStamp{0u};  // the popup's sounds due: 1 stamp, 2 banner, 4 box (runtime plays them)
// Tests (debugHeroes' SH_ACH_LAYER=<k>, set by the runtime with aurora_ach_test_layer; 0 in the game): the
// popup still (3 s in), twice, on black and on white halves of the window, only its layer k: 1 frame,
// 2 face, 3 header outline, 4 header letters, 5 hint, 6 grey badge, 7 colour badge, 8 title stroke,
// 9 title letters.
std::atomic<int> g_achTestLayer{0};
int ach_layer() { return g_achTestLayer.load(std::memory_order_relaxed); }
bool ach_on(int k) { return ach_layer() == 0 || ach_layer() == k; }
// The badge's stamp (as the stages' rank): the grey badge, then the colour one over it from 1.7x and
// -13 degrees, faster and faster, flat on it at kAchLand, a short squash after.
// After the stage results (60 frames a second): the banner in 10 frames (its keys 5), the box from kAchBox
// (keys 2.5 frames), the badge's stamp (keys 10 frames) once the box is drawn; all of it kAchPace times
// slower than the results (theirs flashes by over play), the box's drawing a quarter quicker than that.
constexpr float kAchPace = 1.6f;
constexpr float kAchKey = kAchPace * 5.f / 60.f, kAchBanner = 2.f * kAchKey;
constexpr float kAchBox = kAchPace * 0.30f, kAchBoxKey = kAchPace * 2.5f / 60.f / 1.25f;
constexpr float kAchBoxSides = kAchBox + 3.f * kAchBoxKey;   // top line drawn, sides start
constexpr float kAchBoxBottom = kAchBox + 5.f * kAchBoxKey;  // sides and fill drawn, bottom starts
constexpr float kAchBoxFill = kAchBox + 8.f * kAchBoxKey;    // box drawn, fill and contents start
constexpr float kAchShown = kAchBox + 9.f * kAchBoxKey;      // all of it up: the hold can open it
constexpr float kAchStampKey = kAchPace * 10.f / 60.f;
constexpr float kAchStamp = kAchShown + kAchPace * 0.10f, kAchLand = kAchStamp + kAchStampKey;
constexpr float kAchFadeOut = 0.45f;  // fade out at the end (s)
// The header's wave once its flash is done: a letter's jump (s), the next one's start after it (a quarter
// of the jump: four letters up at once, a broad wave), its height (share of the caps), the rest between
// waves (s).
constexpr float kAchWave0 = kAchBanner + 5.f * kAchKey, kAchWaveJump = 0.24f, kAchWaveStep = 0.25f * kAchWaveJump;
constexpr float kAchWaveH = 0.45f, kAchWavePause = 1.2f;
constexpr float kAchTypeKey = 1.f / 40.f;  // the title typed in: a letter every (s)
// PC Settings > Logros > the popup's style (ach_popup): Completo, the whole one; Reducido, a low strip (a
// smaller badge, the title at its top, the hint under it) with the header over it; Minimalista, the strip with
// the badge, the header in it and the hint; Desactivado, none (the
// unlock is recorded all the same). The strips slide in from the left and back out, their words 0.85 x.
enum : int { kAchFull = 0, kAchReduced, kAchMini, kAchNone };
constexpr float kAchReducedDur = 5.5f, kAchMiniDur = 4.5f;  // the strips up (s)
constexpr float kAchMiniSlide = 0.3f, kAchStripText = 0.85f;  // their slide in or out (s), their words' scale
// Reducido: a title longer than its room scrolls left once, slowly (px a second at 1080p), after a wait and
// with a rest at its end; the strip stays up as long as that takes.
constexpr float kAchScrollSpeed = 36.f, kAchScrollWait = 1.0f, kAchScrollRest = 1.5f;
std::mutex g_achPopupMutex;
std::vector<AchPopup> g_achPopups;

// Words of s that fit maxw at k (Nunito, text_w), one string per line.
std::vector<std::string> ach_wrap(const std::string& s, float k, float maxw) {
  std::vector<std::string> lines;
  std::string cur;
  size_t i = 0;
  while (i < s.size()) {
    const size_t j = std::min(s.find(' ', i), s.size());
    const std::string w = s.substr(i, j - i);
    const std::string next = cur.empty() ? w : cur + " " + w;
    if (!cur.empty() && text_w(next.c_str(), k) > maxw) {
      lines.push_back(cur);
      cur = w;
    } else {
      cur = next;
    }
    i = j + 1;
  }
  if (!cur.empty())
    lines.push_back(cur);
  return lines;
}

// The button (266 x 116 texels): tab rows 19-38 (its slanted end x 94 -> 118), bar rows 37-75 (outer
// edge, bright rim at 42-43 / 70-71, the gradient between), its word only at x ~80-185.
constexpr float kBtnW = 266.f, kBtnH = 116.f;
void btn_piece(ImDrawList* dl, const Tex& t, ImVec2 p0, ImVec2 p1, float x0, float y0, float x1, float y1, ImU32 c) {
  if (p1.x > p0.x && p1.y > p0.y)
    dl->AddImage(t.id, p0, p1, ImVec2(x0 / kBtnW, y0 / kBtnH), ImVec2(x1 / kBtnW, y1 / kBtnH), c);
}

// The popup's design (the mock-up's, in its px; no description, a little narrower): the bar 1300 x
// 290, the tab 754 wide and 71 tall over its left end. The bar's rows follow
// the mock-up's stretch of the button: (bar y, button row) pairs; dark at a quarter down, then navy
// lightening down to the bright rim. A taller bar stretches its dark middle (bar rows 99-167).
constexpr float kPopW = 1300.f, kPopH = 290.f, kPopTabW = 754.f, kPopTabH = 71.f;
constexpr float kPopRows[][2] = {{0, 37},     {6, 39.5f},   {12, 41},     {15, 42},     {18, 43.5f},  {24, 44.5f},
                                 {30, 46.5f}, {39, 48.5f},  {45, 50.5f},  {51, 52},     {59, 53.5f},  {67, 57},
                                 {79, 58},    {99, 59},     {167, 60},    {195, 61.5f}, {209, 62},    {232, 62.7f},
                                 {243, 63.2f}, {249, 64.7f}, {252, 65.9f}, {258, 66.9f}, {264, 68.5f}, {267, 69.8f},
                                 {270, 70.5f}, {273, 71.5f}, {276, 72.3f}, {282, 73.5f}, {287, 75},    {290, 76}};

// The bar (barH design px tall) at a (top left), m = screen px per design px; then the tab (tabW design
// px) over its left end.
void ach_popup_frame(ImDrawList* dl, const Tex& t, ImVec2 a, float m, float tabW, float barH, ImU32 c) {
  // The bar's left end (columns 0-12) at the tab's scale (g a texel): its light rim runs on straight from
  // the tab's, no step where they meet.
  const float g = kPopTabH * m / 18.f;
  const float W = kPopW * m, xl = a.x + 12.f * g, xr = a.x + W - 45.f * m, grow = barH - kPopH;
  auto Y = [&](float y) { return a.y + (y > 99.f ? y + grow : y) * m; };
  for (size_t i = 0; i + 1 < std::size(kPopRows); ++i) {
    const float y0 = Y(kPopRows[i][0]), y1 = Y(kPopRows[i + 1][0]);
    const float v0 = kPopRows[i][1], v1 = kPopRows[i + 1][1];
    const float mx0 = v0 < 39.f ? 200.f : 20.f, mx1 = mx0 + 40.f;  // the top edge's middle: right of the word
    btn_piece(dl, t, ImVec2(a.x, y0), ImVec2(xl, y1), 0.f, v0, 12.f, v1, c);
    btn_piece(dl, t, ImVec2(xl, y0), ImVec2(xr, y1), mx0, v0, mx1, v1, c);
    btn_piece(dl, t, ImVec2(xr, y0), ImVec2(a.x + W, y1), 252.f, v0, 266.f, v1, c);
  }
  // Tab: rows 19-37 above the bar, 37-39.5 down into its top edge (as the bar's first rows);
  // columns 0-40 / 40-60 (stretched) / 60-124 (the slanted end).
  const float x1 = a.x + 40.f * g, x2 = a.x + tabW * m - 64.f * g, xe = a.x + tabW * m;
  for (int r = 0; r < 2; ++r) {
    const float ty0 = r == 0 ? a.y - kPopTabH * m : a.y, ty1 = r == 0 ? a.y : a.y + 6.f * m;
    const float v0 = r == 0 ? 19.f : 37.f, v1 = r == 0 ? 37.f : 39.5f;
    btn_piece(dl, t, ImVec2(a.x, ty0), ImVec2(x1, ty1), 0.f, v0, 40.f, v1, c);
    btn_piece(dl, t, ImVec2(x1, ty0), ImVec2(x2, ty1), 40.f, v0, 60.f, v1, c);
    btn_piece(dl, t, ImVec2(x2, ty0), ImVec2(xe, ty1), 60.f, v0, 124.f, v1, c);
  }
}

// The header's silver (from the design mock-up): grey by the phase along the
// diagonal light, 0-2 in steps of 0.1 (bright, dark trough, bright again); past 2 it mirrors back to the
// trough (reached at 3 and kept), before 0 it keeps the first.
float ach_silver(float d) {
  static constexpr float k[] = {185.f, 181.f, 165.f, 133.f, 98.f, 70.f, 52.f, 42.f, 36.f, 33.f, 32.f,
                                33.f,  37.f,  45.f,  56.f,  76.f, 108.f, 143.f, 175.f, 191.f, 194.f};
  const float p = 10.f * std::clamp(d > 2.f ? 4.f - std::min(d, 3.f) : d, 0.f, 2.f);
  const int i = std::min(19, static_cast<int>(p));
  return k[i] + (k[i + 1] - k[i]) * (p - static_cast<float>(i));
}

// Kimberley lines as two white masks for the popup, made once per text, size and finish: the letters,
// and their outline (kim_stroke). With the HD font at the
// screen's pixels; without it at the popup's texture resolution (block screen px a texel: the user's
// mock-up draws both its words in 2 px blocks, its letters at half its size), brought up to the
// screen as the HUD filter brings the game's art (0 original = nearest, 1 bilinear, 2 scale2x).
struct KimLayers {
  std::string key;                          // what they were made from
  int w = 0, h = 0;                         // the masks' size (screen px)
  ImVec2 org;                               // the first line's top inside them
  ImTextureID tex[2] = {0, 0};              // outline, letters
  uint32_t tw[2] = {0, 0}, th[2] = {0, 0};  // the textures' size (a bigger text makes new ones)
};
KimLayers g_achHead;

// The outline: every point within r (screen px) of the letters' ink, a disc (or a square) round each,
// moved by shift. Made from the ink's distance (Felzenszwalb & Huttenlocher's exact Euclidean distance
// transform, as distance-field text outlines) on a grid 4 x finer than the texels, then each texel the
// share of its cells inside: one smooth edge, no spikes or steps from copies laid at a few offsets.
struct KimStroke {
  float r = 0.f;
  bool square = false;
  ImVec2 shift{0.f, 0.f};
};

// Squared distance to the nearest 0 of f (n values, the rest 1e20): the lower envelope of parabolas.
void edt_1d(const float* f, int n, float* d, int* v, float* z) {
  int k = 0;
  v[0] = 0, z[0] = -1e20f, z[1] = 1e20f;
  for (int q = 1; q < n; ++q) {
    const float fq = f[q] + static_cast<float>(q) * static_cast<float>(q);
    float s = (fq - (f[v[k]] + static_cast<float>(v[k]) * static_cast<float>(v[k]))) / static_cast<float>(2 * (q - v[k]));
    while (s <= z[k]) {
      --k;
      s = (fq - (f[v[k]] + static_cast<float>(v[k]) * static_cast<float>(v[k]))) / static_cast<float>(2 * (q - v[k]));
    }
    ++k;
    v[k] = q, z[k] = s, z[k + 1] = 1e20f;
  }
  k = 0;
  for (int q = 0; q < n; ++q) {
    while (z[k + 1] < static_cast<float>(q))
      ++k;
    d[q] = static_cast<float>((q - v[k]) * (q - v[k])) + f[v[k]];
  }
}

// out (w x h texels): the stroke round letters (w x h, cover 0-1), sc texels a screen px.
void kim_stroke(std::vector<float>& out, const std::vector<float>& letters, int w, int h, float sc, const KimStroke& st) {
  const int S = static_cast<size_t>(w) * static_cast<size_t>(h) > 300000u ? 2 : 4, W = w * S, H = h * S;
  const float fs = static_cast<float>(S), R = st.r * sc * fs;
  auto let = [&](int x, int y) {
    return letters[static_cast<size_t>(std::clamp(y, 0, h - 1)) * static_cast<size_t>(w) + static_cast<size_t>(std::clamp(x, 0, w - 1))];
  };
  std::vector<uint8_t> ink(static_cast<size_t>(W) * static_cast<size_t>(H));  // the letters' shape (cover >= 1/2), bilinear
  for (int Y = 0; Y < H; ++Y)
    for (int X = 0; X < W; ++X) {
      const float u = (static_cast<float>(X) + 0.5f) / fs - 0.5f, v = (static_cast<float>(Y) + 0.5f) / fs - 0.5f;
      const float fu = std::floor(u), fv = std::floor(v), du = u - fu, dv = v - fv;
      const int iu = static_cast<int>(fu), iv = static_cast<int>(fv);
      const float a = (let(iu, iv) * (1.f - du) + let(iu + 1, iv) * du) * (1.f - dv) + (let(iu, iv + 1) * (1.f - du) + let(iu + 1, iv + 1) * du) * dv;
      ink[static_cast<size_t>(Y) * static_cast<size_t>(W) + static_cast<size_t>(X)] = a >= 0.5f ? 1u : 0u;
    }
  std::vector<uint8_t> on(ink.size(), 0u);
  if (st.square) {  // a box of half side R: runs along the rows, then the columns
    const int Ri = static_cast<int>(std::lround(R));
    std::vector<uint8_t> t(ink.size(), 0u);
    std::vector<int> c(static_cast<size_t>(std::max(W, H)) + 1u);
    for (int Y = 0; Y < H; ++Y) {
      for (int X = 0; X < W; ++X)
        c[static_cast<size_t>(X) + 1u] = c[static_cast<size_t>(X)] + ink[static_cast<size_t>(Y) * static_cast<size_t>(W) + static_cast<size_t>(X)];
      for (int X = 0; X < W; ++X)
        t[static_cast<size_t>(Y) * static_cast<size_t>(W) + static_cast<size_t>(X)] =
            c[static_cast<size_t>(std::min(W, X + Ri + 1))] > c[static_cast<size_t>(std::max(0, X - Ri))] ? 1u : 0u;
    }
    for (int X = 0; X < W; ++X) {
      for (int Y = 0; Y < H; ++Y)
        c[static_cast<size_t>(Y) + 1u] = c[static_cast<size_t>(Y)] + t[static_cast<size_t>(Y) * static_cast<size_t>(W) + static_cast<size_t>(X)];
      for (int Y = 0; Y < H; ++Y)
        on[static_cast<size_t>(Y) * static_cast<size_t>(W) + static_cast<size_t>(X)] =
            c[static_cast<size_t>(std::min(H, Y + Ri + 1))] > c[static_cast<size_t>(std::max(0, Y - Ri))] ? 1u : 0u;
    }
  } else {  // a disc of radius R: the exact distance, columns then rows
    const size_t n = static_cast<size_t>(std::max(W, H));
    std::vector<float> g(ink.size()), f(n), d(n), z(n + 1u);
    std::vector<int> v(n);
    for (size_t i = 0; i < ink.size(); ++i)
      g[i] = ink[i] != 0u ? 0.f : 1e20f;
    for (int X = 0; X < W; ++X) {
      for (int Y = 0; Y < H; ++Y)
        f[static_cast<size_t>(Y)] = g[static_cast<size_t>(Y) * static_cast<size_t>(W) + static_cast<size_t>(X)];
      edt_1d(f.data(), H, d.data(), v.data(), z.data());
      for (int Y = 0; Y < H; ++Y)
        g[static_cast<size_t>(Y) * static_cast<size_t>(W) + static_cast<size_t>(X)] = d[static_cast<size_t>(Y)];
    }
    for (int Y = 0; Y < H; ++Y) {
      float* row = &g[static_cast<size_t>(Y) * static_cast<size_t>(W)];
      std::copy(row, row + W, f.begin());
      edt_1d(f.data(), W, row, v.data(), z.data());
    }
    for (size_t i = 0; i < g.size(); ++i)
      on[i] = g[i] <= R * R ? 1u : 0u;
  }
  const int dx = static_cast<int>(std::lround(st.shift.x * sc * fs)), dy = static_cast<int>(std::lround(st.shift.y * sc * fs));
  out.assign(static_cast<size_t>(w) * static_cast<size_t>(h), 0.f);
  for (int y = 0; y < h; ++y)
    for (int x = 0; x < w; ++x) {
      int n = 0;
      for (int j = 0; j < S; ++j)
        for (int i = 0; i < S; ++i) {
          const int X = x * S + i - dx, Y = y * S + j - dy;
          n += X >= 0 && Y >= 0 && X < W && Y < H ? on[static_cast<size_t>(Y) * static_cast<size_t>(W) + static_cast<size_t>(X)] : 0;
        }
      out[static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x)] = static_cast<float>(n) / (fs * fs);
    }
}

// The layers at whole px o (masks 1:1): the outline coloured by col(x, y) at the corners of 8 x 3 px
// cells (graded) or flat, the letters white; alpha al.
template <class Col>
void kim_layers_draw(ImDrawList* dl, const KimLayers& L, ImVec2 o, float al, bool graded, Col&& col, bool outl = true,
                     bool lett = true) {
  const float W = static_cast<float>(L.w), Hh = static_cast<float>(L.h);
  const ImVec2 um(W / static_cast<float>(L.tw[0]), Hh / static_cast<float>(L.th[0]));
  const ImU32 al8 = ImU32(std::clamp(al, 0.f, 1.f) * 255.f + 0.5f) << IM_COL32_A_SHIFT;
  if (!outl) {
  } else if (!graded) {
    dl->AddImage(L.tex[0], o, ImVec2(o.x + W, o.y + Hh), ImVec2(0.f, 0.f), um, (col(o.x, o.y) & ~IM_COL32_A_MASK) | al8);
  } else {
    const int cols = std::max(1, static_cast<int>(std::ceil(W / 8.f))), rows = std::max(1, static_cast<int>(std::ceil(Hh / 3.f)));
    const int v0 = dl->VtxBuffer.Size;
    for (int j = 0; j < rows; ++j)
      for (int i = 0; i < cols; ++i) {
        const float fx0 = static_cast<float>(i) / static_cast<float>(cols), fx1 = static_cast<float>(i + 1) / static_cast<float>(cols);
        const float fy0 = static_cast<float>(j) / static_cast<float>(rows), fy1 = static_cast<float>(j + 1) / static_cast<float>(rows);
        dl->AddImage(L.tex[0], ImVec2(o.x + W * fx0, o.y + Hh * fy0), ImVec2(o.x + W * fx1, o.y + Hh * fy1),
                     ImVec2(um.x * fx0, um.y * fy0), ImVec2(um.x * fx1, um.y * fy1), IM_COL32_WHITE);
      }
    for (int i = v0; i < dl->VtxBuffer.Size; ++i) {
      ImDrawVert& v = dl->VtxBuffer[i];
      v.col = (col(v.pos.x, v.pos.y) & ~IM_COL32_A_MASK) | al8;
    }
  }
  if (lett)
    dl->AddImage(L.tex[1], o, ImVec2(o.x + W, o.y + Hh), ImVec2(0.f, 0.f),
               ImVec2(W / static_cast<float>(L.tw[1]), Hh / static_cast<float>(L.th[1])), (IM_COL32_WHITE & ~IM_COL32_A_MASK) | al8);
}

// The bar's face (from the design mock-up): navy (0, 75, 175) at its top and bottom edges,
// black across the middle; 400 rows, each half eased through 13 stops over its first 154. Over the
// button's own face (design 27,20 - 1273,270, corners 5), one strip per screen row.
void ach_popup_face(ImDrawList* dl, ImVec2 a, float m, float al) {
  static constexpr float kStops[][2] = {{75, 175}, {72, 164}, {68, 152}, {63, 144}, {56, 136}, {50, 128}, {44, 119},
                                        {38, 102}, {32, 85},  {26, 68},  {19, 51},  {13, 35},  {0, 0}};
  const float x0 = a.x + 27.f * m, x1 = a.x + (kPopW - 27.f) * m, y0 = a.y + 20.f * m, y1 = a.y + 270.f * m;
  const float rad = 5.f * m;
  for (float Y = std::floor(y0); Y < y1; Y += 1.f) {
    const float top = std::max(Y, y0), bot = std::min(Y + 1.f, y1);
    if (bot <= top)
      continue;
    const float yc = 0.5f * (top + bot);
    const int row = std::clamp(static_cast<int>((yc - y0) / (y1 - y0) * 400.f), 0, 399);
    const int k = row < 200 ? row : 399 - row;
    const float p = 12.f * (1.f - std::pow(std::max(0.f, 1.f - static_cast<float>(k) / 154.f), 1.85f));
    const int i = std::min(11, static_cast<int>(p));
    const float f = p - static_cast<float>(i);
    const int g = static_cast<int>(std::lround(kStops[i][0] + f * (kStops[i + 1][0] - kStops[i][0])));
    const int b = static_cast<int>(std::lround(kStops[i][1] + f * (kStops[i + 1][1] - kStops[i][1])));
    const float dy = std::min(yc - y0, y1 - yc);
    const float in = dy < rad ? rad - std::sqrt(std::max(0.f, rad * rad - (rad - dy) * (rad - dy))) : 0.f;
    dl->AddRectFilled(ImVec2(x0 + in, top), ImVec2(x1 - in, bot), rgba(0, g, b, al));
  }
}

// Words of s that fit maxw (wf: a string's width), one string per line.
template <class Wf>
std::vector<std::string> words_wrap(const std::string& s, float maxw, Wf&& wf) {
  std::vector<std::string> lines;
  std::string cur;
  size_t i = 0;
  while (i < s.size()) {
    const size_t j = std::min(s.find(' ', i), s.size());
    const std::string w = s.substr(i, j - i);
    const std::string next = cur.empty() ? w : cur + " " + w;
    if (!cur.empty() && wf(next.c_str()) > maxw) {
      lines.push_back(cur);
      cur = w;
    } else {
      cur = next;
    }
    i = j + 1;
  }
  if (!cur.empty())
    lines.push_back(cur);
  return lines;
}

// lines cut to n: the last one takes the rest and ends in "…" where it reaches maxw (w = width of a
// string at the size used).
template <class Wf>
void ach_fit(std::vector<std::string>& lines, size_t n, float maxw, Wf&& w) {
  if (lines.size() <= n || n == 0)
    return;
  std::string l = lines[n - 1];
  for (size_t i = n; i < lines.size(); ++i)
    l += " " + lines[i];
  lines.resize(n);
  static const std::string kDots = "\xE2\x80\xA6";
  while (!l.empty() && w((l + kDots).c_str()) > maxw) {
    size_t k = l.size() - 1;
    while (k > 0 && (static_cast<unsigned char>(l[k]) & 0xC0u) == 0x80u)
      --k;  // whole UTF-8 characters
    l.resize(k);
  }
  while (!l.empty() && (l.back() == ' ' || l.back() == ',' || l.back() == '.'))
    l.pop_back();
  lines[n - 1] = l + kDots;
}

// An unlock's popup: the game's main menu button (main_007, read from the disc) cut around its word,
// its face a navy-black gradient, "Achievement Unlocked!" in silver Kimberley on its tab (at the
// game's words' resolution without the HD font), the badge (the bar's height holds it) and the title beside it
// (two lines at most). Its description: hold D-pad up for the achievements screen (runtime
// retroachievements.cpp; the hint shows where it can open). Bottom left, 689 px wide at 1080p.
// px0, pw: the game picture across the window (4:3: between the side bars).
// Pixel art of the popup with the Original HUD filter (nearest, as the HUD): a picture made k times
// bigger texel by texel on the CPU (once), drawn 1:1 at whole px: every texel k x k screen px, none
// wider than another (no pixel warping), whatever ImGui's sampler. fit_w x fit_h > 0: the picture
// first brought to that size by area (premultiplied), the user's card and the badge to their
// slots on the grid. Kept per key.
// Nearest, as the HUD with the Original filter (crisp at any scale): screen px x, k px a texel, to the
// texel it shows (its centre: texel i at i, for the bilinear sampling below).
float near_at(float x, float k) { return std::floor((x + 0.5f) / k); }

struct PxTex {
  ImTextureID id = 0;
  int w = 0, h = 0;
};
const PxTex* px_tex(const std::string& key, const Tex& t, float k, int fit_w = 0, int fit_h = 0) {
  static std::map<std::string, PxTex> s_px;
  if (t.state != 2 || t.rgba == nullptr || k <= 0.f)
    return nullptr;
  if (auto it = s_px.find(key); it != s_px.end())
    return &it->second;
  const int sw = static_cast<int>(t.w), sh = static_cast<int>(t.h);
  const int bw = fit_w > 0 ? fit_w : sw, bh = fit_h > 0 ? fit_h : sh;
  std::vector<float> base(static_cast<size_t>(bw) * static_cast<size_t>(bh) * 4u, 0.f);
  const float fx = static_cast<float>(sw) / static_cast<float>(bw), fy = static_cast<float>(sh) / static_cast<float>(bh);
  for (int y = 0; y < bh; ++y)
    for (int x = 0; x < bw; ++x) {
      const float x0 = static_cast<float>(x) * fx, x1 = x0 + fx, y0 = static_cast<float>(y) * fy, y1 = y0 + fy;
      float acc[4] = {}, wsum = 0.f;
      for (int sy = static_cast<int>(y0); static_cast<float>(sy) < y1 && sy < sh; ++sy)
        for (int sx = static_cast<int>(x0); static_cast<float>(sx) < x1 && sx < sw; ++sx) {
          const float w = (std::min(x1, static_cast<float>(sx + 1)) - std::max(x0, static_cast<float>(sx))) *
                          (std::min(y1, static_cast<float>(sy + 1)) - std::max(y0, static_cast<float>(sy)));
          const uint8_t* p = &t.rgba[(static_cast<size_t>(sy) * static_cast<size_t>(sw) + static_cast<size_t>(sx)) * 4u];
          const float a = static_cast<float>(p[3]) / 255.f;
          for (int c = 0; c < 3; ++c)
            acc[c] += static_cast<float>(p[c]) * a * w;
          acc[3] += a * w, wsum += w;
        }
      float* o = &base[(static_cast<size_t>(y) * static_cast<size_t>(bw) + static_cast<size_t>(x)) * 4u];
      const float a = wsum > 0.f ? acc[3] / wsum : 0.f;
      for (int c = 0; c < 3; ++c)
        o[c] = acc[3] > 0.f ? acc[c] / acc[3] : 0.f;
      o[3] = a * 255.f;
    }
  PxTex r;
  r.w = static_cast<int>(std::lround(static_cast<float>(bw) * k)), r.h = static_cast<int>(std::lround(static_cast<float>(bh) * k));
  std::vector<uint8_t> px(static_cast<size_t>(r.w) * static_cast<size_t>(r.h) * 4u);
  auto texel = [&](int x, int y) {
    return &base[(static_cast<size_t>(std::clamp(y, 0, bh - 1)) * static_cast<size_t>(bw) + static_cast<size_t>(std::clamp(x, 0, bw - 1))) * 4u];
  };
  for (int y = 0; y < r.h; ++y)
    for (int x = 0; x < r.w; ++x) {  // nearest (the sampling's weights 0 / 1), premultiplied
      const float u = near_at(static_cast<float>(x), k), v = near_at(static_cast<float>(y), k);
      const float fu = std::floor(u), fv = std::floor(v), du = u - fu, dv = v - fv;
      const int iu = static_cast<int>(fu), iv = static_cast<int>(fv);
      const float* q[4] = {texel(iu, iv), texel(iu + 1, iv), texel(iu, iv + 1), texel(iu + 1, iv + 1)};
      const float wq[4] = {(1.f - du) * (1.f - dv), du * (1.f - dv), (1.f - du) * dv, du * dv};
      float acc[4] = {};
      for (int j = 0; j < 4; ++j) {
        for (int c = 0; c < 3; ++c)
          acc[c] += q[j][c] * q[j][3] * wq[j];
        acc[3] += q[j][3] * wq[j];
      }
      uint8_t* o = &px[(static_cast<size_t>(y) * static_cast<size_t>(r.w) + static_cast<size_t>(x)) * 4u];
      for (int c = 0; c < 3; ++c)
        o[c] = static_cast<uint8_t>(std::lround(std::clamp(acc[3] > 0.f ? acc[c] / acc[3] : 0.f, 0.f, 255.f)));
      o[3] = static_cast<uint8_t>(std::lround(std::clamp(acc[3], 0.f, 255.f)));
    }
  r.id = aurora_imgui_add_texture(static_cast<uint32_t>(r.w), static_cast<uint32_t>(r.h), px.data());
  return &(s_px[key] = r);
}

// The game's own lettering (sonic_font: the disc's sonic_e.prs, corrected, built at start by the runtime's
// disc_font.cpp; 16 x 16 cells of 24 x 24, latin-1 code = cell, row 384 red = advance): s as one white
// picture, its caps on rows 5-20.
const Tex* sonic_text(const std::string& s) {
  const Tex& at = image("sonic_font");
  if (at.state != 2 || at.rgba == nullptr || at.w < 384.f || at.h < 385.f)
    return nullptr;
  struct Pic {
    std::vector<uint8_t> px;
    Tex t;
  };
  static std::map<std::string, Pic> cache;
  if (const auto it = cache.find(s); it != cache.end())
    return &it->second.t;
  const int aw = static_cast<int>(at.w);
  auto adv = [&](unsigned cp) { return static_cast<int>(at.rgba[(384u * static_cast<unsigned>(aw) + cp) * 4u]); };
  std::vector<unsigned> cps;
  for (const char* q = s.c_str(); *q != 0;) {
    const unsigned cp = ach_cp(q);
    if (cp == 0x2026)  // "…" (a cut title): three full stops
      cps.insert(cps.end(), 3, '.');
    else
      cps.push_back(cp == 0xA0 ? ' ' : cp < 256u ? cp : '?');
  }
  int w = 0;
  for (unsigned cp : cps)
    w += adv(cp);
  Pic& p = cache[s];
  p.px.assign(static_cast<size_t>(std::max(w, 1)) * 24u * 4u, 0);
  int x = 0;
  for (unsigned cp : cps) {
    const int cx = static_cast<int>(cp % 16u) * 24, cy = static_cast<int>(cp / 16u) * 24, a = adv(cp);
    for (int y = 0; y < 24; ++y)
      for (int gx = 0; gx < 24 && x + gx < w; ++gx) {
        const uint8_t v = at.rgba[(static_cast<size_t>(cy + y) * static_cast<size_t>(aw) + static_cast<size_t>(cx + gx)) * 4u + 3u];
        uint8_t* d = &p.px[(static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x + gx)) * 4u];
        if (v > d[3])
          d[0] = d[1] = d[2] = 255, d[3] = v;
      }
    x += a;
  }
  p.t.state = 2, p.t.w = static_cast<float>(std::max(w, 1)), p.t.h = 24.f, p.t.rgba = p.px.data();
  return &p.t;
}

// Width of s in the game's lettering, in its texels (0 without the atlas).
float sonic_w(const char* s) {
  const Tex& at = image("sonic_font");
  if (at.state != 2 || at.rgba == nullptr || at.w < 384.f || at.h < 385.f)
    return 0.f;
  int w = 0;
  for (const char* q = s; *q != 0;) {
    unsigned cp = ach_cp(q);
    const int n = cp == 0x2026 ? 3 : 1;
    cp = cp == 0x2026 ? '.' : cp == 0xA0 ? ' ' : cp < 256u ? cp : '?';
    w += n * at.rgba[(384u * static_cast<unsigned>(at.w) + cp) * 4u];
  }
  return static_cast<float>(w);
}

// The masks (lw x lh texels) as the layers' textures at the screen's size, block screen px a texel,
// as the HUD filter brings the game's art: Original nearest (each screen px its texel), bilinear, or
// the game's own scale2x then bilinear.
const KimLayers* layers_finish(KimLayers& L, std::vector<float>& outline, std::vector<float>& letters, int lw, int lh,
                               float block, int filter) {
  const std::vector<float>* m[2] = {&outline, &letters};
  // scale2x: the game's own upscale (the runtime's gxcore) of each mask, then bilinear from it.
  std::vector<float> up[2];
  int uw = lw, uh = lh, uf = 1;
  const AuroraMenuAssets* as = g_assets.load();
  if (filter == 2 && as != nullptr && as->upscale_ui != nullptr) {
    uw = lw * 4, uh = lh * 4, uf = 4;
    std::vector<uint8_t> lo(static_cast<size_t>(lw) * static_cast<size_t>(lh) * 4u), hi(static_cast<size_t>(uw) * static_cast<size_t>(uh) * 4u);
    for (int k = 0; k < 2; ++k) {
      for (size_t i = 0; i < m[k]->size(); ++i) {
        lo[i * 4u] = lo[i * 4u + 1u] = lo[i * 4u + 2u] = 255u;
        lo[i * 4u + 3u] = static_cast<uint8_t>(std::lround(std::clamp((*m[k])[i], 0.f, 1.f) * 255.f));
      }
      as->upscale_ui(lo.data(), static_cast<uint32_t>(lw), static_cast<uint32_t>(lh), hi.data());
      up[k].resize(static_cast<size_t>(uw) * static_cast<size_t>(uh));
      for (size_t i = 0; i < up[k].size(); ++i)
        up[k][i] = static_cast<float>(hi[i * 4u + 3u]) / 255.f;
      m[k] = &up[k];
    }
  }
  const float tb = block / static_cast<float>(uf);  // screen px per texel of m
  auto at = [&](const std::vector<float>& v, int x, int y) {
    return v[static_cast<size_t>(std::clamp(y, 0, uh - 1)) * static_cast<size_t>(uw) + static_cast<size_t>(std::clamp(x, 0, uw - 1))];
  };
  // Original: nearest, as the HUD (each screen px its texel, no mixing), at any scale.
  const bool nearest = filter == 0;
  for (int k = 0; k < 2; ++k) {
    if (L.tex[k] == 0 || static_cast<uint32_t>(L.w) > L.tw[k] || static_cast<uint32_t>(L.h) > L.th[k]) {
      L.tw[k] = (static_cast<uint32_t>(L.w) + 63u) & ~63u, L.th[k] = (static_cast<uint32_t>(L.h) + 15u) & ~15u;
      L.tex[k] = 0;  // the old one (smaller) is left: a new window size or language, seldom
    }
    std::vector<uint8_t> px(static_cast<size_t>(L.tw[k]) * L.th[k] * 4u, 0u);
    for (int y = 0; y < L.h; ++y)
      for (int x = 0; x < L.w; ++x) {
        float a;
        {  // bilinear, texel centres aligned; Original: nearest (as the HUD)
          const float u = nearest ? near_at(static_cast<float>(x), tb) : (static_cast<float>(x) + 0.5f) / tb - 0.5f;
          const float v = nearest ? near_at(static_cast<float>(y), tb) : (static_cast<float>(y) + 0.5f) / tb - 0.5f;
          const float fu = std::floor(u), fv = std::floor(v), du = u - fu, dv = v - fv;
          const int iu = static_cast<int>(fu), iv = static_cast<int>(fv);
          a = (at(*m[k], iu, iv) * (1.f - du) + at(*m[k], iu + 1, iv) * du) * (1.f - dv) +
              (at(*m[k], iu, iv + 1) * (1.f - du) + at(*m[k], iu + 1, iv + 1) * du) * dv;
        }
        const int a8 = static_cast<int>(std::lround(std::clamp(a, 0.f, 1.f) * 255.f));
        uint8_t* o = &px[(static_cast<size_t>(y) * L.tw[k] + static_cast<size_t>(x)) * 4u];
        o[0] = o[1] = o[2] = 255u, o[3] = static_cast<uint8_t>(a8);
      }
    if (L.tex[k] == 0 || !aurora_imgui_update_texture(L.tex[k], L.tw[k], L.th[k], px.data()))
      L.tex[k] = aurora_imgui_add_texture(L.tw[k], L.th[k], px.data());
  }
  return &L;
}

// The popup's words in the game's own lettering (sonic_text: 24-texel cells, caps on rows kSonicCap to
// kSonicCap + kSonicCapH - 1, accents above, descenders below), a line every pitch texels, over the
// outline st (screen px); tx screen px a texel. L.org: the first line's cap top left in the masks.
constexpr int kSonicCell = 24, kSonicCap = 6, kSonicCapH = 14, kSonicPitch = 20;
const KimLayers* sonic_layers(KimLayers& L, const std::vector<std::string>& lines, int pitch, const KimStroke& st, float tx,
                              int filter) {
  if (lines.empty() || tx <= 0.f)
    return nullptr;
  std::vector<const Tex*> pics;
  int ww = 0;
  for (const std::string& l : lines) {
    const Tex* pic = sonic_text(l);
    if (pic == nullptr)
      return nullptr;
    pics.push_back(pic);
    ww = std::max(ww, static_cast<int>(pic->w));
  }
  std::string key;
  for (const std::string& l : lines)
    key += l + '\n';
  char nums[96];
  std::snprintf(nums, sizeof nums, "%d|%.4f|%d|%.4f|%d|%.4f|%.4f", pitch, tx, filter, st.r, st.square ? 1 : 0, st.shift.x,
                st.shift.y);
  key += nums;
  if (L.tex[0] != 0 && L.key == key)
    return &L;
  // Room for the outline round the cells (its reach and shift), and a texel's play.
  const int pad = static_cast<int>(std::ceil((st.r + std::max(std::fabs(st.shift.x), std::fabs(st.shift.y))) / tx)) + 2;
  const int lw = ww + 2 * pad, lh = pitch * static_cast<int>(lines.size() - 1u) + kSonicCell + 2 * pad;
  std::vector<float> letters(static_cast<size_t>(lw) * static_cast<size_t>(lh), 0.f), outline(letters.size(), 0.f);
  for (size_t i = 0; i < pics.size(); ++i) {
    const int pw = static_cast<int>(pics[i]->w), y0 = pad + pitch * static_cast<int>(i);
    for (int y = 0; y < kSonicCell; ++y)
      for (int x = 0; x < pw; ++x)
        letters[static_cast<size_t>(y0 + y) * static_cast<size_t>(lw) + static_cast<size_t>(pad + x)] =
            static_cast<float>(pics[i]->rgba[(static_cast<size_t>(y) * static_cast<size_t>(pw) + static_cast<size_t>(x)) * 4u + 3u]) / 255.f;
  }
  // The outline from the letters' ink, its edge in 16ths (4 x 4 samples a texel); the letters as they are.
  kim_stroke(outline, letters, lw, lh, 1.f / tx, st);
  for (float& a : outline)
    a = std::round(a * 16.f) / 16.f;
  L.key = key;
  L.org = ImVec2(static_cast<float>(pad) * tx, static_cast<float>(pad + kSonicCap) * tx);
  L.w = static_cast<int>(std::ceil(static_cast<float>(lw) * tx));
  L.h = static_cast<int>(std::ceil(static_cast<float>(lh) * tx));
  return layers_finish(L, outline, letters, lw, lh, tx, filter);
}

// The popup's words in the HD lettering (Fuente HD: ArchangelFont, drawn by the runtime at the screen's
// pixels): the frame of sonic_layers (caps cap px high, a line every pitch px, L.org the first line's cap
// top left), the letters smooth at any size instead of the game's texels.
// Letters kHdTrack of the caps' height further apart than the font sets them: room for the outline and the
// header's offset shadow between them, as the game's lettering leaves.
constexpr float kHdTrack = 0.05f;
constexpr float kHdPitch = 22.f;             // texels a line (the game's 20): its descenders run deeper
constexpr float kPopScale = 0.53f;           // popup width as a share of its 1300 px design
constexpr float kPi = 3.14159265f;
constexpr float kDegToRad = 0.0174533f;
constexpr int kTitleLines = 3;
constexpr size_t kMaxTitleGlyphs = 96;
constexpr ImU32 kTitleBlue = IM_COL32(0, 21, 255, 255);
bool hd_line(const std::string& s, float cap, AuroraMenuMask& m) {
  const AuroraMenuAssets* as = g_assets.load();
  return as != nullptr && as->hd_line != nullptr && as->hd_line(s.c_str(), cap, kHdTrack * cap, &m);
}

// Width of s in the HD lettering (screen px; 0 without it).
float hd_w(const char* s, float cap) {
  AuroraMenuMask m{};
  return hd_line(s, cap, m) ? m.adv : 0.f;
}

const KimLayers* hd_layers(KimLayers& L, const std::vector<std::string>& lines, float cap, float pitch, const KimStroke& st) {
  if (lines.empty() || !(cap > 0.f))
    return nullptr;
  std::vector<AuroraMenuMask> ms(lines.size());
  float pen = 0.f;
  for (size_t i = 0; i < lines.size(); ++i) {
    if (!hd_line(lines[i], cap, ms[i]))
      return nullptr;
    pen = std::max(pen, ms[i].pen_x);
  }
  std::string key = "hd";
  for (const std::string& l : lines)
    key += l + '\n';
  char nums[96];
  std::snprintf(nums, sizeof nums, "%.4f|%.4f|%.4f|%d|%.4f|%.4f", cap, pitch, st.r, st.square ? 1 : 0, st.shift.x, st.shift.y);
  key += nums;
  if (L.tex[0] != 0 && L.key == key)
    return &L;
  // The lines' pens one under the other, room round them for the outline (its reach and shift).
  const int pad = static_cast<int>(std::ceil(st.r + std::max(std::fabs(st.shift.x), std::fabs(st.shift.y)))) + 2;
  const int p0 = static_cast<int>(std::ceil(pen));
  int lw = 0, lh = 0;
  for (size_t i = 0; i < ms.size(); ++i) {
    lw = std::max(lw, p0 - static_cast<int>(ms[i].pen_x) + static_cast<int>(ms[i].w));
    lh = std::max(lh, static_cast<int>(std::lround(pitch * static_cast<float>(i))) + static_cast<int>(ms[i].h));
  }
  lw += 2 * pad, lh += 2 * pad;
  std::vector<float> letters(static_cast<size_t>(lw) * static_cast<size_t>(lh), 0.f), outline(letters.size(), 0.f);
  for (size_t i = 0; i < ms.size(); ++i) {
    const int ox = pad + p0 - static_cast<int>(ms[i].pen_x), oy = pad + static_cast<int>(std::lround(pitch * static_cast<float>(i)));
    for (uint32_t y = 0; y < ms[i].h; ++y)
      for (uint32_t x = 0; x < ms[i].w; ++x) {
        float& d = letters[static_cast<size_t>(oy + static_cast<int>(y)) * static_cast<size_t>(lw) + static_cast<size_t>(ox + static_cast<int>(x))];
        d = std::max(d, static_cast<float>(ms[i].alpha[static_cast<size_t>(y) * ms[i].w + x]) / 255.f);
      }
  }
  kim_stroke(outline, letters, lw, lh, 1.f, st);
  L.key = key;
  L.org = ImVec2(static_cast<float>(pad + p0), static_cast<float>(pad) + ms[0].cap_top);
  L.w = lw, L.h = lh;
  return layers_finish(L, outline, letters, lw, lh, 1.f, 1);
}

// The list's description box title: the game's lettering (the disc's font) or, with Fuente HD, ArchangelFont,
// yellow over a thin black outline, as the popup's header. at: the caps' top left, tx: screen px a texel
// (caps kSonicCapH texels high), cut to maxW with "…". Returns the caps' bottom (screen y), 0 without the lettering.
KimLayers g_achDescHead;
float ach_desc_title(ImDrawList* dl, ImVec2 at, float tx, const std::string& title, float maxW, float al) {
  const float capPx = static_cast<float>(kSonicCapH) * tx;
  const bool hdl = g_achHd && hd_w("H", capPx) > 0.f;
  if (!hdl && sonic_text("A") == nullptr)
    return 0.f;
  auto wf = [&](const char* q) { return hdl ? hd_w(q, capPx) : sonic_w(q) * tx; };
  std::string t = title;
  if (wf(t.c_str()) > maxW) {
    static const std::string kDots = "\xE2\x80\xA6";
    while (!t.empty() && wf((t + kDots).c_str()) > maxW) {
      size_t k = t.size() - 1;
      while (k > 0 && (static_cast<unsigned char>(t[k]) & 0xC0u) == 0x80u)
        --k;  // whole UTF-8 characters
      t.resize(k);
    }
    while (!t.empty() && (t.back() == ' ' || t.back() == ',' || t.back() == '.'))
      t.pop_back();
    t += kDots;
  }
  const KimStroke st{0.5f * tx, false, ImVec2(0.f, 0.f)};
  const KimLayers* H = hdl ? hd_layers(g_achDescHead, {t}, capPx, kHdPitch * tx, st)
                           : sonic_layers(g_achDescHead, {t}, kSonicPitch, st, tx, g_achHudFilter);
  if (H == nullptr)
    return 0.f;
  const ImVec2 o(std::round(at.x - H->org.x), std::round(at.y - H->org.y));
  kim_layers_draw(dl, *H, o, al, false, [](float, float) { return IM_COL32(0, 0, 0, 255); }, true, false);
  dl->AddImage(H->tex[1], o, ImVec2(o.x + static_cast<float>(H->w), o.y + static_cast<float>(H->h)), ImVec2(0.f, 0.f),
               ImVec2(static_cast<float>(H->w) / static_cast<float>(H->tw[1]), static_cast<float>(H->h) / static_cast<float>(H->th[1])),
               rgba(255, 215, 60, al));
  return at.y + capPx;
}

void ach_unlock_frame(ImDrawList* dl, ImVec2 ds, float px0, float pw, double now, bool hd, int filter, int style) {
  AchPopup p;
  {
    std::lock_guard lk{g_achPopupMutex};
    for (;;) {
      while (!g_achPopups.empty() &&
             (g_achPopups.front().gone ||
              (g_achPopups.front().t0 >= 0.0 && now - g_achPopups.front().t0 > g_achPopups.front().dur)))
        g_achPopups.erase(g_achPopups.begin());
      if (g_achPopups.empty()) {
        g_achPopupShown = 0;
        return;
      }
      AchPopup& f = g_achPopups.front();
      if (f.t0 >= 0.0)
        break;
      // Up now: the style it keeps to its end (Desactivado: none, the next one).
      f.style = ach_layer() != 0 ? kAchFull : style;
      if (f.style == kAchNone) {
        f.gone = true;
        continue;
      }
      f.t0 = now;
      if (f.style == kAchReduced || f.style == kAchMini)
        f.dur = f.style == kAchReduced ? kAchReducedDur : kAchMiniDur;
      break;
    }
    p = g_achPopups.front();
  }
  const bool reduced = p.style == kAchReduced, mini = p.style == kAchMini, slides = reduced || mini;
  // The stage results' art from the player's disc (resultA_disp.one): 005 the boxes' blue line, 007 their
  // fill, 003 MISSION CLEAR (its yellow, top to bottom), 023 the rank's box.
  const Tex &ln = image("res_005"), &fl = image("res_007"), &bn = image("res_003"), &rk = image("res_023");
  if (ln.state != 2 || ln.rgba == nullptr) {
    g_achPopupShown = 0;
    return;  // not read yet (or no disc file): nothing to draw it with
  }
  const float t = ach_layer() != 0 ? 3.f : static_cast<float>(now - p.t0);
  // Its sounds, the results' own: the banner in, the box drawn, the stamp (half way down, as the rank's).
  auto cue = [&](uint32_t bit, float at) {
    if ((p.se & bit) != 0u || t < at)
      return;
    std::lock_guard lk{g_achPopupMutex};
    if (!g_achPopups.empty() && g_achPopups.front().id == p.id && (g_achPopups.front().se & bit) == 0u) {
      g_achPopups.front().se |= bit;
      g_achStamp |= bit;
    }
  };
  if (slides) {  // the stamp's sound as it comes in, the banner's with its header
    cue(1u, 0.f);
    cue(2u, kAchMiniSlide);
  } else if (ach_layer() == 0) {
    cue(2u, 0.f);
    cue(4u, kAchBox);
    cue(1u, (kAchStamp + kAchLand) * 0.5f);
  }
  // Out: the whole one fades, the strip slides away.
  const float end = static_cast<float>(p.dur) - (slides ? kAchMiniSlide : kAchFadeOut);
  const float al = slides ? 1.f : std::clamp((static_cast<float>(p.dur) - t) / kAchFadeOut, 0.f, 1.f);
  g_achPopupShown = t >= (slides ? kAchMiniSlide : kAchShown) && t < end ? p.id : 0u;  // fully up
  if (al <= 0.f)
    return;

  // 827 px wide at 1080p, the same share of the window's height at every size, fitted to its width.
  const float umax = pw * 0.9f / (kPopW * kPopScale);
  const float u = std::min(1.2f * ds.y / 1080.f, umax);
  // The words are the game's lettering, pixel art: tu of u a texel. Original HUD filter: nearest (as the
  // HUD); Bilinear: smooth.
  const bool pxart = filter == 0, sonic = sonic_text("A") != nullptr;
  constexpr float tu = 0.7f;
  const float ts = slides ? kAchStripText : 1.f;
  const float tx = u / tu * ts;  // screen px a texel of the lettering
  // Fuente HD: the words in the HD lettering, caps as tall as the game's (kSonicCapH texels), smooth.
  const float capPx = static_cast<float>(kSonicCapH) * tx;
  const bool hdl = hd && hd_w("H", capPx) > 0.f;
  const float pitchPx = (hdl ? kHdPitch : static_cast<float>(kSonicPitch)) * tx;
  auto line_w = [&](const char* q) { return hdl ? hd_w(q, capPx) : sonic_w(q) * tx; };
  auto layers = [&](KimLayers& K, const std::vector<std::string>& ls, const KimStroke& st) {
    return hdl ? hd_layers(K, ls, capPx, kHdPitch * tx, st) : sonic_layers(K, ls, kSonicPitch, st, tx, filter);
  };
  const float W = kPopW * kPopScale * u;
  const float G = W / 512.f;  // screen px a px of the results screen (its top line, 512 wide)
  // The box as the results' first one (640 x 480): top line 512 wide, sides +-229 from the centre, 112 high.
  const float boxH = 112.f * G, sideX = 229.f * G;
  const float sw = 2.955f * u * ts;  // the title's blue stroke (5 at caps 20)
  const float bsz = std::round(84.f * G), bgap = 14.f * G;
  const int lnH = static_cast<int>(ln.h), lnX = static_cast<int>(ln.w) / 2;
  const float halfLn = 0.5f * static_cast<float>(lnH) * G;  // half the box line's thickness
  // The last row of the line with ink (its rows outside in: the fill starts past it).
  int lnIn = lnH - 1;
  while (lnIn > 0 && ln.rgba[(static_cast<size_t>(lnIn) * static_cast<size_t>(ln.w) + static_cast<size_t>(lnX)) * 4u + 3u] == 0)
    --lnIn;
  const char* head = T("¡Logro desbloqueado!");
  // The title's lines, once per popup (and window size, and once the lettering is read): three at most.
  struct Lay {
    double t0 = -2.0;
    float dsx = 0.f, dsy = 0.f;
    bool sonic = false, hdl = false, mini = false;
    std::vector<std::string> title;
  };
  static Lay L;
  const float titleL = -sideX + 16.f * G + bsz + 18.f * G + sw, titleR = sideX - 12.f * G - sw;
  // The strips: a smaller badge, the words beside it (the title on one line), the frame as wide as they need
  // (the whole box's at most).
  const float mbs = std::round(44.f * G), mgap = 8.f * G;
  const float miniIn = 10.f * G + mbs + 12.f * G + sw, miniOut = 12.f * G + sw;
  const float room = slides ? 2.f * sideX - miniIn - miniOut : titleR - titleL;
  if (L.t0 != p.t0 || L.dsx != pw || L.dsy != ds.y || L.sonic != sonic || L.hdl != hdl || L.mini != mini) {
    L.t0 = p.t0, L.dsx = pw, L.dsy = ds.y, L.sonic = sonic, L.hdl = hdl, L.mini = mini;
    if (reduced) {  // whole, on one line (it scrolls)
      L.title = {p.title};
    } else {
      L.title = words_wrap(p.title, room, line_w);
      ach_fit(L.title, mini ? 1u : kTitleLines, room, line_w);
    }
  }
  // A texture's pixel (straight alpha) times al.
  auto px = [](const Tex& tt, int x, int y, float a) {
    const uint8_t* q = tt.rgba + (static_cast<size_t>(y) * static_cast<size_t>(tt.w) + static_cast<size_t>(x)) * 4u;
    return rgba(q[0], q[1], q[2], a * static_cast<float>(q[3]) / 255.f);
  };
  // MISSION CLEAR's yellow by row of its letters (their solid rows), for the header's cap rows.
  struct Grad {
    const uint8_t* src = nullptr;
    std::vector<std::array<uint8_t, 3>> rows;
    std::array<uint8_t, 3> pale{}, deep{};  // the banner's palest and deepest yellow
  };
  static Grad gr;
  if (bn.state == 2 && bn.rgba != nullptr && gr.src != bn.rgba) {
    gr = {};
    gr.src = bn.rgba;
    for (int y = 0; y < static_cast<int>(bn.h); ++y) {
      int n = 0, s[3] = {0, 0, 0};
      for (int x = 0; x < static_cast<int>(bn.w); ++x) {
        const uint8_t* q = bn.rgba + (static_cast<size_t>(y) * static_cast<size_t>(bn.w) + static_cast<size_t>(x)) * 4u;
        if (q[3] >= 250 && q[0] + q[1] > 300)
          ++n, s[0] += q[0], s[1] += q[1], s[2] += q[2];
      }
      if (n >= 4)
        gr.rows.push_back({uint8_t(s[0] / n), uint8_t(s[1] / n), uint8_t(s[2] / n)});
    }
    if (!gr.rows.empty()) {
      const auto by_green = [](const std::array<uint8_t, 3>& x, const std::array<uint8_t, 3>& y) { return x[1] < y[1]; };
      gr.pale = *std::max_element(gr.rows.begin(), gr.rows.end(), by_green);
      gr.deep = *std::min_element(gr.rows.begin(), gr.rows.end(), by_green);
    }
  }
  auto yellow = [&](float fy, float a) {  // fy: the lettering's row (caps kSonicCap .. +kSonicCapH)
    if (gr.rows.empty())
      return rgba(255, 230, 0, a);
    const float f = std::clamp((fy - static_cast<float>(kSonicCap)) / static_cast<float>(kSonicCapH), 0.f, 0.999f);
    if (!hdl) {  // the game's lettering: a row of the banner a texel row
      const auto& c = gr.rows[static_cast<size_t>(f * static_cast<float>(gr.rows.size()))];
      return rgba(c[0], c[1], c[2], a);
    }
    // HD: gold from the banner's palest yellow at the caps' top to its deepest at their foot, straight (its
    // texel rows' bands would cross smooth letters as stripes).
    auto mix = [&](int ch) { return static_cast<int>(std::lround(gr.pale[ch] + (gr.deep[ch] - gr.pale[ch]) * f)); };
    return rgba(mix(0), mix(1), mix(2), a);
  };

  // The results' box (X0..X1, Y0..Y1 its outer edge): one frame of result_005's rows, its first row outside on
  // every side, ring by ring (G px a row, whole px), the corners closed; result_007's fill (fa opaque) inside.
  // Drawn as far as kTop (the top line, open both ways from the centre), kSide (the sides and the fill, down
  // from it) and kBot (the bottom line, closed from both corners to the centre), each 0..1.
  auto frame = [&](float X0, float Y0, float X1, float Y1, float kTop, float kSide, float kBot, float fa) {
    auto ring = [&](int r) { return std::round(static_cast<float>(r) * G); };
    const float sideY = Y0 + (Y1 - Y0) * kSide;  // the sides' and the fill's reach down
    if (kSide > 0.f && ach_on(1) && fl.state == 2 && fl.rgba != nullptr) {
      const ImU32 fc = px(fl, static_cast<int>(fl.w) / 2, static_cast<int>(fl.h) / 2, al * fa);
      const float in = ring(lnIn + 1);
      const float fy1 = std::min(std::round(sideY), Y1 - in);
      if (fy1 > Y0 + in)
        dl->AddRectFilled(ImVec2(X0 + in, Y0 + in), ImVec2(X1 - in, fy1), fc);
    }
    if (!ach_on(1))
      return;
    auto rect = [&](float x0, float y0, float x1, float y1, ImU32 c) {
      if (x1 > x0 && y1 > y0)
        dl->AddRectFilled(ImVec2(x0, y0), ImVec2(x1, y1), c);
    };
    const float half = 0.5f * (X1 - X0), mid = X0 + half;
    const float t0 = std::round(mid - half * kTop), t1 = std::round(mid + half * kTop);
    const float b0 = std::round(X0 + half * kBot), b1 = std::round(X1 - half * kBot);
    for (int r = 0; r < lnH; ++r) {
      const ImU32 c = px(ln, lnX, r, al);
      const float a0 = ring(r), a1 = ring(r + 1);
      if (a1 <= a0)
        continue;
      const float rx0 = X0 + a0, rx1 = X1 - a0;  // this ring's outer edge
      rect(std::max(rx0, t0), Y0 + a0, std::min(rx1, t1), Y0 + a1, c);                // top
      const float sy1 = std::min(std::round(sideY), Y1 - a1);
      rect(X0 + a0, Y0 + a1, X0 + a1, sy1, c);                                        // left
      rect(X1 - a1, Y0 + a1, X1 - a0, sy1, c);                                        // right
      if (kBot > 0.f) {
        rect(rx0, Y1 - a1, std::min(rx1, b0), Y1 - a0, c);                           // bottom, from the left
        rect(std::max(std::max(rx0, b0), b1), Y1 - a1, rx1, Y1 - a0, c);             // and from the right
      }
    }
  };
  // The colour badge of the popup's achievement (null until read).
  auto badge_tex = [&](bool locked) -> const Tex* {
    const AuroraAchApi* api = g_achApi.load();
    if (api == nullptr || api->badge == nullptr)
      return nullptr;
    const Tex& tt = request("ach|" + std::to_string(p.id) + (locked ? "|l" : "|u"),
                            [api, id = p.id, locked](AuroraMenuImage* o) { return api->badge(id, locked, o); });
    return tt.state == 2 ? &tt : nullptr;
  };

  // The header: the game's lettering in MISSION CLEAR's yellow over its black copy (2 texels right and down,
  // as the banner's 4 px at its size); in as the banner, the black copy from the right and the yellow one from
  // the left (10 frames, straight), then two yellow copies grow and fade. hp: its caps' top left; th: its time.
  auto header = [&](const ImVec2 hp, float th) {
    if (th < 0.f || !ach_on(4))
      return;
    auto ramp = [&](float t0, float t1) { return std::clamp((th - t0) / (t1 - t0), 0.f, 1.f); };
    {
      const KimStroke st{0.5f * tx, false, ImVec2(0.f, 0.f)};
      if (const KimLayers* H = layers(g_achHead, {head}, st)) {
        const float hw = line_w(head);
        const float k = ramp(0.f, kAchBanner), slide = (1.f - k) * (hp.x + hw + 4.f * tx);
        const float sh = 2.f * tx;
        const ImVec2 origin(std::round(hp.x - H->org.x), std::round(hp.y - H->org.y));
        const ImVec2 uv1(static_cast<float>(H->w) / static_cast<float>(H->tw[1]), static_cast<float>(H->h) / static_cast<float>(H->th[1]));
        const float headW = static_cast<float>(H->w), headH = static_cast<float>(H->h);
        const ImVec2 shadowAt(std::round(origin.x + sh + slide), origin.y + std::round(sh));
        const ImVec2 faceAt(std::round(origin.x - slide), origin.y);
        // Once together (the flash done), a wave runs through it: each letter jumps a little after the one
        // before, four in the air at once; again after kAchWavePause while it is up. Letter i: the mask's columns from its
        // pen to the next one's (the first from the mask's left edge, the last to its right).
        std::vector<float> cuts{0.f};
        for (const char* q = head; *q != 0;) {
          ach_cp(q);
          if (*q != 0)
            cuts.push_back(H->org.x + line_w(std::string(head, static_cast<size_t>(q - head)).c_str()));
        }
        cuts.push_back(headW);
        const size_t nl = cuts.size() - 1u;
        const float tw = th - kAchWave0, per = static_cast<float>(nl) * kAchWaveStep + kAchWaveJump + kAchWavePause;
        auto jump = [&](size_t i) {
          if (tw < 0.f)
            return 0.f;
          const float tl = std::fmod(tw, per) - static_cast<float>(i) * kAchWaveStep;
          return tl > 0.f && tl < kAchWaveJump ? -std::round(kAchWaveH * capPx * std::sin(kPi * tl / kAchWaveJump)) : 0.f;
        };
        for (size_t i = 0; i < nl; ++i) {
          const float x0 = std::round(cuts[i]), x1 = std::round(cuts[i + 1]), dy = jump(i);
          if (x1 <= x0)
            continue;
          const float u0 = uv1.x * x0 / headW, u1 = uv1.x * x1 / headW;
          dl->AddImage(H->tex[1], ImVec2(shadowAt.x + x0, shadowAt.y + dy), ImVec2(shadowAt.x + x1, shadowAt.y + dy + headH),
                       ImVec2(u0, 0), ImVec2(u1, uv1.y), rgba(0, 0, 0, al));
          for (int y = 0; y < H->h; ++y) {  // yellow, row by row
            const float fy = (static_cast<float>(y) + 0.5f - H->org.y) / tx + static_cast<float>(kSonicCap);
            const float v0 = uv1.y * static_cast<float>(y) / headH, v1 = uv1.y * static_cast<float>(y + 1) / headH;
            dl->AddImage(H->tex[1], ImVec2(faceAt.x + x0, faceAt.y + dy + static_cast<float>(y)),
                         ImVec2(faceAt.x + x1, faceAt.y + dy + static_cast<float>(y + 1)), ImVec2(u0, v0), ImVec2(u1, v1), yellow(fy, al));
          }
        }
        for (const float t0 : {kAchBanner, kAchBanner + kAchKey}) {  // the flash
          const float f = ramp(t0, t0 + 4.f * kAchKey);
          if (f <= 0.f || f >= 1.f)
            continue;
          const float sc = 1.f + 0.25f * f;
          const ImVec2 c(hp.x + hw * 0.5f, hp.y + capPx * 0.5f);
          const ImVec2 q0(c.x + (origin.x - c.x) * sc, c.y + (origin.y - c.y) * sc);
          dl->AddImage(H->tex[1], q0, ImVec2(q0.x + headW * sc, q0.y + headH * sc), ImVec2(0, 0), uv1,
                       yellow(static_cast<float>(kSonicCap) + 0.4f * static_cast<float>(kSonicCapH), al * (1.f - f)));
        }
      }
    }
  };

  // Hold D-pad up for the whole description (runtime: only where the screen can open now): the hint ending at
  // x1, its middle at cy (shrunk to avail), a line under it filling with the hold.
  const std::string holdHint = T("Mantén [DUP] para verlo");
  const float holdK = 1.4f * kPopScale * u * ts;
  auto hint = [&](float x1, float cy, float avail, float ca) {
    if ((!g_achHoldOk.load() && ach_layer() == 0) || !ach_on(5))
      return;
    float hk = holdK;
    const float w0 = rich_w(holdHint, hk);
    const bool shrink = w0 > avail && w0 > 0.f;
    if (shrink)
      hk *= avail / w0;
    const float w = shrink ? rich_w(holdHint, hk) : w0, x = x1 - w;
    rich_line(dl, ImVec2(x, cy - mid_off(hk)), hk, rgba(255, 255, 255, ca), holdHint, false, rgba(0, 0, 10, 0.85f * ca));
    if (const float hp = std::clamp(g_achHoldP.load(), 0.f, 1.f); hp > 0.f) {
      const float by = cy + 8.f * G, bh = std::max(3.f, 2.f * G);
      dl->AddRectFilled(ImVec2(x, by), ImVec2(x + w, by + bh), rgba(0, 0, 10, 0.55f * ca), bh * 0.5f);
      dl->AddRectFilled(ImVec2(x, by), ImVec2(x + w * hp, by + bh), rgba(90, 190, 255, ca), bh * 0.5f);
    }
  };

  auto body = [&](const ImVec2 a) {  // a: the box's left end of its top line, its centre row
    const float cx = std::round(a.x + W * 0.5f), yt = std::round(a.y), yb = std::round(yt + boxH);
    const float xl = cx - sideX, xr = cx + sideX;
    auto ramp = [&](float t0, float t1) { return std::clamp((t - t0) / (t1 - t0), 0.f, 1.f); };
    header(ImVec2(xl, yt - halfLn - 6.f * G - capPx), t);  // above the box's top line

    // The box, drawn as the results' (2.5 frames a key): the top line opens both ways from the centre
    // (3 keys), the sides grow down from it with the fill (2 keys: 0.80, 0.55, then 0.42 opaque), the
    // bottom line closes from both corners to the centre (3 keys). One frame of result_005's rows, its
    // first row outside on every side, ring by ring (G px a row, whole px), the corners closed.
    const float kSide = ramp(kAchBoxSides, kAchBoxBottom);
    frame(std::round(xl - halfLn), std::round(yt - halfLn), std::round(xr + halfLn), std::round(yb + halfLn),
          ramp(kAchBox, kAchBoxSides), kSide, ramp(kAchBoxBottom, kAchBoxFill),
          kSide < 0.5f ? 0.80f - 0.5f * kSide : 0.55f - 0.26f * (kSide - 0.5f));
    // Then what is in it, in at once (a key).
    const float ca = al * ramp(kAchBoxFill, kAchShown);
    if (ca <= 0.f)
      return;
    const ImU32 whiteCa = rgba(255, 255, 255, ca), whiteHalf = rgba(255, 255, 255, 0.5f * ca);

    // Badge: square, in the rank's box (result_023, half opaque, as the results' rank).
    const ImVec2 ba(std::round(xl + 16.f * G), std::round(yt + bgap)), bb(ba.x + bsz, ba.y + bsz);
    if (ach_on(6) && rk.state == 2) {
      const float m6 = std::round(6.f * G);
      const ImVec2 ra(ba.x - m6, ba.y - m6), rb(bb.x + m6, bb.y + m6);
      const int gw = static_cast<int>(std::lround((rb.x - ra.x) / tx));
      if (const PxTex* pr = pxart ? px_tex("rank|" + std::to_string(tx) + "|" + std::to_string(gw), rk, tx, gw, gw) : nullptr)
        dl->AddImage(pr->id, ra, ImVec2(ra.x + static_cast<float>(pr->w), ra.y + static_cast<float>(pr->h)), ImVec2(0, 0), ImVec2(1, 1),
                     whiteHalf);
      else
        dl->AddImage(rk.id, ra, rb, ImVec2(0, 0), ImVec2(1, 1), whiteHalf);
    }
    const int bg = static_cast<int>(std::lround(bsz / tx));  // the slot in texels
    auto badge = [&](const Tex& tt, const char* v, ImU32 col) {
      if (const PxTex* pb = pxart ? px_tex("badge|" + std::to_string(p.id) + v + std::to_string(tx), tt, tx, bg, bg) : nullptr)
        dl->AddImage(pb->id, ba, ImVec2(ba.x + static_cast<float>(pb->w), ba.y + static_cast<float>(pb->h)), ImVec2(0, 0),
                     ImVec2(1, 1), col);
      else
        dl->AddImage(tt.id, ba, bb, ImVec2(0, 0), ImVec2(1, 1), col);
    };
    {
      if (const Tex* gb = badge_tex(true); gb != nullptr && (ach_layer() == 6 || (ach_layer() == 0 && t < kAchLand)))
        badge(*gb, "|l|", whiteCa);
      // The stamp, as the rank's letter (10 frames a key): from 1.75 x and +20 degrees, half seen, flat on
      // its box in a key; then a copy of it grows to 1.25 x and fades (a key).
      if (const Tex* bd = badge_tex(false); bd != nullptr && t >= kAchStamp && ach_on(7)) {
        const float k = ramp(kAchStamp, kAchLand);
        const ImVec2 ctr((ba.x + bb.x) * 0.5f, (ba.y + bb.y) * 0.5f);
        auto quad = [&](float sc, float ang, ImU32 col) {
          const float h = bsz * 0.5f * sc, cs = std::cos(ang), sn = std::sin(ang);
          auto pt = [&](float x, float y) { return ImVec2(ctr.x + (x * cs - y * sn) * h, ctr.y + (x * sn + y * cs) * h); };
          dl->AddImageQuad(bd->id, pt(-1.f, -1.f), pt(1.f, -1.f), pt(1.f, 1.f), pt(-1.f, 1.f), ImVec2(0, 0), ImVec2(1, 0),
                           ImVec2(1, 1), ImVec2(0, 1), col);
        };
        if (k < 1.f) {
          quad(1.75f - 0.75f * k, 20.f * kDegToRad * (1.f - k), rgba(255, 255, 255, ca * (0.5f + 0.5f * k)));
        } else {
          badge(*bd, "|u|", whiteCa);  // flat: the badge's own pixels
          if (const float g = ramp(kAchLand, kAchLand + kAchStampKey); g < 1.f)
            quad(1.f + 0.25f * g, 0.f, rgba(255, 255, 255, ca * (1.f - g)));
        }
      }
    }

    // Title: white, round blue stroke, one to three lines, its cap top a stroke below the badge's top;
    // typed in once the box is drawn, a letter every kAchTypeKey. Each letter has its own masks (made once
    // a popup), set at its pen: the outlines of the letters shown, then their faces over them, so a letter
    // comes in whole, its outline merging with its neighbours' as in the whole line.
    if (const float tt = t - kAchBoxFill; tt > 0.f) {
      const KimStroke st{sw, false, ImVec2(0.f, 0.f)};  // round
      struct Ch {
        std::string s;
        float pen;  // its pen from the line's (screen px)
        size_t line;
      };
      static std::vector<Ch> chs;
      static std::vector<KimLayers> chL;
      static std::string chKey;
      std::string key;
      for (const std::string& l : L.title)
        key += l + '\n';
      key += std::to_string(capPx) + (hdl ? "h" : "s") + std::to_string(sw);
      if (key != chKey) {
        chKey = key, chs.clear();
        for (size_t li = 0; li < L.title.size(); ++li) {
          const std::string& ln = L.title[li];
          for (const char* q = ln.c_str(); *q != 0;) {
            const char* c0 = q;
            ach_cp(q);
            const std::string c(c0, static_cast<size_t>(q - c0));
            if (c == " " || c == "\xC2\xA0")
              continue;
            // Its pen: where the line up to and with it ends, less its own advance (kerning kept).
            const float pen = line_w(std::string(ln.c_str(), static_cast<size_t>(q - ln.c_str())).c_str()) - line_w(c.c_str());
            chs.push_back({c, pen, li});
          }
        }
        if (chL.size() < chs.size())
          chL.resize(chs.size());
      }
      const size_t shown = ach_layer() != 0 ? chs.size() : std::min(chs.size(), static_cast<size_t>(tt / kAchTypeKey) + 1u);
      const size_t n = std::min(shown, kMaxTitleGlyphs);
      const KimLayers* lay[kMaxTitleGlyphs] = {};
      for (size_t k = 0; k < n; ++k)
        lay[k] = layers(chL[k], {chs[k].s}, st);
      const float x0 = cx + titleL, y0 = ba.y + sw;
      for (int pass = 0; pass < 2; ++pass)  // outlines, then faces
        for (size_t k = 0; k < n; ++k)
          if (const KimLayers* C = lay[k]; C != nullptr && ach_on(pass == 0 ? 8 : 9))
            kim_layers_draw(dl, *C, ImVec2(std::round(x0 + chs[k].pen - C->org.x), std::round(y0 + pitchPx * static_cast<float>(chs[k].line) - C->org.y)),
                            al, false, [](float, float) { return kTitleBlue; }, pass == 0, pass == 1);
    }

    hint(xr - 12.f * G, yb - halfLn - 13.f * G, xr - 12.f * G - (cx + titleL), ca);
  };
  // Reducido and Minimalista: the strip (x its frame's left line, yb its bottom one, at their centre rows),
  // drawn at once, in from past the window's left edge and back out (eased); the header once it is in.
  auto strip = [&](float x, float yb) {
    const float topW = reduced ? (L.title.empty() ? 0.f : line_w(L.title[0].c_str())) : line_w(head);
    const float w = std::min(2.f * sideX, std::ceil(miniIn + std::max(topW, rich_w(holdHint, holdK)) + miniOut));
    const float h = mbs + 2.f * mgap;
    const float kIn = std::clamp(t / kAchMiniSlide, 0.f, 1.f), kOut = std::clamp((t - end) / kAchMiniSlide, 0.f, 1.f);
    const float ease = 1.f - (1.f - kIn) * (1.f - kIn) - kOut * kOut;
    const float xl = std::round(x - (1.f - ease) * (x + w + 2.f * halfLn + 8.f)), yt = std::round(yb - h);
    frame(std::round(xl - halfLn), std::round(yt - halfLn), std::round(xl + w + halfLn), std::round(yb + halfLn), 1.f, 1.f, 1.f,
          0.42f);
    const ImVec2 ba(std::round(xl + 10.f * G), std::round(yt + mgap));
    if (const Tex* bd = badge_tex(false)) {
      const int bg = static_cast<int>(std::lround(mbs / tx));  // the slot in texels
      if (const PxTex* pb = pxart ? px_tex("badge|" + std::to_string(p.id) + "|m|" + std::to_string(tx), *bd, tx, bg, bg) : nullptr)
        dl->AddImage(pb->id, ba, ImVec2(ba.x + static_cast<float>(pb->w), ba.y + static_cast<float>(pb->h)));
      else
        dl->AddImage(bd->id, ba, ImVec2(ba.x + mbs, ba.y + mbs));
    }
    const ImVec2 top(xl + miniIn, ba.y + sw);  // the top line's caps' top left
    hint(xl + w - 12.f * G, yb - halfLn - 11.f * G, w - miniIn - 12.f * G, 1.f);
    if (!reduced) {  // Minimalista: the header in it, at the top
      header(top, t - kAchMiniSlide);
      return;
    }
    header(ImVec2(xl, yt - halfLn - 6.f * G - capPx), t - kAchMiniSlide);
    static KimLayers title;
    if (L.title.empty() || !ach_on(9))
      return;
    // Too long for its room: it scrolls, cut at the room's edges (its stroke kept), the popup kept up for it.
    const float roomW = w - miniIn - miniOut, over = std::max(0.f, topW - roomW), speed = kAchScrollSpeed * ds.y / 1080.f;
    const float t0 = kAchMiniSlide + kAchScrollWait, shift = std::clamp((t - t0) * speed, 0.f, over);
    if (over > 0.f) {
      const double need = t0 + over / speed + kAchScrollRest + kAchMiniSlide;
      std::lock_guard lk{g_achPopupMutex};
      if (!g_achPopups.empty() && g_achPopups.front().id == p.id && g_achPopups.front().dur < need)
        g_achPopups.front().dur = need;
    }
    if (const KimLayers* C = layers(title, {L.title[0]}, KimStroke{sw, false, ImVec2(0.f, 0.f)})) {
      if (over > 0.f)
        dl->PushClipRect(ImVec2(top.x - sw, yt), ImVec2(top.x + roomW + sw, yb), true);
      kim_layers_draw(dl, *C, ImVec2(std::round(top.x - shift - C->org.x), std::round(top.y - C->org.y)), 1.f, false,
                      [](float, float) { return kTitleBlue; });
      if (over > 0.f)
        dl->PopClipRect();
    }
  };
  // 48 px (at 1080p) in from the window's bottom left corner (the box's bottom line's lowest row).
  const float yTop = ds.y - 48.f * u - halfLn - boxH;
  if (slides) {
    strip(std::floor(px0 + 48.f * u), std::floor(ds.y - 48.f * u - halfLn));
  } else if (ach_layer() == 0) {
    body(ImVec2(std::floor(px0 + 48.f * u), std::floor(yTop)));
  } else {  // black and white halves, the popup on each
    dl->AddRectFilled(ImVec2(0, 0), ImVec2(ds.x * 0.5f, ds.y), IM_COL32(0, 0, 0, 255));
    dl->AddRectFilled(ImVec2(ds.x * 0.5f, 0), ds, IM_COL32(255, 255, 255, 255));
    body(ImVec2(std::floor(ds.x * 0.25f - W * 0.5f), std::floor(ds.y * 0.5f)));
    body(ImVec2(std::floor(ds.x * 0.75f - W * 0.5f), std::floor(ds.y * 0.5f)));
  }
}
