// The achievements popup's lettering, built in memory from the player's disc: files/advertise/sonic_e.prs
// (the game's own font), corrected letter by letter and with the accented letters composed from its own
// pieces. Nothing of the disc goes into the repo or the pak.
#pragma once

#include <cstdint>
#include <filesystem>
#include <vector>

namespace sh {

// 384 x 385 RGBA: 16 x 16 cells of 24 x 24 (latin-1 code = cell), white, alpha = the letter's level;
// row 384: red of pixel x = advance of code x. False (nothing built) without the disc's file.
bool BuildSonicFontAtlas(const std::filesystem::path& game_dir, std::vector<uint8_t>& rgba, uint32_t& w, uint32_t& h);

}  // namespace sh
