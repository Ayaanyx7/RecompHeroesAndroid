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
// Changes whenever a replacement is added or removed: handles obtained before are to be looked up again.
uint32_t generation() noexcept;
bool has_source_replacements() noexcept;
struct PackTexture {
  TextureHandle handle;    // null: draw the game's texture
  uint64_t pendingId = 0;  // the pack's one is on its way: pack_stream::frame() hands it over
  bool familyMiss = false; // not in the pack, which has others of the same size, format and palette
};
// Dolphin-style lookup from raw guest texels (gxcore path): level-0 bytes, and for CI formats
// the guest TLUT (big-endian entries).
PackTexture find_replacement_raw(uint32_t width, uint32_t height, uint32_t format, const void* data, uint32_t size,
                                 const void* tlut, uint32_t tlutBytes) noexcept;
} // namespace aurora::gfx::texture_replacement
