#ifndef AURORA_IMGUI_H
#define AURORA_IMGUI_H

#include <imgui.h>

#ifdef __cplusplus
#include <cstdint>

extern "C" {
#else
#include "stdint.h"
#include "stdbool.h"
#endif

ImTextureID aurora_imgui_add_texture(uint32_t width, uint32_t height, const void* rgba8);
// New pixels for a texture from aurora_imgui_add_texture (same size only; false otherwise).
bool aurora_imgui_update_texture(ImTextureID id, uint32_t width, uint32_t height, const void* rgba8);

#ifdef __cplusplus
}
#endif

#endif
