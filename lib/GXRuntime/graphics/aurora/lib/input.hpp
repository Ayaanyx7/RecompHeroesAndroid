#pragma once

#include <mutex>
#include <string>
#include "dolphin/ms.h"
#include "dolphin/pad.h" // For PADDeaZones and PADButtonMapping
#include "SDL3/SDL_events.h"
#include "SDL3/SDL_gamepad.h"
#include "SDL3/SDL_keyboard.h"
#include "SDL3/SDL_keycode.h"
#include "SDL3/SDL_mouse.h"
#include "logging.hpp"

#include <absl/container/flat_hash_map.h>

namespace aurora::input {
extern Module Log;

struct GameController {
  SDL_Gamepad* m_controller = nullptr;
  bool m_isGameCube = false;
  Sint32 m_index = -1;
  bool m_hasRumble = false;
  PADDeadZones m_deadZones{
      .emulateTriggers = true,
      .useDeadzones = true,
      .stickDeadZone = 8000,
      .substickDeadZone = 8000,
      .leftTriggerActivationZone = 31150,
      .rightTriggerActivationZone = 31150,
  };
  uint16_t m_vid = 0;
  uint16_t m_pid = 0;
  std::array<PADButtonMapping, PAD_BUTTON_COUNT> m_buttonMapping{};
  std::array<PADAxisMapping, PAD_AXIS_COUNT> m_axisMapping{};
  uint16_t m_rumbleIntensityLow = 32767;
  uint16_t m_rumbleIntensityHigh = 32767;
  bool m_forceDeviceRumble = false;
  bool m_mappingLoaded = false;
  constexpr bool operator==(const GameController& other) const {
    return m_controller == other.m_controller && m_index == other.m_index;
  }
  uint8_t m_ledRed = 0xFF;
  uint8_t m_ledGreen = 0xFF;
  uint8_t m_ledBlue = 0xFF;
  bool m_isColorDirty = true;
  bool m_hasRgbLed = false;
};

GameController* get_controller_for_player(uint32_t player) noexcept;
Sint32 get_instance_for_player(uint32_t player) noexcept;
SDL_JoystickID add_controller(SDL_JoystickID which) noexcept;
void remove_controller(Uint32 instance) noexcept;
Sint32 player_index(Uint32 instance) noexcept;
void set_player_index(Uint32 instance, Sint32 index) noexcept;
std::string controller_name(Uint32 instance) noexcept;
bool is_gamecube(Uint32 instance) noexcept;
bool controller_has_rumble(Uint32 instance) noexcept;
void controller_rumble(uint32_t instance, uint16_t low_freq_intensity, uint16_t high_freq_intensity,
                       uint16_t duration_ms) noexcept;
void get_device_rumble_intensity(uint16_t* low_freq_intensity, uint16_t* high_freq_intensity) noexcept;
void set_device_rumble_intensity(uint16_t low_freq_intensity, uint16_t high_freq_intensity) noexcept;
uint32_t controller_count() noexcept;
void initialize() noexcept;
void directinput_probe_poll() noexcept;  // Windows: DirectInput auto mode (#85), each event poll
void steam_filter_poll() noexcept;       // Steam Input's pad filter left no pad: drop it, each event poll
void persist_controller_for_player(uint32_t player, const GameController* controller) noexcept;
extern absl::flat_hash_map<Uint32, GameController> g_GameControllers;
// Held while g_GameControllers changes (SDL events) and while the game thread reads pads (PADRead and
// friends): unplugging a controller mid-game used to free it under a running PADRead.
extern std::recursive_mutex g_GameControllersMutex;

// The mouse: fed by the window's events (window.cpp, positions already on the game's picture), read by the
// game thread through MSRead.
void mouse_motion(float x, float y, float xrel, float yrel) noexcept;
void mouse_button(Uint8 button, bool down, float x, float y) noexcept;
void mouse_wheel(float x, float y) noexcept;
void mouse_drop_buttons() noexcept;        // focus lost: nothing held, no click left half done
void mouse_block(bool block) noexcept;     // PADBlockInput: a still mouse for the game
MSStatus mouse_read() noexcept;            // since the last read

// The mouse as the hardware moves it, for the stages (pad/pc_controls.cpp): apart from the one above, which is
// read by other screens. Fed on the event thread, read by the game thread.
struct RawMouse {
  u32 buttons = 0;                // MS_BUTTON_*: held, or clicked since the last read
  float dx = 0.f, dy = 0.f;       // counts since the last read
  int notches = 0;                // wheel since the last read, away from the player > 0
  float x = 0.f, y = 0.f;         // the cursor, -1..1 from the window's centre
  bool lost = false;              // the window lost the focus since the last read
};
void raw_mouse_event(const SDL_Event& event, SDL_Window* window) noexcept;
RawMouse raw_mouse_read() noexcept;
void raw_mouse_capture(bool capture) noexcept;              // hides and holds the cursor, from the next poll
void raw_mouse_apply_capture(SDL_Window* window) noexcept;  // event thread

void shutdown() noexcept;
} // namespace aurora::input
