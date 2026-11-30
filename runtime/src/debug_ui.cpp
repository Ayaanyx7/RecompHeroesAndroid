// debugUpdate.exe / debugLauncher.exe (Windows, never packaged): the startup windows alone, for
// looking at their design. Small executables: only the window code plus stubs here, not the game.
// Nothing works behind them (no download, no disc export); the language comes from SonicHeroes.ini
// and is never saved. debugUpdate: SH_UPDATE_SHOT etc. still render to PNG (update_window.cpp).
#include "runtime.h"
#include "pak.h"
#include "platform.h"

#include <windows.h>

#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <string>
#include <vector>

namespace sh {

Settings g_settings;
void SettingsSave() {}
void Log(const char*, ...) {}

namespace {
std::filesystem::path ExeDirW() {
    wchar_t buf[MAX_PATH * 4];
    GetModuleFileNameW(nullptr, buf, (DWORD)std::size(buf));
    return std::filesystem::path(buf).parent_path();
}
}  // namespace

// Launcher.pak (pak.cpp).
bool LauncherPakFile(const std::string& want, std::vector<uint8_t>& bytes) {
    static const PakFiles pak = [] {
        PakFiles files;
        std::ifstream in(ExeDirW() / "Launcher.pak", std::ios::binary);
        std::vector<uint8_t> all((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        ParsePak(all, files);
        return files;
    }();
    const auto it = pak.find(want);
    if (it == pak.end())
        return false;
    bytes = it->second;
    return true;
}

}  // namespace sh

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    // Only the language from the ini.
    std::ifstream ini(sh::ExeDirW() / "SonicHeroes.ini");
    for (std::string line; std::getline(ini, line);)
        if (line.rfind("language", 0) == 0 && line.find('=') != std::string::npos) {
            std::string v = line.substr(line.find('=') + 1);
            v.erase(0, v.find_first_not_of(" \t"));
            static const char* codes[] = {"en", "de", "fr", "es", "it"};  // settings.cpp kLanguageCodes
            for (int i = 0; i < 5; i++)
                if (v.rfind(codes[i], 0) == 0)
                    sh::g_settings.language = i;
        }
#if defined(SH_DEBUG_UPDATE)
    sh::UpdateWindow("9.9.9", "https://github.com/projectarchangelrecomped/RecompHeroes/releases/latest",
                     [] { Sleep(2000); return 1; }, true);  // Yes: 2 s of "downloading", then the error state
#else
    sh::RunInstaller(sh::ExeDirW() / "debug_launcher_game");
#endif
    return 0;
}
