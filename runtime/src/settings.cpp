// User settings (SonicHeroes.ini next to the executable): display mode and renderer options.
#include "runtime.h"

#ifdef _WIN32
#include <windows.h>
#endif

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <string>
#include <vector>

extern "C" {
void VISetFrameBufferScale(float scale);
void AuroraSetViewportPolicy(int policy);  // 0 fit (keep 4:3), 1 stretch to the window
void AuroraGetRenderSize(uint32_t* width, uint32_t* height);
void aurora_set_fps_overlay(bool enabled);
void dol_aurora_set_frame_rate(int hz);
void aurora_set_side_bars(float fraction);
void aurora_set_fullscreen(bool enabled);
void aurora_enable_vsync(bool enabled);
void dol_aurora_set_present_pacing(int on);
struct AuroraRecompMenu {
    int* aspect;
    float* internal_scale;
    bool* model_shine;
    bool* texture_smooth;
    unsigned* anisotropy;
    bool* pillarbox_2d;
    bool* show_fps;
    bool* fullscreen;
    bool* hud_wide;
    bool* vsync;
    int* volume;
    int* language;
    int* button_style;
    int* music_volume;
    int* sfx_volume;
    int* voice_volume;
    int* hud_filter;
    void (*apply)();
    void (*save)();
    bool* mods;
    int (*mod_count)();
    const char* (*mod_name)(int);
    const char* (*mod_desc)(int);
    int (*mod_get)(int);
    void (*mod_set)(int, int);
    int (*mods_restart)();
    bool* hd_font;
    int* renderer;  // AuroraBackend, applies on restart
    bool* nitpick_team_select;
    int* subtitle_bg;
    int* subtitle_size;
    bool* nitpick_ring_lod;
    int* frame_rate;
    bool* pad_led;
    bool* skip_intro;
};
void aurora_set_recomp_menu(const AuroraRecompMenu* menu);
}
namespace gxruntime::gxcore {
extern float g_perspective_x_scale;
extern float g_perspective_min_width;
extern std::uint32_t g_world_draw_count;
extern std::uint32_t g_movie_draw_count;
extern bool g_texgen_normal_source;
extern int g_subtitle_bg;
extern float g_subtitle_scale;
extern bool g_hud_widescreen;
extern bool g_texture_smooth;
extern bool g_movie_pillarbox;
extern bool g_ui_smooth;
extern int g_ui_filter;
extern unsigned g_texture_replace_generation;
extern unsigned g_texture_anisotropy;
}

namespace sh {

void PcMenuInit();   // pc_previews.cpp
void HdTextInit();   // hd_text.cpp
void HdFontInit();   // hd_font.cpp
void HdFontPreload();  // hd_font.cpp
void PcMenuFrame();

Settings g_settings;
std::filesystem::path g_settings_path;
int g_menu_aspect = 0;

namespace {

const char kDefaultIni[] =
    "; Sonic Heroes - opciones de video\n"
    ";\n"
    "; aspect: 4:3 (original, con bandas laterales), 16:9 o auto (panoramico real con el\n"
    ";         aspecto de la ventana; amplia el campo de vision horizontal)\n"
    "aspect = 4:3\n"
    "; pillarbox_2d: en 16:9/auto, muestra los videos en 4:3 (bandas laterales)\n"
    "pillarbox_2d = true\n"
    "; hd_font: textos del juego redibujados en HD con la fuente Nunito\n"
    "hd_font = false\n"
    "; subtitle_bg: fondo detras de los subtitulos: no (como el juego), translucent o black\n"
    "subtitle_bg = no\n"
    "; subtitle_size: tamano de los subtitulos en % (50 a 100; 100 = como el juego)\n"
    "subtitle_size = 100\n"
    "; hud_16_9: en 16:9/auto, lleva el HUD a los bordes de la pantalla (false = HUD 4:3 centrado)\n"
    "hud_16_9 = false\n"
    "; model_shine: brillo de los modelos (reflejos de entorno en los personajes jugables; el resto no cambia)\n"
    "model_shine = true\n"
    "; hud_filter: filtro de iconos, HUD y menus: bilinear (suave), scale2x (escalado 4x pixel-art) u original\n"
    "hud_filter = bilinear\n"
    "; texture_filter: smooth (bilineal/trilineal, recomendado a alta resolucion) u original\n"
    "texture_filter = smooth\n"
    "; anisotropy: filtrado anisotropico 1-16 (con texture_filter = smooth)\n"
    "anisotropy = 8\n"
    "; show_fps: contador de FPS arriba a la izquierda\n"
    "show_fps = true\n"
    "; frame_rate: imagenes por segundo (60 = original; 120/144/165/180/195/240 interpolan entre frames del juego,\n"
    ";   la logica sigue a 60 Hz; +1 frame de retardo)\n"
    "frame_rate = 60\n"
    "; pad_led: luz del mando (PS4/PS5 y otros con LED) del color del lider del equipo en las fases\n"
    "; (azul velocidad, amarillo vuelo, rojo potencia) y del equipo en la seleccion de historia\n"
    "pad_led = true\n"
    "; internal_resolution: native (pixeles de la ventana), 75% / 50% de la ventana (graficas modestas,\n"
    ";   reescalado con enfoque) o un multiplo de 640x480 (1, 2, 3, 4...)\n"
    "internal_resolution = native\n"
    "; ventana inicial (0 = segun aspecto)\n"
    "window_width = 0\n"
    "window_height = 0\n"
    "fullscreen = false\n"
    "; vsync: false = presentacion sin bloqueo y sin tearing (recomendado); true = vsync clasico\n"
    "vsync = false\n"
    "; msaa: 1, 2, 4 u 8\n"
    "msaa = 1\n"
    "; renderer: auto, d3d12, d3d11 (experimental) o vulkan (experimental); se aplica al reiniciar\n"
    "renderer = auto\n"
    "; volume: volumen general 0-100\n"
    "volume = 100\n"
    "; music_volume / sfx_volume / voice_volume: musica, efectos y voces 0-100 (sobre el general)\n"
    "music_volume = 100\n"
    "sfx_volume = 100\n"
    "voice_volume = 100\n"
    "; language: idioma del juego: en, de, fr, es, it o auto (el de Windows)\n"
    "language = auto\n"
    "; buttons: iconos de botones: auto (segun el mando), gamecube, xbox o playstation\n"
    "buttons = auto\n"
    "; mods: carga la carpeta mods\\ (packs de texturas de Dolphin y archivos del disco)\n"
    "mods = true\n"
    "; nitpicks: detalles del juego original que se pueden pulir (false = como en la consola)\n"
    "; nitpick_team_select: seleccion de equipo con los personajes completos desde el primer frame\n"
    ";   (el juego oculta 2 frames parpados, pestanas y alas de los recien elegidos)\n"
    "nitpick_team_select = false\n"
    "; nitpick_ring_lod: los anillos lejanos mantienen el modelo completo\n"
    ";   (el juego los cambia por un modelo de pocos poligonos a partir de cierta distancia)\n"
    "nitpick_ring_lod = false\n"
    "; skip_intro: al arrancar, sin logos ni pantalla de inicio: carga la partida y va al menu principal\n"
    "skip_intro = false\n";

std::string Trim(std::string s) {
    while (!s.empty() && isspace((unsigned char)s.back()))
        s.pop_back();
    size_t i = 0;
    while (i < s.size() && isspace((unsigned char)s[i]))
        i++;
    return s.substr(i);
}

bool ParseBool(const std::string& v) { return v == "true" || v == "1" || v == "yes" || v == "on"; }

const char* const kLanguageCodes[] = {"en", "de", "fr", "es", "it"};

int SystemLanguage() {
#ifdef _WIN32
    switch (PRIMARYLANGID(GetUserDefaultUILanguage())) {
    case LANG_GERMAN: return 1;
    case LANG_FRENCH: return 2;
    case LANG_SPANISH: return 3;
    case LANG_ITALIAN: return 4;
    default: return 0;
    }
#else
    // LANGUAGE / LC_ALL / LC_MESSAGES / LANG, e.g. "es_ES.UTF-8".
    const char* lang = nullptr;
    for (const char* v : {"LANGUAGE", "LC_ALL", "LC_MESSAGES", "LANG"})
        if (const char* e = std::getenv(v); e && *e) {
            lang = e;
            break;
        }
    if (lang == nullptr)
        return 0;
    const std::string l(lang, std::min<size_t>(2, std::strlen(lang)));
    return l == "de" ? 1 : l == "fr" ? 2 : l == "es" ? 3 : l == "it" ? 4 : 0;
#endif
}

}  // namespace

void SettingsLoad(const std::filesystem::path& path) {
    g_settings_path = path;
    std::ifstream in(path);
    if (!in) {
        std::ofstream out(path, std::ios::binary);
        out << kDefaultIni;
        in.open(path);
    }
    std::map<std::string, std::string> kv;
    std::string line;
    while (std::getline(in, line)) {
        const size_t c = line.find(';');
        if (c != std::string::npos)
            line.resize(c);
        const size_t eq = line.find('=');
        if (eq == std::string::npos)
            continue;
        std::string k = Trim(line.substr(0, eq)), v = Trim(line.substr(eq + 1));
        std::transform(k.begin(), k.end(), k.begin(), ::tolower);
        if (k != "mods_disabled")  // folder names: kept as written
            std::transform(v.begin(), v.end(), v.begin(), [](char ch) { return (char)std::tolower((unsigned char)ch); });
        kv[k] = v;
    }
    Settings& s = g_settings;
    if (auto it = kv.find("aspect"); it != kv.end()) {
        if (it->second == "16:9")
            s.aspect = Aspect::Wide16x9;
        else if (it->second == "auto")
            s.aspect = Aspect::Auto;
        else
            s.aspect = Aspect::Standard4x3;
    }
    if (auto it = kv.find("internal_resolution"); it != kv.end())
    {
        // native | 75% | 50% (fraction of the window's pixels, for weak GPUs) | multiple of 640x480
        const std::string& v = it->second;
        if (v == "native")
            s.internal_scale = 0.f;
        else if (!v.empty() && v.back() == '%')
            s.internal_scale = -std::clamp((float)std::atof(v.c_str()), 25.f, 100.f) / 100.f;
        else
            s.internal_scale = std::clamp((float)std::atof(v.c_str()), 0.f, 8.f);
        if (s.internal_scale == -1.f)
            s.internal_scale = 0.f;
    }
    if (auto it = kv.find("window_width"); it != kv.end())
        s.window_width = (unsigned)std::atoi(it->second.c_str());
    if (auto it = kv.find("window_height"); it != kv.end())
        s.window_height = (unsigned)std::atoi(it->second.c_str());
    if (auto it = kv.find("fullscreen"); it != kv.end())
        s.fullscreen = ParseBool(it->second);
    if (auto it = kv.find("show_fps"); it != kv.end())
        s.show_fps = ParseBool(it->second);
    if (auto it = kv.find("frame_rate"); it != kv.end())
        s.frame_rate = std::clamp(std::atoi(it->second.c_str()), 60, 360);
    if (auto it = kv.find("texture_filter"); it != kv.end())
        s.texture_smooth = it->second != "original";
    if (auto it = kv.find("anisotropy"); it != kv.end())
        s.anisotropy = (unsigned)std::clamp(std::atoi(it->second.c_str()), 1, 16);
    if (auto it = kv.find("hud_smooth"); it != kv.end())  // legacy key
        s.hud_filter = ParseBool(it->second) ? 1 : 0;
    if (auto it = kv.find("hud_filter"); it != kv.end())
        s.hud_filter = it->second == "original" || it->second == "nearest" ? 0 : it->second == "scale2x" ? 2 : 1;
    if (auto it = kv.find("model_shine"); it != kv.end())
        s.model_shine = ParseBool(it->second);
    if (auto it = kv.find("hud_16_9"); it != kv.end())
        s.hud_wide = ParseBool(it->second);
    if (auto it = kv.find("pillarbox_2d"); it != kv.end())
        s.pillarbox_2d = ParseBool(it->second);
    if (auto it = kv.find("hd_font"); it != kv.end())
        s.hd_font = ParseBool(it->second);
    if (auto it = kv.find("subtitle_bg"); it != kv.end())
        s.subtitle_bg = it->second == "black" ? 2 : it->second == "translucent" ? 1 : 0;
    if (auto it = kv.find("subtitle_size"); it != kv.end())
        s.subtitle_size = std::clamp(std::atoi(it->second.c_str()), 50, 100);
    if (auto it = kv.find("nitpick_team_select"); it != kv.end())
        s.nitpick_team_select = ParseBool(it->second);
    if (auto it = kv.find("nitpick_ring_lod"); it != kv.end())
        s.nitpick_ring_lod = ParseBool(it->second);
    if (auto it = kv.find("skip_intro"); it != kv.end())
        s.skip_intro = ParseBool(it->second);
    if (auto it = kv.find("pad_led"); it != kv.end())
        s.pad_led = ParseBool(it->second);
    if (auto it = kv.find("clear_cache_on_exit"); it != kv.end())
        s.clear_cache_on_exit = ParseBool(it->second);
    if (auto it = kv.find("directinput"); it != kv.end())
        s.directinput = it->second;
#ifdef _WIN32
    // Read by aurora's input initialize (DirectInput auto probe, #85).
    _putenv_s("SH_DIRECTINPUT", s.directinput.c_str());
#endif
    if (auto it = kv.find("update_check"); it != kv.end())
        s.update_check = ParseBool(it->second);
    if (auto it = kv.find("volume"); it != kv.end())
        s.volume = std::clamp(std::atoi(it->second.c_str()), 0, 100);
    if (auto it = kv.find("music_volume"); it != kv.end())
        s.music_volume = std::clamp(std::atoi(it->second.c_str()), 0, 100);
    if (auto it = kv.find("sfx_volume"); it != kv.end())
        s.sfx_volume = std::clamp(std::atoi(it->second.c_str()), 0, 100);
    if (auto it = kv.find("voice_volume"); it != kv.end())
        s.voice_volume = std::clamp(std::atoi(it->second.c_str()), 0, 100);
    if (auto it = kv.find("vsync"); it != kv.end())
        s.vsync = ParseBool(it->second);
    if (auto it = kv.find("mods"); it != kv.end())
        s.mods = ParseBool(it->second);
    if (auto it = kv.find("mods_disabled"); it != kv.end())
        s.mods_disabled = it->second;
    s.language = SystemLanguage();
    if (auto it = kv.find("buttons"); it != kv.end()) {
        const char* const styles[] = {"auto", "gamecube", "xbox", "playstation"};
        for (int i = 0; i < 4; i++)
            if (it->second == styles[i])
                s.button_style = i;
    }
    if (auto it = kv.find("language"); it != kv.end())
        for (int i = 0; i < 5; i++)
            if (it->second == kLanguageCodes[i])
                s.language = i;
    if (auto it = kv.find("renderer"); it != kv.end()) {
        const std::string& v = it->second;
        s.renderer = v == "d3d12" ? 2 : v == "d3d11" ? 1 : v == "vulkan" ? 4 : 0;
    }
    if (auto it = kv.find("msaa"); it != kv.end()) {
        const int m = std::atoi(it->second.c_str());
        s.msaa = (m == 2 || m == 4 || m == 8) ? (unsigned)m : 1u;
    }
    if (s.window_width == 0 || s.window_height == 0) {
        if (s.aspect == Aspect::Standard4x3) {
            s.window_width = 1280;
            s.window_height = 960;
        } else {
            s.window_width = 1600;
            s.window_height = 900;
        }
    }
    Log("settings: aspect=%d internal=%.1f window=%ux%u fullscreen=%d vsync=%d msaa=%u", (int)s.aspect,
        s.internal_scale, s.window_width, s.window_height, s.fullscreen, s.vsync, s.msaa);
}

void SettingsSave() {
    // Rewrite known keys in place, keep comments and unknown lines.
    const Settings& s = g_settings;
    char res[16];
    if (s.internal_scale < 0.f)
        std::snprintf(res, sizeof res, "%d%%", (int)std::lround(-s.internal_scale * 100.f));
    else if (s.internal_scale == 0.f)
        std::snprintf(res, sizeof res, "native");
    else
        std::snprintf(res, sizeof res, "%g", s.internal_scale);
    const std::map<std::string, std::string> values = {
        {"aspect", s.aspect == Aspect::Wide16x9 ? "16:9" : s.aspect == Aspect::Auto ? "auto" : "4:3"},
        {"internal_resolution", res},
        {"fullscreen", s.fullscreen ? "true" : "false"},
        {"pillarbox_2d", s.pillarbox_2d ? "true" : "false"},
        {"hd_font", s.hd_font ? "true" : "false"},
        {"subtitle_bg", s.subtitle_bg == 2 ? "black" : s.subtitle_bg == 1 ? "translucent" : "no"},
        {"subtitle_size", std::to_string(s.subtitle_size)},
        {"renderer", s.renderer == 2 ? "d3d12" : s.renderer == 1 ? "d3d11" : s.renderer == 4 ? "vulkan" : "auto"},
        {"clear_cache_on_exit", s.clear_cache_on_exit ? "true" : "false"},
        {"update_check", s.update_check ? "true" : "false"},
        {"directinput", s.directinput},
        {"hud_16_9", s.hud_wide ? "true" : "false"},
        {"model_shine", s.model_shine ? "true" : "false"},
        {"hud_filter", s.hud_filter == 0 ? "original" : s.hud_filter == 2 ? "scale2x" : "bilinear"},
        {"texture_filter", s.texture_smooth ? "smooth" : "original"},
        {"anisotropy", std::to_string(s.anisotropy)},
        {"show_fps", s.show_fps ? "true" : "false"},
        {"frame_rate", std::to_string(s.frame_rate)},
        {"vsync", s.vsync ? "true" : "false"},
        {"volume", std::to_string(s.volume)},
        {"music_volume", std::to_string(s.music_volume)},
        {"sfx_volume", std::to_string(s.sfx_volume)},
        {"voice_volume", std::to_string(s.voice_volume)},
        {"language", kLanguageCodes[std::clamp(s.language, 0, 4)]},
        {"buttons", std::array<const char*, 4>{"auto", "gamecube", "xbox", "playstation"}[std::clamp(s.button_style, 0, 3)]},
        {"mods", s.mods ? "true" : "false"},
        {"mods_disabled", s.mods_disabled},
        {"nitpick_team_select", s.nitpick_team_select ? "true" : "false"},
        {"nitpick_ring_lod", s.nitpick_ring_lod ? "true" : "false"},
        {"skip_intro", s.skip_intro ? "true" : "false"},
        {"pad_led", s.pad_led ? "true" : "false"},
    };
    std::vector<std::string> lines;
    std::map<std::string, bool> written;
    {
        std::ifstream in(g_settings_path);
        std::string line;
        while (std::getline(in, line)) {
            if (!line.empty() && line.back() == '\r')
                line.pop_back();
            const size_t eq = line.find('=');
            if (eq != std::string::npos && line[0] != ';') {
                std::string k = Trim(line.substr(0, eq));
                std::transform(k.begin(), k.end(), k.begin(), ::tolower);
                if (auto it = values.find(k); it != values.end()) {
                    line = k + " = " + it->second;
                    written[k] = true;
                }
            }
            lines.push_back(line);
        }
    }
    for (const auto& [k, v] : values)
        if (!written[k])
            lines.push_back(k + " = " + v);
    std::ofstream out(g_settings_path, std::ios::binary | std::ios::trunc);
    for (const std::string& l : lines)
        out << l << "\n";
    Log("settings: saved %s", g_settings_path.string().c_str());
}

static void MenuApply() {
    g_settings.aspect = g_menu_aspect == 1 ? Aspect::Wide16x9 : g_menu_aspect == 2 ? Aspect::Auto : Aspect::Standard4x3;
    SettingsApplyRenderer();
}

// More than 60 FPS (frame interpolation) only inside levels: the title, menus, team select and
// videos stay at the game's own 60. Called on every REL link/unlink and settings change.
void ApplyFrameRate() {
    int hz = g_settings.frame_rate;
    if (const char* e = std::getenv("SH_INTERP"))  // tests: SH_INTERP=120
        hz = std::atoi(e);
    if (!StageLoaded())
        hz = 60;
    static int applied = -1;
    if (hz != applied) {
        applied = hz;
        dol_aurora_set_frame_rate(hz);
    }
}

void SettingsApplyRenderer() {
    aurora_set_fullscreen(g_settings.fullscreen);
    static int applied_vsync = -1;
    if (applied_vsync != -1 && applied_vsync != (int)g_settings.vsync)
        aurora_enable_vsync(g_settings.vsync);
    applied_vsync = (int)g_settings.vsync;
    // Without vsync (mailbox) presents are paced on the game's retrace (#70). SH_PRESENT_PACING=0/1.
    {
        const char* e = std::getenv("SH_PRESENT_PACING");
        dol_aurora_set_present_pacing(e != nullptr && *e ? std::atoi(e) : !g_settings.vsync);
    }
    gxruntime::gxcore::g_texgen_normal_source = g_settings.model_shine;
    ApplyHudMode();
    ApplyRingLod();
    ButtonIconsUpdate();
    gxruntime::gxcore::g_texture_smooth = g_settings.texture_smooth;
    gxruntime::gxcore::g_movie_pillarbox = g_settings.pillarbox_2d;
    static int applied_hd_font = -1;
    if (applied_hd_font != -1 && applied_hd_font != (int)g_settings.hd_font)
        ++gxruntime::gxcore::g_texture_replace_generation;  // text atlases decoded again
    applied_hd_font = (int)g_settings.hd_font;
    if (g_settings.hd_font)
        HdFontPreload();  // reference letters off the render thread
    gxruntime::gxcore::g_ui_filter = g_settings.hud_filter;
    gxruntime::gxcore::g_subtitle_bg = g_settings.subtitle_bg;
    gxruntime::gxcore::g_subtitle_scale = float(std::clamp(g_settings.subtitle_size, 50, 100)) / 100.f;
    if (gxruntime::gxcore::g_ui_smooth != (g_settings.hud_filter == 2)) {
        gxruntime::gxcore::g_ui_smooth = g_settings.hud_filter == 2;
        ++gxruntime::gxcore::g_texture_replace_generation;  // drop cached decodes
    }
    gxruntime::gxcore::g_texture_anisotropy = g_settings.anisotropy;
    aurora_set_fps_overlay(g_settings.show_fps && !g_dbg_hide_ui);
    ApplyFrameRate();
    static AuroraRecompMenu menu{};
    if (menu.aspect == nullptr) {
        g_menu_aspect = g_settings.aspect == Aspect::Wide16x9 ? 1 : g_settings.aspect == Aspect::Auto ? 2 : 0;
        menu = {&g_menu_aspect,        &g_settings.internal_scale, &g_settings.model_shine,
                &g_settings.texture_smooth, &g_settings.anisotropy, &g_settings.pillarbox_2d,
                &g_settings.show_fps,  &g_settings.fullscreen,     &g_settings.hud_wide, &g_settings.vsync,
                &g_settings.volume,    &g_settings.language, &g_settings.button_style,
                &g_settings.music_volume, &g_settings.sfx_volume, &g_settings.voice_volume, &g_settings.hud_filter, &MenuApply,
                &SettingsSave, &g_settings.mods, &ModsCount, &ModsName, &ModsDesc, &ModsGet, &ModsSet,
                &ModsNeedRestart, &g_settings.hd_font, &g_settings.renderer,
                &g_settings.nitpick_team_select, &g_settings.subtitle_bg, &g_settings.subtitle_size,
                &g_settings.nitpick_ring_lod, &g_settings.frame_rate, &g_settings.pad_led,
                &g_settings.skip_intro};
        aurora_set_recomp_menu(&menu);
        PcMenuInit();
        HdTextInit();
        HdFontInit();
    }
    AuroraSetViewportPolicy(g_settings.aspect == Aspect::Standard4x3 ? 0 : 1);
    VISetFrameBufferScale(g_settings.internal_scale);
    SettingsUpdateFrame();
}

void SettingsUpdateFrame() {
    static bool s_in_menu_frame = false;  // PcMenuFrame may re-apply settings (re-enters here)
    if (!s_in_menu_frame) {
        s_in_menu_frame = true;
        PcMenuFrame();
        s_in_menu_frame = false;
    }
    float xs = 1.f;
    bool wide = g_settings.aspect != Aspect::Standard4x3;
    if (wide) {
        uint32_t w = 0, h = 0;
        AuroraGetRenderSize(&w, &h);
        if (w && h) {
            const float aspect = (float)w / (float)h;
            if (aspect > 4.f / 3.f)
                xs = (4.f / 3.f) / aspect;
        }
    }
    gxruntime::gxcore::g_perspective_x_scale = xs;
    // Video playing (new FMV frames lately) in 4:3: black side bars over the EFB clear colour.
    static std::uint32_t s_movie_seen = 0;
    static int s_movie_hold = 0;
    if (gxruntime::gxcore::g_movie_draw_count != s_movie_seen) {
        s_movie_seen = gxruntime::gxcore::g_movie_draw_count;
        s_movie_hold = 30;
    } else if (s_movie_hold > 0) {
        --s_movie_hold;
    }
    aurora_set_side_bars(g_settings.pillarbox_2d && s_movie_hold > 0 && xs < 1.f ? (1.f - xs) * 0.5f : 0.f);
}

}  // namespace sh
