#pragma once

#include <cstdint>

// Recomp options bridge (filled by the game runtime; layout shared with runtime/src/settings.cpp).
extern "C" struct AuroraRecompMenu {
  int* aspect;            // 0 4:3, 1 16:9, 2 auto
  float* internal_scale;  // 0 native, < 0 fraction of native, else multiple of 640x480
  bool* model_shine;
  bool* texture_smooth;
  unsigned* anisotropy;
  bool* pillarbox_2d;
  bool* show_fps;
  bool* fullscreen;
  bool* hud_wide;
  bool* vsync;
  int* volume;        // 0..100
  int* language;      // game language 0 en, 1 de, 2 fr, 3 es, 4 it (applies on restart)
  int* button_style;  // 0 auto, 1 GameCube, 2 Xbox, 3 PlayStation
  int* music_volume;  // 0..100 per category (multiplied by the master volume)
  int* sfx_volume;
  int* voice_volume;
  int* hud_filter;  // 0 original, 1 bilinear, 2 scale2x
  void (*apply)();
  void (*save)();
  bool* mods;  // load mods\ at all (applies on restart)
  int (*mod_count)();  // folders of mods\ (also the disabled ones)
  const char* (*mod_name)(int);
  const char* (*mod_desc)(int);
  int (*mod_get)(int);
  void (*mod_set)(int, int);
  int (*mods_restart)();  // a change only applies when the game starts again
  bool* hd_font;          // game texts redrawn with the HD font (Nunito)
  int* renderer;          // AuroraBackend (0 auto, 2 D3D12, 1 D3D11, 4 Vulkan); applies on restart
  bool* nitpick_team_select;  // Nitpicks (original-game quirks, off = original): team select parts
  int* subtitle_bg;           // band behind the subtitles: 0 none, 1 translucent, 2 black
  int* subtitle_size;         // subtitle size, percent (50..100)
};

struct ImFont;

namespace aurora::imgui {
// Large UI font for the options menu (Segoe UI Bold from Windows), or nullptr.
extern ImFont* g_menuFont;
}

namespace aurora::pcmenu {
// Draws the PC options menu (and the Options-screen prompt) for this frame; handles its input.
void draw(const AuroraRecompMenu* menu);
bool is_open();
void set_open(const AuroraRecompMenu* menu, bool open);
}  // namespace aurora::pcmenu
