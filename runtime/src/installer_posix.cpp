// Linux first-run launcher: a copy of the Windows one (installer.cpp), drawn with SDL3 + ImGui's draw
// list (ui_posix.h). The player picks the game language and their own Sonic Heroes disc image, which
// is checked, exported to game/ and verified (SHA-1 of main.dol and every REL the recompiled code was
// built from); then the shader cache is built once (--precompile). Same layout, art (launcher folder
// next to the executable, else Launcher.pak), texts, keys and test hooks (SH_LAUNCHER_SHOT etc.).
#include "runtime.h"
#include "platform.h"
#include "ui_posix.h"

#include "disc_export.hpp"

#include <SDL3/SDL.h>

#include <poll.h>
#include <signal.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

extern char** environ;

namespace sh {
namespace {
namespace fs = std::filesystem;
using ui::Align;
using ui::Pt;
using ui::Rect;
using ui::Rgba;

// ------------------------------------------------------------------ text

constexpr int kLangCount = 5;  // order = IPL SRAM language code
const char* const kLangNames[kLangCount] = {"English", "Deutsch", "Français", "Español", "Italiano"};

struct Strings {
    const char *subtitle, *setup, *language, *language_note, *disc, *browse, *no_disc, *disc_ok,
        *disc_wrong,  // {} = region · game id (Sonic Heroes, other region)
        *disc_err,    // {} = reason
        *prepare, *exporting, *verifying,
        *verify_fail,  // {} = file
        *export_fail,  // {} = reason
        *done, *cancel, *footer, *pick_title, *shaders,
        *no_chooser,  // Linux only: no file dialog (no portal / zenity)
        *disc_other,  // {} = title · game id (not Sonic Heroes)
        *step;        // {} = 1..3, before the phase name while installing
};

const Strings kStrings[kLangCount] = {
    {"Native PC recompilation", "Setup", "Language", "You can change it later in the pause menu Options.",
     "Game disc", "Browse…", "Valid formats: .rvz, .iso, .gcm, .ciso, .gcz, .wia, .nkit.iso",
     "✓ Sonic Heroes (USA) · G9SE8P", "Wrong region ({})\nCorrect: (USA · G9SE8P)",
     "Could not read the image: {}", "Begin", "Exporting game files", "Verifying game code",
     "{} does not match. Use an unmodified copy of the disc.", "Export failed: {}", "Ready! Starting…",
     "Cancel", "Esc: quit · Enter: continue", "Select your Sonic Heroes disc (USA)", "Preparing shaders",
     "No file chooser on this system (needs xdg-desktop-portal or zenity). Put your disc image in the "
     "SonicHeroes folder and press the folder button again, or start it with SH_DISC=/path/to/disc.rvz",
     "Wrong game ({})\nCorrect: (Sonic Heroes USA · G9SE8P)", "Step {} of 3 · "},
    {"Native PC-Rekompilierung", "Einrichtung", "Sprache", "Später im Pausemenü unter Optionen änderbar.",
     "Spiel-Disc", "Durchsuchen…", "Gültige Formate: .rvz, .iso, .gcm, .ciso, .gcz, .wia, .nkit.iso",
     "✓ Sonic Heroes (USA) · G9SE8P", "Falsche Region ({})\nRichtig: (USA · G9SE8P)",
     "Abbild konnte nicht gelesen werden: {}", "Starten", "Spieldateien werden exportiert",
     "Spielcode wird geprüft", "{} stimmt nicht überein. Verwende eine unveränderte Kopie.",
     "Export fehlgeschlagen: {}", "Fertig! Starte…", "Abbrechen", "Esc: beenden · Enter: weiter",
     "Wähle deine Sonic-Heroes-Disc (USA)", "Shader werden vorbereitet",
     "Kein Dateiauswahldialog verfügbar (benötigt xdg-desktop-portal oder zenity). Lege dein Disc-Abbild in "
     "den SonicHeroes-Ordner und drücke erneut auf den Ordner-Knopf, oder starte mit SH_DISC=/pfad/zur/disc.rvz",
     "Falsches Spiel ({})\nRichtig: (Sonic Heroes USA · G9SE8P)", "Schritt {} von 3 · "},
    {"Recompilation native pour PC", "Configuration", "Langue", "Modifiable plus tard dans Options du menu pause.",
     "Disque du jeu", "Parcourir…", "Formats valides : .rvz, .iso, .gcm, .ciso, .gcz, .wia, .nkit.iso",
     "✓ Sonic Heroes (USA) · G9SE8P", "Mauvaise région ({})\nCorrecte : (USA · G9SE8P)",
     "Impossible de lire l'image : {}", "Commencer", "Exportation des fichiers du jeu",
     "Vérification du code du jeu", "{} ne correspond pas. Utilise une copie non modifiée.",
     "L'exportation a échoué : {}", "Prêt ! Lancement…", "Annuler",
     "Échap : quitter · Entrée : continuer", "Choisis ton disque de Sonic Heroes (USA)", "Préparation des shaders",
     "Aucun sélecteur de fichiers sur ce système (il faut xdg-desktop-portal ou zenity). Mets ton image "
     "disque dans le dossier de SonicHeroes et appuie de nouveau sur le bouton dossier, ou lance avec "
     "SH_DISC=/chemin/vers/disque.rvz",
     "Mauvais jeu ({})\nCorrect : (Sonic Heroes USA · G9SE8P)", "Étape {} sur 3 · "},
    {"Recompilación nativa para PC", "Instalación", "Idioma", "Puedes cambiarlo luego en Opciones del menú de pausa.",
     "Disco del juego", "Examinar…", "Formatos válidos: .rvz, .iso, .gcm, .ciso, .gcz, .wia, .nkit.iso",
     "✓ Sonic Heroes (USA) · G9SE8P", "Región incorrecta ({})\nCorrecta: (USA · G9SE8P)",
     "No se pudo leer la imagen: {}", "Empezar", "Exportando archivos del juego",
     "Verificando el código del juego", "{} no coincide. Usa una copia sin modificar del disco.",
     "La exportación falló: {}", "¡Listo! Iniciando…", "Cancelar",
     "Esc: salir · Enter: continuar", "Selecciona tu disco de Sonic Heroes (USA)", "Preparando shaders",
     "Este sistema no tiene selector de archivos (necesita xdg-desktop-portal o zenity). Pon tu imagen de "
     "disco en la carpeta de SonicHeroes y pulsa otra vez el botón de carpeta, o ábrelo con SH_DISC=/ruta/al/disco.rvz",
     "Juego incorrecto ({})\nCorrecto: (Sonic Heroes USA · G9SE8P)", "Paso {} de 3 · "},
    {"Ricompilazione nativa per PC", "Configurazione", "Lingua", "Puoi cambiarla dopo in Opzioni del menu di pausa.",
     "Disco del gioco", "Sfoglia…", "Formati validi: .rvz, .iso, .gcm, .ciso, .gcz, .wia, .nkit.iso",
     "✓ Sonic Heroes (USA) · G9SE8P", "Regione errata ({})\nCorretta: (USA · G9SE8P)",
     "Impossibile leggere l'immagine: {}", "Inizia", "Esportazione dei file del gioco",
     "Verifica del codice del gioco", "{} non corrisponde. Usa una copia non modificata.",
     "Esportazione non riuscita: {}", "Pronto! Avvio…", "Annulla", "Esc: esci · Invio: continua",
     "Scegli il tuo disco di Sonic Heroes (USA)", "Preparazione degli shader",
     "Nessun selettore di file su questo sistema (serve xdg-desktop-portal o zenity). Metti l'immagine del "
     "disco nella cartella di SonicHeroes e premi di nuovo il pulsante cartella, oppure avvia con "
     "SH_DISC=/percorso/al/disco.rvz",
     "Gioco errato ({})\nCorretto: (Sonic Heroes USA · G9SE8P)", "Passo {} di 3 · "},
};

std::string Fmt(const char* pattern, const std::string& arg) {
    std::string s = pattern;
    if (const size_t at = s.find("{}"); at != std::string::npos)
        s.replace(at, 2, arg);
    return s;
}

// ------------------------------------------------------------------ verification

// Same list as the Windows installer: every executable module of the retail G9SE8P disc.
struct ExpectedFile {
    const char* path;
    const char* sha1;
};
const ExpectedFile kExpected[] = {
    {"sys/main.dol", "9214426b8a3fb1d6fe3dcff09bcc1a959e1e04a8"},
    {"files/advertiseD.rel", "0b28051533603c5f330b1af7e1959be8e73856ea"},
    {"files/autosaveD.rel", "120e89d6ca861f63ecf9c8f2d282bab5b500ab17"},
    {"files/movieD.rel", "6e2773a99ec5b05d5634d09521246e3e28bd6de9"},
    {"files/stage00D.rel", "3ef757fe69b177792cf6c3ee9fd54fb275df01ba"},
    {"files/stage01D.rel", "7c61a97a347c714cd72bdf6cab204b0749e946f2"},
    {"files/stage03D.rel", "9e1c377aa780e2bee876a14325263a6b2b541934"},
    {"files/stage05D.rel", "76a08d21162462b8c75b124aee8bb213db292bee"},
    {"files/stage07D.rel", "89b6ee655fa9bb07ca8ef9d30dc00befcc9295f2"},
    {"files/stage09D.rel", "836d0accf611530095e01d5f87c43d35bc87bc3c"},
    {"files/stage11D.rel", "79a86badbc61416b3efc14802c536eeaef6cf0aa"},
    {"files/stage13D.rel", "c86851d0e26cfb3b9c639c33babfc7768868fab4"},
    {"files/stage26D.rel", "e5585aec40ebb843bbd5c9a2d947abeda4acc048"},
    {"files/stage27D.rel", "06e4b2926228a64dd7ae81007c75fd9194c402c2"},
    {"files/stage28D.rel", "93b0dd05156fa2dee32a64930d354c9e985d7e4a"},
    {"files/stage31D.rel", "4c052149e2df1c88c29038dd20e7a53c863c1d09"},
    {"files/stage32D.rel", "27d8092da77c4fdb3b53381849966e91d9672e68"},
    {"files/stage33D.rel", "8456fb201666c6ea3bf200fcf2fe8dfd2e05ca50"},
    {"files/stage40D.rel", "efc22e14f102354f27547b3d68c1df6b5e63fce6"},
};

// ---- SHA-1 (FIPS 180-1), streaming.
struct Sha1 {
    uint32_t h[5] = {0x67452301u, 0xEFCDAB89u, 0x98BADCFEu, 0x10325476u, 0xC3D2E1F0u};
    uint8_t block[64];
    size_t used = 0;
    uint64_t bytes = 0;

    static uint32_t Rol(uint32_t v, int n) { return (v << n) | (v >> (32 - n)); }
    void Compress(const uint8_t* p) {
        uint32_t w[80];
        for (int i = 0; i < 16; i++)
            w[i] = (uint32_t)p[i * 4] << 24 | (uint32_t)p[i * 4 + 1] << 16 | (uint32_t)p[i * 4 + 2] << 8 | p[i * 4 + 3];
        for (int i = 16; i < 80; i++)
            w[i] = Rol(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
        uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4];
        for (int i = 0; i < 80; i++) {
            uint32_t f, k;
            if (i < 20)
                f = (b & c) | (~b & d), k = 0x5A827999u;
            else if (i < 40)
                f = b ^ c ^ d, k = 0x6ED9EBA1u;
            else if (i < 60)
                f = (b & c) | (b & d) | (c & d), k = 0x8F1BBCDCu;
            else
                f = b ^ c ^ d, k = 0xCA62C1D6u;
            const uint32_t t = Rol(a, 5) + f + e + k + w[i];
            e = d, d = c, c = Rol(b, 30), b = a, a = t;
        }
        h[0] += a, h[1] += b, h[2] += c, h[3] += d, h[4] += e;
    }
    void Update(const uint8_t* p, size_t n) {
        bytes += n;
        while (n > 0) {
            const size_t take = std::min(n, sizeof block - used);
            std::memcpy(block + used, p, take);
            used += take, p += take, n -= take;
            if (used == sizeof block) {
                Compress(block);
                used = 0;
            }
        }
    }
    std::string Hex() {
        const uint64_t bits = bytes * 8;
        const uint8_t pad = 0x80, zero = 0;
        Update(&pad, 1);
        while (used != 56)
            Update(&zero, 1);
        uint8_t len[8];
        for (int i = 0; i < 8; i++)
            len[i] = (uint8_t)(bits >> (56 - 8 * i));
        Update(len, 8);
        char hex[41];
        for (int i = 0; i < 20; i++)
            std::snprintf(hex + i * 2, 3, "%02x", (unsigned)(h[i / 4] >> (24 - 8 * (i % 4))) & 0xFF);
        return hex;
    }
};

std::string Sha1Hex(const fs::path& path) {
    FILE* f = plat::Fopen(path, "rb");
    if (!f)
        return {};
    Sha1 s;
    std::vector<uint8_t> buf(1 << 20);
    size_t n;
    while ((n = std::fread(buf.data(), 1, buf.size(), f)) > 0)
        s.Update(buf.data(), n);
    std::fclose(f);
    return s.Hex();
}

// Old game/ (only replaced after the new copy verified): a symlink loses just the link.
void RemoveGameDir(const fs::path& dir) {
    std::error_code ec;
    if (fs::is_symlink(dir, ec))
        fs::remove(dir, ec);
    else
        fs::remove_all(dir, ec);
}

// ------------------------------------------------------------------ launcher window
constexpr float kW = 1120.f, kH = 640.f;  // logical layout size

// Left side layout: logo on top; character1 left, character2 centre (drawn last, in front),
// character3 right. Images are fitted into their box keeping their proportions.
const Rect kTitleBox{130.f, 14.f, 340.f, 230.f};
const Rect kCharBox[3] = {{3.f, 245.f, 255.f, 340.f}, {130.f, 175.f, 340.f, 460.f}, {300.f, 215.f, 300.f, 400.f}};
const char* const kCharStem[3] = {"character1", "character2", "character3"};

enum class Phase { Setup, Exporting, Verifying, Shaders, Done };
enum Target { kNone, kLangPrev, kLangNext, kBrowse, kPrepare, kCancel, kFullscreen, kClose };

struct Launcher {
    fs::path game_dir;
    ui::Canvas c;
    float scale = 1.f;
    bool fullscreen = false;
    float ox = 0.f, oy = 0.f;
    int view_w = (int)kW, view_h = (int)kH;  // device pixels
    float LX(float px) const { return (px - ox) / scale; }
    float LY(float py) const { return (py - oy) / scale; }
    int lang = 0;
    bool installed = false;
    bool running = true;
    bool shot = false;
    std::chrono::steady_clock::time_point t0 = std::chrono::steady_clock::now();
    std::chrono::steady_clock::time_point launch_at{};

    // Disc selection.
    fs::path image;
    fs::path preset_image;  // --disc
    bool disc_ok = false;
    std::string disc_status;
    int status_kind = 0;  // 0 hint, 1 ok, 2 error
    bool status_long = false;  // the no-chooser message: more lines

    // File dialog (asynchronous; its callback may come from another thread).
    std::mutex dlg_m;
    bool dialog_open = false, dialog_done = false, dialog_failed = false;
    fs::path dialog_result;

    // Worker.
    std::atomic<Phase> phase{Phase::Setup};
    std::atomic<uint32_t> done{0}, total{0};
    std::atomic<bool> cancel{false}, worker_done{false};
    std::mutex m;
    std::string current, failure;
    std::thread worker;
    bool closing = false;

    // Input.
    Target hover = kNone, pressed = kNone;
    Rect targets[kClose + 1];
    Rect tab_targets[kClose + 1];  // the tab above a button (empty when it has none)
    SDL_Cursor* arrow = nullptr;
    SDL_Cursor* hand = nullptr;

    // Artwork (empty: placeholder box; no background: the animated one).
    ui::Image bg, title, chars[3];

    const Strings& S() const { return kStrings[lang]; }
    float Time() const {
        return shot ? 0.f : std::chrono::duration<float>(std::chrono::steady_clock::now() - t0).count();
    }

    void LoadArt(const fs::path& dir) {
        // <stem>.png / .jpg / .jpeg in the folder, else Launcher.pak. SH_NO_CUSTOM=1: pak only.
        const bool no_folder = std::getenv("SH_NO_CUSTOM") != nullptr;
        auto load = [&](const char* stem, ui::Image& out) {
            std::error_code ec;
            for (const char* ext : {".png", ".jpg", ".jpeg"})
                if (!no_folder && fs::exists(dir / (std::string(stem) + ext), ec) &&
                    ui::LoadImageFile(dir / (std::string(stem) + ext), out))
                    return;
            std::vector<uint8_t> bytes;
            for (const char* ext : {".png", ".jpg", ".jpeg"})
                if (LauncherPakFile(std::string(stem) + ext, bytes) && ui::DecodeImage(bytes, out)) {
                    Log("launcher: %s desde Launcher.pak (%dx%d)", stem, out.w, out.h);
                    return;
                }
        };
        load("background", bg);
        load("title", title);
        for (int i = 0; i < 3; i++)
            load(kCharStem[i], chars[i]);
        LoadCardArt();
    }

    void SetDiscStatus() {
        status_long = false;
        if (image.empty()) {
            disc_ok = false;
            status_kind = 0;
            disc_status = S().no_disc;
            return;
        }
        std::string error;
        heroes::DiscInfo info;
        if (!heroes::ReadDiscInfo(image, &info, &error)) {
            disc_ok = false;
            status_kind = 2;
            disc_status = Fmt(S().disc_err, error);
        } else if (info.game_id != "G9SE8P") {
            disc_ok = false;
            status_kind = 2;
            // Sonic Heroes of another region (G9S?..): name the region; any other game: its title.
            const std::string& id = info.game_id;
            if (id.rfind("G9S", 0) == 0 && id.size() >= 4) {
                const char* region = id[3] == 'E' ? "USA" : id[3] == 'P' ? "PAL" : id[3] == 'J' ? "JPN" : "?";
                disc_status = Fmt(S().disc_wrong, std::string(region) + " · " + id);
            } else {
                disc_status = Fmt(S().disc_other, info.title + " · " + id);
            }
        } else {
            disc_ok = true;
            status_kind = 1;
            disc_status = S().disc_ok;
        }
    }

    void SetLanguage(int l) {
        const bool no_chooser = status_long;
        lang = (l + kLangCount) % kLangCount;
        SetDiscStatus();  // re-localize the status line
        if (no_chooser && image.empty())
            ShowNoChooser();
    }

    void ShowNoChooser() {
        status_kind = 2;
        status_long = true;
        disc_status = S().no_chooser;
    }

    static fs::path FallbackImage() {
        if (const char* env = std::getenv("SH_DISC"); env != nullptr && *env)
            return env;
        std::error_code ec;
        for (const auto& e : fs::directory_iterator(plat::ExeDir(), ec)) {
            std::string ext = e.path().extension().string();
            for (char& ch : ext)
                ch = (char)std::tolower((unsigned char)ch);
            if (e.is_regular_file(ec) && (ext == ".iso" || ext == ".gcm" || ext == ".rvz" || ext == ".ciso" ||
                                          ext == ".gcz" || ext == ".wia" || ext == ".tgc" || ext == ".nfs"))
                return e.path();
        }
        return {};
    }

    void Browse() {
#ifdef __ANDROID__
        image = FallbackImage();
        SetDiscStatus();
        return;
#endif
        if (dialog_open)
            return;
        static const SDL_DialogFileFilter kFilters[] = {
            {"GameCube (*.iso;*.rvz;*.ciso;*.gcm;*.gcz;*.wia)", "iso;rvz;ciso;gcm;gcz;wia;tgc;nfs"},
            {"*.*", "*"},
        };
        dialog_open = true;
        SDL_ShowOpenFileDialog(
            [](void* user, const char* const* files, int) {
                auto* self = static_cast<Launcher*>(user);
                std::lock_guard lk(self->dlg_m);
                if (files == nullptr)  // no dialog could be shown (files[0] == nullptr: cancelled)
                    self->dialog_failed = true;
                else if (files[0] != nullptr)
                    self->dialog_result = fs::path(files[0]);
                self->dialog_done = true;
            },
            this, c.Window(), kFilters, 2, nullptr, false);
    }

    void PollDialog() {
        std::lock_guard lk(dlg_m);
        if (!dialog_done)
            return;
        dialog_open = dialog_done = false;
        if (dialog_failed) {
            dialog_failed = false;
            Log("instalador: sin selector de archivos (%s)", SDL_GetError());
            // No dialog (no portal / zenity, e.g. WSL): SH_DISC or an image next to the executable.
            image = FallbackImage();
            if (image.empty())
                ShowNoChooser();
            else
                SetDiscStatus();
        } else if (!dialog_result.empty()) {
            image = dialog_result;
            dialog_result.clear();
            SetDiscStatus();
        }
    }

    void Prepare() {
        if (!disc_ok || phase != Phase::Setup)
            return;
        g_settings.language = lang;
        SettingsSave();
        cancel = false;
        done = 0;
        total = 0;
        phase = Phase::Exporting;
        if (worker.joinable())
            worker.join();
        worker_done = false;
        worker = std::thread([this] {
            Work();
            worker_done = true;
        });
    }

    void Fail(const std::string& why) {
        std::lock_guard lk(m);
        failure = why;
    }

    void Work() {
        fs::path staging = game_dir;
        staging += ".partial";
        std::error_code ec;
        fs::remove_all(staging, ec);
        std::string error;
        const bool ok = heroes::ExportDisc(image, staging, "G9SE8P",
                                           [&](uint32_t d, uint32_t t, const std::string& path) {
                                               done = d;
                                               total = t;
                                               {
                                                   std::lock_guard lk(m);
                                                   current = path;
                                               }
                                               return !cancel.load();
                                           },
                                           &error);
        if (!ok) {
            fs::remove_all(staging, ec);
            Fail(cancel ? std::string() : Fmt(kStrings[lang].export_fail, error));
            return;
        }
        phase = Phase::Verifying;
        total = (uint32_t)std::size(kExpected);
        done = 0;
        for (const ExpectedFile& e : kExpected) {
            if (cancel)
                break;
            {
                std::lock_guard lk(m);
                current = e.path;
            }
            if (Sha1Hex(staging / e.path) != e.sha1) {
                fs::remove_all(staging, ec);
                Fail(Fmt(kStrings[lang].verify_fail, e.path));
                return;
            }
            ++done;
        }
        if (cancel) {
            fs::remove_all(staging, ec);
            Fail({});
            return;
        }
        RemoveGameDir(game_dir);
        fs::rename(staging, game_dir, ec);
        if (ec) {
            Fail(Fmt(kStrings[lang].export_fail, ec.message()));
            return;
        }
        Log("installed game data from %s", image.string().c_str());
        phase = Phase::Shaders;
        PrecompileShaders();
        phase = Phase::Done;
    }

    // Builds the shader cache once in a child "SonicHeroes --precompile"; progress comes as
    // "done total" lines on its stdout. Cancel / close / 5 minutes end it.
    void PrecompileShaders() {
        const std::string exe = (plat::ResourceDir() / "SonicHeroes").string();
        if (!fs::exists(exe))
            return;
        int fds[2];
        if (pipe(fds) != 0)
            return;
        posix_spawn_file_actions_t fa;
        posix_spawn_file_actions_init(&fa);
        posix_spawn_file_actions_adddup2(&fa, fds[1], STDOUT_FILENO);
        posix_spawn_file_actions_addclose(&fa, fds[0]);
        char a0[] = "SonicHeroes", a1[] = "--precompile";
        char* argv[] = {a0, a1, nullptr};
        pid_t pid = 0;
        const bool started = posix_spawn(&pid, exe.c_str(), &fa, nullptr, argv, environ) == 0;
        posix_spawn_file_actions_destroy(&fa);
        close(fds[1]);
        if (!started) {
            close(fds[0]);
            return;
        }
        done = 0;
        total = 0;
        {
            std::lock_guard lk(m);
            current.clear();
        }
        const auto start = std::chrono::steady_clock::now();
        std::string pending;
        char buf[256];
        for (;;) {
            if (cancel || std::chrono::steady_clock::now() - start > std::chrono::minutes(5)) {
                kill(pid, SIGKILL);
                break;
            }
            pollfd p{fds[0], POLLIN, 0};
            if (poll(&p, 1, 100) <= 0)
                continue;
            const ssize_t got = read(fds[0], buf, sizeof buf);
            if (got <= 0)
                break;  // child gone
            pending.append(buf, (size_t)got);
            size_t nl;
            while ((nl = pending.find('\n')) != std::string::npos) {
                unsigned d = 0, t = 0;
                if (std::sscanf(pending.c_str(), "%u %u", &d, &t) == 2) {
                    total = t;
                    done = d;
                }
                pending.erase(0, nl + 1);
            }
        }
        close(fds[0]);
        int status = 0;
        waitpid(pid, &status, 0);
        Log("precompile: terminado (estado %d, %u/%u)", status, done.load(), total.load());
    }

    void OnWorkerDone() {
        if (worker.joinable())
            worker.join();
        worker_done = false;
        if (closing) {
            running = false;
            return;
        }
        if (phase == Phase::Done) {
            launch_at = std::chrono::steady_clock::now() + std::chrono::milliseconds(900);
            return;
        }
        std::string why;
        {
            std::lock_guard lk(m);
            why = failure;
            failure.clear();
        }
        phase = Phase::Setup;
        if (!why.empty()) {
            status_kind = 2;
            status_long = false;
            disc_status = why;
        }
    }

    bool Busy() const { return phase == Phase::Exporting || phase == Phase::Verifying || phase == Phase::Shaders; }

    void Close() {
        if (Busy()) {
            cancel = true;
            closing = true;  // window goes away once the worker has cleaned up
            return;
        }
        running = false;
    }

    void Activate(Target t) {
        if (dialog_open && t != kClose)
            return;  // the file dialog is modal on Windows
        switch (t) {
        case kLangPrev: if (phase == Phase::Setup) SetLanguage(lang - 1); break;
        case kLangNext: if (phase == Phase::Setup) SetLanguage(lang + 1); break;
        case kBrowse: if (phase == Phase::Setup) Browse(); break;
        case kPrepare: Prepare(); break;
        case kCancel:
            if (Busy())
                cancel = true;
            break;
        case kFullscreen: SetFullscreen(!fullscreen); break;
        case kClose: Close(); break;
        default: break;
        }
    }

    Target HitTest(float x, float y) const {
        for (int t = kLangPrev; t <= kClose; t++)
            if (targets[t].w > 0.f && (targets[t].Contains(x, y) || tab_targets[t].Contains(x, y)))
                return (Target)t;
        return kNone;
    }

    // ---- painting ----

    // Bare icon (no box): draw(rect, colour, width). Brighter with a soft glow on hover.
    template <class F>
    void IconButton(Target id, const Rect& r, bool enabled, float width, F draw) {
        targets[id] = enabled ? r : Rect();
        const bool hot = enabled && hover == id;
        const Rect b = hot && pressed == id ? r.Offset(0, 1.5f) : r;
        if (hot)
            draw(b, Rgba(140, 200, 255, 70), width + 5.f);
        draw(b, Rgba(255, 255, 255, !enabled ? 90 : hot ? 255 : 215), width);
    }

    // ---- Setup card (yellow, right). Same layout as installer.cpp (logical px relative to kCard).
    const Rect kCard{606.f, 61.f, 464.f, 519.f};
    ui::Image circle, folder_icon, band, words[kLangCount][4], nums[11], ghost;
    enum { kWordSetup, kWordLang, kWordDisc, kWordStart };

    void LoadCardArt() {
        auto pak = [](const std::string& name, ui::Image& out) {
            std::vector<uint8_t> bytes;
            if (LauncherPakFile(name, bytes))
                ui::DecodeImage(bytes, out);
        };
        pak("folder.png", folder_icon);
        pak("words/band.png", band);
        for (size_t i = 3; i < band.rgba.size(); i += 4)  // bands are drawn at 30 %
            band.rgba[i] = (uint8_t)(band.rgba[i] * 0.3f + 0.5f);
        const char* code[kLangCount] = {"en", "de", "fr", "es", "it"};
        const char* key[4] = {"setup", "lang", "disc", "start"};
        for (int l = 0; l < kLangCount; l++)
            for (int k = 0; k < 4; k++)
                pak(std::string("words/") + code[l] + "_" + key[k] + ".png", words[l][k]);
        for (int i = 0; i < 11; i++)
            pak(i < 10 ? "words/num_" + std::to_string(i) + ".png" : std::string("words/num_pct.png"), nums[i]);
        // The circle, cut to the part inside the card, with the card's bottom-right corner (radius 12)
        // masked: the canvas clips to rectangles only.
        ui::Image full;
        pak("circle.png", full);
        if (full) {
            const float k = full.w / 348.f;  // source px per logical px
            const int x0 = 0, y0 = 0, w = (int)std::lround((kCard.w - 215.f) * k), h = (int)std::lround((kCard.h - 282.f) * k);
            circle.w = std::min(w, full.w), circle.h = std::min(h, full.h);
            circle.rgba.assign((size_t)circle.w * circle.h * 4, 0);
            const float rad = 12.f * k, cx = circle.w - rad, cy = circle.h - rad;
            for (int y = 0; y < circle.h; y++)
                for (int x = 0; x < circle.w; x++) {
                    const uint8_t* s = &full.rgba[((size_t)(y + y0) * full.w + (x + x0)) * 4];
                    uint8_t* d = &circle.rgba[((size_t)y * circle.w + x) * 4];
                    std::memcpy(d, s, 4);
                    if (x + 0.5f > cx && y + 0.5f > cy) {  // corner: coverage of the rounded edge
                        const float dist = std::hypot(x + 0.5f - cx, y + 0.5f - cy);
                        d[3] = (uint8_t)(d[3] * std::clamp(rad - dist + 0.5f, 0.f, 1.f));
                    }
                }
        }
        // Progress ghost: the logo grey, brightened 1.4x, at 35 %.
        if (title) {
            ghost = title;
            ghost.tex = nullptr;
            for (size_t i = 0; i + 3 < ghost.rgba.size(); i += 4) {
                const float l = std::min(255.f, (ghost.rgba[i] * 0.299f + ghost.rgba[i + 1] * 0.587f + ghost.rgba[i + 2] * 0.114f) * 1.4f);
                ghost.rgba[i] = ghost.rgba[i + 1] = ghost.rgba[i + 2] = (uint8_t)l;
                ghost.rgba[i + 3] = (uint8_t)(ghost.rgba[i + 3] * 0.35f + 0.5f);
            }
        }
    }

    // Word PNGs are rendered at 2x: drawn at half size. (x, cy) = left (or centre) and vertical centre.
    void Word(ui::Image& img, float x, float cy, bool centred) {
        if (!img)
            return;
        const float w = img.w / 2.f, h = img.h / 2.f;
        c.DrawImage(img, {centred ? x - w / 2 : x, cy - h / 2, w, h});
    }

    // Outlined UI text, line starting at x, ink centred on cy.
    void TextAt(const std::string& s, float em, float x, float cy, ui::Color fill, float outline, ui::Color line) {
        const Rect ink = c.Ink(s, em);
        c.OutlinedAt(s, em, {x, cy - ink.h / 2 - ink.y}, fill, outline, line);
    }

    std::string Ellipsize(std::string s, float em, float width) {
        if (c.TextWidth(s, em) <= width)
            return s;
        while (!s.empty() && c.TextWidth(s + "…", em) > width) {
            s.pop_back();
            while (!s.empty() && ((uint8_t)s.back() & 0xC0) == 0x80)  // whole UTF-8 characters
                s.pop_back();
            if (!s.empty() && ((uint8_t)s.back() & 0xC0) == 0xC0)
                s.pop_back();
        }
        return s + "…";
    }

    // A file path that does not fit: "…" + its end, so the file name stays whole (the name alone is
    // cut at its end only when even it does not fit).
    std::string EllipsizePath(const std::string& s, float em, float width) {
        if (c.TextWidth(s, em) <= width)
            return s;
        const size_t name = s.find_last_of('/');
        size_t a = 0;
        while (a < s.size()) {
            a++;
            while (a < s.size() && ((uint8_t)s[a] & 0xC0) == 0x80)  // whole UTF-8 characters
                a++;
            if (name != std::string::npos && a > name)
                break;
            if (c.TextWidth("…" + s.substr(a), em) <= width)
                return "…" + s.substr(a);
        }
        return Ellipsize(name == std::string::npos ? s : s.substr(name + 1), em, width);
    }

    // s split into lines no wider than width: at each '\n', then between words.
    std::vector<std::string> WrapLines(const std::string& s, float em, float width) {
        std::vector<std::string> out;
        size_t a = 0;
        while (a <= s.size()) {
            const size_t b = std::min(s.find('\n', a), s.size());
            std::string line;
            size_t w = a;
            while (w < b) {
                size_t e = s.find(' ', w);
                e = e == std::string::npos || e > b ? b : e;
                const std::string word = s.substr(w, e - w);
                const std::string next = line.empty() ? word : line + " " + word;
                if (!line.empty() && c.TextWidth(next, em) > width) {
                    out.push_back(line);
                    line = word;
                } else {
                    line = next;
                }
                w = e + 1;
            }
            out.push_back(line);
            a = b + 1;
        }
        return out;
    }

    // Game-style bar button (see installer.cpp BarFrame). Returns the body rect.
    Rect BarFrame(const Rect& r, float tab_w, bool hot) {
        const ui::Color frame = hot ? Rgba(0, 24, 200) : Rgba(0, 9, 129);
        std::vector<Pt> tab;
        if (tab_w > 0.f) {
            const float x0 = r.x, x1 = r.x + tab_w, top = r.y - 12.f;
            tab = {{x0, r.y + 4.f}, {x0, top}, {x1 - 12.f, top}, {x1, top + 12.f}, {x1, r.y + 4.f}};
        }
        if (hot)
            for (float w : {10.f, 6.f, 3.f}) {
                c.Stroke(ui::Canvas::RectPts(r), true, Rgba(80, 200, 255, 40), w, true);
                if (!tab.empty())
                    c.Stroke(tab, false, Rgba(80, 200, 255, 40), w, true);
            }
        if (!tab.empty()) {
            c.FillPoly(tab, frame);
            c.FillRect(r, frame);
        } else {
            c.FillRound(r, 3.f, frame);
        }
        const Rect body{r.x + 4.f, r.y + 4.f, r.w - 8.f, r.h - 8.f};
        static const ui::Color normal[5] = {Rgba(4, 32, 215), Rgba(2, 16, 112), Rgba(0, 5, 15), Rgba(3, 26, 92), Rgba(7, 53, 189)};
        static const float npos[5] = {0.f, 0.3f, 0.5f, 0.72f, 1.f};
        static const ui::Color light[6] = {Rgba(42, 85, 255), Rgba(11, 47, 216), Rgba(0, 5, 16), Rgba(0, 18, 31), Rgba(18, 183, 234), Rgba(10, 127, 208)};
        static const float lpos[6] = {0.f, 0.28f, 0.48f, 0.6f, 0.8f, 1.f};
        const ui::Color* col = hot ? light : normal;
        const float* pos = hot ? lpos : npos;
        const int n = hot ? 6 : 5;
        for (int i = 0; i + 1 < n; i++) {  // multi-stop gradient: one two-colour band per stop pair
            const float y0 = body.y + body.h * pos[i], y1 = body.y + body.h * pos[i + 1];
            c.FillPolyGrad(ui::Canvas::RectPts({body.x, y0, body.w, y1 - y0 + (i + 2 < n ? 0.5f : 0.f)}), {body.x, y0},
                           {body.x, y1}, col[i], col[i + 1], false);
        }
        return body;
    }

    Rect BarButton(Target id, Rect r, float tab_w, bool enabled) {
        targets[id] = enabled ? r : Rect();
        tab_targets[id] = enabled && tab_w > 0.f ? Rect{r.x, r.y - 12.f, tab_w, 12.f} : Rect();
        const bool hot = enabled && hover == id;
        if (hot && pressed == id)
            r = r.Offset(0, 1.5f);
        return BarFrame(r, tab_w, hot);
    }

    void Flag(int l, const Rect& r) {
        auto band = [&](int i, int n, bool vertical, ui::Color col) {
            c.FillRect(vertical ? Rect{r.x + r.w * i / n, r.y, r.w / n, r.h} : Rect{r.x, r.y + r.h * i / n, r.w, r.h / n}, col);
        };
        switch (l) {
        case 0: {  // United Kingdom
            band(0, 1, false, Rgba(1, 33, 105));
            const float k = r.w / 60.f;
            c.PushClip(r);
            c.Line({r.x, r.y}, {r.R(), r.B()}, Rgba(255, 255, 255), 6.f * k);
            c.Line({r.R(), r.y}, {r.x, r.B()}, Rgba(255, 255, 255), 6.f * k);
            c.Line({r.x, r.y}, {r.R(), r.B()}, Rgba(200, 16, 46), 2.f * k);
            c.Line({r.R(), r.y}, {r.x, r.B()}, Rgba(200, 16, 46), 2.f * k);
            c.PopClip();
            const float cx = r.x + r.w / 2, cy = r.y + r.h / 2;
            c.FillRect({cx - 5.f * k, r.y, 10.f * k, r.h}, Rgba(255, 255, 255));
            c.FillRect({r.x, cy - 5.f * k, r.w, 10.f * k}, Rgba(255, 255, 255));
            c.FillRect({cx - 3.f * k, r.y, 6.f * k, r.h}, Rgba(200, 16, 46));
            c.FillRect({r.x, cy - 3.f * k, r.w, 6.f * k}, Rgba(200, 16, 46));
            break;
        }
        case 1: band(0, 3, false, Rgba(0, 0, 0)), band(1, 3, false, Rgba(221, 0, 0)), band(2, 3, false, Rgba(255, 206, 0)); break;
        case 2: band(0, 3, true, Rgba(0, 38, 84)), band(1, 3, true, Rgba(255, 255, 255)), band(2, 3, true, Rgba(206, 17, 38)); break;
        case 3:  // Spain: red, yellow (double height), red
            band(0, 1, false, Rgba(170, 21, 27));
            c.FillRect({r.x, r.y + r.h / 4, r.w, r.h / 2}, Rgba(241, 191, 0));
            break;
        default: band(0, 3, true, Rgba(0, 146, 70)), band(1, 3, true, Rgba(255, 255, 255)), band(2, 3, true, Rgba(206, 43, 55)); break;
        }
        c.Stroke(ui::Canvas::RectPts(r), true, Rgba(0, 0, 0, 140), 1.f);
    }

    void PaintCard(float t) {
        const float X = kCard.x, Y = kCard.y;
        const bool setup = phase == Phase::Setup;
        for (int i = 6; i >= 1; i--) {  // soft shadow (0 6 18 px, 35 %)
            const float k = i * 3.f;
            c.FillRound({X - k / 2, Y + 6.f - k / 2, kCard.w + k, kCard.h + k}, 12.f + k / 2, Rgba(0, 0, 0, 13));
        }
        c.FillRound(kCard, 12.f, Rgba(255, 205, 48));
        if (circle)
            c.DrawImage(circle, {X + 215.f, Y + 282.f, kCard.w - 215.f, kCard.h - 282.f});
        // "HEROES RECOMP" bands (30 %), inside the card: top runs right, bottom runs left. Clip inset
        // 2.5 px at the sides so nothing pokes past the rounded corners.
        if (band) {
            const float bw = band.w / 2.f, bh = band.h / 2.f, tw = bw + 28.f;
            const float shift = std::fmod(t * 40.f, tw);
            c.PushClip({X + 2.5f, Y, kCard.w - 5.f, kCard.h});
            for (int row = 0; row < 2; row++) {
                const float y = Y + (row == 0 ? 5.f : 451.f) + (60.f - bh) / 2;
                for (float x = X - tw + (row == 0 ? shift : tw - shift); x < X + kCard.w; x += tw)
                    c.DrawImage(band, {x, y, bw, bh});
            }
            c.PopClip();
        }
        Word(words[lang][kWordSetup], X + 232.f, Y + 81.f, true);
        c.FillRect({X + 122.f, Y + 112.f, 220.f, 5.f}, Rgba(254, 36, 35));
        const ui::Color soft = Rgba(0, 0, 0, 77);  // 1 px black outline at 30 %

        Word(words[lang][kWordLang], X + 32.f, Y + 190.f, false);
        {
            const Rect body = BarButton(kLangNext, {X + 262.f, Y + 170.f, 170.f, 40.f}, 74.5f, setup);
            const std::string name = kLangNames[lang];
            const float nw = c.TextWidth(name, 22.f), gw = 27.f + 9.f + nw;
            const float fx = body.x + (body.w - gw) / 2;
            Flag(lang, {fx, body.y + (body.h - 18.f) / 2, 27.f, 18.f});
            TextAt(name, 22.f, fx + 36.f, body.y + body.h / 2, Rgba(255, 255, 255), 2.f, soft);
        }

        Word(words[lang][kWordDisc], X + 32.f, Y + 270.f, false);
        {
            const std::string hint = S().no_disc;
            float em = 13.f;
            while (em > 9.f && c.TextWidth(hint, em) > 340.f)
                em -= 0.5f;
            TextAt(hint, em, X + 32.f, Y + 304.f, Rgba(255, 255, 255), 4.f, Rgba(0, 0, 0));
        }
        {
            const Rect body = BarFrame({X + 32.f, Y + 316.f, 336.f, 40.f}, 0.f, false);
            if (!image.empty())
                c.Outlined(EllipsizePath(image.string(), 14.f, body.w - 24.f), 14.f, body, Rgba(255, 255, 255), 2.f, soft);
            const Rect fb = BarButton(kBrowse, {X + 376.f, Y + 316.f, 56.f, 40.f}, 28.f, setup && !dialog_open);
            if (folder_icon)
                c.DrawImage(folder_icon, {fb.x + (fb.w - 28.f) / 2, fb.y + (fb.h - 20.f) / 2, 28.f, 20.f});
        }
        // While installing, the status line names the phase (the disc line it replaces is settled).
        std::string status = disc_status;
        int kind = status_kind;
        if (const Phase ph = phase; ph != Phase::Setup) {
            kind = 1;
            status = ph == Phase::Done ? std::string(S().done)
                                       : Fmt(S().step, ph == Phase::Exporting ? "1" : ph == Phase::Verifying ? "2" : "3") +
                                             (ph == Phase::Exporting ? S().exporting : ph == Phase::Verifying ? S().verifying : S().shaders);
        }
        if (kind == 2 && status_long) {  // long Linux help (no file chooser): plain wrapped text
            // No Begin button without a disc: the help may use the card down to its bottom.
            c.Text(status, 13.f, true, Rgba(255, 43, 43), {X + 32.f, Y + 366.f, 400.f, 120.f}, Align::Near,
                   Align::Near, false, true);
        } else if (kind != 0) {
            const bool err = kind == 2;
            const ui::Color fill = err ? Rgba(255, 43, 43) : Rgba(255, 255, 255);
            const ui::Color line = err ? Rgba(110, 0, 0, 77) : Rgba(0, 0, 0);  // ok: 2 px black, as the hint
            // Wrapped to the card; up to two lines above the Begin tab (Y+408): long reasons get a
            // smaller size first, and only then lose their end.
            float em = 14.f;
            std::vector<std::string> lines = WrapLines(status, em, 400.f);
            while (lines.size() > 2 && em > 10.f) {
                em -= 0.5f;
                lines = WrapLines(status, em, 400.f);
            }
            if (lines.size() > 2) {
                lines.resize(2);
                lines[1] = Ellipsize(lines[1] + " …", em, 400.f);
            }
            const float step = em * 18.f / 14.f;
            float y = Y + 366.f + em * 9.f / 14.f;
            for (const std::string& ln : lines) {
                if (err) {
                    TextAt(ln, em, X + 32.f, y + 2.f, Rgba(0, 0, 0, 153), 0.f, line);  // drop shadow
                    TextAt(ln, em, X + 32.f, y, fill, 2.f, line);
                } else {
                    TextAt(ln, em, X + 32.f, y, fill, 4.f, line);
                }
                y += step;
            }
        }

        if (setup) {
            if (disc_ok) {
                const Rect body = BarButton(kPrepare, {X + 132.f, Y + 420.f, 200.f, 44.f}, 88.f, true);
                Word(words[lang][kWordStart], body.x + body.w / 2, body.y + body.h / 2, true);
            }
            return;
        }
        // Progress: the logo, grey and see-through, fills with colour from the left; "N%" beside it.
        const uint32_t d = done, n = total;
        const int pct = phase == Phase::Done ? 100 : n ? (int)((float)d * 100.f / (float)n + 0.5f) : 0;
        if (title) {
            const Rect box{X + 52.f, Y + 384.f, 280.f, 120.f};
            const float s = std::min(box.w / title.w, box.h / title.h);
            const Rect r{box.x + (box.w - title.w * s) / 2, box.y + (box.h - title.h * s) / 2, title.w * s, title.h * s};
            c.DrawImage(ghost, r);
            c.PushClip({r.x, r.y, r.w * pct / 100.f, r.h});
            c.DrawImage(title, r);
            c.PopClip();
        }
        float x = X + 52.f + 286.f;
        for (char ch : std::to_string(pct) + "%") {
            ui::Image& img = nums[ch == '%' ? 10 : ch - '0'];
            if (!img)
                continue;
            Word(img, x, Y + 384.f + 60.f, false);
            x += img.w / 2.f - 2.f;
        }
    }

    // Image fitted into r keeping aspect, or a placeholder box naming the expected file.
    void Art(ui::Image& img, const Rect& r, const char* file) {
        if (img) {
            const float s = std::min(r.w / img.w, r.h / img.h);
            const float w = img.w * s, h = img.h * s;
            c.DrawImage(img, {r.x + (r.w - w) / 2, r.y + (r.h - h) / 2, w, h});
            return;
        }
        c.FillRound(r, 14.f, Rgba(255, 255, 255, 34));
        c.Line({r.x + 12, r.y + 12}, {r.R() - 12, r.B() - 12}, Rgba(255, 255, 255, 50), 2.f);
        c.Line({r.R() - 12, r.y + 12}, {r.x + 12, r.B() - 12}, Rgba(255, 255, 255, 50), 2.f);
        c.StrokeDashed(c.RoundPts(r, 14.f), Rgba(255, 255, 255, 170), 2.5f, 7.5f, 2.5f);
        c.FillRound({r.x + r.w / 2 - 82, r.y + r.h / 2 - 28, 164, 56}, 10.f, Rgba(10, 20, 60, 150));
        c.Text("PLACEHOLDER", 20.f, true, Rgba(255, 255, 255), {r.x, r.y + r.h / 2 - 26, r.w, 30}, Align::Center);
        c.Text(file, 13.f, false, Rgba(200, 215, 255), {r.x, r.y + r.h / 2 + 4, r.w, 22}, Align::Center);
    }

    // Default background: blue gradient, diagonal light bands (moving with t) and a glow behind the art.
    void DefaultBackground(const Rect& v, float t) {
        const float sx = v.w / kW, sy = v.h / kH;
        auto P = [&](float x, float y) { return Pt{v.x + x * sx, v.y + y * sy}; };
        c.FillPolyGrad(ui::Canvas::RectPts(v), P(0, 0), P(0, kH), Rgba(28, 92, 210), Rgba(8, 22, 84));
        const float shift = std::fmod(t * 22.f, 160.f);
        for (float x = -kH - 160.f + shift; x < kW + 160.f; x += 160.f)
            c.FillPoly({P(x, kH), P(x + 60.f, kH), P(x + 60.f + kH, 0.f), P(x + kH, 0.f)}, Rgba(255, 255, 255, 14));
        const Pt g0 = P(40.f, 150.f), g1 = P(560.f, 610.f);
        c.FillRadial({g0.x, g0.y, g1.x - g0.x, g1.y - g0.y}, Rgba(120, 190, 255, 90), Rgba(120, 190, 255, 0));
    }

    void Paint() {
        const float t = Time();
        for (Rect& r : targets)
            r = Rect();
        for (Rect& r : tab_targets)
            r = Rect();
        c.Begin();

        // Background over the visible logical area.
        const Rect view{-ox / scale, -oy / scale, view_w / scale, view_h / scale};
        if (bg) {
            const float s = std::max(view.w / bg.w, view.h / bg.h);  // cover
            const float bw = bg.w * s, bh = bg.h * s;
            Art(bg, {view.x + (view.w - bw) / 2, view.y + (view.h - bh) / 2, bw, bh}, "background.png");
        } else {
            DefaultBackground(view, t);
        }

        // Static logo; floating characters (left): vertical bob only; Sonic (character2) drawn last, on top.
        Art(title, kTitleBox, "title.png");
        const char* names[3] = {"character1.png", "character2.png", "character3.png"};
        for (int i : {0, 2, 1}) {
            const float dy = std::sin(t * 1.6f + i * 2.1f) * 8.f;
            Art(chars[i], kCharBox[i].Offset(0, dy), names[i]);
        }

        PaintCard(t);

        // Window chrome.
        IconButton(kFullscreen, {kW - 90.f, 10.f, 36.f, 36.f}, true, 2.5f, [this](const Rect& r, ui::Color col, float width) {
            // Four corners: pointing out (enter) or in (leave fullscreen).
            const float cx = r.x + r.w / 2, cy = r.y + r.h / 2, d = 8.f, a = 4.f;
            for (int sx : {-1, 1})
                for (int sy : {-1, 1}) {
                    const float px = cx + sx * d, py = cy + sy * d;
                    std::vector<Pt> pts = {{px - sx * a, py}, {px, py}, {px, py - sy * a}};
                    if (fullscreen) {
                        const float ix = cx + sx * (d - a), iy = cy + sy * (d - a);
                        pts = {{ix + sx * a, iy}, {ix, iy}, {ix, iy + sy * a}};
                    }
                    c.Stroke(pts, false, col, width, true);
                }
        });
        IconButton(kClose, {kW - 48.f, 10.f, 36.f, 36.f}, true, 2.5f, [this](const Rect& r, ui::Color col, float width) {
            const float cx = r.x + r.w / 2, cy = r.y + r.h / 2, d = 7.5f;
            c.Line({cx - d, cy - d}, {cx + d, cy + d}, col, width, true);
            c.Line({cx + d, cy - d}, {cx - d, cy + d}, col, width, true);
        });
        c.End();
    }

    // Convex polygon clipped to x >= at (keep_left false) or x <= at (keep_left true).
    static std::vector<Pt> Clip(const std::vector<Pt>& in, float at, bool keep_left) {
        std::vector<Pt> out;
        auto inside = [&](const Pt& p) { return keep_left ? p.x <= at : p.x >= at; };
        for (size_t i = 0; i < in.size(); i++) {
            const Pt& a = in[i];
            const Pt& b = in[(i + 1) % in.size()];
            if (inside(a))
                out.push_back(a);
            if (inside(a) != inside(b) && b.x != a.x) {
                const float t = (at - a.x) / (b.x - a.x);
                out.push_back({at, a.y + (b.y - a.y) * t});
            }
        }
        return out;
    }

    // Layout scale / offset from the window's pixel size.
    void Relayout() {
        int pw = 0, ph = 0;
        SDL_GetWindowSizeInPixels(c.Window(), &pw, &ph);
        if (pw <= 0 || ph <= 0)
            return;
        view_w = pw;
        view_h = ph;
        if (fullscreen) {
            scale = std::min(pw / kW, ph / kH);
            ox = std::round((pw - kW * scale) / 2);
            oy = std::round((ph - kH * scale) / 2);
        } else {
            scale = pw / kW;
            ox = oy = 0.f;
        }
        c.SetTransform(scale, ox, oy);
    }

    void SetFullscreen(bool on) {
        if (on == fullscreen)
            return;
        fullscreen = on;
        SDL_SetWindowFullscreen(c.Window(), on);
        SDL_SyncWindow(c.Window());
        hover = pressed = kNone;
        Relayout();
    }

    Target TargetAt(float wx, float wy) const {
        const float d = c.PixelDensity();
        return HitTest(LX(wx * d), LY(wy * d));
    }

    static SDL_HitTestResult HitTestCb(SDL_Window*, const SDL_Point* p, void* user) {
        auto* self = static_cast<Launcher*>(user);
        return !self->fullscreen && self->TargetAt((float)p->x, (float)p->y) == kNone ? SDL_HITTEST_DRAGGABLE
                                                                                     : SDL_HITTEST_NORMAL;
    }

    void OnEvent(const SDL_Event& e) {
        switch (e.type) {
        case SDL_EVENT_QUIT:
        case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
            Close();
            break;
        case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
        case SDL_EVENT_WINDOW_RESIZED:
            Relayout();
            break;
        case SDL_EVENT_MOUSE_MOTION: {
            const Target t = TargetAt(e.motion.x, e.motion.y);
            if (t != hover) {
                hover = t;
                SDL_SetCursor(t == kNone ? arrow : hand);
            }
            break;
        }
        case SDL_EVENT_WINDOW_MOUSE_LEAVE:
            hover = pressed = kNone;
            break;
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
            if (e.button.button == SDL_BUTTON_LEFT)
                pressed = hover = TargetAt(e.button.x, e.button.y);
            break;
        case SDL_EVENT_MOUSE_BUTTON_UP:
            if (e.button.button == SDL_BUTTON_LEFT) {
                const Target t = TargetAt(e.button.x, e.button.y);
                const Target p = pressed;
                pressed = kNone;
                if (t != kNone && t == p)
                    Activate(t);
            }
            break;
        case SDL_EVENT_KEY_DOWN:
            if (e.key.key == SDLK_ESCAPE)
                fullscreen ? SetFullscreen(false) : Close();
            else if (e.key.key == SDLK_F11)
                SetFullscreen(!fullscreen);
            else if (e.key.key == SDLK_RETURN || e.key.key == SDLK_KP_ENTER)
                disc_ok ? Prepare() : Activate(kBrowse);
            else if (e.key.key == SDLK_LEFT)
                Activate(kLangPrev);
            else if (e.key.key == SDLK_RIGHT)
                Activate(kLangNext);
            break;
        default:
            break;
        }
    }

    // Tests: SH_LAUNCHER_SHOT=out.png renders one frame offscreen (no display needed) and quits.
    // SH_LAUNCHER_LANG=n, SH_LAUNCHER_HOVER=n (Target),
    // SH_LAUNCHER_STATE=ok|wrong|error|nochooser|exporting|verifying|shaders|done (as installer.cpp).
    bool Shot() {
        const char* out = std::getenv("SH_LAUNCHER_SHOT");
        if (out == nullptr || !*out)
            return false;
        shot = true;
        c.shape_offset = 0.5f;
        c.SetTransform(1.f, 0.f, 0.f);
        if (const char* v = std::getenv("SH_LAUNCHER_LANG"))
            SetLanguage(std::atoi(v));
        if (const char* v = std::getenv("SH_LAUNCHER_HOVER"))
            hover = Target(std::atoi(v));
        const std::string st = std::getenv("SH_LAUNCHER_STATE") ? std::getenv("SH_LAUNCHER_STATE") : "";
        if (!st.empty() && st != "setup" && st != "nochooser") {
            image = "Sonic Heroes (USA).rvz";
            disc_ok = true;
            status_kind = 1;
            disc_status = S().disc_ok;
        }
        if (st == "nochooser") {
            ShowNoChooser();
        } else if (st == "wrong") {
            image = "Other Game.iso";
            disc_ok = false;
            status_kind = 2;
            disc_status = Fmt(S().disc_wrong, "PAL · G9SP8P");
        } else if (st == "error") {
            status_kind = 2;
            disc_status = Fmt(S().verify_fail, "sys/main.dol");
        } else if (st == "exporting") {
            phase = Phase::Exporting, done = 412, total = 1063, current = "files/stage03D.rel";
        } else if (st == "verifying") {
            phase = Phase::Verifying, done = 7, total = 19, current = "files/stage05D.rel";
        } else if (st == "shaders") {
            phase = Phase::Shaders, done = 120, total = 300;
        } else if (st == "done") {
            phase = Phase::Done;
        }
        if (const char* v = std::getenv("SH_LAUNCHER_IMAGE"))  // a long path, to see how it is cut
            image = v;
        Paint();
        if (!c.SavePng(out))
            Log("launcher: no se pudo guardar %s (%s)", out, SDL_GetError());
        return true;
    }

    std::vector<float> FontSizes() const {
        return {9.f, 9.5f, 10.f, 10.5f, 11.f, 11.5f, 12.f, 12.5f, 13.f, 13.5f, 14.f, 15.f, 16.f, 20.f, 22.f, 30.f};
    }

    bool Run() {
        lang = std::clamp(g_settings.language, 0, kLangCount - 1);
        if (!preset_image.empty())
            image = preset_image;
        SetDiscStatus();
        std::vector<uint8_t> ttf;
        LauncherPakFile("Nunito-SemiBold.ttf", ttf);
        if (std::getenv("SH_LAUNCHER_SHOT") != nullptr) {
            LoadArt(plat::ExeDir() / "launcher");
            if (!c.OpenOffscreen((int)kW, (int)kH))
                return false;
            c.SetFont(ttf, FontSizes());
            Shot();
            return false;
        }
        if (!c.OpenWindow("HeroesRecomp", (int)kW, (int)kH)) {
            Log("instalador: no se pudo abrir la ventana (%s)", SDL_GetError());
            plat::ErrorBox("HeroesRecomp", "Could not open the setup window.");
            return false;
        }
        // HiDPI X11 desktops (no pixel density): size the window by the display scale, like Windows DPI.
        const float cs = SDL_GetDisplayContentScale(SDL_GetDisplayForWindow(c.Window()));
        if (c.PixelDensity() < 1.05f && cs > 1.05f)
            SDL_SetWindowSize(c.Window(), (int)(kW * cs), (int)(kH * cs));
        SDL_SetWindowPosition(c.Window(), SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
        c.shape_offset = 0.5f;
        Relayout();
        c.SetFont(ttf, FontSizes());
        LoadArt(plat::ExeDir() / "launcher");
        SDL_SetWindowHitTest(c.Window(), HitTestCb, this);
        arrow = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_DEFAULT);
        hand = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_POINTER);
        Paint();
        SDL_ShowWindow(c.Window());
        SDL_RaiseWindow(c.Window());
        if (!preset_image.empty())
            Prepare();  // no-op unless it's the right disc
        while (running) {
            SDL_Event e;
            if (SDL_WaitEventTimeout(&e, 16)) {
                OnEvent(e);
                while (running && SDL_PollEvent(&e))
                    OnEvent(e);
            }
            PollDialog();
            if (worker_done)
                OnWorkerDone();
            if (launch_at != std::chrono::steady_clock::time_point{} && std::chrono::steady_clock::now() >= launch_at) {
                installed = true;
                running = false;
            }
            if (running)
                Paint();
        }
        if (worker.joinable())
            worker.join();
        SDL_SetCursor(SDL_GetDefaultCursor());
        if (arrow != nullptr)
            SDL_DestroyCursor(arrow);
        if (hand != nullptr)
            SDL_DestroyCursor(hand);
        return installed;
    }
};

}  // namespace

// Menu entry + icon (#85 Linux): file managers (Dolphin), the menu and the panel show the recomp's
// logo without Gear Lever / AppImageLauncher. Writes sonicheroes.png to the hicolor icon theme,
// sonicheroes.desktop to the applications dir and "Sonic Heroes.desktop" next to the game, only when
// missing or different (the AppImage or folder moved). StartupWMClass matches the window's app id.
namespace {
std::string DesktopQuote(const std::string& s) {
    std::string o = "\"";
    for (char c : s) {
        if (c == '"' || c == '`' || c == '$' || c == '\\')
            o += '\\';
        o += c;
    }
    return o + "\"";
}

bool WriteIfDifferent(const fs::path& p, const std::string& text, bool exec) {
    std::error_code ec;
    if (std::FILE* f = std::fopen(p.c_str(), "rb")) {
        std::string old;
        char buf[4096];
        for (size_t n; (n = std::fread(buf, 1, sizeof buf, f)) > 0;)
            old.append(buf, n);
        std::fclose(f);
        if (old == text)
            return false;
    }
    fs::create_directories(p.parent_path(), ec);
    std::FILE* f = std::fopen(p.c_str(), "wb");
    if (f == nullptr)
        return false;
    std::fwrite(text.data(), 1, text.size(), f);
    std::fclose(f);
    if (exec)
        fs::permissions(p, fs::perms::owner_exec | fs::perms::group_exec | fs::perms::others_exec,
                        fs::perm_options::add, ec);
    return true;
}
}  // namespace

void EnsureLinuxShortcuts() {
    // RecompLauncher has its own library entry, and writes nothing outside the game's folder.
    if (plat::HasEnv("SH_NO_SHORTCUTS") || plat::FromRecompLauncher())
        return;
    const char* home = std::getenv("HOME");
    if (home == nullptr || *home == '\0')
        return;
    const char* xdg = std::getenv("XDG_DATA_HOME");
    const fs::path data = (xdg != nullptr && *xdg == '/') ? fs::path(xdg) : fs::path(home) / ".local" / "share";
    std::error_code ec;
    fs::path exe;
    if (const char* a = std::getenv("APPIMAGE"); a != nullptr && *a != '\0')
        exe = a;
    else
        exe = fs::read_symlink("/proc/self/exe", ec);
    if (exe.empty())
        return;
    const fs::path icon = data / "icons" / "hicolor" / "256x256" / "apps" / "sonicheroes.png";
    std::vector<uint8_t> png;
    if (PakFile("icon.png", png) && !png.empty())
        WriteIfDifferent(icon, std::string(png.begin(), png.end()), false);
    const std::string entry = "[Desktop Entry]\n"
                              "Type=Application\n"
                              "Name=HeroesRecomp\n"
                              "Comment=Sonic Heroes recomp (PC nativo)\n"
                              "Exec=" + DesktopQuote(exe.string()) + "\n"
                              "Path=" + plat::ExeDir().string() + "\n"
                              "Icon=" + icon.string() + "\n"
                              "StartupWMClass=sonicheroes\n"
                              "Categories=Game;\n"
                              "Terminal=false\n";
    bool changed = WriteIfDifferent(data / "applications" / "sonicheroes.desktop", entry, true);
    // The file keeps its name: players' links to it (desktop, Steam) go on working. What shows is Name=.
    changed |= WriteIfDifferent(plat::ExeDir() / "Sonic Heroes.desktop", entry, true);
    if (changed)
        Log("accesos directos: %s y %s", (data / "applications" / "sonicheroes.desktop").c_str(),
            (plat::ExeDir() / "Sonic Heroes.desktop").c_str());
}

bool RunInstaller(const fs::path& game_dir, const fs::path& disc) {
    Launcher launcher;
    launcher.game_dir = game_dir;
    launcher.preset_image = disc;
    return launcher.Run();
}

}  // namespace sh
