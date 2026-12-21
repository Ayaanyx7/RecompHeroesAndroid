#pragma once

#include <cstdint>

#include <aurora/recomp_bridge.h>

extern "C" void aurora_ach_set_api(const AuroraAchApi* api);
extern "C" void aurora_ach_request_open();              // opens the menu frame on the achievements screen
extern "C" uint32_t aurora_ach_popup_shown();           // the unlock popup up (id, 0 none)
extern "C" void aurora_ach_popup_hold(float progress, bool possible);  // hold D-pad up on it
extern "C" void aurora_ach_popup_dismiss(uint32_t id);
extern "C" void aurora_ach_request_detail(uint32_t id, bool live);  // the screen on id's detail
extern "C" void aurora_ach_request_shot(uint32_t id);               // screenshot of the next game frame for an unlock
extern "C" void aurora_ach_unlock_popup(uint32_t id, const char* title, const char* desc);  // unlock popup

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

