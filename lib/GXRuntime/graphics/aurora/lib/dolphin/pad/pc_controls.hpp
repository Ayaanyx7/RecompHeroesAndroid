#pragma once
// Controles in the stages, on the keyboard's port: the mouse and the bindings beyond one key per button
// (PADSetPcBindings), read by PADRead (pad.cpp). Notas: docs/notas_codigo.md#pc_controls
#include <dolphin/pad.h>

namespace aurora::pc_controls {

enum class Context {
  Idle,   // nobody's, or the pause menu (it reads the mouse itself) or the PC menu
  Menus,  // the menus outside the stages
  Stage,
};
// In this order: begin_read once per PADRead, then one of the others for the keyboard's port.
void begin_read() noexcept;
// Outside the menus' fixed keys. `paused`: Esc and Backspace only close the pause menu.
void add_bindings(PADStatus& status, Context context, const bool* keys, int numKeys, bool paused) noexcept;
void add_menu_mouse(PADStatus& status) noexcept;  // the menus' fixed mouse
void end_read(Context context) noexcept;          // the context of the port that had the keyboard

} // namespace aurora::pc_controls
