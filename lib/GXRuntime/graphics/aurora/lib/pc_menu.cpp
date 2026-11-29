// PC options menu: the recomp's own settings (image, graphics, interface, sound, language) as a
// full-screen, gamepad-driven menu in the style of the game's menus. It opens from the game's
// Options screen (a prompt is shown there), with SELECT/VIEW/SHARE on a pad or F1 anywhere.
// Each option shows an example photo: a screenshot of the player's own game in
// custom/options_screenshots/<key>.jpg|png (loaded by runtime/src/pc_previews.cpp; never shipped).
#include "pc_menu.hpp"

#include <aurora/imgui.h>
#include <dolphin/pad.h>
#include <imgui.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <vector>

namespace aurora::pcmenu {
namespace {

struct Preview {
  uint32_t w = 0, h = 0;
  std::vector<uint8_t> rgba;  // pending upload
  ImTextureID tex = 0;
};
std::mutex g_mutex;  // previews, status
std::map<std::string, Preview> g_previews;
std::string g_status;
std::atomic<bool> g_optionsScreen{false};
bool g_open = false;
int g_cat = 0, g_row = 0;

// Menu texts follow the game language (pc_menu_text.inc); the Spanish text is the key.
int g_lang = 0;  // 0 en, 1 de, 2 fr, 3 es, 4 it
const char* T(const char* es) {
  struct Row {
    const char* es;
    const char* en;
    const char* de;
    const char* fr;
    const char* it;
  };
  static const Row kRows[] = {
#include "pc_menu_text.inc"
  };
  static const std::map<std::string, const Row*> kMap = [] {
    std::map<std::string, const Row*> m;
    for (const Row& r : kRows)
      m.emplace(r.es, &r);
    return m;
  }();
  const auto it = kMap.find(es);
  if (it == kMap.end())
    return es;
  switch (g_lang) {
  case 0: return it->second->en;
  case 1: return it->second->de;
  case 2: return it->second->fr;
  case 4: return it->second->it;
  default: return es;
  }
}

enum class Kind { Toggle, Choice, Slider };

struct Opt {
  const char* label;
  const char* desc;
  Kind kind;
  std::function<int()> get;
  std::function<void(int)> set;
  std::vector<const char*> names;  // Toggle {off, on}; Choice: one per value
  int lo = 0, hi = 100, step = 5;  // Slider
  std::function<std::string(int)> photo;  // example photo key for a value ("" = none)
  const char* box = nullptr;  // text in the example frame when there is no photo
};
struct Category {
  const char* name;
  std::vector<Opt> opts;
};

std::vector<Category> build(const AuroraRecompMenu& m) {
  auto toggle = [](bool* b) {
    return std::make_pair(std::function<int()>([b] { return *b ? 1 : 0; }),
                          std::function<void(int)>([b](int v) { *b = v != 0; }));
  };
  auto integer = [](int* p) {
    return std::make_pair(std::function<int()>([p] { return *p; }), std::function<void(int)>([p](int v) { *p = v; }));
  };
  auto key = [](const char* prefix) {
    return std::function<std::string(int)>([prefix](int v) { return std::string(prefix) + "_" + std::to_string(v); });
  };
  // Volume options: the game's own sound settings screen.
  const auto sound = std::function<std::string(int)>([](int) { return std::string("sound"); });
  // Language: the game's own language screen (Options > language).
  const auto language = std::function<std::string(int)>([](int) { return std::string("language"); });
  std::vector<Category> cats;

  Category screen{T("Pantalla"), {}};
  {
    auto [g, s] = integer(m.aspect);
    screen.opts.push_back({T("Aspecto"),
                           T("4:3 es la imagen original, con bandas a los lados. 16:9 amplía el campo de visión: "
                           "se ve más escenario a izquierda y derecha. Auto usa la forma de la ventana."),
                           Kind::Choice, g, s, {T("4:3 original"), T("16:9 panorámico"), T("Auto (ventana)")}, 0, 0, 1,
                           [](int v) { return std::string(v == 0 ? "aspect_0" : "aspect_1"); }});
  }
  {
    float* f = m.internal_scale;
    screen.opts.push_back({T("Resolución interna"),
                           T("Resolución a la que se dibuja el juego. Nativa usa los píxeles de tu pantalla (lo más "
                           "nítido). Nativa 75% / 50%: para gráficas modestas, dibuja con menos píxeles y reescala "
                           "con enfoque. 1x es la de la GameCube (640x480): bordes dentados. Más alta pide más GPU."),
                           Kind::Choice,
                           // Order: Nativa, Nativa 75 %, Nativa 50 %, then the 640x480 multiples.
                           [f] {
                             if (*f < 0.f)
                               return *f < -0.6f ? 1 : 2;  // -0.75 = 75 %, -0.5 = 50 %
                             const int m = std::clamp(static_cast<int>(*f), 0, 6);
                             return m == 0 ? 0 : m + 2;
                           },
                           [f](int v) {
                             *f = v == 1 ? -0.75f : v == 2 ? -0.5f : v == 0 ? 0.f : static_cast<float>(v - 2);
                           },
                           {T("Nativa"), T("Nativa 75%"), T("Nativa 50%"), "1x  640x480", "2x  1280x960",
                            "3x  1920x1440", "4x  2560x1920", "5x  3200x2400", "6x  3840x2880"},
                           0, 0, 1, std::function<std::string(int)>([](int v) {
                             return v == 1 ? std::string("res_75") : v == 2 ? std::string("res_50")
                                                                            : "res_" + std::to_string(v == 0 ? 0 : v - 2);
                           })});
  }
  {
    auto [g, s] = toggle(m.fullscreen);
    screen.opts.push_back({T("Pantalla completa"), T("Pantalla completa sin bordes. También con F11 o Alt+Intro."),
                           Kind::Toggle, g, s, {T("No"), T("Sí")}, 0, 0, 1, key("fullscreen")});
  }
  {
    auto [g, s] = toggle(m.vsync);
    screen.opts.push_back({T("Sincronización vertical"),
                           T("Desactivada (recomendado): imagen sin bloqueos ni tearing, el juego mantiene su ritmo. "
                           "Activada: vsync clásico, puede añadir retardo."),
                           Kind::Toggle, g, s, {T("No"), T("Sí")}, 0, 0, 1, key("vsync")});
  }
  {
    auto [g, s] = toggle(m.pillarbox_2d);
    screen.opts.push_back({T("Vídeos y menús en 4:3"),
                           T("En 16:9, los vídeos y las imágenes de pantalla completa se muestran en 4:3 con bandas "
                           "laterales en vez de estirarse."),
                           Kind::Toggle, g, s, {T("No"), T("Sí")}, 0, 0, 1, key("pillar")});
  }
  {
    auto [g, s] = toggle(m.show_fps);
    screen.opts.push_back({T("Contador de FPS"), T("Muestra los fotogramas por segundo arriba a la izquierda."),
                           Kind::Toggle, g, s, {T("No"), T("Sí")}, 0, 0, 1, key("fps")});
  }
  cats.push_back(std::move(screen));

  Category gfx{T("Gráficos"), {}};
  {
    auto [g, s] = toggle(m.texture_smooth);
    gfx.opts.push_back({T("Filtrado de texturas"),
                        T("Suave: filtrado bilineal y trilineal, las texturas no se ven en bloques a alta resolución. "
                        "Original: muestreo de la consola, pixelado de cerca."),
                        Kind::Toggle, g, s, {T("Original"), T("Suave")}, 0, 0, 1, key("tex")});
  }
  {
    unsigned* a = m.anisotropy;
    static const int kVals[] = {1, 2, 4, 8, 16};
    gfx.opts.push_back({T("Filtrado anisotrópico"),
                        T("Nitidez del suelo y las paredes vistos en ángulo, a lo lejos. Necesita el filtrado de "
                        "texturas suave."),
                        Kind::Choice,
                        [a] {
                          int i = 0;
                          while (i < 4 && kVals[i] < static_cast<int>(*a))
                            ++i;
                          return i;
                        },
                        [a](int v) { *a = static_cast<unsigned>(kVals[std::clamp(v, 0, 4)]); },
                        {T("No"), "2x", "4x", "8x", "16x"}, 0, 0, 1,
                        key("aniso")});
  }
  {
    auto [g, s] = toggle(m.model_shine);
    gfx.opts.push_back({T("Brillo de los modelos"),
                        T("Reflejos de entorno en personajes, anillos y objetos metálicos, como en la consola."),
                        Kind::Toggle, g, s, {T("No"), T("Sí")}, 0, 0, 1, key("shine")});
  }
  if (m.renderer != nullptr) {
    int* r = m.renderer;
#ifdef _WIN32
    static const int kBackends[] = {0, 2, 1, 4};  // Auto, D3D12, D3D11, Vulkan
    std::vector<const char*> names = {T("Auto"), "Direct3D 12", T("Direct3D 11 (experimental)"),
                                      T("Vulkan (experimental)")};
#else
    static const int kBackends[] = {0, 4};  // Auto, Vulkan
    std::vector<const char*> names = {T("Auto"), "Vulkan"};
#endif
    const int count = static_cast<int>(sizeof kBackends / sizeof kBackends[0]);
    gfx.opts.push_back({T("Renderizador"),
                        T("API gráfica. Auto elige la mejor (Direct3D 12 en Windows). Direct3D 11 y Vulkan son "
                        "experimentales: pueden ir mejor en gráficas antiguas o con algunos drivers, o mostrar "
                        "fallos. Se aplica al reiniciar el juego; si no arranca, se usa otra automáticamente."),
                        Kind::Choice,
                        [r, count] {
                          for (int i = 0; i < count; ++i)
                            if (kBackends[i] == *r)
                              return i;
                          return 0;
                        },
                        [r, count](int v) { *r = kBackends[std::clamp(v, 0, count - 1)]; }, names, 0, 0, 1,
                        key("renderer")});
  }
  cats.push_back(std::move(gfx));

  Category ui{T("Interfaz"), {}};
  {
    auto [g, s] = toggle(m.hud_wide);
    ui.opts.push_back({T("HUD en los bordes (16:9)"),
                       T("En 16:9, el marcador, los anillos y los iconos del equipo van a los bordes de la pantalla. "
                       "Desactivado: HUD en el área 4:3 central. Solo en los niveles."),
                       Kind::Toggle, g, s, {T("No"), T("Sí")}, 0, 0, 1, key("hud")});
  }
  if (m.hd_font != nullptr) {
    auto [g, s] = toggle(m.hd_font);
    ui.opts.push_back({T("Fuente HD"),
                       T("Los textos del juego (menús, diálogos, pistas) se redibujan en alta resolución con la "
                       "fuente Nunito. Desactivada: la fuente original de la consola."),
                       Kind::Toggle, g, s, {T("No"), T("Sí")}, 0, 0, 1, key("hdfont")});
  }
  if (m.hud_filter != nullptr) {
    auto [g, s] = integer(m.hud_filter);
    ui.opts.push_back({T("Filtro de HUD y menús"),
                       T("Bilineal: iconos y textos suaves. Original: píxeles tal cual, como en la consola. Scale2x: "
                       "escalado de pixel art, bordes nítidos con escalones."),
                       Kind::Choice, g, s, {T("Original"), T("Bilineal"), "Scale2x"}, 0, 0, 1, key("hudf")});
  }
  if (m.button_style != nullptr) {
    auto [g, s] = integer(m.button_style);
    ui.opts.push_back({T("Iconos de botones"),
                       T("Cambia los botones que muestra el juego por los de tu mando. Automático: según el mando "
                       "conectado."),
                       Kind::Choice, g, s, {T("Automático"), "GameCube", "Xbox", "PlayStation"}, 0, 0, 1,
                       key("buttons")});
  }
  cats.push_back(std::move(ui));

  Category snd{T("Sonido"), {}};
  {
    auto [g, s] = integer(m.volume);
    snd.opts.push_back({T("Volumen general"), T("Volumen de todo el juego. Multiplica a los volúmenes de abajo."),
                        Kind::Slider, g, s, {}, 0, 100, 5, sound});
  }
  if (m.music_volume != nullptr) {
    auto [g, s] = integer(m.music_volume);
    snd.opts.push_back({T("Música"), T("Volumen de la música."), Kind::Slider, g, s, {}, 0, 100, 5, sound});
    auto [g2, s2] = integer(m.sfx_volume);
    snd.opts.push_back({T("Efectos"), T("Volumen de los efectos de sonido (anillos, golpes, saltos...)."), Kind::Slider,
                        g2, s2, {}, 0, 100, 5, sound});
    auto [g3, s3] = integer(m.voice_volume);
    snd.opts.push_back({T("Voces"), T("Volumen de las voces de los personajes."), Kind::Slider, g3, s3, {}, 0, 100, 5,
                        sound});
  }
  cats.push_back(std::move(snd));

  if (m.language != nullptr) {
    Category lang{T("Idioma"), {}};
    auto [g, s] = integer(m.language);
    lang.opts.push_back({T("Idioma del juego"),
                         T("Idioma de los textos del juego y de este menú. Se aplica al reiniciar el juego. Si lo "
                         "cambias en Opciones > Idioma del propio juego, también cambia aquí."),
                         Kind::Choice, g, s, {"English", "Deutsch", "Français", "Español", "Italiano"}, 0, 0, 1,
                         language});
    cats.push_back(std::move(lang));
  }

  if (m.mods != nullptr && m.mod_count != nullptr) {
    Category mods{"Mods", {}};
    auto [g, s] = toggle(m.mods);
    mods.opts.push_back({T("Usar mods"),
                         T("Carga la carpeta mods\\ (packs de texturas, archivos del disco, códigos Gecko). "
                         "Se aplica al reiniciar el juego."),
                         Kind::Toggle, g, s, {T("No"), T("Sí")}, 0, 0, 1, nullptr,
                         T("Cada mod va en su carpeta dentro de mods\\\n(tal cual se descomprime).")});
    const int n = m.mod_count();
    for (int i = 0; i < n; ++i) {
      auto get = m.mod_get;
      auto set = m.mod_set;
      mods.opts.push_back({m.mod_name(i), m.mod_desc(i), Kind::Toggle, [get, i] { return get(i); },
                           [set, i](int v) { set(i, v); }, {T("No"), T("Sí")}, 0, 0, 1, nullptr, m.mod_name(i)});
    }
    if (n == 0)
      mods.opts.back().box = T("No hay mods.\nPon cada mod en su carpeta dentro de mods\\");
    cats.push_back(std::move(mods));
  }
  return cats;
}

bool change(Opt& o, int dir) {
  const int v = o.get();
  int nv = v;
  switch (o.kind) {
  case Kind::Toggle:
    nv = v ? 0 : 1;
    break;
  case Kind::Choice: {
    const int n = static_cast<int>(o.names.size());
    nv = ((v + dir) % n + n) % n;
    break;
  }
  case Kind::Slider:
    nv = std::clamp(v + dir * o.step, o.lo, o.hi);
    break;
  }
  if (nv == v)
    return false;
  o.set(nv);
  return true;
}

std::string value_text(const Opt& o) {
  const int v = o.get();
  if (o.kind == Kind::Slider)
    return std::to_string(v) + " %";
  if (v >= 0 && v < static_cast<int>(o.names.size()))
    return o.names[v];
  return "?";
}

bool pressed(std::initializer_list<ImGuiKey> keys, bool repeat = true) {
  for (ImGuiKey k : keys)
    if (ImGui::IsKeyPressed(k, repeat))
      return true;
  return false;
}

ImVec2 operator+(ImVec2 a, ImVec2 b) { return {a.x + b.x, a.y + b.y}; }

void text_outlined(ImDrawList* dl, ImFont* f, float size, ImVec2 p, ImU32 col, ImU32 outline, float w,
                   const char* t) {
  static const float kDirs[8][2] = {{-1, 0}, {1, 0}, {0, -1}, {0, 1}, {-1, -1}, {1, -1}, {-1, 1}, {1, 1}};
  for (const auto& d : kDirs)
    dl->AddText(f, size, ImVec2(p.x + d[0] * w, p.y + d[1] * w), outline, t);
  dl->AddText(f, size, p, col, t);
}

ImVec2 text_size(ImFont* f, float size, const char* t, float wrap = 0.f) {
  return f->CalcTextSizeA(size, FLT_MAX, wrap, t);
}

// Capsule (fully rounded rectangle) with a top highlight.
void capsule(ImDrawList* dl, ImVec2 a, ImVec2 b, ImU32 fill, ImU32 border, float thick) {
  const float r = (b.y - a.y) * 0.5f;
  dl->AddRectFilled(a, b, fill, r);
  dl->AddRectFilled(ImVec2(a.x + r * 0.5f, a.y + 2.f), ImVec2(b.x - r * 0.5f, a.y + (b.y - a.y) * 0.45f),
                    IM_COL32(255, 255, 255, 28), r * 0.8f);
  if (thick > 0.f)
    dl->AddRect(a, b, border, r, 0, thick);
}

std::string g_testSpec;  // SH_PCMENU="t:cat:row" opens the menu at t seconds (automated tests)
bool g_testDone = false;
bool g_testPress = false;  // SH_PCMENU="t:cat:row:1": also change that row's value once
std::atomic<bool> g_requestOpen{false};  // the game's PC hexagon was chosen (guest thread)
bool g_confirmArmed = true;

}  // namespace

bool is_open() { return g_open; }

void set_open(const AuroraRecompMenu* m, bool open) {
  if (open == g_open)
    return;
  g_open = open;
  PADBlockInput(open);  // the game sees a neutral pad while the menu is up
  if (!open && m != nullptr && m->save != nullptr)
    m->save();
}

void draw(const AuroraRecompMenu* mp) {
  if (mp == nullptr)
    return;
  const AuroraRecompMenu& m = *mp;
  g_lang = m.language != nullptr ? std::clamp(*m.language, 0, 4) : 0;
  ImGuiIO& io = ImGui::GetIO();
  ImFont* font = imgui::g_menuFont != nullptr ? imgui::g_menuFont : ImGui::GetFont();
  const ImVec2 ds = io.DisplaySize;
  if (ds.x < 64.f || ds.y < 64.f)
    return;

  if (!g_testDone) {
    if (const char* t = std::getenv("SH_PCMENU")) {
      double at = 0;
      int cat = 0, row = 0, press = 0;
      std::sscanf(t, "%lf:%d:%d:%d", &at, &cat, &row, &press);
      if (ImGui::GetTime() >= at) {
        g_testDone = true;
        set_open(mp, true);
        g_cat = cat;
        g_row = row;
        g_testPress = press != 0;
      }
    } else {
      g_testDone = true;
    }
  }

  if (g_requestOpen.exchange(false) && !g_open) {
    set_open(mp, true);
    g_cat = 0;
    g_row = 0;
    g_confirmArmed = false;
  }
  // Open / close.
  const bool toggle_key = pressed({ImGuiKey_F1, ImGuiKey_GamepadBack}, false);
  if (toggle_key)
    set_open(mp, !g_open);
  else if (g_open && pressed({ImGuiKey_Escape, ImGuiKey_GamepadFaceRight, ImGuiKey_Backspace}, false))
    set_open(mp, false);

  ImDrawList* dl = ImGui::GetForegroundDrawList();
  const float us = ds.y / 900.f;

  // Toast (example photos being taken, etc.).
  {
    std::lock_guard lk{g_mutex};
    if (!g_status.empty()) {
      const float sz = 24.f * us;
      const ImVec2 ts = text_size(font, sz, g_status.c_str());
      const ImVec2 p(20.f * us, ds.y - ts.y - 30.f * us);
      capsule(dl, ImVec2(p.x - 14 * us, p.y - 8 * us), ImVec2(p.x + ts.x + 14 * us, p.y + ts.y + 8 * us),
              IM_COL32(10, 25, 80, 220), IM_COL32(90, 190, 255, 255), 2.f * us);
      dl->AddText(font, sz, p, IM_COL32(255, 255, 255, 255), g_status.c_str());
    }
  }

  if (!g_open) {
    if (g_optionsScreen.load()) {
      // Prompt on the game's Options screen, in its capsule style.
      const int style = m.button_style != nullptr ? *m.button_style : 0;
      const char* btn = style == 3 ? "SHARE" : style == 2 ? "VIEW" : "SELECT";
      char text[64];
      std::snprintf(text, sizeof text, "%s", T("Opciones PC"));
      const float sz = 30.f * us, bsz = 20.f * us;
      const ImVec2 ts = text_size(font, sz, text), bs = text_size(font, bsz, btn), ks = text_size(font, bsz, "F1");
      const float h = 54.f * us;
      const float wcap = 24 * us + bs.x + 24 * us + ts.x + 26 * us + ks.x + 30 * us;
      const float x0 = ds.x * 0.5f - wcap * 0.5f, y0 = ds.y * 0.86f;
      const float pulse = 0.5f + 0.5f * std::sin(static_cast<float>(ImGui::GetTime()) * 3.f);
      capsule(dl, ImVec2(x0, y0), ImVec2(x0 + wcap, y0 + h), IM_COL32(38, 40, 46, 235),
              IM_COL32(60, 170, 255, static_cast<int>(180 + 75 * pulse)), 3.f * us);
      float x = x0 + 16 * us;
      capsule(dl, ImVec2(x, y0 + 11 * us), ImVec2(x + bs.x + 20 * us, y0 + h - 11 * us), IM_COL32(15, 17, 20, 255),
              IM_COL32(120, 125, 135, 255), 1.5f * us);
      dl->AddText(font, bsz, ImVec2(x + 10 * us, y0 + (h - bs.y) * 0.5f), IM_COL32(235, 235, 235, 255), btn);
      x += bs.x + 32 * us;
      dl->AddText(font, sz, ImVec2(x, y0 + (h - ts.y) * 0.5f), IM_COL32(255, 255, 255, 255), text);
      x += ts.x + 18 * us;
      dl->AddRectFilled(ImVec2(x, y0 + 13 * us), ImVec2(x + ks.x + 14 * us, y0 + h - 13 * us),
                        IM_COL32(200, 205, 215, 255), 4 * us);
      dl->AddText(font, bsz, ImVec2(x + 7 * us, y0 + (h - ks.y) * 0.5f), IM_COL32(20, 20, 30, 255), "F1");
    }
    return;
  }

  std::vector<Category> cats = build(m);
  g_cat = std::clamp(g_cat, 0, static_cast<int>(cats.size()) - 1);
  Category& cat = cats[g_cat];
  g_row = std::clamp(g_row, 0, static_cast<int>(cat.opts.size()) - 1);
  bool changed = false;
  if (g_testPress) {
    g_testPress = false;
    changed |= change(cat.opts[g_row], +1);
  }

  // Input: pad, keyboard.
  if (pressed({ImGuiKey_GamepadL1, ImGuiKey_Q, ImGuiKey_PageUp}, false)) {
    g_cat = (g_cat + static_cast<int>(cats.size()) - 1) % static_cast<int>(cats.size());
    g_row = 0;
  } else if (pressed({ImGuiKey_GamepadR1, ImGuiKey_E, ImGuiKey_PageDown, ImGuiKey_Tab}, false)) {
    g_cat = (g_cat + 1) % static_cast<int>(cats.size());
    g_row = 0;
  } else {
    const int n = static_cast<int>(cat.opts.size());
    if (pressed({ImGuiKey_GamepadDpadUp, ImGuiKey_GamepadLStickUp, ImGuiKey_UpArrow, ImGuiKey_W}))
      g_row = (g_row + n - 1) % n;
    if (pressed({ImGuiKey_GamepadDpadDown, ImGuiKey_GamepadLStickDown, ImGuiKey_DownArrow, ImGuiKey_S}))
      g_row = (g_row + 1) % n;
    Opt& o = cat.opts[g_row];
    if (pressed({ImGuiKey_GamepadDpadLeft, ImGuiKey_GamepadLStickLeft, ImGuiKey_LeftArrow, ImGuiKey_A}))
      changed |= change(o, -1);
    if (pressed({ImGuiKey_GamepadDpadRight, ImGuiKey_GamepadLStickRight, ImGuiKey_RightArrow, ImGuiKey_D}))
      changed |= change(o, +1);
    // Opened with A on the game's PC hexagon: that press must not also change a value.
    if (!ImGui::IsKeyDown(ImGuiKey_GamepadFaceDown) && !ImGui::IsKeyDown(ImGuiKey_Enter) &&
        !ImGui::IsKeyDown(ImGuiKey_Space))
      g_confirmArmed = true;
    if (g_confirmArmed && pressed({ImGuiKey_GamepadFaceDown, ImGuiKey_Enter, ImGuiKey_Space}, false))
      changed |= change(o, +1);
  }
  if (g_cat >= static_cast<int>(cats.size()))
    g_cat = 0;
  Category& c = cats[g_cat];
  g_row = std::clamp(g_row, 0, static_cast<int>(c.opts.size()) - 1);

  // Layout: a 16:9 panel in design units (1422 x 800).
  float H = std::min(ds.y * 0.92f, ds.x * 0.96f * 9.f / 16.f);
  const float W = H * 16.f / 9.f;
  const ImVec2 o((ds.x - W) * 0.5f, (ds.y - H) * 0.5f);
  const float s = H / 800.f;
  auto P = [&](float x, float y) { return ImVec2(o.x + x * s, o.y + y * s); };
  const float t = static_cast<float>(ImGui::GetTime());
  const float pulse = 0.5f + 0.5f * std::sin(t * 4.f);
  const ImVec2 mouse = io.MousePos;
  const bool click = ImGui::IsMouseClicked(ImGuiMouseButton_Left);
  auto hover = [&](ImVec2 a, ImVec2 b) { return mouse.x >= a.x && mouse.x < b.x && mouse.y >= a.y && mouse.y < b.y; };

  // Backdrop and panel.
  dl->AddRectFilled(ImVec2(0, 0), ds, IM_COL32(0, 0, 20, 170));
  const ImVec2 pa = P(0, 0), pb = P(1422, 800);
  dl->AddRectFilledMultiColor(pa, pb, IM_COL32(12, 40, 150, 245), IM_COL32(12, 40, 150, 245),
                              IM_COL32(6, 18, 80, 245), IM_COL32(6, 18, 80, 245));
  dl->PushClipRect(pa, pb, true);
  for (float x = -800.f; x < 1422.f; x += 46.f)  // diagonal stripes
    dl->AddLine(P(x, 800), P(x + 800, 0), IM_COL32(255, 255, 255, 10), 14.f * s);
  dl->PopClipRect();
  dl->AddRect(pa, pb, IM_COL32(90, 190, 255, 255), 18.f * s, 0, 4.f * s);

  // Header band with the title.
  dl->AddQuadFilled(P(0, 24), P(720, 24), P(670, 104), P(0, 104), IM_COL32(255, 150, 0, 255));
  dl->AddQuadFilled(P(0, 24), P(720, 24), P(704, 50), P(0, 50), IM_COL32(255, 205, 40, 255));
  text_outlined(dl, font, 58.f * s, P(40, 32), IM_COL32(255, 255, 255, 255), IM_COL32(20, 40, 160, 255), 3.f * s,
                T("OPCIONES PC"));

  // Category tabs.
  {
    const float x0 = 130.f, x1 = 1292.f, gap = 14.f;
    const int n = static_cast<int>(cats.size());
    const float tw = (x1 - x0 - gap * (n - 1)) / n;
    for (int i = 0; i < n; ++i) {
      const ImVec2 a = P(x0 + i * (tw + gap), 124), b = P(x0 + i * (tw + gap) + tw, 172);
      if (click && hover(a, b)) {
        g_cat = i;
        g_row = 0;
      }
      const bool sel = i == g_cat;
      capsule(dl, a, b, sel ? IM_COL32(255, 205, 40, 255) : IM_COL32(15, 45, 140, 255),
              sel ? IM_COL32(255, 255, 255, 255) : IM_COL32(80, 170, 255, 255), 2.5f * s);
      const ImVec2 ts = text_size(font, 28.f * s, cats[i].name);
      dl->AddText(font, 28.f * s, ImVec2((a.x + b.x - ts.x) * 0.5f, (a.y + b.y - ts.y) * 0.5f),
                  sel ? IM_COL32(15, 30, 110, 255) : IM_COL32(255, 255, 255, 255), cats[i].name);
    }
    auto hint = [&](float xa, float xb, const char* label) {
      const ImVec2 a = P(xa, 130), b = P(xb, 166);
      capsule(dl, a, b, IM_COL32(30, 32, 38, 255), IM_COL32(140, 145, 155, 255), 1.5f * s);
      const ImVec2 ts = text_size(font, 20.f * s, label);
      dl->AddText(font, 20.f * s, ImVec2((a.x + b.x - ts.x) * 0.5f, (a.y + b.y - ts.y) * 0.5f),
                  IM_COL32(230, 230, 230, 255), label);
    };
    hint(40, 118, "L1 / Q");
    hint(1304, 1382, "R1 / E");
  }

  // Option rows (scrolling when there are more than fit).
  Category& cur = cats[std::clamp(g_cat, 0, static_cast<int>(cats.size()) - 1)];
  g_row = std::clamp(g_row, 0, static_cast<int>(cur.opts.size()) - 1);
  constexpr int kVisibleRows = 7;
  const int nrows = static_cast<int>(cur.opts.size());
  const int first = std::clamp(g_row - (kVisibleRows - 2), 0, std::max(0, nrows - kVisibleRows));
  if (first > 0)
    dl->AddTriangleFilled(P(410, 186), P(430, 186), P(420, 176), IM_COL32(255, 230, 80, 255));
  if (first + kVisibleRows < nrows)
    dl->AddTriangleFilled(P(410, 762), P(430, 762), P(420, 772), IM_COL32(255, 230, 80, 255));
  for (int i = first; i < std::min(nrows, first + kVisibleRows); ++i) {
    Opt& opt = cur.opts[i];
    const float y = 200.f + (i - first) * 80.f;
    const ImVec2 a = P(40, y), b = P(800, y + 66);
    const bool sel = i == g_row;
    if (hover(a, b) && (io.MouseDelta.x != 0.f || io.MouseDelta.y != 0.f || click))
      g_row = i;
    if (click && hover(a, b)) {
      const float mid = o.x + 640.f * s;
      if (opt.kind == Kind::Toggle)
        changed |= change(opt, 1);
      else
        changed |= change(opt, mouse.x < mid ? -1 : 1);
    }
    if (sel)
      capsule(dl, a, b, IM_COL32(40, 140, 255, 255), IM_COL32(255, 220, 60, static_cast<int>(160 + 95 * pulse)),
              3.5f * s);
    else
      capsule(dl, a, b, IM_COL32(8, 25, 90, 225), IM_COL32(60, 120, 220, 255), 2.f * s);
    float fs = 30.f * s;
    const float label_w = 440.f * s;  // up to the value arrows
    ImVec2 ls = text_size(font, fs, opt.label);
    if (ls.x > label_w) {  // long mod folder names: smaller, then clipped
      fs = std::max(20.f * s, fs * label_w / ls.x);
      ls = text_size(font, fs, opt.label);
    }
    dl->PushClipRect(a, ImVec2(a.x + 30.f * s + label_w, b.y), true);
    dl->AddText(font, fs, ImVec2(a.x + 30.f * s, (a.y + b.y - ls.y) * 0.5f), IM_COL32(255, 255, 255, 255), opt.label);
    dl->PopClipRect();
    // Value: arrows + text, or a bar for sliders.
    const float vx0 = o.x + 488.f * s, vx1 = o.x + 778.f * s, cy = (a.y + b.y) * 0.5f;
    const ImU32 arrow = sel ? IM_COL32(255, 230, 80, 255) : IM_COL32(120, 160, 230, 255);
    const float ar = 9.f * s;
    dl->AddTriangleFilled(ImVec2(vx0, cy), ImVec2(vx0 + ar * 1.6f, cy - ar), ImVec2(vx0 + ar * 1.6f, cy + ar), arrow);
    dl->AddTriangleFilled(ImVec2(vx1, cy), ImVec2(vx1 - ar * 1.6f, cy - ar), ImVec2(vx1 - ar * 1.6f, cy + ar), arrow);
    const std::string vt = value_text(opt);
    if (opt.kind == Kind::Slider) {
      const float bx0 = vx0 + 26.f * s, bx1 = vx1 - 110.f * s;
      const float f = static_cast<float>(opt.get() - opt.lo) / static_cast<float>(opt.hi - opt.lo);
      dl->AddRectFilled(ImVec2(bx0, cy - 7 * s), ImVec2(bx1, cy + 7 * s), IM_COL32(5, 15, 60, 255), 7 * s);
      dl->AddRectFilled(ImVec2(bx0, cy - 7 * s), ImVec2(bx0 + (bx1 - bx0) * f, cy + 7 * s),
                        IM_COL32(255, 205, 40, 255), 7 * s);
      const ImVec2 vs = text_size(font, 26.f * s, vt.c_str());
      dl->AddText(font, 26.f * s, ImVec2(vx1 - 26.f * s - vs.x, cy - vs.y * 0.5f), IM_COL32(255, 255, 255, 255),
                  vt.c_str());
    } else {
      const ImVec2 vs = text_size(font, 27.f * s, vt.c_str());
      dl->AddText(font, 27.f * s, ImVec2((vx0 + vx1 - vs.x) * 0.5f, cy - vs.y * 0.5f),
                  sel ? IM_COL32(255, 240, 150, 255) : IM_COL32(220, 230, 255, 255), vt.c_str());
    }
  }

  // Example (photo or drawing) and description of the selected option.
  {
    Opt& opt = cur.opts[g_row];
    const ImVec2 fa = P(830, 200), fb = P(1382, 510);
    dl->AddRectFilled(fa, fb, IM_COL32(0, 0, 0, 255), 10.f * s);
    const std::string key = opt.photo ? opt.photo(opt.get()) : std::string();
    bool drawn = false;
    if (!key.empty()) {
      std::lock_guard lk{g_mutex};
      auto it = g_previews.find(key);
      if (it != g_previews.end()) {
        Preview& pv = it->second;
        if (!pv.rgba.empty()) {
          pv.tex = aurora_imgui_add_texture(pv.w, pv.h, pv.rgba.data());
          pv.rgba.clear();
          pv.rgba.shrink_to_fit();
        }
        if (pv.tex != 0 && pv.w != 0 && pv.h != 0) {
          // Fit (letterbox) inside the frame.
          const float bw = fb.x - fa.x - 8 * s, bh = fb.y - fa.y - 8 * s;
          const float sc = std::min(bw / pv.w, bh / pv.h);
          const float iw = pv.w * sc, ih = pv.h * sc;
          const ImVec2 ia((fa.x + fb.x - iw) * 0.5f, (fa.y + fb.y - ih) * 0.5f);
          dl->AddImageRounded(pv.tex, ia, ImVec2(ia.x + iw, ia.y + ih), ImVec2(0, 0), ImVec2(1, 1),
                              IM_COL32(255, 255, 255, 255), 6.f * s);
          drawn = true;
        }
      }
    }
    if (!drawn) {
      const char* msg = opt.box != nullptr ? opt.box : T("Sin foto de ejemplo\n(custom/options_screenshots)");
      const float wrap = fb.x - fa.x - 40.f * s;
      const ImVec2 ts = text_size(font, 26.f * s, msg, wrap);
      dl->AddText(font, 26.f * s, ImVec2((fa.x + fb.x - ts.x) * 0.5f, (fa.y + fb.y - ts.y) * 0.5f),
                  IM_COL32(200, 210, 240, 255), msg, nullptr, wrap);
    }
    dl->AddRect(fa, fb, IM_COL32(255, 205, 40, 255), 10.f * s, 0, 4.f * s);
    if (!key.empty() && drawn && key != "sound" && key != "language") {  // "Ejemplo: <value>" tag
      char tag[96];
      std::snprintf(tag, sizeof tag, T("Ejemplo: %s"), value_text(opt).c_str());
      const ImVec2 ts = text_size(font, 20.f * s, tag);
      const ImVec2 ta(fa.x + 12 * s, fa.y + 12 * s);
      dl->AddRectFilled(ta, ImVec2(ta.x + ts.x + 16 * s, ta.y + ts.y + 8 * s), IM_COL32(0, 0, 0, 170), 5 * s);
      dl->AddText(font, 20.f * s, ImVec2(ta.x + 8 * s, ta.y + 4 * s), IM_COL32(255, 230, 120, 255), tag);
    }
    dl->PushClipRect(P(830, 520), P(1390, 790), true);
    dl->AddText(font, 30.f * s, P(834, 526), IM_COL32(255, 205, 40, 255), opt.label, nullptr, 546.f * s);
    const float label_h = text_size(font, 30.f * s, opt.label, 546.f * s).y;
    dl->AddText(font, 24.f * s, ImVec2(o.x + 834.f * s, o.y + 526.f * s + label_h + 10.f * s),
                IM_COL32(230, 236, 255, 255), opt.desc, nullptr, 546.f * s);
    dl->PopClipRect();
  }

  // Mods changed that only apply on restart: warning in the header band.
  if (m.mods_restart != nullptr && m.mods_restart()) {
    const char* warn = T("Reinicia el juego para aplicar los cambios de mods");
    const float fs = 24.f * s;
    const ImVec2 ts = text_size(font, fs, warn);
    const ImVec2 a(o.x + 1382.f * s - ts.x - 40.f * s, o.y + 42.f * s), b(o.x + 1382.f * s, o.y + 92.f * s);
    capsule(dl, a, b, IM_COL32(170, 20, 20, 240), IM_COL32(255, 220, 60, static_cast<int>(160 + 95 * pulse)),
            3.f * s);
    dl->AddText(font, fs, ImVec2(a.x + 20.f * s, (a.y + b.y - ts.y) * 0.5f), IM_COL32(255, 255, 255, 255), warn);
  }

  if (changed && m.apply != nullptr)
    m.apply();
}

}  // namespace aurora::pcmenu

extern "C" {
void aurora_pcmenu_set_options_screen(bool visible) { aurora::pcmenu::g_optionsScreen = visible; }
// Open the menu on its first page (the game's PC hexagon). Any thread.
void aurora_pcmenu_request_open() { aurora::pcmenu::g_requestOpen = true; }
bool aurora_pcmenu_is_open() { return aurora::pcmenu::g_open; }
// Example photo for an option value (tight RGBA8); replaces an earlier one. Any thread.
void aurora_pcmenu_set_preview(const char* key, uint32_t w, uint32_t h, const uint8_t* rgba) {
  if (key == nullptr || rgba == nullptr || w == 0 || h == 0)
    return;
  std::lock_guard lk{aurora::pcmenu::g_mutex};
  auto& pv = aurora::pcmenu::g_previews[key];
  pv.w = w;
  pv.h = h;
  pv.rgba.assign(rgba, rgba + size_t(w) * h * 4u);
  pv.tex = 0;  // re-uploaded on next use (the old texture stays alive until shutdown)
}
// Short status line shown at the bottom left ("" hides it). Any thread.
void aurora_pcmenu_set_status(const char* text) {
  std::lock_guard lk{aurora::pcmenu::g_mutex};
  aurora::pcmenu::g_status = text != nullptr ? text : "";
}
}
