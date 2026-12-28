// Other > JP Disc settings: the Japanese release's mouths, title logo and short voices, all of them on this disc. A mod
// with Japanese voices (pc_mods.cpp) brings the mouths and the short voices too, and the logo if it changes the title.
// Notas: docs/notas_codigo.md#jp_version
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

#include "bytes.h"
#include "disc_assets.h"
#include "ppc_recomp_shared.h"
#include "runtime.h"

namespace sh {
namespace {
constexpr uint32_t kSoundLibrary = 0x80432D60u - 0x5DF4u;  // pointer to the library's state
constexpr uint32_t kSlots = 0x52F8u;    // per bank: {ARAM address, room}
constexpr uint32_t kTables = 0x5378u;   // per bank: {tables, size}
constexpr uint32_t kVoiceBank = 3u;
constexpr uint32_t kFirstSample = 0x20u;  // in the tables: its length and its coefficients
constexpr uint32_t kModeSwitch = 0x8042C180u, kVoiceLanguage = 0x14u;  // the game's own: 0 Japanese, 1 English
constexpr const char* kSong = "SNG_TBSFA4E.adx";  // Team Chaotix's Team Blast, in English

bool g_mod_voices = false;     // a mod's voices are Japanese
bool g_mod_logo = false;       // and so is its title logo
bool g_song_japanese = false;  // the Team Blast song playing or last played

struct Bank {
    const uint8_t* samples = nullptr;
    uint32_t samples_size = 0;
    const uint8_t* tables = nullptr;
    uint32_t tables_size = 0;
};

// .mlt with a single bank: "gcaxMPB " at 0x40, then its samples and its tables, each {name, size, data}.
bool ParseBank(const std::vector<uint8_t>& file, Bank* bank) {
    constexpr size_t kHeader = 0x10, kSamples = 0x50;
    if (file.size() < kSamples + kHeader || std::memcmp(&file[kSamples], "gcaxMPBW", 8) != 0)
        return false;
    bank->samples_size = Be32(&file[kSamples + 12]);
    const size_t tables = kSamples + kHeader + size_t(bank->samples_size);
    if (tables + kHeader > file.size() || std::memcmp(&file[tables], "gcaxMPBP", 8) != 0)
        return false;
    bank->tables_size = Be32(&file[tables + 12]);
    if (tables + kHeader + bank->tables_size > file.size() || bank->tables_size < kFirstSample + 0x50u)
        return false;
    bank->samples = &file[kSamples + kHeader];
    bank->tables = &file[tables + kHeader];
    return true;
}

bool PutVoices(bool japanese, uint32_t aram, uint32_t room, uint32_t tables, uint32_t tables_size) {
    const char* const name = japanese ? "SE_VOICE_J.mlt" : "SE_VOICE_E.mlt";
    const std::vector<uint8_t> file = disc::ReadAll(DvdHostPath(name));
    Bank bank;
    if (!ParseBank(file, &bank)) {
        Log("voces: %s no esta o no es un banco de sonido", name);
        return false;
    }
    uint8_t* const to = AramPtr(aram, bank.samples_size);
    if (!to || bank.samples_size > room || bank.tables_size > tables_size || !IsGuestRam(tables, tables_size)) {
        Log("voces: %s no cabe (%u de %u, tablas %u de %u)", name, bank.samples_size, room, bank.tables_size, tables_size);
        return false;
    }
    std::memcpy(to, bank.samples, bank.samples_size);
    std::memcpy(g_base + tables, bank.tables, bank.tables_size);
    Log("voces: %s (%u KB)", name, bank.samples_size >> 10);
    return true;
}

// The Japanese file for the one the game asks for ("" = that one).
std::string JapanesePath(std::string_view path) {
    const auto ends = [&](std::string_view s) { return path.size() >= s.size() && path.substr(path.size() - s.size()) == s; };
    constexpr std::string_view kScript = "_e.scr", kTitle = "_us.one";
    if (ends(kScript) && path.find("event") != path.npos && (g_settings.jp_mouths || g_mod_voices))
        return std::string(path.substr(0, path.size() - kScript.size())) + ".scr";
    if (ends(kTitle) && path.find("adv_title") != path.npos && (g_settings.jp_logo || g_mod_logo))  // each language has its own
        return std::string(path.substr(0, path.size() - kTitle.size())) + ".one";
    return {};
}
}  // namespace

void SetJapaneseMod(bool voices, bool logo) {
    g_mod_voices = voices;
    g_mod_logo = logo;
}

void SyncJapaneseVoices() {
    static bool s_japanese = false;    // the bank now in place; the game loads the English one at boot
    static uint8_t s_mark[0x50] = {};  // first sample of the bank put here
    static int s_failed = -1;          // language that could not be loaded: not tried again until the option changes
    const bool want = g_settings.jp_voices || g_mod_voices;
    if (!want && !s_japanese)
        s_failed = -1;
    if ((!want && !s_japanese) || s_failed == int(want))
        return;
    s_failed = -1;
    const uint32_t lib = Read32(kSoundLibrary);
    if (!IsGuestRam(lib, 0x10000u))
        return;
    const uint32_t aram = Read32(lib + kSlots + kVoiceBank * 8u), room = Read32(lib + kSlots + kVoiceBank * 8u + 4u);
    const uint32_t tables = Read32(lib + kTables + kVoiceBank * 8u), size = Read32(lib + kTables + kVoiceBank * 8u + 4u);
    if (!IsGuestRam(tables, kFirstSample + sizeof s_mark))
        return;  // not loaded yet
    const uint8_t* const sample = g_base + tables + kFirstSample;
    if (s_japanese && std::memcmp(sample, s_mark, sizeof s_mark) != 0)
        s_japanese = false;  // the game loaded its own again
    if (want == s_japanese || AxPlaying(aram, room))
        return;  // a voice still sounding reads the old samples: next frame
    if (!PutVoices(want, aram, room, tables, size)) {
        s_failed = int(want);
        return;
    }
    s_japanese = want;
    std::memcpy(s_mark, sample, sizeof s_mark);
}

}  // namespace sh

// The game's voice language is Japanese while fn runs.
template <class Fn>
static void InJapanese(PPCContext& ctx, uint8_t* base, Fn fn) {
    const uint32_t mode = sh::Read32(sh::kModeSwitch);
    if (!sh::IsGuestRam(mode, 0x40u))
        return fn(ctx, base);
    const uint8_t own = ppc_ld8(base, mode + sh::kVoiceLanguage);
    ppc_st8(base, mode + sh::kVoiceLanguage, 0);
    fn(ctx, base);
    ppc_st8(base, mode + sh::kVoiceLanguage, own);
}

// fn_80098730: starts a Team Blast, with the team's song.
PPC_EXTERN_FUNC(sub_80098730_orig);
void wrap_fn_80098730(PPCContext& ctx, uint8_t* base) {
    const bool wanted = sh::g_mod_voices || sh::g_settings.jp_voices, mod_song = wanted && sh::DvdFromMod(sh::kSong);
    sh::g_song_japanese = sh::g_mod_voices || (wanted && !mod_song);
    if (sh::g_song_japanese && !mod_song)
        return InJapanese(ctx, base, sub_80098730_orig);
    sub_80098730_orig(ctx, base);
}

// fn_80093290: the Team Blast each frame. Team Chaotix's ends with its song, longer in Japanese.
PPC_EXTERN_FUNC(sub_80093290_orig);
void wrap_fn_80093290(PPCContext& ctx, uint8_t* base) {
    if (sh::g_song_japanese)
        return InJapanese(ctx, base, sub_80093290_orig);
    sub_80093290_orig(ctx, base);
}

// DVDConvertPathToEntrynum(path) -> the file's number (-1: none). A mod's file wins over the Japanese one, looked up by its
// number: the seven title folders use the same names. The Japanese path is shorter: written over the game's for the call.
PPC_EXTERN_FUNC(sub_801D8644_orig);
void wrap_DVDConvertPathToEntrynum(PPCContext& ctx, uint8_t* base) {
    constexpr uint32_t kMax = 128u;
    const uint32_t at = ctx.r[3];
    if (!sh::IsGuestRam(at, kMax))
        return sub_801D8644_orig(ctx, base);
    char* const path = reinterpret_cast<char*>(base + at);
    const size_t size = strnlen(path, kMax);
    const std::string own(path, size), japanese = size < kMax ? sh::JapanesePath(own) : std::string();
    sub_801D8644_orig(ctx, base);
    const uint64_t entry = ctx.r[3];
    if (japanese.empty() || japanese.size() > size || sh::DvdEntryFromMod(uint32_t(entry)))
        return;
    std::memcpy(path, japanese.c_str(), japanese.size() + 1);
    ctx.r[3] = at;
    sub_801D8644_orig(ctx, base);
    std::memcpy(path, own.c_str(), size + 1);
    if (int32_t(uint32_t(ctx.r[3])) < 0)
        ctx.r[3] = entry;
}
