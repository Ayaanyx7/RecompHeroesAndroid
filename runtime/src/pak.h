#pragma once
// .pak files next to the exe (SonicHeroes.pak, Launcher.pak): format in pak.cpp.
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace sh {

using PakFiles = std::map<std::string, std::vector<uint8_t>>;

// Parses a whole .pak file; false if it is damaged (files read before the damage stay in `files`).
bool ParsePak(const std::vector<uint8_t>& all, PakFiles& files);

}  // namespace sh
