// Linux installer (v1, minimal): the player's own Sonic Heroes USA (G9SE8P) disc image -> game/.
// Picks the image (SH_DISC=<path>, an image next to the executable, or a file dialog), exports it
// with nod, checks the executable modules against the SHA-1 list the code was recompiled from and
// builds the shader cache once (--precompile). Progress goes to the terminal; errors to a message box.
#include "runtime.h"
#include "platform.h"

#include "disc_export.hpp"

#include <SDL3/SDL.h>

#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

extern char** environ;

namespace sh {
namespace {
namespace fs = std::filesystem;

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

bool Spanish() { return g_settings.language == 3; }
const char* Tr(const char* en, const char* es) { return Spanish() ? es : en; }

void ErrorBox(const std::string& msg) {
    Log("instalador: %s", msg.c_str());
    plat::ErrorBox("Sonic Heroes", msg.c_str());
}

bool IsDiscImage(const fs::path& p) {
    std::string ext = p.extension().string();
    for (char& c : ext)
        c = (char)std::tolower((unsigned char)c);
    return ext == ".iso" || ext == ".gcm" || ext == ".rvz" || ext == ".ciso" || ext == ".gcz" || ext == ".wia" ||
           ext == ".tgc" || ext == ".nfs";
}

// File dialog (xdg portal / zenity through SDL). Empty path: cancelled.
fs::path PickImage() {
    if (!SDL_InitSubSystem(SDL_INIT_VIDEO))
        return {};
    struct State {
        std::atomic<bool> done{false};
        fs::path result;
    } st;
    static const SDL_DialogFileFilter kFilters[] = {
        {"GameCube disc image", "iso;gcm;rvz;ciso;gcz;wia;tgc;nfs"},
        {"All files", "*"},
    };
    SDL_ShowOpenFileDialog(
        [](void* user, const char* const* files, int) {
            auto* s = static_cast<State*>(user);
            if (files != nullptr && files[0] != nullptr)
                s->result = fs::path(files[0]);
            s->done = true;
        },
        &st, nullptr, kFilters, 2, nullptr, false);
    while (!st.done) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
        }
        SDL_Delay(20);
    }
    SDL_QuitSubSystem(SDL_INIT_VIDEO);
    return st.result;
}

// Builds the shader cache once, in a child process ("SonicHeroes --precompile"), and waits for it.
void PrecompileShaders() {
    const std::string exe = (plat::ExeDir() / "SonicHeroes").string();
    if (!fs::exists(exe))
        return;
    std::fprintf(stderr, "%s\n", Tr("Building shaders (first run only)...", "Compilando shaders (solo la primera vez)..."));
    char a0[] = "SonicHeroes", a1[] = "--precompile";
    char* argv[] = {a0, a1, nullptr};
    pid_t pid = 0;
    if (posix_spawn(&pid, exe.c_str(), nullptr, nullptr, argv, environ) == 0) {
        int status = 0;
        waitpid(pid, &status, 0);
        Log("precompile: terminado (estado %d)", status);
    }
}

}  // namespace

bool RunInstaller(const fs::path& game_dir) {
    fs::path image;
    if (const char* env = std::getenv("SH_DISC"); env && *env)
        image = env;
    if (image.empty()) {
        std::error_code ec;
        for (const auto& e : fs::directory_iterator(plat::ExeDir(), ec))
            if (e.is_regular_file(ec) && IsDiscImage(e.path())) {
                image = e.path();
                break;
            }
    }
    if (image.empty()) {
        plat::ErrorBox("Sonic Heroes",
                       Tr("Choose your Sonic Heroes (USA, G9SE8P) disc image. The game data is copied to the "
                          "game folder next to the executable.",
                          "Elige tu imagen de disco de Sonic Heroes (USA, G9SE8P). Los datos se copian a la "
                          "carpeta game junto al ejecutable."));
        image = PickImage();
        if (image.empty())
            return false;
    }

    heroes::DiscInfo info;
    std::string error;
    if (!heroes::ReadDiscInfo(image, &info, &error)) {
        ErrorBox(std::string(Tr("Can't read the disc image: ", "No se puede leer la imagen: ")) + error);
        return false;
    }
    if (info.game_id != "G9SE8P") {
        ErrorBox(std::string(Tr("This image is ", "Esta imagen es ")) + info.game_id +
                 Tr(". Sonic Heroes USA (G9SE8P) is required.", ". Se necesita Sonic Heroes USA (G9SE8P)."));
        return false;
    }

    fs::path staging = game_dir;
    staging += ".partial";
    std::error_code ec;
    fs::remove_all(staging, ec);
    std::fprintf(stderr, "%s %s\n", Tr("Exporting", "Exportando"), image.string().c_str());
    uint32_t last_pct = 101;
    const bool ok = heroes::ExportDisc(image, staging, "G9SE8P",
                                       [&](uint32_t done, uint32_t total, const std::string&) {
                                           const uint32_t pct = total ? done * 100 / total : 0;
                                           if (pct != last_pct) {
                                               std::fprintf(stderr, "\r%3u %%", pct);
                                               last_pct = pct;
                                           }
                                           return true;
                                       },
                                       &error);
    std::fprintf(stderr, "\n");
    if (!ok) {
        fs::remove_all(staging, ec);
        ErrorBox(std::string(Tr("Export failed: ", "Fallo al exportar: ")) + error);
        return false;
    }
    for (const ExpectedFile& e : kExpected) {
        if (Sha1Hex(staging / e.path) != e.sha1) {
            fs::remove_all(staging, ec);
            ErrorBox(std::string(Tr("This disc doesn't match the retail game: ", "El disco no coincide con el original: ")) +
                     e.path);
            return false;
        }
    }
    // Old game/ (only replaced after the new copy verified): a symlink loses just the link.
    if (fs::is_symlink(game_dir, ec))
        fs::remove(game_dir, ec);
    else
        fs::remove_all(game_dir, ec);
    fs::rename(staging, game_dir, ec);
    if (ec) {
        ErrorBox(std::string(Tr("Export failed: ", "Fallo al exportar: ")) + ec.message());
        return false;
    }
    Log("installed game data from %s", image.string().c_str());
    PrecompileShaders();
    return true;
}

}  // namespace sh
