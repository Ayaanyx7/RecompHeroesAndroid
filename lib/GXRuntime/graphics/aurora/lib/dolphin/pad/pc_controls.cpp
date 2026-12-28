// The mouse and the bindings of Controles in the stages. Notas: docs/notas_codigo.md#pc_controls
#include "pc_controls.hpp"

#include "../../input.hpp"

#include <aurora/key_prompt.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <utility>
#include <vector>

extern "C" double aurora_burst_elapsed();

namespace aurora::pc_controls {
namespace {
constexpr float kDragPerCount = 0.006f;   // type B: stick per mouse count
constexpr float kCursorGain = 4.f;        // type A: stick per half window
constexpr float kCursorDeadZone = 0.025f;
constexpr float kPcStickDeadZone = 40.f, kPcStickRange = 60.f, kPcStickFull = 128.f;
constexpr float kGameStickMinimum = 15.f, kGameStickFull = 64.f;  // PADClamp's minimum, the game's full stick
constexpr float kTurnPerCount = 0.05f * 65536.f / 360.f;          // Camera: 0.05 degrees per mouse count
constexpr int kMaxTurnReads = 6;   // reads a turn waits for the game, which takes none in a scripted camera
constexpr int kMaxNotches = 2;  // wheel notches waiting: a fast spin does not go on after the wheel stops

std::atomic<int> g_mode{PAD_PC_MOUSE_OFF};
std::atomic<float> g_sensitivity{1.f};
std::atomic<bool> g_invertX{false};
std::atomic<bool> g_used{false};  // a binding, a mouse button or the wheel, on the last read

std::mutex g_bindingsMutex;
std::vector<PADPcBinding> g_bindings;

// Everything below: the game thread's (PADRead and PADTakePc*).
input::RawMouse g_mouse{};
float g_dragX = 0.f, g_dragY = 0.f;  // type B: the stick, kept when the button is let go
float g_turn = 0.f;                  // Camera: turn the game has not taken yet, 65536 = 360 degrees
int g_turnReads = 0;                 // reads since the game last took it
int g_notches = 0;                   // wheel notches to play, up > 0
bool g_notchHeld = false;            // the last read pressed one: this one releases it

void still() noexcept {
  g_dragX = g_dragY = g_turn = 0.f;
  g_notches = 0;
  g_notchHeld = false;
}

// -1 / 1 for the read that presses a wheel notch, with a released read between two.
int take_notch() noexcept {
  if (g_notchHeld || g_notches == 0) {
    g_notchHeld = false;
    return 0;
  }
  const int notch = g_notches > 0 ? 1 : -1;
  g_notches -= notch;
  g_notchHeld = true;
  return notch;
}

// The PC release's mouse stick (-1..1, y down) as the raw stick that gives the game the same value.
void add_stick(PADStatus& status, const float x, const float y) noexcept {
  const auto dead = [](const float v) {
    const float m = std::max(std::abs(v) * kPcStickFull - kPcStickDeadZone, 0.f);
    return std::copysign(m, v);
  };
  float sx = dead(x), sy = dead(-y);
  const float m = std::hypot(sx, sy);
  if (m <= 0.f)
    return;
  const float scale = std::min(m, kPcStickRange) / m / kPcStickRange * kGameStickFull;
  const auto raw = [scale](const float v) {
    return static_cast<s8>(v == 0.f ? 0.f : std::copysign(kGameStickMinimum + std::abs(v) * scale, v));
  };
  status.stickX = raw(sx);
  status.stickY = raw(sy);
}

// Types A and B: moving with PAD_PC_MOVE held. The keys win, and stop what type B keeps.
void move(PADStatus& status, const int mode, const bool held, const bool keeps) noexcept {
  if (status.stickX != 0 || status.stickY != 0) {
    g_dragX = g_dragY = 0.f;
    return;
  }
  if (mode == PAD_PC_MOUSE_TYPE_A) {
    const auto axis = [](const float v) {
      return std::abs(v) < kCursorDeadZone ? 0.f : std::clamp(v * kCursorGain, -1.f, 1.f);
    };
    if (held)
      add_stick(status, axis(g_mouse.x), axis(g_mouse.y));
    return;
  }
  if (held) {
    const auto drag = [](float& v, const float counts) {
      const float d = counts * kDragPerCount * g_sensitivity.load(std::memory_order_relaxed);
      v = v * d < 0.f ? 0.f : std::clamp(v + d, -1.f, 1.f);  // dragging back stops first
    };
    drag(g_dragX, g_mouse.dx);
    drag(g_dragY, g_mouse.dy);
  } else if (!keeps) {
    g_dragX = g_dragY = 0.f;
  }
  add_stick(status, g_dragX, g_dragY);
}

// Tests: SH_PADMOUSE="t:seconds:buttons:dx:dy:notches;..." (buttons L, R, M or -; dx / dy per read, in type A
// the cursor from the window's centre in percent; X and Y are buttons 4 and 5): the test window never has the focus.
void add_test_mouse(input::RawMouse& mouse) noexcept {
  struct Step {
    double t, length;
    u32 buttons;
    float dx, dy;
    int notches;
    bool wheel;
  };
  static std::vector<Step> steps = [] {
    std::vector<Step> v;
    for (const char* s = std::getenv("SH_PADMOUSE"); s != nullptr && *s != 0;) {
      Step st{};
      char buttons[8]{};
      if (std::sscanf(s, "%lf:%lf:%7[^:]:%f:%f:%d", &st.t, &st.length, buttons, &st.dx, &st.dy, &st.notches) == 6) {
        for (const char* b = buttons; *b != 0; ++b)
          st.buttons |= *b == 'L' ? MS_BUTTON_LEFT : *b == 'R' ? MS_BUTTON_RIGHT : *b == 'M' ? MS_BUTTON_MIDDLE
                        : *b == 'X' ? MS_BUTTON_X1 : *b == 'Y' ? MS_BUTTON_X2 : 0u;
        v.push_back(st);
      }
      while (*s != 0 && *s++ != ';') {
      }
    }
    return v;
  }();
  if (steps.empty())
    return;
  const double now = aurora_burst_elapsed();
  for (Step& st : steps) {
    if (now < st.t || now >= st.t + st.length)
      continue;
    mouse.buttons |= st.buttons;
    mouse.dx += st.dx;
    mouse.dy += st.dy;
    mouse.x = st.dx / 100.f;
    mouse.y = st.dy / 100.f;
    if (!std::exchange(st.wheel, true))
      mouse.notches += st.notches;
  }
}
} // namespace

void begin_read() noexcept {
  g_mouse = input::raw_mouse_read();
  if (g_mouse.lost)
    still();  // type B keeps its stick without the button: not after Alt+Tab
  add_test_mouse(g_mouse);
  g_used.store(g_mode.load(std::memory_order_relaxed) != PAD_PC_MOUSE_OFF && (g_mouse.buttons != 0 || g_mouse.notches != 0),
               std::memory_order_relaxed);
}

void add_bindings(PADStatus& status, const Context context, const bool* keys, const int numKeys,
                  const bool paused) noexcept {
  const int mode = g_mode.load(std::memory_order_relaxed);
  const bool stage = context == Context::Stage, mouse = stage && mode != PAD_PC_MOUSE_OFF;
  const auto down = [&](const s32 key) { return key > 0 && key < numKeys && keys[key]; };
  int notch = 0;
  if (mouse) {
    g_notches = std::clamp(g_notches + g_mouse.notches, -kMaxNotches, kMaxNotches);
    notch = take_notch();
  }
  const auto active = [&](const PADPcBinding& b) {
    if (b.input > 0)
      return down(b.input) && b.input != SDL_SCANCODE_ESCAPE && !(paused && b.input == SDL_SCANCODE_BACKSPACE);
    if (!mouse)
      return false;
    if (b.input == PAD_KEY_WHEEL_UP || b.input == PAD_KEY_WHEEL_DOWN)
      return notch == (b.input == PAD_KEY_WHEEL_UP ? 1 : -1);
    return std::ranges::any_of(key_prompt::kMouseInputs, [&](const auto& m) { return m.input == b.input && (g_mouse.buttons & m.button) != 0u; });
  };

  std::lock_guard lock{g_bindingsMutex};
  bool moving = false, used = false;
  int x[2]{}, y[2]{};
  for (const PADPcBinding& b : g_bindings) {
    if (!active(b))
      continue;
    used = true;
    if (b.command == PAD_PC_MOVE) {
      moving = true;
      continue;
    }
    status.button |= b.button;
    switch (b.axis) {
    case PAD_AXIS_LEFT_X_POS: ++x[0]; break;
    case PAD_AXIS_LEFT_X_NEG: --x[0]; break;
    case PAD_AXIS_LEFT_Y_POS: ++y[0]; break;
    case PAD_AXIS_LEFT_Y_NEG: --y[0]; break;
    case PAD_AXIS_RIGHT_X_POS: ++x[1]; break;
    case PAD_AXIS_RIGHT_X_NEG: --x[1]; break;
    case PAD_AXIS_RIGHT_Y_POS: ++y[1]; break;
    case PAD_AXIS_RIGHT_Y_NEG: --y[1]; break;
    case PAD_AXIS_TRIGGER_L: status.triggerLeft = 255; break;
    case PAD_AXIS_TRIGGER_R: status.triggerRight = 255; break;
    default: break;
    }
  }
  if (used)
    g_used.store(true, std::memory_order_relaxed);
  const auto add = [](s8& stick, const int v) { stick = static_cast<s8>(std::clamp(stick + v * 127, -127, 127)); };
  add(status.stickX, x[0]);
  add(status.stickY, y[0]);
  add(status.substickX, x[1]);
  add(status.substickY, y[1]);
  if (!stage)
    return;

  if (++g_turnReads > kMaxTurnReads)
    g_turn = 0.f;
  if (mode == PAD_PC_MOUSE_TYPE_A || mode == PAD_PC_MOUSE_TYPE_B)
    move(status, mode, moving, true);
  if (mode == PAD_PC_MOUSE_CAMERA) {
    const float turn = g_mouse.dx * kTurnPerCount * g_sensitivity.load(std::memory_order_relaxed);
    g_turn += g_invertX.load(std::memory_order_relaxed) ? -turn : turn;
    if (g_turn >= 1.f)  // what the game looks at to hand the camera to the player
      status.button |= PAD_TRIGGER_L;
    else if (g_turn <= -1.f)
      status.button |= PAD_TRIGGER_R;
  }
}

void add_menu_mouse(PADStatus& status) noexcept {
  const int mode = g_mode.load(std::memory_order_relaxed);
  if (mode == PAD_PC_MOUSE_OFF)
    return;
  g_notches = std::clamp(g_notches + g_mouse.notches, -kMaxNotches, kMaxNotches);
  const int notch = take_notch();
  if ((g_mouse.buttons & MS_BUTTON_LEFT) != 0u)
    status.button |= PAD_BUTTON_A;
  if ((g_mouse.buttons & MS_BUTTON_RIGHT) != 0u)
    status.button |= PAD_BUTTON_B;
  if (notch != 0)
    status.button |= notch > 0 ? PAD_BUTTON_UP : PAD_BUTTON_DOWN;
}

void end_read(const Context context) noexcept {
  const int mode = g_mode.load(std::memory_order_relaxed);
  static Context s_last = Context::Idle;
  static int s_mode = PAD_PC_MOUSE_OFF;
  if (context != s_last || mode != s_mode)
    still();  // nothing kept goes on in the next screen
  s_last = context;
  s_mode = mode;
  // Type A needs the cursor; the others hide it, without a window edge to stop at or a click outside.
  input::raw_mouse_capture(context == Context::Stage && mode != PAD_PC_MOUSE_OFF && mode != PAD_PC_MOUSE_TYPE_A);
}

} // namespace aurora::pc_controls

using namespace aurora::pc_controls;

void PADSetPcControls(const int mouse, const f32 sensitivity, const BOOL invertX) {
  g_mode = std::clamp(mouse, PAD_PC_MOUSE_OFF, PAD_PC_MOUSE_TYPE_B);
  g_sensitivity = sensitivity;
  g_invertX = invertX != FALSE;
}

void PADSetPcBindings(const PADPcBinding* bindings, const u32 count) {
  std::lock_guard lock{g_bindingsMutex};
  g_bindings.assign(bindings, bindings + count);
}

s32 PADTakePcCameraTurn() {
  const float whole = std::trunc(g_turn);
  g_turn -= whole;
  g_turnReads = 0;
  return static_cast<s32>(whole);
}

BOOL PADPcControlsUsed() { return g_used.load(std::memory_order_relaxed); }

BOOL PADGetPcMouseBinding(const PADButton button, s32* input) {
  if (g_mode.load(std::memory_order_relaxed) == PAD_PC_MOUSE_OFF)
    return FALSE;
  std::lock_guard lock{g_bindingsMutex};
  for (const PADPcBinding& b : g_bindings) {
    if (b.button == button && b.prompt && b.input < PAD_KEY_INVALID) {
      *input = b.input;
      return TRUE;
    }
  }
  return FALSE;
}
