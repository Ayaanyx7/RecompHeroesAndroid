#pragma once

#include "texture.hpp"
#include <optional>

namespace aurora::gfx::texture_replacement {
void initialize() noexcept;
void shutdown() noexcept;
void register_tlut(const GXTlutObj* obj, const void* data, GXTlutFmt format, uint16_t entries) noexcept;
void load_tlut(const GXTlutObj* obj, uint32_t idx) noexcept;
std::optional<TextureHandle> find_replacement(const GXTexObj_& obj) noexcept;
std::optional<TextureHandle> find_replacement(const GXTexObj_& obj, const GXTlutObj_& tlut) noexcept;
std::string build_texture_replacement_name(const GXTexObj_& obj) noexcept;
// Dolphin-style lookup from raw guest texels (gxcore path): level-0 bytes, and for CI formats
// the guest TLUT (big-endian entries). Returns nothing when no pack provides this texture;
// familyMiss then tells whether the pack has other textures of the same size, format and palette.
bool has_source_replacements() noexcept;
std::optional<TextureHandle> find_replacement_raw(uint32_t width, uint32_t height, uint32_t format,
                                                  const void* data, uint32_t size, const void* tlut,
                                                  uint32_t tlutBytes, bool* familyMiss = nullptr) noexcept;
} // namespace aurora::gfx::texture_replacement
