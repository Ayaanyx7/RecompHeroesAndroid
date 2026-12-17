#pragma once

#include <cstdint>

#include <aurora/recomp_bridge.h>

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

