// User settings (SonicHeroes.ini next to the executable): display mode and renderer options.
#include <atomic>
#include <aurora/recomp_bridge.h>
#include "platform.h"
#include "runtime.h"

#ifdef _WIN32
#include <windows.h>
#endif

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <initializer_list>
#include <cstring>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

extern "C" {
void VISetFrameBufferScale(float scale);
void AuroraSetViewportPolicy(int policy);  // 0 fit (keep 4:3), 1 stretch to the window
void AuroraGetRenderSize(uint32_t* width, uint32_t* height);
void aurora_set_fps_overlay(bool enabled);
void dol_aurora_set_frame_rate(int hz);
void aurora_set_side_bars(float fraction);
void aurora_set_clear_outside_4x3(bool on);
void aurora_set_logo_counter(const volatile std::uint32_t* counter);
void aurora_set_fullscreen(bool enabled);
void aurora_enable_vsync(bool enabled);
void aurora_set_vsync_mode(int mode);
void dol_aurora_set_present_pacing(int on);
void aurora_set_recomp_menu(const AuroraRecompMenu* menu);
void aurora_controls_apply(const AuroraRecompMenu* menu);
}
namespace gxruntime::gxcore {
extern std::atomic<float> g_perspective_x_scale;  // same type as gxcore.hpp (the game thread reads it)
extern float g_perspective_min_width;
extern std::uint32_t g_world_draw_count;
extern std::uint32_t g_movie_draw_count;
extern std::uint32_t g_still_draw_count;
extern std::uint32_t g_logo_draw_count;
extern bool g_texgen_normal_source;
extern int g_subtitle_bg;
extern float g_subtitle_scale;
extern bool g_hud_widescreen;
extern bool g_texture_smooth;
extern bool g_movie_pillarbox;
extern bool g_movie_fill_height;
extern std::atomic<float> g_movie_fill_scale;
extern bool g_menu_4x3;
extern bool g_stage_active;
extern bool g_ui_smooth;
extern int g_ui_filter;
extern std::atomic_uint g_texture_replace_generation;
extern unsigned g_texture_anisotropy;
}

namespace sh {

void PcMenuInit();   // pc_previews.cpp
void HdTextInit();   // hd_text.cpp
void HdFontInit();   // hd_font.cpp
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
    "; video_format: en 16:9/auto, formato de los videos: 4:3 (original, con bandas), 16:9 (toda la\n"
    ";               pantalla, estirados) o 10:7 (su formato real, todo el alto, bandas solo a los lados)\n"
    "video_format = 4:3\n"
    "; menus_4_3: en 16:9/auto, muestra los menus en 4:3 (bandas laterales)\n"
    "menus_4_3 = true\n"
    "; hd_font: textos del juego redibujados en HD con la fuente Nunito\n"
    "hd_font = false\n"
    "; subtitle_bg: fondo detras de los subtitulos: no (como el juego), translucent o black\n"
    "subtitle_bg = no\n"
    "; subtitle_size: tamano de los subtitulos en % (50 a 100; 100 = como el juego)\n"
    "subtitle_size = 100\n"
    "; hud: HUD de los niveles en pantalla panoramica: 4:3 (centrado, como en la consola), 16:10 (a los\n"
    ";      bordes de un area 16:10, mas cerca del centro) o 16:9 (a los bordes de la ventana)\n"
    "hud = 4:3\n"
    "; model_shine: brillo de los modelos (reflejos de entorno en los personajes jugables; el resto no cambia)\n"
    "model_shine = true\n"
    "; hud_filter: filtro de iconos, HUD y menus: bilinear (suave), scale2x (escalado 4x pixel-art) u original\n"
    "hud_filter = bilinear\n"
    "; texture_filter: smooth (bilineal/trilineal, recomendado a alta resolucion) u original\n"
    "texture_filter = smooth\n"
    "; anisotropy: 1 = el de la consola (4x, solo suelo de los niveles), 0 = ninguno, 2-16 = en todo el escenario\n"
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
    ";   reescalado con enfoque) o veces 480 lineas, ancho segun la ventana (1, 2, 3, 4...; 1.6 = 768,\n"
    ";   1.875 = 900, 2.25 = 1080)\n"
    "internal_resolution = native\n"
    "; ventana inicial (0 = segun aspecto)\n"
    "window_width = 0\n"
    "window_height = 0\n"
    "fullscreen = false\n"
    "; vsync: on = vsync clasico; off = sin vsync (tearing, para FreeSync/G-Sync);\n"
    ";   fast = sin bloqueo y sin tearing, la imagen mas reciente en cada refresco\n"
    "vsync = fast\n"
    "; msaa: 1 o 4 (WebGPU no admite otros; 2 y 8 se toman como 4)\n"
    "msaa = 1\n"
    "; renderer: auto, d3d12, d3d11 (experimental) o vulkan (experimental); se aplica al reiniciar\n"
    "renderer = auto\n"
    "; update_check: al arrancar, mira si hay una version nueva en GitHub (true / false)\n"
    "update_check = true\n"
    "; directinput: mandos por DirectInput (solo Windows): auto, on u off\n"
    "directinput = auto\n"
    "; volume: volumen general 0-100\n"
    "volume = 100\n"
    "; music_volume / sfx_volume / voice_volume / video_volume: musica, efectos, voces y videos 0-100 (sobre el general)\n"
    "music_volume = 100\n"
    "sfx_volume = 100\n"
    "voice_volume = 100\n"
    "video_volume = 100\n"
    "; language: idioma del juego: en, de, fr, es, it o auto (el de Windows)\n"
    "language = auto\n"
    "; buttons: iconos de botones: auto (segun el mando), gamecube, xbox o playstation\n"
    "buttons = auto\n"
    "; controls_pad / controls_keys: botones del mando y teclas cambiados en Opciones PC > Controles\n"
    ";   (accion=boton|accion=boton...; vacio = los de fabrica)\n"
    "controls_pad = \n"
    "controls_keys = \n"
    "; deadzone_left / deadzone_right: zona muerta del stick izquierdo / derecho (stick C, camara) en %\n"
    ";   (0 a 50; circular, el resto del recorrido se reescala) u original (como hasta ahora: 24 % por eje)\n"
    "deadzone_left = original\n"
    "deadzone_right = original\n"
    "; invert_camera_x / invert_camera_y: invierte el eje X / Y de la camara (stick derecho o C y sus\n"
    ";   teclas: primera persona del juego; L/R no cambian)\n"
    "invert_camera_x = false\n"
    "invert_camera_y = false\n"
    "; mouse: raton en las fases: off, buttons (solo clics y rueda), camera (ademas gira la camara), pc_a o pc_b\n"
    ";   (tipos A y B del PC de 2004)\n"
    "mouse = off\n"
    "; mouse_sensitivity: velocidad del raton en % (10 a 300) en camera y pc_b\n"
    "mouse_sensitivity = 100\n"
    "; controls_mouse / controls_mouse_pc: botones y rueda del raton (accion=lmb, wheelup...; vacio =\n"
    ";   los de fabrica) en buttons y camera / en pc_a y pc_b\n"
    "controls_mouse = \n"
    "controls_mouse_pc = \n"
    "; camera_distance: distancia en % (70 a 180) de la camara que sigue al equipo; las fijas no cambian\n"
    "camera_distance = 100\n"
    "; mods: carga la carpeta mods\\ (packs de texturas de Dolphin y archivos del disco)\n"
    "mods = false\n"
    "; nitpicks: detalles del juego original que se pueden pulir (false = como en la consola)\n"
    "; nitpick_team_select: seleccion de equipo con los personajes completos desde el primer frame\n"
    ";   (el juego oculta 2 frames parpados, pestanas y alas de los recien elegidos)\n"
    "nitpick_team_select = false\n"
    "; nitpick_ring_lod: los anillos lejanos mantienen el modelo completo\n"
    ";   (el juego los cambia por un modelo de pocos poligonos a partir de cierta distancia)\n"
    "nitpick_ring_lod = false\n"
    "; two_player_60fps: modo 2 jugadores (pantalla partida) a 60 FPS (el juego: 30)\n"
    "two_player_60fps = true\n"
    "; skip_intro: al arrancar, sin logos: directo a PULSA START\n"
    "skip_intro = false\n"
    "; pause_modern: en la pausa con mando, A elige y Atras / START la cierran (false: START elige, como en GameCube).\n"
    ";   Con teclado, siempre: Intro elige y Esc la cierra\n"
    "pause_modern = false\n"
    "; hold_b_skip: mantener Atras salta las cinematicas de las fases\n"
    "hold_b_skip = false\n"
    "; skip_ending_credits: START salta los videos finales y los creditos\n"
    "skip_ending_credits = false\n"
    "; nitpick_team_blast_homing: el Homing Attack puede fijar las capsulas de Team Blast\n"
    "nitpick_team_blast_homing = false\n"
    "; nitpick_team_blast_gate: un Team Blast junto a un transformador ya no se queda atascado\n"
    "nitpick_team_blast_gate = false\n"
    "; nitpick_2p_level_lights: a dos jugadores, las luces de nivel del jugador 1 sobre sus circulos\n"
    ";   (el juego las dibuja a la izquierda; se aplica al arrancar; no sale en el menu)\n"
    "nitpick_2p_level_lights = false\n"
    "; chao_voices: en las fases especiales se oyen las voces de los Chao de la nave\n"
    "chao_voices = false\n"
    "; jp_mouths, jp_logo, jp_voices: bocas de las escenas, logo del titulo y voces cortas de la version japonesa\n"
    "jp_mouths = false\n"
    "jp_logo = false\n"
    "jp_voices = false\n"
    "; metal_shine: reflejos de metal y cristal: off como en GameCube, full como en PC y Xbox, half la mitad de full\n"
    "metal_shine = off\n"
    "; full_speed_moveset: Amy y Espio con todos los movimientos de velocidad\n"
    "full_speed_moveset = false\n"
    "; pal60_speed: como la version PAL EUR a 60 Hz: fases al 120 %, menus a velocidad normal\n"
    "pal60_speed = false\n"
    "; steady_speed: 1 jugador por debajo de 60 FPS sin camara lenta (la logica recupera los fotogramas perdidos)\n"
    "steady_speed = false\n"
    "; rumble_strength: fuerza de la vibracion del mando 0-100 (0 = sin vibracion; el juego la pide si esta activada en sus Opciones)\n"
    "rumble_strength = 100\n"
    "; menu_keep_bgm: musica en Opciones y Archivos de guardado, como en la version de PC\n"
    "menu_keep_bgm = false\n"
    "; retroachievements: RetroAchievements: inicia sesion, cuenta logros y muestra avisos\n"
    ";   (false: sin conexion, aunque haya una sesion guardada)\n"
    "retroachievements = true\n"
    "; ach_popup: aviso de logro: 0 completo, 1 reducido, 2 minimalista, 3 desactivado\n"
    "ach_popup = 0\n"
    "; ach_volume: volumen de los sonidos del aviso de logro 0-100 (sobre el de los efectos)\n"
    "ach_volume = 100\n"
    "; cheat_f4 / _f12 / _f5 / _f10: trucos de teclado activos (camara libre, Team Blast lleno,\n"
    ";   victoria instantanea, ocultar HUD)\n"
    "cheat_f4 = false\n"
    "cheat_f12 = false\n"
    "cheat_f5 = false\n"
    "cheat_f10 = false\n"
    "; cheat_rings999 / _maxlevel / _moonjump / _flyinf / _spboost / _sptime / _keepkey: anillos siempre en 999,\n"
    ";   personajes siempre al nivel 3, moon jump (A en el aire), vuelo infinito, impulso y tiempo infinitos en las fases\n"
    ";   especiales, no perder la llave de la fase especial al recibir un golpe ni al perder una vida\n"
    "cheat_rings999 = false\n"
    "cheat_maxlevel = false\n"
    "cheat_moonjump = false\n"
    "cheat_flyinf = false\n"
    "cheat_spboost = false\n"
    "cheat_sptime = false\n"
    "cheat_keepkey = false\n";

std::string Trim(std::string s) {
    while (!s.empty() && isspace((unsigned char)s.back()))
        s.pop_back();
    size_t i = 0;
    while (i < s.size() && isspace((unsigned char)s[i]))
        i++;
    return s.substr(i);
}

bool ParseBool(const std::string& v) { return v == "true" || v == "1" || v == "yes" || v == "on"; }

constexpr std::string_view kMetalShine[] = {"off", "full", "half"};
constexpr std::string_view kMouseModes[] = {"off", "buttons", "camera", "pc_a", "pc_b"};  // PAD_PC_MOUSE_*
const char* const kLanguageCodes[] = {"en", "de", "fr", "es", "it"};

// Dead zone: "original" (or anything not a number) = -1, else percent 0..50 ("15" or "15%").
int ParseDeadZone(const std::string& v) {
    return !v.empty() && std::isdigit((unsigned char)v[0]) ? std::clamp(std::atoi(v.c_str()), 0, 50) : -1;
}
// 100, the original, if it is not a number.
int ParsePercent(const std::string& v, int lo, int hi) {
    return !v.empty() && std::isdigit((unsigned char)v[0]) ? std::clamp(std::atoi(v.c_str()), lo, hi) : 100;
}
std::string DeadZoneName(int pct) { return pct < 0 ? "original" : std::to_string(pct > 50 ? 50 : pct); }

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

// After an update the player's ini lacks the options added since: append each missing one with its
// comment lines and default value (from kDefaultIni), so every option shows up in the file. Values
// already in the ini are never touched.
static void AddMissingKeys(const std::filesystem::path& path, const std::map<std::string, std::string>& kv) {
    std::istringstream def(kDefaultIni);
    std::string line, block, add;
    int added = 0;
    while (std::getline(def, line)) {
        block += line + "\n";
        if (line.empty() || line[0] == ';')
            continue;  // comment: belongs to the next key
        const size_t eq = line.find('=');
        if (eq != std::string::npos) {
            std::string k = Trim(line.substr(0, eq));
            std::transform(k.begin(), k.end(), k.begin(), ::tolower);
            if (kv.find(k) == kv.end()) {
                add += block;
                ++added;
            }
        }
        block.clear();
    }
    if (added == 0)
        return;
    {
        std::ifstream f(path, std::ios::binary | std::ios::ate);
        if (f && f.tellg() > 0) {
            f.seekg(-1, std::ios::end);
            char last = 0;
            f.get(last);
            if (last != '\n')
                add.insert(add.begin(), '\n');
        }
    }
    std::ofstream out(path, std::ios::binary | std::ios::app);
    out << add;
    Log("settings: %d opciones nuevas anadidas al ini (valores por defecto)", added);
}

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
        // Older controls_keys records used SDL's literal ';' as a value.
        size_t c = line.find(';');
        if (c != std::string::npos && Trim(line.substr(0, line.find('='))) == "controls_keys") {
            while (c != std::string::npos && c > 0 && line[c - 1] == '=' &&
                   (c + 1 == line.size() || line[c + 1] == '|' || line[c + 1] == '\r' || line[c + 1] == ' '))
                c = line.find(';', c + 1);
        }
        if (c != std::string::npos)
            line.resize(c);
        const size_t eq = line.find('=');
        if (eq == std::string::npos)
            continue;
        std::string k = Trim(line.substr(0, eq)), v = Trim(line.substr(eq + 1));
        std::transform(k.begin(), k.end(), k.begin(), ::tolower);
        if (k != "mods_disabled" && !k.starts_with("controls_"))  // kept as written
            std::transform(v.begin(), v.end(), v.begin(), [](char ch) { return (char)std::tolower((unsigned char)ch); });
        kv[k] = v;
    }
    in.close();
    // hud_16_9 (before 0.9.4) became hud: its value carries over instead of hud's default being added.
    if (auto it = kv.find("hud_16_9"); it != kv.end() && kv.find("hud") == kv.end())
        kv["hud"] = ParseBool(it->second) ? "16:9" : "4:3";
    // Before video_format: movie_fill_height (videos without black bars, dev builds only) = 10:7;
    // pillarbox_2d (videos in 4:3 yes / no): no = stretched, now 16:9.
    if (kv.find("video_format") == kv.end()) {
        // movie_fill_height with pillarbox_2d = false: stretched and whole height, which is 16:9 now.
        const auto pb = kv.find("pillarbox_2d");
        if (auto it = kv.find("movie_fill_height"); it != kv.end() && ParseBool(it->second))
            kv["video_format"] = pb != kv.end() && !ParseBool(pb->second) ? "16:9" : "10:7";
        else if (auto it2 = kv.find("pillarbox_2d"); it2 != kv.end())
            kv["video_format"] = ParseBool(it2->second) ? "4:3" : "16:9";
    }
    AddMissingKeys(path, kv);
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
        s.anisotropy = (unsigned)std::clamp(std::atoi(it->second.c_str()), 0, 16);
    if (auto it = kv.find("hud_smooth"); it != kv.end())  // legacy key
        s.hud_filter = ParseBool(it->second) ? 1 : 0;
    if (auto it = kv.find("hud_filter"); it != kv.end())
        s.hud_filter = it->second == "original" || it->second == "nearest" ? 0 : it->second == "scale2x" ? 2 : 1;
    if (auto it = kv.find("model_shine"); it != kv.end())
        s.model_shine = ParseBool(it->second);
    if (auto it = kv.find("hud_16_9"); it != kv.end())  // before 0.9.4
        s.hud_layout = ParseBool(it->second) ? 2 : 0;
    if (auto it = kv.find("hud"); it != kv.end())
        s.hud_layout = it->second == "16:9" ? 2 : it->second == "16:10" ? 1 : 0;
    s.hud_wide = s.hud_layout != 0;
    if (auto it = kv.find("video_format"); it != kv.end())
        s.video_format = it->second == "16:9" ? 1 : it->second == "10:7" ? 2 : 0;
    if (auto it = kv.find("menus_4_3"); it != kv.end())
        s.menus_4x3 = ParseBool(it->second);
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
    if (auto it = kv.find("two_player_60fps"); it != kv.end())
        s.two_player_60 = ParseBool(it->second);
    if (auto it = kv.find("deadzone_left"); it != kv.end())
        s.deadzone_left = ParseDeadZone(it->second);
    if (auto it = kv.find("deadzone_right"); it != kv.end())
        s.deadzone_right = ParseDeadZone(it->second);
    if (auto it = kv.find("invert_camera_x"); it != kv.end())
        s.invert_camera_x = ParseBool(it->second);
    if (auto it = kv.find("invert_camera_y"); it != kv.end())
        s.invert_camera_y = ParseBool(it->second);
    if (auto it = kv.find("mouse"); it != kv.end())
        s.mouse = int(std::find(std::begin(kMouseModes), std::end(kMouseModes), it->second) - kMouseModes) % int(std::size(kMouseModes));
    if (auto it = kv.find("mouse_sensitivity"); it != kv.end())
        s.mouse_sensitivity = ParsePercent(it->second, 10, 300);
    if (auto it = kv.find("camera_distance"); it != kv.end())
        s.camera_distance = ParsePercent(it->second, kCameraDistanceMin, kCameraDistanceMax);
    if (auto it = kv.find("skip_intro"); it != kv.end())
        s.skip_intro = ParseBool(it->second);
    s.main_menu_exit = true;  // always on (user 2026-12-13): not an option any more
    for (auto [key, b] : {std::pair{"cheat_f4", &s.cheat_f4}, std::pair{"cheat_f12", &s.cheat_f12},
                          std::pair{"cheat_f5", &s.cheat_f5}, std::pair{"cheat_f10", &s.cheat_f10},
                          std::pair{"cheat_rings999", &s.cheat_rings999}, std::pair{"cheat_maxlevel", &s.cheat_maxlevel}, std::pair{"cheat_moonjump", &s.cheat_moonjump}, std::pair{"cheat_flyinf", &s.cheat_flyinf}, std::pair{"cheat_spboost", &s.cheat_spboost}, std::pair{"cheat_sptime", &s.cheat_sptime}, std::pair{"cheat_keepkey", &s.cheat_keepkey}})
        if (auto it = kv.find(key); it != kv.end())
            *b = ParseBool(it->second);
    if (auto it = kv.find("hold_b_skip"); it != kv.end())
        s.hold_b_skip_cutscene = ParseBool(it->second);
    if (auto it = kv.find("pause_modern"); it != kv.end())
        s.pause_modern = ParseBool(it->second);
    if (auto it = kv.find("skip_ending_credits"); it != kv.end())
        s.skip_ending_credits = ParseBool(it->second);
    if (auto it = kv.find("nitpick_team_blast_homing"); it != kv.end())
        s.nitpick_team_blast_homing = ParseBool(it->second);
    if (auto it = kv.find("nitpick_team_blast_gate"); it != kv.end())
        s.nitpick_team_blast_gate = ParseBool(it->second);
    if (auto it = kv.find("nitpick_2p_level_lights"); it != kv.end())
        s.nitpick_2p_level_lights = ParseBool(it->second);
    if (auto it = kv.find("chao_voices"); it != kv.end())
        s.chao_voices = ParseBool(it->second);
    if (auto it = kv.find("jp_mouths"); it != kv.end())
        s.jp_mouths = ParseBool(it->second);
    if (auto it = kv.find("jp_logo"); it != kv.end())
        s.jp_logo = ParseBool(it->second);
    if (auto it = kv.find("jp_voices"); it != kv.end())
        s.jp_voices = ParseBool(it->second);
    if (auto it = kv.find("metal_shine"); it != kv.end())
        s.metal_shine = int(std::find(std::begin(kMetalShine), std::end(kMetalShine), it->second) - kMetalShine) % int(std::size(kMetalShine));
    if (auto it = kv.find("full_speed_moveset"); it != kv.end())
        s.full_speed_moveset = ParseBool(it->second);
    if (auto it = kv.find("pal60_speed"); it != kv.end())
        s.pal60_speed = ParseBool(it->second);
    if (auto it = kv.find("steady_speed"); it != kv.end())
        s.steady_speed = ParseBool(it->second);
    if (auto it = kv.find("rumble_strength"); it != kv.end())
        s.rumble_strength = std::clamp(std::atoi(it->second.c_str()), 0, 100);
    if (auto it = kv.find("menu_keep_bgm"); it != kv.end())
        s.menu_keep_bgm = ParseBool(it->second);
    if (auto it = kv.find("pad_led"); it != kv.end())
        s.pad_led = ParseBool(it->second);
    if (auto it = kv.find("retroachievements"); it != kv.end())
        s.retroachievements = ParseBool(it->second);
    if (auto it = kv.find("ach_popup"); it != kv.end())
        s.ach_popup = std::clamp(std::atoi(it->second.c_str()), 0, 3);
    if (auto it = kv.find("ach_volume"); it != kv.end())
        s.ach_volume = std::clamp(std::atoi(it->second.c_str()), 0, 100);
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
    if (auto it = kv.find("video_volume"); it != kv.end())
        s.video_volume = std::clamp(std::atoi(it->second.c_str()), 0, 100);
    if (auto it = kv.find("vsync"); it != kv.end()) {  // true / false: the old switch, false being fast (mailbox)
        const std::string& v = it->second;
        s.vsync = v == "on" ? 0 : v == "off" ? 1 : v == "fast" ? 2 : ParseBool(v) ? 0 : 2;
    }
    if (auto it = kv.find("mods"); it != kv.end())
        s.mods = ParseBool(it->second);
    if (auto it = kv.find("mods_disabled"); it != kv.end())
        s.mods_disabled = it->second;
    if (auto it = kv.find("controls_pad"); it != kv.end())
        std::snprintf(s.controls_pad, sizeof s.controls_pad, "%s", it->second.c_str());
    if (auto it = kv.find("controls_keys"); it != kv.end())
        std::snprintf(s.controls_keys, sizeof s.controls_keys, "%s", it->second.c_str());
    if (auto it = kv.find("controls_mouse"); it != kv.end())
        std::snprintf(s.controls_mouse, sizeof s.controls_mouse, "%s", it->second.c_str());
    if (auto it = kv.find("controls_mouse_pc"); it != kv.end())
        std::snprintf(s.controls_mouse_pc, sizeof s.controls_mouse_pc, "%s", it->second.c_str());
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
        s.msaa = m > 1 ? 4u : 1u;  // WebGPU: sampleCount 1 o 4 (8 abortaba Dawn Vulkan, #32)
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
    // Values from older versions (vsync true/false, msaa 2/8): write back what the game uses, so the
    // launcher, which only knows the current values, shows them.
    const auto outdated = [&](const char* key, std::initializer_list<const char*> current) {
        const auto it = kv.find(key);
        if (it == kv.end())
            return false;
        for (const char* c : current)
            if (it->second == c)
                return false;
        return true;
    };
    if (outdated("vsync", {"on", "off", "fast"}) || outdated("msaa", {"1", "4"}))
        SettingsSave();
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
        {"video_format", s.video_format == 1 ? "16:9" : s.video_format == 2 ? "10:7" : "4:3"},
        {"menus_4_3", s.menus_4x3 ? "true" : "false"},
        {"hd_font", s.hd_font ? "true" : "false"},
        {"subtitle_bg", s.subtitle_bg == 2 ? "black" : s.subtitle_bg == 1 ? "translucent" : "no"},
        {"subtitle_size", std::to_string(s.subtitle_size)},
        {"renderer", s.renderer == 2 ? "d3d12" : s.renderer == 1 ? "d3d11" : s.renderer == 4 ? "vulkan" : "auto"},
        {"clear_cache_on_exit", s.clear_cache_on_exit ? "true" : "false"},
        {"update_check", s.update_check ? "true" : "false"},
        {"directinput", s.directinput},
        {"hud", std::array<const char*, 3>{"4:3", "16:10", "16:9"}[std::clamp(s.hud_layout, 0, 2)]},
        {"model_shine", s.model_shine ? "true" : "false"},
        {"hud_filter", s.hud_filter == 0 ? "original" : s.hud_filter == 2 ? "scale2x" : "bilinear"},
        {"texture_filter", s.texture_smooth ? "smooth" : "original"},
        {"anisotropy", std::to_string(s.anisotropy)},
        {"show_fps", s.show_fps ? "true" : "false"},
        {"frame_rate", std::to_string(s.frame_rate)},
        {"vsync", std::array<const char*, 3>{"on", "off", "fast"}[std::clamp(s.vsync, 0, 2)]},
        {"msaa", s.msaa > 1 ? "4" : "1"},
        {"volume", std::to_string(s.volume)},
        {"music_volume", std::to_string(s.music_volume)},
        {"sfx_volume", std::to_string(s.sfx_volume)},
        {"voice_volume", std::to_string(s.voice_volume)},
        {"video_volume", std::to_string(s.video_volume)},
        {"language", kLanguageCodes[std::clamp(s.language, 0, 4)]},
        {"buttons", std::array<const char*, 4>{"auto", "gamecube", "xbox", "playstation"}[std::clamp(s.button_style, 0, 3)]},
        {"mods", s.mods ? "true" : "false"},
        {"mods_disabled", s.mods_disabled},
        {"controls_pad", s.controls_pad},
        {"controls_keys", s.controls_keys},
        {"controls_mouse", s.controls_mouse},
        {"controls_mouse_pc", s.controls_mouse_pc},
        {"nitpick_team_select", s.nitpick_team_select ? "true" : "false"},
        {"nitpick_ring_lod", s.nitpick_ring_lod ? "true" : "false"},
        {"two_player_60fps", s.two_player_60 ? "true" : "false"},
        {"deadzone_left", DeadZoneName(s.deadzone_left)},
        {"deadzone_right", DeadZoneName(s.deadzone_right)},
        {"invert_camera_x", s.invert_camera_x ? "true" : "false"},
        {"invert_camera_y", s.invert_camera_y ? "true" : "false"},
        {"mouse", std::string(kMouseModes[std::clamp(s.mouse, 0, int(std::size(kMouseModes)) - 1)])},
        {"mouse_sensitivity", std::to_string(s.mouse_sensitivity)},
        {"camera_distance", std::to_string(s.camera_distance)},
        {"skip_intro", s.skip_intro ? "true" : "false"},
        {"hold_b_skip", s.hold_b_skip_cutscene ? "true" : "false"},
        {"pause_modern", s.pause_modern ? "true" : "false"},
        {"skip_ending_credits", s.skip_ending_credits ? "true" : "false"},
        {"nitpick_team_blast_homing", s.nitpick_team_blast_homing ? "true" : "false"},
        {"nitpick_team_blast_gate", s.nitpick_team_blast_gate ? "true" : "false"},
        {"nitpick_2p_level_lights", s.nitpick_2p_level_lights ? "true" : "false"},
        {"chao_voices", s.chao_voices ? "true" : "false"},
        {"jp_mouths", s.jp_mouths ? "true" : "false"},
        {"jp_logo", s.jp_logo ? "true" : "false"},
        {"jp_voices", s.jp_voices ? "true" : "false"},
        {"metal_shine", std::string(kMetalShine[std::clamp(s.metal_shine, 0, int(std::size(kMetalShine)) - 1)])},
        {"full_speed_moveset", s.full_speed_moveset ? "true" : "false"},
        {"pal60_speed", s.pal60_speed ? "true" : "false"},
        {"steady_speed", s.steady_speed ? "true" : "false"},
        {"rumble_strength", std::to_string(s.rumble_strength)},
        {"menu_keep_bgm", s.menu_keep_bgm ? "true" : "false"},
        {"retroachievements", s.retroachievements ? "true" : "false"},
        {"ach_popup", std::to_string(s.ach_popup)},
        {"ach_volume", std::to_string(s.ach_volume)},
        {"cheat_f4", s.cheat_f4 ? "true" : "false"},
        {"cheat_f12", s.cheat_f12 ? "true" : "false"},
        {"cheat_f5", s.cheat_f5 ? "true" : "false"},
        {"cheat_f10", s.cheat_f10 ? "true" : "false"},
        {"cheat_rings999", s.cheat_rings999 ? "true" : "false"},
        {"cheat_maxlevel", s.cheat_maxlevel ? "true" : "false"},
        {"cheat_moonjump", s.cheat_moonjump ? "true" : "false"},
        {"cheat_flyinf", s.cheat_flyinf ? "true" : "false"},
        {"cheat_spboost", s.cheat_spboost ? "true" : "false"},
        {"cheat_sptime", s.cheat_sptime ? "true" : "false"},
        {"cheat_keepkey", s.cheat_keepkey ? "true" : "false"},
        {"pad_led", s.pad_led ? "true" : "false"},
    };
    std::vector<std::string> lines;
    std::map<std::string, bool> written;
    {
        std::ifstream in(g_settings_path);
        std::string line;
        bool retired = false;  // keyboard_player (now coop.cpp: the last device used): its line and comment go
        while (std::getline(in, line)) {
            if (!line.empty() && line.back() == '\r')
                line.pop_back();
            if (line.rfind("; keyboard_player:", 0) == 0 || (retired && line.rfind(";     ", 0) == 0) ||
                line.rfind("keyboard_player", 0) == 0) {
                retired = true;
                continue;
            }
            retired = false;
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
    Log("settings: saved %s", plat::Utf8(g_settings_path).c_str());
}

static void MenuApply() {
    g_settings.hud_wide = g_settings.hud_layout != 0;
    g_settings.aspect = g_menu_aspect == 1 ? Aspect::Wide16x9 : g_menu_aspect == 2 ? Aspect::Auto : Aspect::Standard4x3;
    SettingsApplyRenderer();
}

// More than 60 FPS (frame interpolation) only inside levels: the title, menus, team select and
// videos stay at the game's own 60. Called every frame (ApplyHudMode), REL link/unlink and settings change (reask:
// the option was applied again: the pace guard measures anew even with the same value).
void ApplyFrameRate(bool reask) {
    int hz = g_settings.frame_rate;
    static const char* const test_hz = std::getenv("SH_INTERP");  // tests: SH_INTERP=120
    if (test_hz != nullptr)
        hz = std::atoi(test_hz);
    if (!StageOrLoading() || MovieLoaded())  // prerendered videos: never interpolated (#95)
        hz = 60;
    static int applied = -1;
    if (hz != applied || (reask && hz > 60)) {
        applied = hz;
        dol_aurora_set_frame_rate(hz);
        PerfTargetHz(hz);
    }
}

void SettingsApplyRenderer() {
    // RecompLauncher Big Picture starts full screen for that run (main.cpp) without touching the ini:
    // there only a change of the full screen option itself switches mode.
    static const bool big_picture = [] {
        const char* m = std::getenv("RECOMPLAUNCHER_MODE");
        return m != nullptr && std::strcmp(m, "bigpicture") == 0;
    }();
    static int applied_fullscreen = -1;
    if (!big_picture || (applied_fullscreen != -1 && applied_fullscreen != (int)g_settings.fullscreen))
        aurora_set_fullscreen(g_settings.fullscreen);
    applied_fullscreen = (int)g_settings.fullscreen;
    static int applied_vsync = -1;
    if (applied_vsync != -1 && applied_vsync != g_settings.vsync)
        aurora_set_vsync_mode(g_settings.vsync);
    applied_vsync = g_settings.vsync;
    // Without vsync (mailbox) presents are paced on the game's retrace (#70). SH_PRESENT_PACING=0/1.
    {
        const char* e = std::getenv("SH_PRESENT_PACING");
        dol_aurora_set_present_pacing(e != nullptr && *e ? std::atoi(e) : g_settings.vsync != 0);
    }
    gxruntime::gxcore::g_texgen_normal_source = g_settings.model_shine;
    ApplyHudMode();
    ApplyRingLod();
    ApplyTeamBlastHoming();
    ButtonIconsUpdate();
    gxruntime::gxcore::g_texture_smooth = g_settings.texture_smooth;
    gxruntime::gxcore::g_movie_pillarbox = g_settings.video_format != 1;  // 16:9: stretched
    // "Fuente HD": switched (with its cache flush and preparation) by MenuWordsFrame, game thread.
    gxruntime::gxcore::g_ui_filter = g_settings.hud_filter;
    gxruntime::gxcore::g_subtitle_bg = g_settings.subtitle_bg;
    gxruntime::gxcore::g_subtitle_scale = float(std::clamp(g_settings.subtitle_size, 50, 100)) / 100.f;
    if (gxruntime::gxcore::g_ui_smooth != (g_settings.hud_filter == 2)) {
        gxruntime::gxcore::g_ui_smooth = g_settings.hud_filter == 2;
        ++gxruntime::gxcore::g_texture_replace_generation;  // drop cached decodes
    }
    gxruntime::gxcore::g_texture_anisotropy = g_settings.anisotropy;
    aurora_set_fps_overlay(g_settings.show_fps && !g_cheat_hide_ui);  // F10 keeps it hidden
    ApplyFrameRate(true);
    static AuroraRecompMenu menu{};
    if (menu.aspect == nullptr) {
        g_menu_aspect = g_settings.aspect == Aspect::Wide16x9 ? 1 : g_settings.aspect == Aspect::Auto ? 2 : 0;
        // Each option by name: the compiler checks names and order against recomp_bridge.h. A list by
        // position let a pointer land in the option next to it, with no error, when one was added.
        menu = AuroraRecompMenu{
            .aspect = &g_menu_aspect,
            .internal_scale = &g_settings.internal_scale,
            .model_shine = &g_settings.model_shine,
            .texture_smooth = &g_settings.texture_smooth,
            .anisotropy = &g_settings.anisotropy,
            .video_format = &g_settings.video_format,
            .show_fps = &g_settings.show_fps,
            .fullscreen = &g_settings.fullscreen,
            .hud_wide = &g_settings.hud_wide,
            .vsync = &g_settings.vsync,
            .volume = &g_settings.volume,
            .language = &g_settings.language,
            .button_style = &g_settings.button_style,
            .music_volume = &g_settings.music_volume,
            .sfx_volume = &g_settings.sfx_volume,
            .voice_volume = &g_settings.voice_volume,
            .video_volume = &g_settings.video_volume,
            .hud_filter = &g_settings.hud_filter,
            .apply = &MenuApply,
            .save = &SettingsSave,
            .mods = &g_settings.mods,
            .mod_count = &ModsCount,
            .mod_name = &ModsName,
            .mod_desc = &ModsDesc,
            .mod_get = &ModsGet,
            .mod_set = &ModsSet,
            .mods_restart = &ModsNeedRestart,
            .hd_font = &g_settings.hd_font,
            .renderer = &g_settings.renderer,
            .nitpick_team_select = &g_settings.nitpick_team_select,
            .subtitle_bg = &g_settings.subtitle_bg,
            .subtitle_size = &g_settings.subtitle_size,
            .nitpick_ring_lod = &g_settings.nitpick_ring_lod,
            .frame_rate = &g_settings.frame_rate,
            .pad_led = &g_settings.pad_led,
            .skip_intro = &g_settings.skip_intro,
            .menus_4x3 = &g_settings.menus_4x3,
            .hud_layout = &g_settings.hud_layout,
            .two_player_60 = &g_settings.two_player_60,
            .controls_pad = g_settings.controls_pad,
            .controls_keys = g_settings.controls_keys,
            .controls_mouse = g_settings.controls_mouse,
            .controls_mouse_pc = g_settings.controls_mouse_pc,
            .deadzone_left = &g_settings.deadzone_left,
            .deadzone_right = &g_settings.deadzone_right,
            .invert_camera_x = &g_settings.invert_camera_x,
            .invert_camera_y = &g_settings.invert_camera_y,
            .mouse = &g_settings.mouse,
            .mouse_sensitivity = &g_settings.mouse_sensitivity,
            .main_menu_exit = &g_settings.main_menu_exit,
            .hold_b_skip_cutscene = &g_settings.hold_b_skip_cutscene,
            .pause_modern = &g_settings.pause_modern,
            .skip_ending_credits = &g_settings.skip_ending_credits,
            .nitpick_team_blast_homing = &g_settings.nitpick_team_blast_homing,
            .menu_keep_bgm = &g_settings.menu_keep_bgm,
            .nitpick_team_blast_gate = &g_settings.nitpick_team_blast_gate,
            .chao_voices = &g_settings.chao_voices,
            .jp_mouths = &g_settings.jp_mouths,
            .jp_logo = &g_settings.jp_logo,
            .jp_voices = &g_settings.jp_voices,
            .cheat_f4 = &g_settings.cheat_f4,
            .cheat_f12 = &g_settings.cheat_f12,
            .cheat_f5 = &g_settings.cheat_f5,
            .cheat_f10 = &g_settings.cheat_f10,
            .metal_shine = &g_settings.metal_shine,
            .full_speed_moveset = &g_settings.full_speed_moveset,
            .pal60_speed = &g_settings.pal60_speed,
            .rumble_strength = &g_settings.rumble_strength,
            .cheat_rings999 = &g_settings.cheat_rings999,
            .cheat_maxlevel = &g_settings.cheat_maxlevel,
            .cheat_moonjump = &g_settings.cheat_moonjump,
            .cheat_flyinf = &g_settings.cheat_flyinf,
            .cheat_spboost = &g_settings.cheat_spboost,
            .cheat_sptime = &g_settings.cheat_sptime,
            .cheat_keepkey = &g_settings.cheat_keepkey,
            .steady_speed = &g_settings.steady_speed,
            .retroachievements = &g_settings.retroachievements,
            .ach_popup = &g_settings.ach_popup,
            .ach_volume = &g_settings.ach_volume,
        };
        aurora_set_recomp_menu(&menu);
        aurora_controls_apply(&menu);  // Controles remap
        aurora_set_logo_counter(&gxruntime::gxcore::g_logo_draw_count);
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
    // Video or full-screen still in 4:3: black side bars over the EFB clear colour. Every video is a
    // movieD object (REL 17, movie_player.cpp), so a video's bars last exactly while that module is
    // linked; that also covers an ending video's last 14-41 s (the staff roll over black, after the
    // video stops). A hold after the last video frame (30 frames) put the bars over the first half
    // second of the title when a video ended or was skipped.
    static std::uint32_t s_movie_seen = 0;
    // Full-screen stills drawn in 4:3 count too (their texture is decoded once, then drawn every game
    // frame; this runs once per game frame).
    const std::uint32_t movie_or_still = gxruntime::gxcore::g_movie_draw_count + gxruntime::gxcore::g_still_draw_count;
    static int s_full_recent = 0;  // a video frame or full-screen still in the last frames
    if (movie_or_still != s_movie_seen) {
        s_movie_seen = movie_or_still;
        s_full_recent = 3;
    } else if (s_full_recent > 0) {
        --s_full_recent;
    }
    const bool bars = s_full_recent > 0 || MovieLoaded();
    // Menus (no level loaded) in 4:3 with the same bars; a video or still follows its own option.
    const bool menu43 = g_settings.menus_4x3 && !gxruntime::gxcore::g_stage_active && xs < 1.f;
    gxruntime::gxcore::g_menu_4x3 = menu43;
    // Videos stretched (option off): no bars over a stretched frame; the logos drawn between them
    // (Dolby) are menus and keep theirs, the EFB clear beside them is not black.
    // Boot logos: always 4:3, their bars drawn by aurora in each frame that draws one
    // (aurora_set_logo_counter): a hold here kept them over the first frames of the title.
    const bool pillar = g_settings.video_format != 1;  // videos 4:3 or 10:7: side bars
    const bool side = (bars && pillar) || (menu43 && (pillar || s_full_recent == 0));
    // Video format 16:9 / 10:7 (a 16:9 screen's option: a 4:3 one keeps them as the original): the
    // video's own rows over the whole window height (gxcore measures the scale on the video's draw);
    // in 10:7 the bars only cover what lies beside it.
    const bool fill = g_settings.video_format != 0 && xs < 1.f;
    gxruntime::gxcore::g_movie_fill_height = fill;
    if (!MovieLoaded() || !fill)
        gxruntime::gxcore::g_movie_fill_scale.store(1.f, std::memory_order_relaxed);
    const float shown = MovieLoaded() ? (std::min)(1.f, xs * gxruntime::gxcore::g_movie_fill_scale.load(std::memory_order_relaxed)) : xs;
    aurora_set_side_bars(side && shown < 1.f ? (1.f - shown) * 0.5f : 0.f);
    // Videos, stills and 4:3 menus: beside the 4:3 picture the EFB is cleared black, not in the game's
    // clear colour (white in the staff roll, flashing while the bars still had the video's width).
    aurora_set_clear_outside_4x3(bars || menu43);
    // Videos (#95): while the movie module is linked, a second without a new frame is logged (a black
    // video), and the total at the end. SH_MOVIE_LOG=1: every second.
    static bool s_mv = false;
    static std::uint32_t s_mv_c0 = 0, s_mv_sec_c = 0, s_mv_gaps = 0;
    static std::chrono::steady_clock::time_point s_mv_t0, s_mv_sec;
    const auto now = std::chrono::steady_clock::now();
    const std::uint32_t mc = gxruntime::gxcore::g_movie_draw_count;
    if (MovieLoaded()) {
        if (!s_mv) {
            s_mv = true;
            s_mv_t0 = s_mv_sec = now;
            s_mv_c0 = s_mv_sec_c = mc;
            s_mv_gaps = 0;
        } else if (now - s_mv_sec >= std::chrono::seconds(1)) {
            static const bool verbose = std::getenv("SH_MOVIE_LOG") != nullptr;
            const std::uint32_t n = mc - s_mv_sec_c;
            const double t = std::chrono::duration<double>(now - s_mv_t0).count();
            if (verbose || (n == 0 && mc != s_mv_c0))
                Log("video: %u fotogramas en el segundo %.0f", n, t);
            if (n == 0 && mc != s_mv_c0)
                ++s_mv_gaps;
            s_mv_sec = now;
            s_mv_sec_c = mc;
        }
    } else if (s_mv) {
        s_mv = false;
        Log("video: fin, %u fotogramas en %.1f s, %u s sin fotogramas", mc - s_mv_c0,
            std::chrono::duration<double>(now - s_mv_t0).count(), s_mv_gaps);
    }
}

}  // namespace sh
