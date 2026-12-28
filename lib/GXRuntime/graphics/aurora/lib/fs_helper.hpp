#pragma once

#include <filesystem>
#include <string>

/**
 * Converts a std::filesystem::path to a std::string, UTF-8, without exploding on Windows.
 */
inline std::string fs_path_to_string(const std::filesystem::path& path) {
#ifdef _WIN32
  // u8string() throws on a name that is not valid UTF-16, and NTFS allows them: U+FFFD there.
  const std::wstring& name = path.native();
  std::string out;
  out.reserve(name.size());
  for (size_t i = 0; i < name.size(); ++i) {
    char32_t c = name[i];
    if (c >= 0xD800 && c < 0xDC00 && i + 1 < name.size() && name[i + 1] >= 0xDC00 && name[i + 1] < 0xE000) {
      c = 0x10000 + ((c - 0xD800) << 10) + (name[++i] - 0xDC00);
    } else if (c >= 0xD800 && c < 0xE000) {
      c = 0xFFFD;
    }
    if (c < 0x80) {
      out += static_cast<char>(c);
      continue;
    }
    const int more = c < 0x800 ? 1 : c < 0x10000 ? 2 : 3;
    out += static_cast<char>((0xFF00 >> (more + 1)) | (c >> (6 * more)));
    for (int k = more - 1; k >= 0; --k) {
      out += static_cast<char>(0x80 | ((c >> (6 * k)) & 0x3F));
    }
  }
  return out;
#else
  return path.native();
#endif
}
