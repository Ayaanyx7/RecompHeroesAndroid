// Controles: the mouse in the stages (aurora pad/pc_controls.cpp), and the follow camera's turn and distance.
// Notas: docs/notas_codigo.md#pc_controls
#include <dolphin/pad.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdlib>

#include "ppc_recomp_shared.h"
#include "runtime.h"

namespace sh {
void PcControlsBefore() {
    struct Applied {
        int mouse, sensitivity;
        bool invert;
        bool operator==(const Applied&) const = default;
    };
    static Applied applied{PAD_PC_MOUSE_OFF, 100, false};
    const Applied now{g_settings.mouse, g_settings.mouse_sensitivity, g_settings.invert_camera_x};
    if (now == applied)
        return;
    applied = now;
    PADSetPcControls(now.mouse, float(now.sensitivity) / 100.0f, now.invert);
    RequestButtonIcons();  // the prompts name its buttons
    Log("raton: modo %d, sensibilidad %d %%", now.mouse, now.sensitivity);
}

}  // namespace sh

// periConvertPadData(pad, PADStatus): one port's pad for the game. The follow camera (SARATOGA, 801348D0) turns
// by its analog R minus L, 5 units of 65536 per step each frame, so the mouse goes in there: the game's own
// camera, with its collisions and its rules for when the player may turn it. PADRead presses R or L meanwhile.
// R takes the camera around to the right, which turns the view left: the mouse to the right is L.
PPC_EXTERN_FUNC(sub_80015170_orig);
void wrap_periConvertPadData(PPCContext& ctx, uint8_t* base) {
    constexpr uint32_t kPadStatus = 0x8029C1D4u, kPadStatusSize = 12u;
    constexpr uint32_t kAnalogR = 0x10u, kAnalogL = 0x12u;
    constexpr int kTurnPerStep = 5;
    const uint32_t pad = uint32_t(ctx.r[3]), status = uint32_t(ctx.r[4]);
    sub_80015170_orig(ctx, base);
    if (sh::g_settings.mouse != PAD_PC_MOUSE_CAMERA || status != kPadStatus + uint32_t(sh::KeyboardPort()) * kPadStatusSize)
        return;
    static int s_rest = 0;  // what does not make a whole step
    const int turn = PADTakePcCameraTurn() + s_rest;
    const int steps = turn / kTurnPerStep;
    s_rest = turn % kTurnPerStep;
    if (steps == 0)
        return;
    const uint32_t analog = pad + (steps > 0 ? kAnalogL : kAnalogR);
    sh::Write16(analog, uint16_t(std::min(int(sh::Read16(analog)) + std::abs(steps), 0xFFFF)));
}

// fn_8013568C(camera): where the follow camera goes, from the distance and the height of its parameters. Only that
// camera calls it, so the scripted and fixed ones keep theirs. Both are scaled for the call and put back: the game
// goes on changing its own (2 players, its speed), and its collisions and smoothing come after.
PPC_EXTERN_FUNC(sub_8013568C_orig);
void wrap_fn_8013568C(PPCContext& ctx, uint8_t* base) {
    constexpr uint32_t kCameraIndex = 0x8042C1FCu, kParameters = 0x8042C7B0u;
    constexpr uint32_t kDistance = 0x0u, kHeight = 0xCu;
    constexpr float kFarthest = 100.0f;  // the game's own limit for it (80134A7C, 80134C00)
    constexpr float kEase = 0.2f;        // of what is left, each frame
    constexpr uint32_t kCameras = 4u;
    const uint32_t index = sh::Read32(kCameraIndex);
    if (index >= kCameras)
        return sub_8013568C_orig(ctx, base);

    static float s_scale[kCameras] = {1.0f, 1.0f, 1.0f, 1.0f};
    float& scale = s_scale[index];
    const float target = float(sh::g_settings.camera_distance) / 100.0f;
    scale += (target - scale) * kEase;
    if (std::abs(target - scale) < 0.001f)
        scale = target;
    if (scale == 1.0f)
        return sub_8013568C_orig(ctx, base);

    const uint32_t parameters = sh::Read32(kParameters);
    const uint32_t distance_bits = sh::Read32(parameters + kDistance), height_bits = sh::Read32(parameters + kHeight);
    const float distance = std::bit_cast<float>(distance_bits), height = std::bit_cast<float>(height_bits);
    const float scaled = std::min(distance * scale, std::max(distance, kFarthest));
    sh::Write32(parameters + kDistance, std::bit_cast<uint32_t>(scaled));
    sh::Write32(parameters + kHeight, std::bit_cast<uint32_t>(distance > 0.0f ? height * scaled / distance : height));
    sub_8013568C_orig(ctx, base);
    sh::Write32(parameters + kDistance, distance_bits);
    sh::Write32(parameters + kHeight, height_bits);
}
