// Otros > Arreglos: shine on metal and glass, reflections that neither the light nor the material dims.
// Notas: docs/notas_codigo.md#metal_shine
#include <cstdint>

#include "ppc_recomp_shared.h"
#include "runtime.h"

namespace sh {
namespace {
constexpr uint32_t kGXSetChanMatColor = 0x801F4EA0u, kGXSetNumChans = 0x801F4F90u, kGXSetChanCtrl = 0x801F4FCCu,
                   kGXSetTevOrder = 0x801F6BA4u;
constexpr uint32_t kColor1A1 = 5u;         // GXChannelID
constexpr uint32_t kReflectionStage = 1u;  // TEV stage, coordinate and map
constexpr uint32_t kStrength[] = {0u, 0xFFFFFFFFu, 0x808080FFu};  // by metal_shine: off, full, half

bool g_draw_pending = false;  // the reflection being drawn takes the second channel

template <class... Args>
void Gx(PPCContext& ctx, uint32_t fn, Args... args) {
    uint32_t reg = 3u;
    ((ctx.r[reg++] = uint32_t(args)), ...);
    CallGuest(ctx, fn);
}

// The second channel: a plain grey, without light. White leaves the reflection as it is.
void SetPlainChannel(PPCContext& ctx, uint32_t rgba) {
    const PPCContext saved = ctx;
    ctx.r[1] -= 0x20u;
    const uint32_t color = ctx.r[1] + 0x10u;
    Write32(ctx.r[1], saved.r[1]);
    Write32(color, rgba);
    Gx(ctx, kGXSetChanMatColor, kColor1A1, color);
    Gx(ctx, kGXSetChanCtrl, kColor1A1, 0u, 0u, 0u, 0u, 0u, 2u);  // off, both colours from registers
    ctx = saved;
}
}  // namespace
}  // namespace sh

// fn_80140E04(mesh, display list, frame, lighting): RenderWare's mesh with an environment map.
PPC_EXTERN_FUNC(sub_80140E04_orig);
void wrap_fn_80140E04(PPCContext& ctx, uint8_t* base) {
    using namespace sh;
    if (g_settings.metal_shine == 0)
        return sub_80140E04_orig(ctx, base);
    SetPlainChannel(ctx, kStrength[g_settings.metal_shine]);
    g_draw_pending = true;
    sub_80140E04_orig(ctx, base);
    g_draw_pending = false;
    const PPCContext saved = ctx;
    Gx(ctx, kGXSetNumChans, 1u);  // the other meshes of the model count on it
    ctx = saved;
}

// Right before its draw, with the stages set.
void hook_GXCallDisplayList(PPCContext& ctx, uint8_t*) {
    using namespace sh;
    if (!g_draw_pending)
        return;
    g_draw_pending = false;
    const PPCContext saved = ctx;
    Gx(ctx, kGXSetNumChans, 2u);
    Gx(ctx, kGXSetTevOrder, kReflectionStage, kReflectionStage, kReflectionStage, kColor1A1);
    ctx = saved;
}
