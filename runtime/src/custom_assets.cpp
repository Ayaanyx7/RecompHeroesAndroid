// custom\ folder next to the executable: our own art (PC Settings title and icon, button icons) as
// editable PNG files. A file that exists is used as is (any size: it is drawn over the same area).
// Else the recomp's default art in SonicHeroes.pak (next to the exe, shipped with it: only our own
// drawings, no game data) is used; else it is generated at run time and written to custom\, ready
// to edit. Delete a file to get the default back. The PC Settings title is cut from the player's
// own disc.
#include "runtime.h"

#include <windows.h>
#include <objidl.h>
#include <gdiplus.h>

#include <cstring>
#include <fstream>
#include <iterator>
#include <map>
#include <mutex>
#pragma comment(lib, "ole32.lib")  // CreateStreamOnHGlobal

namespace sh {
namespace {

std::filesystem::path CustomDir() {
    static const std::filesystem::path dir = [] {
        wchar_t buf[MAX_PATH];
        GetModuleFileNameW(nullptr, buf, MAX_PATH);
        return std::filesystem::path(buf).parent_path() / "custom";
    }();
    return dir;
}

// SH_NO_CUSTOM=1 (automated tests): ignore custom\ (read the pak / generate, write nothing there).
bool IgnoreCustom() {
    static const bool ignore = GetEnvironmentVariableA("SH_NO_CUSTOM", nullptr, 0) != 0;
    return ignore;
}

void EnsureGdiplus() {
    static std::once_flag once;
    std::call_once(once, [] {
        ULONG_PTR token = 0;
        Gdiplus::GdiplusStartupInput in;
        Gdiplus::GdiplusStartup(&token, &in, nullptr);
    });
}

// SonicHeroes.pak: "SHPK", u32 version (1), u32 count, then per file: u16 name length, name (UTF-8,
// '/' separators), u32 size, the file's bytes XOR-ed with a xorshift32 keystream seeded from the name.
// The files are PNG / JPEG (already compressed). Built by tools/make_pak.py (SonicHeroes.pak from
// assets/pak/, Launcher.pak from assets/launcher/).
using PakFiles = std::map<std::string, std::vector<uint8_t>>;
PakFiles ReadPak(const char* file) {
        PakFiles files;
        std::ifstream in(CustomDir().parent_path() / file, std::ios::binary);
        if (!in)
            return files;
        std::vector<uint8_t> all((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        auto u32 = [&](size_t o) { return uint32_t(all[o]) | all[o + 1] << 8 | all[o + 2] << 16 | uint32_t(all[o + 3]) << 24; };
        if (all.size() < 12 || std::memcmp(all.data(), "SHPK", 4) != 0 || u32(4) != 1) {
            Log("%s: formato no valido", file);
            return files;
        }
        const uint32_t count = u32(8);
        size_t o = 12;
        for (uint32_t i = 0; i < count; i++) {
            if (o + 2 > all.size())
                break;
            const size_t nlen = all[o] | all[o + 1] << 8;
            o += 2;
            if (o + nlen + 4 > all.size())
                break;
            std::string name((const char*)&all[o], nlen);
            o += nlen;
            const size_t size = u32(o);
            o += 4;
            if (o + size > all.size())
                break;
            uint32_t x = 2166136261u;
            for (unsigned char c : name)
                x = (x ^ c) * 16777619u;
            x |= 1u;
            std::vector<uint8_t> data(all.begin() + o, all.begin() + o + size);
            for (uint8_t& b : data) {
                x ^= x << 13, x ^= x >> 17, x ^= x << 5;
                b ^= uint8_t(x);
            }
            o += size;
            files.emplace(std::move(name), std::move(data));
        }
        Log("%s: %zu archivos", file, files.size());
        return files;
}

const PakFiles& Pak() {
    static const PakFiles pak = ReadPak("SonicHeroes.pak");
    return pak;
}

// PNG bytes in memory -> RGBA8.
bool DecodePng(const std::vector<uint8_t>& png, std::vector<uint8_t>& rgba, uint32_t& w, uint32_t& h) {
    HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE, png.size());
    if (mem == nullptr)
        return false;
    std::memcpy(GlobalLock(mem), png.data(), png.size());
    GlobalUnlock(mem);
    IStream* stream = nullptr;
    if (CreateStreamOnHGlobal(mem, TRUE, &stream) != S_OK) {
        GlobalFree(mem);
        return false;
    }
    EnsureGdiplus();
    bool ok = false;
    {
        Gdiplus::Bitmap bmp(stream);
        w = bmp.GetWidth(), h = bmp.GetHeight();
        Gdiplus::BitmapData bd;
        Gdiplus::Rect all(0, 0, (INT)w, (INT)h);
        if (bmp.GetLastStatus() == Gdiplus::Ok && w != 0 && h != 0 &&
            bmp.LockBits(&all, Gdiplus::ImageLockModeRead, PixelFormat32bppARGB, &bd) == Gdiplus::Ok) {
            rgba.assign(size_t(w) * h * 4, 0);
            for (uint32_t y = 0; y < h; y++) {
                const auto* row = (const uint8_t*)bd.Scan0 + y * bd.Stride;
                for (uint32_t x = 0; x < w; x++) {
                    uint8_t* d = &rgba[(size_t(y) * w + x) * 4];
                    d[0] = row[x * 4 + 2], d[1] = row[x * 4 + 1], d[2] = row[x * 4 + 0], d[3] = row[x * 4 + 3];
                }
            }
            bmp.UnlockBits(&bd);
            ok = true;
        }
    }
    stream->Release();
    return ok;
}

}  // namespace

bool CustomLoad(const std::string& name, std::vector<uint8_t>& rgba, uint32_t& w, uint32_t& h) {
    const auto path = CustomDir() / name;
    std::error_code ec;
    if (IgnoreCustom() || !std::filesystem::is_regular_file(path, ec)) {
        const auto& pak = Pak();
        const auto it = pak.find(name);
        return it != pak.end() && DecodePng(it->second, rgba, w, h);
    }
    EnsureGdiplus();
    Gdiplus::Bitmap bmp(path.c_str());
    if (bmp.GetLastStatus() != Gdiplus::Ok || bmp.GetWidth() == 0 || bmp.GetHeight() == 0)
        return false;
    w = bmp.GetWidth();
    h = bmp.GetHeight();
    Gdiplus::BitmapData bd;
    Gdiplus::Rect all(0, 0, (INT)w, (INT)h);
    if (bmp.LockBits(&all, Gdiplus::ImageLockModeRead, PixelFormat32bppARGB, &bd) != Gdiplus::Ok)
        return false;
    rgba.assign(size_t(w) * h * 4, 0);
    for (uint32_t y = 0; y < h; y++) {
        const uint8_t* row = (const uint8_t*)bd.Scan0 + y * bd.Stride;
        for (uint32_t x = 0; x < w; x++) {
            uint8_t* d = &rgba[(size_t(y) * w + x) * 4];
            d[0] = row[x * 4 + 2];
            d[1] = row[x * 4 + 1];
            d[2] = row[x * 4 + 0];
            d[3] = row[x * 4 + 3];
        }
    }
    bmp.UnlockBits(&bd);
    return true;
}

void CustomSave(const std::string& name, const std::vector<uint8_t>& rgba, uint32_t w, uint32_t h) {
    if (w == 0 || h == 0 || rgba.size() < size_t(w) * h * 4 || IgnoreCustom())
        return;
    const auto path = CustomDir() / name;
    std::error_code ec;
    std::filesystem::create_directories(path.parent_path(), ec);
    if (std::filesystem::exists(path, ec))
        return;  // never overwrite the player's edits
    EnsureGdiplus();
    Gdiplus::Bitmap bmp((INT)w, (INT)h, PixelFormat32bppARGB);
    Gdiplus::BitmapData bd;
    Gdiplus::Rect all(0, 0, (INT)w, (INT)h);
    if (bmp.LockBits(&all, Gdiplus::ImageLockModeWrite, PixelFormat32bppARGB, &bd) != Gdiplus::Ok)
        return;
    for (uint32_t y = 0; y < h; y++) {
        uint8_t* row = (uint8_t*)bd.Scan0 + y * bd.Stride;
        for (uint32_t x = 0; x < w; x++) {
            const uint8_t* s = &rgba[(size_t(y) * w + x) * 4];
            row[x * 4 + 0] = s[2];
            row[x * 4 + 1] = s[1];
            row[x * 4 + 2] = s[0];
            row[x * 4 + 3] = s[3];
        }
    }
    bmp.UnlockBits(&bd);
    static const CLSID kPng = {0x557cf406, 0x1a04, 0x11d3, {0x9a, 0x73, 0x00, 0x00, 0xf8, 0x1e, 0xf3, 0x2e}};
    if (bmp.Save(path.c_str(), &kPng, nullptr) == Gdiplus::Ok)
        Log("custom: %s creado (editable)", name.c_str());
}

bool PakFile(const std::string& name, std::vector<uint8_t>& bytes) {
    const auto it = Pak().find(name);
    if (it == Pak().end())
        return false;
    bytes = it->second;
    return true;
}

bool LauncherPakFile(const std::string& name, std::vector<uint8_t>& bytes) {
    static const PakFiles pak = ReadPak("Launcher.pak");
    const auto it = pak.find(name);
    if (it == pak.end())
        return false;
    bytes = it->second;
    return true;
}

// Generated file the game keeps adding to (not a player edit): rewritten each time.
void CustomReplace(const std::string& name, const std::vector<uint8_t>& rgba, uint32_t w, uint32_t h) {
    if (IgnoreCustom())
        return;
    std::error_code ec;
    std::filesystem::remove(CustomDir() / name, ec);
    CustomSave(name, rgba, w, h);
}

}  // namespace sh
