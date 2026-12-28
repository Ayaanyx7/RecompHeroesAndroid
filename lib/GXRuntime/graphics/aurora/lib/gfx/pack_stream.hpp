#pragma once

#include "texture.hpp"
#include "texture_convert.hpp"

#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

// Texture pack files read, decoded and uploaded off the render thread.
// Notas: docs/notas_codigo.md#texture-pack-streaming
namespace aurora::gfx::pack_stream {
struct File {
  std::filesystem::path path;
  uint32_t mipFiles = 0;  // <name>_mip1 ... _mipN next to it
  std::string label;
};
using FilePtr = std::shared_ptr<const File>;
using LoadFn = std::optional<ConvertedTexture> (*)(const File&) noexcept;

enum class State : uint8_t { Loading, Ready, Failed };
struct Lookup {
  State state = State::Loading;
  TextureHandle handle;  // Ready only
};
struct Finished {
  uint64_t id = 0;
  TextureHandle handle;  // null: the file cannot be used, the game's own texture stays
};

void initialize(LoadFn load) noexcept;
void shutdown() noexcept;

// Files are identified by the id of their registration (never reused).
Lookup request(uint64_t id, const FilePtr& file) noexcept;   // being drawn: goes first
void prefetch(uint64_t id, const FilePtr& file) noexcept;    // the game has just loaded its texture
void release(uint64_t id) noexcept;                          // the game has destroyed that texture
void forget(uint64_t id) noexcept;                           // unregistered
void forget_all() noexcept;

// Once per game frame, render thread. `finished`: requested files that are now ready.
// `evicted`: textures dropped: the game no longer has them, to stay inside the video memory budget, or replaced.
void frame(uint64_t seq, std::vector<Finished>& finished, std::vector<TextureHandle>& evicted) noexcept;
} // namespace aurora::gfx::pack_stream
