// shexport <disc image> <output dir>
// Exports the user's own Sonic Heroes disc (G9SE8P) to a directory tree.
#include "disc_export.hpp"

#include <cstdio>

int main(int argc, char** argv) {
    if (argc < 3) {
        std::fprintf(stderr, "usage: shexport <iso|rvz|ciso|gcz|wia|nkit.iso> <output dir>\n");
        return 2;
    }
    std::string error;
    uint32_t last_percent = 101;
    const bool ok = heroes::ExportDisc(
        std::filesystem::u8path(argv[1]), std::filesystem::u8path(argv[2]), "G9SE8P",
        [&](uint32_t done, uint32_t total, const std::string&) {
            const uint32_t percent = total ? done * 100 / total : 0;
            if (percent != last_percent && percent % 10 == 0) {
                std::printf("exporting... %u%% (%u/%u files)\n", percent, done, total);
                last_percent = percent;
            }
            return true;
        },
        &error);
    if (!ok) {
        std::fprintf(stderr, "export failed: %s\n", error.c_str());
        return 1;
    }
    std::printf("export complete: %s\n", argv[2]);
    return 0;
}
