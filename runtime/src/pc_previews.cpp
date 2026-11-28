// PC options menu glue (game side):
// - detects the game's Options screen (its hexagon icon textures) for the PC hexagon;
// - example photos for the options: custom\options_screenshots\<key>.jpg|png next to the exe
//   (screenshots of the player's own game; editable, never part of the distributed package).
//   Keys: see the photo keys in aurora/lib/pc_menu.cpp (aspect_0, res_2, lang_3, ...).
// - SH_SETAT test hook: settings changed at given times (automated screenshots, tests).
#define NOMINMAX
#include <windows.h>

#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>
#include <thread>
#include <vector>

#include "runtime.h"

extern "C" {
void aurora_pcmenu_set_options_screen(bool visible);
void aurora_pcmenu_set_preview(const char* key, uint32_t w, uint32_t h, const uint8_t* rgba);
double aurora_burst_elapsed();
}
namespace gxruntime::gxcore {
extern std::uint32_t g_hud_frame;
extern std::uint64_t g_watch_hash[8];
extern std::uint32_t g_watch_seen[8];
extern unsigned g_watch_count;
extern bool g_stage_active;
}  // namespace gxruntime::gxcore

namespace sh {
namespace {
namespace gxc = gxruntime::gxcore;

// Hexagon icons of the game's Options screen (texel hashes, 140x150 CI4).
constexpr uint64_t kOptionsHex[2] = {0x42c9bc618d433e21ull, 0x363f39cfb06b0cb9ull};

void LoadAll() {
    wchar_t buf[MAX_PATH];
    GetModuleFileNameW(nullptr, buf, MAX_PATH);
    const auto dir = std::filesystem::path(buf).parent_path() / "custom" / "options_screenshots";
    std::error_code ec;
    for (const auto& e : std::filesystem::directory_iterator(dir, ec)) {
        std::string ext = e.path().extension().string();
        for (char& c : ext)
            c = char(std::tolower((unsigned char)c));
        if (ext != ".jpg" && ext != ".jpeg" && ext != ".png")
            continue;
        std::vector<uint8_t> rgba;
        uint32_t w = 0, h = 0;
        if (!CustomLoad("options_screenshots/" + e.path().filename().string(), rgba, w, h))
            continue;
        for (size_t i = 3; i < rgba.size(); i += 4)
            rgba[i] = 255;
        aurora_pcmenu_set_preview(e.path().stem().string().c_str(), w, h, rgba.data());
    }
}

// SH_SETAT="t:key=v,key=v;t:key=v": at t seconds (SH_BURST clock) change those settings
// (aspect 0/1/2, scale, fs, vsync, hud, hudf, tex, aniso, shine, fps, pillar, btn).
struct SetAt {
    double t;
    std::string changes;
};
std::vector<SetAt> g_setat;
size_t g_setat_next = 0;

void ParseSetAt() {
    const char* env = std::getenv("SH_SETAT");
    if (env == nullptr)
        return;
    std::string s = env;
    size_t pos = 0;
    while (pos < s.size()) {
        size_t end = s.find(';', pos);
        if (end == std::string::npos)
            end = s.size();
        const std::string item = s.substr(pos, end - pos);
        const size_t colon = item.find(':');
        if (colon != std::string::npos)
            g_setat.push_back({std::atof(item.substr(0, colon).c_str()), item.substr(colon + 1)});
        pos = end + 1;
    }
}

void ApplySetAt(const std::string& changes) {
    size_t pos = 0;
    while (pos < changes.size()) {
        size_t end = changes.find(',', pos);
        if (end == std::string::npos)
            end = changes.size();
        const std::string kv = changes.substr(pos, end - pos);
        pos = end + 1;
        const size_t eq = kv.find('=');
        if (eq == std::string::npos)
            continue;
        const std::string k = kv.substr(0, eq);
        const double v = std::atof(kv.c_str() + eq + 1);
        const int i = int(v);
        Settings& g = g_settings;
        if (k == "aspect")
            g.aspect = i == 1 ? Aspect::Wide16x9 : i == 2 ? Aspect::Auto : Aspect::Standard4x3;
        else if (k == "scale")
            g.internal_scale = float(v);
        else if (k == "fs")
            g.fullscreen = i != 0;
        else if (k == "vsync")
            g.vsync = i != 0;
        else if (k == "hud")
            g.hud_wide = i != 0;
        else if (k == "hudf")
            g.hud_filter = i;
        else if (k == "tex")
            g.texture_smooth = i != 0;
        else if (k == "aniso")
            g.anisotropy = unsigned(i);
        else if (k == "shine")
            g.model_shine = i != 0;
        else if (k == "fps")
            g.show_fps = i != 0;
        else if (k == "pillar")
            g.pillarbox_2d = i != 0;
        else if (k == "btn")
            g.button_style = i;
    }
    Log("SH_SETAT: %s", changes.c_str());
    SettingsApplyRenderer();
}

}  // namespace

void PcMenuInit() {
    gxc::g_watch_hash[0] = kOptionsHex[0];
    gxc::g_watch_hash[1] = kOptionsHex[1];
    gxc::g_watch_count = 2;
    OptionsHexInit();
    ParseSetAt();
    std::thread(LoadAll).detach();
}

void PcMenuFrame() {
    bool options = false;
    for (int i = 0; i < 2; i++)
        if (gxc::g_watch_seen[i] != 0 && gxc::g_hud_frame - gxc::g_watch_seen[i] <= 3)
            options = true;
    aurora_pcmenu_set_options_screen(false);  // the PC hexagon is the entry there now
    DebugWatchFrame(options && !gxc::g_stage_active);

    if (g_setat_next < g_setat.size() && aurora_burst_elapsed() >= g_setat[g_setat_next].t)
        ApplySetAt(g_setat[g_setat_next++].changes);  // re-enters PcMenuFrame through SettingsUpdateFrame
}

}  // namespace sh
