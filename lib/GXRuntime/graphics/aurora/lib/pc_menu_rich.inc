// ---- Help texts with button icons ----
// The notes and descriptions name buttons and keys as tokens, drawn as the art of the controller or
// keyboard in use (g_promptStyle), never as letters: [A] confirm (Enter on the keyboard), [L] / [R]
// rotate the camera (as bound now in Controles), [START] (Enter on the keyboard), [NORTH] (north face
// button, Supr on the keyboard), [BACK] (Back in the menus: B / Circle or the GameCube's B, Esc; pad.cpp
// menu_buttons / menu_keyboard) and
// [DUP] (D-pad up / Up arrow, fixed), keyboard-only keys [ESC] [DEL] [TAB] [ENTER] [F11] [ALT]; the menu buttons below ([FACE2] [NORTH] [LOGOUT]
// [SHL] [SHR]). Option names take them too.

// ---- Menu buttons: one name per button of the menus, drawn and read through the same entry ----
// A token names it in texts ([FACE2] ...); help_icon draws the art of the device in use (the pad's
// button, or its keyboard key as a key cap) and menu_pressed reads that same button or key, so what
// the screen shows is always what works.
ImGuiKey menu_free_face() {  // the menus' X: the side face button that is not Back (U on the keyboard)
  return pad_back_key() == ImGuiKey_GamepadFaceRight ? ImGuiKey_GamepadFaceLeft : ImGuiKey_GamepadFaceRight;
}
ImGuiKey menu_north() { return ImGuiKey_GamepadFaceUp; }
ImGuiKey menu_start() { return ImGuiKey_GamepadStart; }
ImGuiKey menu_l1() { return ImGuiKey_GamepadL1; }
ImGuiKey menu_r1() { return ImGuiKey_GamepadR1; }
struct MenuButton {
  const char* tok;
  ImGuiKey (*pad)();  // the pad button now
  ImGuiKey kb;        // its keyboard key
  SDL_Scancode sc;    // the same key, for its key cap
  int shoulder;       // 0 / 1 left / right shoulder (btn_img art: LB, L1, L, Q / RB, R1, R, E); -1 face
};
constexpr MenuButton kMenuButtons[] = {
    {"FACE2", menu_free_face, ImGuiKey_U, SDL_SCANCODE_U, -1},
    {"NORTH", menu_north, ImGuiKey_I, SDL_SCANCODE_I, -1},           // Y / triangle (the game's Y: I)
    {"LOGOUT", menu_start, ImGuiKey_Delete, SDL_SCANCODE_DELETE, -1},  // START on any pad, Supr
    {"SHL", menu_l1, ImGuiKey_Q, SDL_SCANCODE_Q, 0},
    {"SHR", menu_r1, ImGuiKey_E, SDL_SCANCODE_E, 1},
};
const MenuButton* menu_button(const std::string& t) {
  for (const MenuButton& b : kMenuButtons)
    if (t == b.tok)
      return &b;
  return nullptr;
}
bool menu_pressed(const char* tok) {
  const MenuButton* b = menu_button(tok);
  return b != nullptr && pressed({b->pad(), b->kb}, false);
}
SDL_GamepadButton menu_sdl_button(ImGuiKey k) {
  switch (k) {
  case ImGuiKey_GamepadFaceLeft: return SDL_GAMEPAD_BUTTON_WEST;
  case ImGuiKey_GamepadFaceRight: return SDL_GAMEPAD_BUTTON_EAST;
  case ImGuiKey_GamepadFaceUp: return SDL_GAMEPAD_BUTTON_NORTH;
  case ImGuiKey_GamepadStart: return SDL_GAMEPAD_BUTTON_START;
  default: return SDL_GAMEPAD_BUTTON_SOUTH;
  }
}

float help_icon(ImDrawList* dl, const std::string& t, ImVec2 c, float h, float a, bool measure) {
  if (const MenuButton* b = menu_button(t)) {
    const int st0 = g_promptStyle;
    if (b->shoulder >= 0)
      if (const float w = btn_img(dl, st0, b->shoulder, c, h, a, measure); w > 0.f)
        return w;
    const bool tall = st0 == 3 && b->pad() == ImGuiKey_GamepadStart;  // the PlayStation OPTIONS pill, as [START]
    return st0 == 0 || b->shoulder >= 0 ? ctl::key_icon(dl, b->sc, c, h, a, measure)
                                        : ctl::pad_icon(dl, st0, menu_sdl_button(b->pad()), c, tall ? h * 1.45f : h, a, measure);
  }
  const int st = g_promptStyle;
  const int pst = st == 0 ? 1 : st;  // a controller button named while the keyboard is in use: GameCube art
  auto kb_art = [&](const char* name, int sc) {
    if (const float w = ctl::art(dl, name, c, h, a, measure); w > 0.f)
      return w;
    return ctl::key_icon(dl, sc, c, h, a, measure);
  };
  if (t == "A")
    return st == 0 ? kb_art("btn_kb_hud_enter", SDL_SCANCODE_RETURN)
                   : ctl::pad_icon(dl, st, SDL_GAMEPAD_BUTTON_SOUTH, c, h, a, measure);
  if (t == "GA")  // the game's A (jump), as bound now in Controles: J on the keyboard by default
    return st == 0 ? ctl::key_icon(dl, ctl::g_key[0], c, h, a, measure)
                   : ctl::pad_icon(dl, st, ctl::g_pad[0], c, h, a, measure);
  if (t == "L" || t == "R") {
    const int i = t == "L" ? 5 : 6;  // ctl::kActions "l" / "r"
    return st == 0 ? ctl::key_icon(dl, ctl::g_key[i], c, h, a, measure)
                   : ctl::pad_icon(dl, st, ctl::g_pad[i], c, h, a, measure);
  }
  if (t == "START") {
    if (st != 0)  // the PlayStation OPTIONS pill is tall and thin: bigger, or its name cannot be read
      return ctl::pad_icon(dl, st, SDL_GAMEPAD_BUTTON_START, c, st == 3 ? h * 1.45f : h, a, measure);
    return kb_art("btn_kb_hud_enter", SDL_SCANCODE_RETURN);  // Enter is always START (pad.cpp)
  }
  if (t == "DUP")  // D-pad up, fixed like the menus' buttons (Up arrow on the keyboard)
    return st == 0 ? ctl::key_icon(dl, SDL_SCANCODE_UP, c, h, a, measure)
                   : ctl::pad_icon(dl, st, SDL_GAMEPAD_BUTTON_DPAD_UP, c, h, a, measure);
  if (t == "BACK") {  // Back in the menus: Esc, B / Circle, the GameCube controller's B
    if (st == 0)
      return kb_art("btn_kb_hud_esc", SDL_SCANCODE_ESCAPE);
    return ctl::pad_icon(dl, st, menu_sdl_button(pad_back_key()), c, h, a, measure);
  }
  if (t == "ESC")
    return kb_art("btn_kb_hud_esc", SDL_SCANCODE_ESCAPE);
  if (t == "ENTER")
    return kb_art("btn_kb_hud_enter", SDL_SCANCODE_RETURN);
  if (t == "DEL")
    return ctl::key_icon(dl, SDL_SCANCODE_DELETE, c, h, a, measure);
  if (t == "TAB")
    return ctl::key_icon(dl, SDL_SCANCODE_TAB, c, h, a, measure);
  if (t == "F11")
    return ctl::key_icon(dl, SDL_SCANCODE_F11, c, h, a, measure);
  if (t == "ALT")
    return ctl::key_icon(dl, SDL_SCANCODE_LALT, c, h, a, measure);
  return 0.f;
}

// A token at s ("[A]"...): its length (with the brackets) and name, 0 when it is not one.
size_t help_token(const char* s, std::string* name) {
  if (s[0] != '[')
    return 0;
  size_t n = 1;
  while (n < 8 && ((s[n] >= 'A' && s[n] <= 'Z') || (s[n] >= '0' && s[n] <= '9')))
    ++n;
  if (n == 1 || s[n] != ']')
    return 0;
  if (name != nullptr)
    name->assign(s + 1, n - 1);
  return n + 1;
}

float rich_icon_h(float k) { return line_h(k) * 1.0f; }

// Draws (or measures) one line: text runs and icons, the icons centred on the text. Returns its width.
float rich_line(ImDrawList* dl, ImVec2 p, float k, ImU32 col, const std::string& line, bool measure, ImU32 outline = 0) {
  const float a = static_cast<float>((col >> IM_COL32_A_SHIFT) & 0xFF) / 255.f;
  const float h = rich_icon_h(k), cy = p.y + mid_off(k);
  float x = p.x;
  std::string run, name;
  auto flush = [&] {
    if (run.empty())
      return;
    if (!measure) {
      if (outline != 0)
        text_ol(dl, ImVec2(x, p.y), k, col, run.c_str(), outline);
      else
        text(dl, ImVec2(x, p.y), k, col, run.c_str());
    }
    x += text_w(run.c_str(), k);
    run.clear();
  };
  for (size_t i = 0; i < line.size();) {
    if (const size_t n = help_token(line.c_str() + i, &name)) {
      const float w = help_icon(dl, name, ImVec2(0.f, 0.f), h, a, true);
      if (w > 0.f) {
        flush();
        const float gap = h * 0.08f;
        if (!measure)
          help_icon(dl, name, ImVec2(x + gap + w * 0.5f, cy), h, a, false);
        x += w + gap * 2.f;
        i += n;
        continue;
      }
    }
    run.push_back(line[i++]);
  }
  flush();
  return x - p.x;
}

float rich_w(const std::string& line, float k) { return rich_line(nullptr, ImVec2(0.f, 0.f), k, IM_COL32_WHITE, line, true); }

void rich_text(ImDrawList* dl, ImVec2 p, float k, ImU32 col, const std::string& line) { rich_line(dl, p, k, col, line, false); }

// wrap() measuring the icons as drawn.
std::vector<std::string> rich_wrap(const char* s, float k, float maxw) {
  std::vector<std::string> lines;
  std::string line, word;
  auto flush_word = [&] {
    if (word.empty())
      return;
    const std::string cand = line.empty() ? word : line + " " + word;
    if (!line.empty() && rich_w(cand, k) > maxw) {
      lines.push_back(line);
      line = word;
    } else {
      line = cand;
    }
    word.clear();
  };
  for (const char* p = s; *p != 0; ++p) {
    if (*p == ' ') {
      flush_word();
    } else if (*p == '\n') {
      flush_word();
      lines.push_back(line);
      line.clear();
    } else {
      word.push_back(*p);
    }
  }
  flush_word();
  if (!line.empty() || lines.empty())
    lines.push_back(line);
  return lines;
}

// The same in at most `maxh`: `k` shrinks (down to 0.75 of the screen's scale s) until every line fits.
constexpr float kDescEnd = 1072.f;  // where the room for a description ends, on the 1080 layout
std::vector<std::string> fit_lines(const char* text, float& k, float maxw, float maxh, float spacing, float s) {
  std::vector<std::string> lines = rich_wrap(text, k, maxw);
  while (static_cast<float>(lines.size()) * line_h(k) * spacing > maxh && k > 0.75f * s) {
    k *= 0.93f;
    lines = rich_wrap(text, k, maxw);
  }
  return lines;
}
