#include "png_io.hpp"

#include <cstring>

#include "dds_io.hpp"
#include "png.h"
#include "../fs_helper.hpp"
#include "../webgpu/gpu.hpp"

static aurora::Module Log("aurora::gfx::png");

namespace aurora::gfx::png {

struct PngStructs {
  png_structp pStruct;
  png_infop pInfo;
  ByteBuffer file;
  size_t at = 0;

  ~PngStructs() {
    png_destroy_read_struct(&pStruct, &pInfo, nullptr);
  }
};

static void readPngData(png_structp png, png_bytep data, const size_t length) {
  auto structs = static_cast<PngStructs*>(png_get_io_ptr(png));
  if (length > structs->file.size() - structs->at) {
    png_error(png, "file read failed!");
  }
  std::memcpy(data, structs->file.data() + structs->at, length);
  structs->at += length;
}

std::optional<ConvertedTexture>
load_png_file(const std::filesystem::path& path) noexcept {
  PngStructs structs{};

  auto file = dds::read_binary_file(path);
  if (!file) {
    Log.error("failed to open file: {}", fs_path_to_string(path));
    return std::nullopt;
  }
  structs.file = std::move(*file);

  structs.pStruct = png_create_read_struct(PNG_LIBPNG_VER_STRING, nullptr, nullptr, nullptr);
  if (!structs.pStruct) {
    Log.error("png_create_read_struct failed");
    return std::nullopt;
  }

  structs.pInfo = png_create_info_struct(structs.pStruct);
  if (!structs.pInfo) {
    Log.error("png_create_info_struct failed");
    return std::nullopt;
  }

  // I'm scared of putting any locals after that setjmp.
  std::vector<png_bytep> rowPointers;
  ByteBuffer imageData{};
  png_uint_32 width, height;
  int bit_depth, color_type, interlace_type, compression_type, filter_type;
  size_t rowBytes;
  int i;

  if (setjmp(png_jmpbuf(structs.pStruct))) {
    Log.error("libpng encountered an error");
    return std::nullopt;
  }

  png_set_read_fn(structs.pStruct, &structs, readPngData);
  png_set_user_limits(structs.pStruct, webgpu::g_maxTextureSize, webgpu::g_maxTextureSize);
  png_read_info(structs.pStruct, structs.pInfo);
  // The checksums of the pixels are not worth their time: damaged ones fail to inflate. The header's is checked.
  png_set_crc_action(structs.pStruct, PNG_CRC_QUIET_USE, PNG_CRC_QUIET_USE);

  if (!png_get_IHDR(structs.pStruct, structs.pInfo, &width, &height, &bit_depth, &color_type, &interlace_type, &compression_type, &filter_type)) {
    Log.error("libpng unable to read IHDR");
    return std::nullopt;
  }

  // Always read as RGBA8.
  png_set_gray_to_rgb(structs.pStruct);
  png_set_filler(structs.pStruct, 0xFF, PNG_FILLER_AFTER);
  png_set_expand(structs.pStruct);
  png_set_strip_16(structs.pStruct);

  png_read_update_info(structs.pStruct, structs.pInfo);
  rowBytes = png_get_rowbytes(structs.pStruct, structs.pInfo);
  rowPointers.resize(height);

  imageData = ByteBuffer{rowBytes * height};
  if (imageData.data() == nullptr) {
    Log.error("no memory for {}x{}: {}", width, height, fs_path_to_string(path));
    return std::nullopt;
  }

  for (i = 0; i < height; i++) {
    rowPointers[i] = imageData.data() + i * rowBytes;
  }

  png_read_image(structs.pStruct, rowPointers.data());
  png_read_end(structs.pStruct, nullptr);

  return ConvertedTexture{
    .format = wgpu::TextureFormat::RGBA8Unorm,
    .width = width,
    .height = height,
    .mips = 1,
    .data = std::move(imageData)
  };
}
}