// Opciones PC > Triangle on a setting: a big picture or clip of each value,
// all of the same frame of the game, and the setting's text. Left / right change the value shown, not the setting.
// Notas: docs/notas_codigo.md#setting_previews
std::atomic<const AuroraPreviewApi*> g_pvApi{nullptr};

struct PvKey {
  const char* es;   // the row's name in pc_menu.cpp
  const char* key;  // previews\<key>
};
constexpr PvKey kPvKeys[] = {
    {"Aspecto", "aspect"},
    {"Formato de vídeo", "video_format"},
    {"Menús en 4:3", "menus_4_3"},
    {"Fotogramas por segundo", "frame_rate"},
    {"Contador de FPS", "show_fps"},
    {"Resolución interna", "internal_resolution"},
    {"Filtrado anisotrópico", "anisotropy"},
    {"Brillo de los modelos", "model_shine"},
    {"Modo HUD", "hud"},
    {"Fuente HD", "hd_font"},
    {"Fondo de subtítulos", "subtitle_bg"},
    {"Tamaño de subtítulos", "subtitle_size"},
    {"Filtro de HUD y menús", "hud_filter"},
    {"Idioma del juego", "language"},
    {"Aviso de logro", "ach_popup"},
    {"Arreglar párpados y alas de Rouge", "nitpick_team_select"},
    {"Anillos lejanos detallados", "nitpick_ring_lod"},
    {"Restaurar reflejos metálicos", "metal_shine"},
    {"Homing Attack en ciertas cápsulas", "nitpick_team_blast_homing"},
    {"Velocidad PAL60 (120 %)", "pal60_speed"},
    {"2 jugadores a 60 FPS", "two_player_60fps"},
    {"Bocas japonesas", "jp_mouths"},
    {"Logo japonés del título", "jp_logo"},
};

const char* g_pvKey = nullptr;  // the setting on screen (null: closed)
std::vector<int> g_pvValues;
int g_pvSel = 0;
bool g_pvFull = false;
double g_pvT = -10.0;
struct PvTex {
  ImTextureID id = 0;
  uint32_t w = 0, h = 0;
};
std::vector<PvTex> g_pvTex;  // one for each size: the menu's textures are never freed
bool g_pvLoading = false;    // nothing to show yet
int g_pvShown = -1;          // the one with this setting's picture

const char* pv_key(const Opt& o) {
  if (o.label == nullptr || g_pvApi.load() == nullptr)
    return nullptr;
  for (const PvKey& k : kPvKeys)
    if (std::strcmp(T(k.es), o.label) == 0) {
      // The folders do not change while the game runs.
      static std::map<std::string, bool> s_has;
      const auto it = s_has.find(k.key);
      if (it != s_has.end())
        return it->second ? k.key : nullptr;
      int v[2];
      const int n = g_pvApi.load()->values(k.key, v, 2);
      if (n < 0)  // still looking for them
        return nullptr;
      const bool has = n == 2;
      s_has.emplace(k.key, has);
      return has ? k.key : nullptr;
    }
  return nullptr;
}

bool pv_open() { return g_pvKey != nullptr; }

void pv_begin(const Opt& o, double now) {
  const char* key = pv_key(o);
  if (key == nullptr)
    return;
  int v[32];
  const int n = g_pvApi.load()->values(key, v, 32);
  if (n < 2)  // files gone since pv_key looked
    return;
  g_pvKey = key;
  g_pvValues.assign(v, v + n);
  g_pvSel = 0;
  const int cur = o.get();
  for (int i = 0; i < n; ++i)
    if (std::abs(v[i] - cur) < std::abs(v[g_pvSel] - cur))
      g_pvSel = i;
  g_pvFull = false;
  g_pvT = now;
  g_pvShown = -1;
}

void pv_end() {
  if (g_pvKey == nullptr)
    return;
  g_pvKey = nullptr;
  g_pvFull = false;
  if (const AuroraPreviewApi* api = g_pvApi.load(); api != nullptr)
    api->close();
}

std::string pv_value_name(const Opt& o, int v) {
  if (o.kind != Kind::Slider && v >= 0 && v < static_cast<int>(o.names.size()) && o.names[v] != nullptr)
    return o.names[v];
  return std::to_string(v) + " %";
}

void pv_input() {
  const int n = static_cast<int>(g_pvValues.size());
  const int before = g_pvSel;
  if (pressed({ImGuiKey_GamepadDpadLeft, ImGuiKey_GamepadLStickLeft, ImGuiKey_LeftArrow, ImGuiKey_A, ImGuiKey_GamepadL1,
               ImGuiKey_Q}))
    g_pvSel = (g_pvSel + n - 1) % n;
  if (pressed({ImGuiKey_GamepadDpadRight, ImGuiKey_GamepadLStickRight, ImGuiKey_RightArrow, ImGuiKey_D,
               ImGuiKey_GamepadR1, ImGuiKey_E}))
    g_pvSel = (g_pvSel + 1) % n;
  if (g_pvSel != before)
    snd(1);
  if (pressed({ImGuiKey_GamepadFaceDown, ImGuiKey_Enter, ImGuiKey_Space}, false)) {
    g_pvFull = !g_pvFull;
    snd(2);
  } else if (pressed({ImGuiKey_Escape, pad_back_key(), ImGuiKey_Backspace, ImGuiKey_GamepadBack, ImGuiKey_F1, menu_north(),
                      ImGuiKey_I},
                     false)) {
    snd(4);
    if (g_pvFull)
      g_pvFull = false;
    else
      pv_end();
  }
}

// The picture of the value on screen: the one before for the instant it takes to be ready, null until the first one.
const PvTex* pv_texture() {
  AuroraMenuImage im{};
  bool fresh = false;
  const AuroraPreviewApi* api = g_pvApi.load();
  g_pvLoading = api != nullptr && !api->frame(g_pvKey, g_pvValues[g_pvSel], &im, &fresh) && g_pvShown < 0;
  if (fresh) {
    g_pvShown = 0;
    while (g_pvShown < static_cast<int>(g_pvTex.size()) &&
           (g_pvTex[g_pvShown].w != im.width || g_pvTex[g_pvShown].h != im.height))
      ++g_pvShown;
    if (g_pvShown == static_cast<int>(g_pvTex.size()))
      g_pvTex.push_back({aurora_imgui_add_texture(im.width, im.height, im.rgba), im.width, im.height});
    else
      aurora_imgui_update_texture(g_pvTex[g_pvShown].id, im.width, im.height, im.rgba);
  }
  return g_pvShown >= 0 ? &g_pvTex[g_pvShown] : nullptr;
}

// The recomp's logo without its words, in grey, turning, and "Loading" under it. Not for a wait too short to be seen.
void pv_loading(ImDrawList* dl, ImVec2 c, float s, double now, float a) {
  a *= clamp01((static_cast<float>(now - g_pvT) - 0.2f) / 0.15f);
  if (a <= 0.f)
    return;
  if (const Tex& t = image("loading_logo"); t.id != 0) {
    // It turns on the point between its three rings: (0.503, 0.42) of the picture.
    const float h = 190.f * s, ang = static_cast<float>(std::fmod(now, 1.8) / 1.8) * 6.2831853f;
    const float cs = std::cos(ang), sn = std::sin(ang);
    const auto pt = [&](float u, float v) {
      const float x = (u - 0.503f) * h, y = (v - 0.42f) * h;
      return ImVec2(c.x + x * cs - y * sn, c.y - 30.f * s + x * sn + y * cs);
    };
    dl->AddImageQuad(t.id, pt(0, 0), pt(1, 0), pt(1, 1), pt(0, 1), ImVec2(0, 0), ImVec2(1, 0), ImVec2(1, 1), ImVec2(0, 1),
                     rgba(255, 255, 255, a));
  }
  const char* const lab = T("Cargando");
  const float k = 1.5f * s;
  text(dl, ImVec2(c.x - text_w(lab, k) * 0.5f, c.y + 125.f * s - mid_off(k)), k, rgba(255, 255, 255, a), lab);
}

// The values in a row centred at (cx, cy), the one shown in yellow, the setting's own underlined.
// True if the click was on them.
bool pv_values(ImDrawList* dl, const Opt& o, float cx, float cy, float maxW, float s, float a, bool click) {
  const int n = static_cast<int>(g_pvValues.size());
  float k = 1.45f * s, gap = 44.f * s, total = 0.f;
  std::vector<std::string> names;
  for (int v : g_pvValues)
    names.push_back(pv_value_name(o, v));
  int i0 = 0, i1 = n;  // values shown: with too many to stay readable, those around the chosen one
  const auto width = [&] {
    float w = gap * static_cast<float>(i1 - i0 - 1);
    for (int i = i0; i < i1; ++i)
      w += text_w(names[i].c_str(), k);
    return w;
  };
  while ((total = width()) > maxW - 90.f * s) {
    if (k > 1.1f * s)
      k *= 0.95f, gap *= 0.95f;
    else if (i1 - i0 <= 1)
      break;
    else if (g_pvSel - i0 > i1 - 1 - g_pvSel)
      ++i0;
    else
      --i1;
  }
  float x = cx - total * 0.5f;
  const int own = o.get();
  const ImVec2 mouse = ImGui::GetIO().MousePos;
  for (int i = i0; i < i1; ++i) {
    const float w = text_w(names[i].c_str(), k);
    const ImVec2 p(x, cy - mid_off(k));
    const bool sel = i == g_pvSel;
    text(dl, p + ImVec2(2.f * s, 2.f * s), k, rgba(0, 0, 10, 0.7f * a), names[i].c_str());
    text(dl, p, k, sel ? rgba(255, 240, 130, a) : rgba(225, 232, 255, 0.75f * a), names[i].c_str());
    if (g_pvValues[i] == own)
      dl->AddRectFilled(ImVec2(x, cy + 19.f * s), ImVec2(x + w, cy + 22.f * s),
                        sel ? rgba(255, 240, 130, a) : rgba(225, 232, 255, 0.75f * a));
    if (click && std::fabs(mouse.y - cy) < 26.f * s && mouse.x >= x - gap * 0.5f && mouse.x < x + w + gap * 0.5f &&
        !sel) {
      g_pvSel = i;
      snd(1);
    }
    x += w + gap;
  }
  const float ah = 11.f * s, aw = 18.f * s, lx = cx - total * 0.5f - 40.f * s, rx = cx + total * 0.5f + 40.f * s;
  const ImU32 white = rgba(255, 255, 255, a);
  dl->AddTriangleFilled(ImVec2(lx - aw, cy), ImVec2(lx, cy - ah), ImVec2(lx, cy + ah), white);
  dl->AddTriangleFilled(ImVec2(rx + aw, cy), ImVec2(rx, cy + ah), ImVec2(rx, cy - ah), white);
  if (!click || std::fabs(mouse.y - cy) >= 26.f * s || mouse.x < lx - aw - 12.f * s || mouse.x > rx + aw + 12.f * s)
    return false;
  const int step = mouse.x < lx + 12.f * s ? n - 1 : mouse.x > rx - 12.f * s ? 1 : 0;
  if (step != 0) {
    g_pvSel = (g_pvSel + step) % n;
    snd(1);
  }
  return true;
}

void pv_body(ImDrawList* dl, const Layout& L, const Opt& o, double now, float a, bool click) {
  const float s = L.s;
  auto P = [&](float x, float y) { return ImVec2(L.o.x + x * s, L.o.y + y * s); };
  a *= clamp01(static_cast<float>(now - g_pvT) / 0.15f);
  const PvTex* t = pv_texture();
  const float w = L.narrow ? 1040.f : 1104.f, h = w * 9.f / 16.f, x0 = (L.bw - w) * 0.5f, y0 = 226.f;
  // The name of the setting, on the title band's right.
  {
    float k = 1.9f * s;
    const float room = (L.narrow ? 420.f : 860.f) * s;
    while (text_w(o.label, k) > room && k > 0.7f * s)
      k *= 0.95f;
    const ImVec2 p(P(L.promptR, 0).x - text_w(o.label, k), P(0, 150.f).y - mid_off(k));
    rich_text(dl, p + ImVec2(2.f * s, 2.f * s), k, rgba(0, 0, 10, 0.7f * a), o.label);
    rich_text(dl, p, k, rgba(255, 255, 255, a), o.label);
  }
  const ImVec2 i0 = P(x0, y0), i1 = P(x0 + w, y0 + h);
  dl->AddRectFilled(ImVec2(i0.x - 4.f * s, i0.y - 4.f * s), i1 + ImVec2(4.f * s, 4.f * s), rgba(55, 73, 204, a));
  dl->AddRectFilled(i0, i1, rgba(0, 0, 0, a));
  if (t != nullptr)
    dl->AddImage(t->id, i0, i1, ImVec2(0, 0), ImVec2(1, 1), rgba(255, 255, 255, a));
  else if (g_pvLoading)
    pv_loading(dl, ImVec2((i0.x + i1.x) * 0.5f, (i0.y + i1.y) * 0.5f), s, now, a);
  pv_values(dl, o, P(L.bw * 0.5f, 0).x, P(0, y0 + h + 42.f).y, w * s, s, a, click && !g_pvFull);
  if (o.desc != nullptr && o.desc[0] != 0) {
    float k = 1.1f * s;
    const float dy = y0 + h + 84.f;
    float dw = w;
    // Text that reaches the buttons' height keeps to their left.
    if (dy + static_cast<float>(rich_wrap(o.desc, k, dw * s).size()) * line_h(k) / s > L.backY - 34.f)
      dw = L.promptR - 470.f - x0;
    const std::vector<std::string> lines = fit_lines(o.desc, k, dw * s, (1062.f - dy) * s, 1.f, s);
    float y = dy;
    for (const std::string& l : lines) {
      rich_text(dl, P(x0 + 2.f, y + 2.f), k, rgba(0, 0, 10, 0.7f * a), l);
      rich_text(dl, P(x0, y), k, rgba(225, 235, 255, a), l);
      y += line_h(k) / s;
    }
  }
}

// Over the whole menu, pixel for pixel on a 1080p screen.
void pv_full(ImDrawList* dl, const Layout& L, ImVec2 ds, const Opt& o, double now, bool click) {
  const float s = L.s;
  dl->AddRectFilled(ImVec2(0, 0), ds, rgba(0, 0, 0, 1.f));
  if (const PvTex* t = pv_texture(); t != nullptr) {
    const float r = static_cast<float>(t->w) / static_cast<float>(t->h);
    const float fw = std::min(ds.x, ds.y * r), fh = fw / r;
    const ImVec2 f0((ds.x - fw) * 0.5f, (ds.y - fh) * 0.5f);
    dl->AddImage(t->id, f0, f0 + ImVec2(fw, fh));
  } else if (g_pvLoading) {
    pv_loading(dl, ImVec2(ds.x * 0.5f, ds.y * 0.5f), s, now, 1.f);
  }
  const float cy = ds.y - 40.f * s;
  dl->AddRectFilled(ImVec2(0, cy - 34.f * s), ds, rgba(0, 0, 12, 0.6f));
  if (!pv_values(dl, o, ds.x * 0.5f, cy, ds.x * 0.9f, s, 1.f, click) && click) {
    g_pvFull = false;  // a click anywhere else leaves it
    snd(4);
  }
}
