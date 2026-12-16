// First-run launcher: language + disc image, checked and exported to game/. Art from launcher/,
// else Launcher.pak. --launcher opens it anyway.
// Notas: docs/notas_codigo.md#installer
#include "runtime.h"

#include "disc_export.hpp"

#include <windows.h>
#include <windowsx.h>
#include <bcrypt.h>
#include <commdlg.h>
#include <dwmapi.h>
#include <objidl.h>
#include <gdiplus.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace sh {
namespace {

using namespace Gdiplus;
namespace fs = std::filesystem;

// ------------------------------------------------------------------ text

constexpr int kLangCount = 5;  // order = IPL SRAM language code
const wchar_t* const kLangNames[kLangCount] = {L"English", L"Deutsch", L"Français", L"Español",
                                               L"Italiano"};

struct Strings {
    const wchar_t* subtitle;
    const wchar_t* setup;
    const wchar_t* language;
    const wchar_t* language_note;
    const wchar_t* disc;
    const wchar_t* browse;
    const wchar_t* no_disc;
    const wchar_t* disc_ok;
    const wchar_t* disc_wrong;  // {} = region · game id (Sonic Heroes, other region)
    const wchar_t* disc_err;    // {} = reason
    const wchar_t* prepare;
    const wchar_t* exporting;
    const wchar_t* verifying;
    const wchar_t* verify_fail;  // {} = file
    const wchar_t* export_fail;  // {} = reason
    const wchar_t* done;
    const wchar_t* cancel;
    const wchar_t* footer;
    const wchar_t* pick_title;
    const wchar_t* shaders;
    const wchar_t* disc_other;  // {} = title · game id (not Sonic Heroes)
    const wchar_t* step;        // {} = 1..3, before the phase name while installing
};

const Strings kStrings[kLangCount] = {
    {L"Native PC recompilation", L"Setup", L"Language", L"You can change it later in the pause menu Options.",
     L"Game disc", L"Browse…", L"Valid formats: .rvz, .iso, .gcm, .ciso, .gcz, .wia, .nkit.iso",
     L"✓ Sonic Heroes (USA) · G9SE8P", L"Wrong region ({})\nCorrect: (USA · G9SE8P)",
     L"Could not read the image: {}", L"Begin", L"Exporting game files", L"Verifying game code",
     L"{} does not match. Use an unmodified copy of the disc.", L"Export failed: {}", L"Ready! Starting…",
     L"Cancel", L"Esc: quit · Enter: continue", L"Select your Sonic Heroes disc (USA)", L"Preparing shaders",
     L"Wrong game ({})\nCorrect: (Sonic Heroes USA · G9SE8P)", L"Step {} of 3 · "},
    {L"Native PC-Rekompilierung", L"Einrichtung", L"Sprache", L"Später im Pausemenü unter Optionen änderbar.",
     L"Spiel-Disc", L"Durchsuchen…", L"Gültige Formate: .rvz, .iso, .gcm, .ciso, .gcz, .wia, .nkit.iso",
     L"✓ Sonic Heroes (USA) · G9SE8P", L"Falsche Region ({})\nRichtig: (USA · G9SE8P)",
     L"Abbild konnte nicht gelesen werden: {}", L"Starten", L"Spieldateien werden exportiert",
     L"Spielcode wird geprüft", L"{} stimmt nicht überein. Verwende eine unveränderte Kopie.",
     L"Export fehlgeschlagen: {}", L"Fertig! Starte…", L"Abbrechen", L"Esc: beenden · Enter: weiter",
     L"Wähle deine Sonic-Heroes-Disc (USA)", L"Shader werden vorbereitet",
     L"Falsches Spiel ({})\nRichtig: (Sonic Heroes USA · G9SE8P)", L"Schritt {} von 3 · "},
    {L"Recompilation native pour PC", L"Configuration", L"Langue", L"Modifiable plus tard dans Options du menu pause.",
     L"Disque du jeu", L"Parcourir…", L"Formats valides : .rvz, .iso, .gcm, .ciso, .gcz, .wia, .nkit.iso",
     L"✓ Sonic Heroes (USA) · G9SE8P", L"Mauvaise région ({})\nCorrecte : (USA · G9SE8P)",
     L"Impossible de lire l'image : {}", L"Commencer", L"Exportation des fichiers du jeu",
     L"Vérification du code du jeu", L"{} ne correspond pas. Utilise une copie non modifiée.",
     L"L'exportation a échoué : {}", L"Prêt ! Lancement…", L"Annuler",
     L"Échap : quitter · Entrée : continuer", L"Choisis ton disque de Sonic Heroes (USA)", L"Préparation des shaders",
     L"Mauvais jeu ({})\nCorrect : (Sonic Heroes USA · G9SE8P)", L"Étape {} sur 3 · "},
    {L"Recompilación nativa para PC", L"Instalación", L"Idioma", L"Puedes cambiarlo luego en Opciones del menú de pausa.",
     L"Disco del juego", L"Examinar…", L"Formatos válidos: .rvz, .iso, .gcm, .ciso, .gcz, .wia, .nkit.iso",
     L"✓ Sonic Heroes (USA) · G9SE8P", L"Región incorrecta ({})\nCorrecta: (USA · G9SE8P)",
     L"No se pudo leer la imagen: {}", L"Empezar", L"Exportando archivos del juego",
     L"Verificando el código del juego", L"{} no coincide. Usa una copia sin modificar del disco.",
     L"La exportación falló: {}", L"¡Listo! Iniciando…", L"Cancelar",
     L"Esc: salir · Enter: continuar", L"Selecciona tu disco de Sonic Heroes (USA)", L"Preparando shaders",
     L"Juego incorrecto ({})\nCorrecto: (Sonic Heroes USA · G9SE8P)", L"Paso {} de 3 · "},
    {L"Ricompilazione nativa per PC", L"Configurazione", L"Lingua", L"Puoi cambiarla dopo in Opzioni del menu di pausa.",
     L"Disco del gioco", L"Sfoglia…", L"Formati validi: .rvz, .iso, .gcm, .ciso, .gcz, .wia, .nkit.iso",
     L"✓ Sonic Heroes (USA) · G9SE8P", L"Regione errata ({})\nCorretta: (USA · G9SE8P)",
     L"Impossibile leggere l'immagine: {}", L"Inizia", L"Esportazione dei file del gioco",
     L"Verifica del codice del gioco", L"{} non corrisponde. Usa una copia non modificata.",
     L"Esportazione non riuscita: {}", L"Pronto! Avvio…", L"Annulla", L"Esc: esci · Invio: continua",
     L"Scegli il tuo disco di Sonic Heroes (USA)", L"Preparazione degli shader",
     L"Gioco errato ({})\nCorretto: (Sonic Heroes USA · G9SE8P)", L"Passo {} di 3 · "},
};

std::wstring Widen(const std::string& s) {
    if (s.empty())
        return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    std::wstring w(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), w.data(), n);
    return w;
}

std::wstring Fmt(const wchar_t* pattern, const std::wstring& arg) {
    std::wstring s = pattern;
    if (const size_t at = s.find(L"{}"); at != std::wstring::npos)
        s.replace(at, 2, arg);
    return s;
}

// ------------------------------------------------------------------ verification

// SHA-1 of every executable module of the retail G9SE8P disc. The recompiled code in this
// executable was generated from exactly these files.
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

std::string Sha1Hex(const fs::path& path) {
    std::string result;
    FILE* f = _wfopen(path.c_str(), L"rb");
    if (!f)
        return result;
    BCRYPT_ALG_HANDLE alg = nullptr;
    BCRYPT_HASH_HANDLE hash = nullptr;
    if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA1_ALGORITHM, nullptr, 0) == 0 &&
        BCryptCreateHash(alg, &hash, nullptr, 0, nullptr, 0, 0) == 0) {
        std::vector<uint8_t> buf(1 << 20);
        size_t n;
        while ((n = std::fread(buf.data(), 1, buf.size(), f)) > 0)
            BCryptHashData(hash, buf.data(), (ULONG)n, 0);
        uint8_t digest[20];
        if (BCryptFinishHash(hash, digest, sizeof digest, 0) == 0) {
            char hex[41];
            for (int i = 0; i < 20; i++)
                std::snprintf(hex + i * 2, 3, "%02x", digest[i]);
            result = hex;
        }
    }
    if (hash)
        BCryptDestroyHash(hash);
    if (alg)
        BCryptCloseAlgorithmProvider(alg, 0);
    std::fclose(f);
    return result;
}

// Removes game_dir if it is a leftover. A junction/symlink is unlinked, never followed.
void RemoveGameDir(const fs::path& dir) {
    const DWORD attr = GetFileAttributesW(dir.c_str());
    if (attr == INVALID_FILE_ATTRIBUTES)
        return;
    if (attr & FILE_ATTRIBUTE_REPARSE_POINT) {
        RemoveDirectoryW(dir.c_str());
        return;
    }
    std::error_code ec;
    fs::remove_all(dir, ec);
}

// ------------------------------------------------------------------ drawing helpers

Color Rgba(int r, int g, int b, int a = 255) { return Color((BYTE)a, (BYTE)r, (BYTE)g, (BYTE)b); }

void RoundRectPath(GraphicsPath& p, const RectF& r, float rad) {
    const float d = rad * 2.f;
    p.AddArc(r.X, r.Y, d, d, 180.f, 90.f);
    p.AddArc(r.X + r.Width - d, r.Y, d, d, 270.f, 90.f);
    p.AddArc(r.X + r.Width - d, r.Y + r.Height - d, d, d, 0.f, 90.f);
    p.AddArc(r.X, r.Y + r.Height - d, d, d, 90.f, 90.f);
    p.CloseFigure();
}

void FillRound(Graphics& g, const Brush& b, const RectF& r, float rad) {
    GraphicsPath p;
    RoundRectPath(p, r, rad);
    g.FillPath(&b, &p);
}

void StrokeRound(Graphics& g, const Pen& pen, const RectF& r, float rad) {
    GraphicsPath p;
    RoundRectPath(p, r, rad);
    g.DrawPath(&pen, &p);
}

enum class Align { Near, Center, Far };
// Text that does not fit: cut at the end with "…", wrapped onto more lines, or a file path cut in the
// middle so its file name stays whole.
enum class Fit { End, Wrap, Path };
const FontFamily* UiFamily();

void Text(Graphics& g, const std::wstring& s, float size, int style, const Color& c, const RectF& r,
          Align h = Align::Near, Align v = Align::Center, bool ellipsis = false, bool wrap = false) {
    const FontFamily* nunito = UiFamily();
    FontFamily segoe(L"Segoe UI");
    Font font(nunito ? nunito : &segoe, size, nunito ? FontStyleRegular : style, UnitPixel);
    SolidBrush brush(c);
    StringFormat fmt;
    fmt.SetAlignment(h == Align::Near ? StringAlignmentNear : h == Align::Center ? StringAlignmentCenter : StringAlignmentFar);
    fmt.SetLineAlignment(v == Align::Near ? StringAlignmentNear
                         : v == Align::Center ? StringAlignmentCenter
                                              : StringAlignmentFar);
    if (!wrap)
        fmt.SetFormatFlags(StringFormatFlagsNoWrap);
    if (ellipsis)
        fmt.SetTrimming(StringTrimmingEllipsisPath);
    g.DrawString(s.c_str(), (INT)s.size(), &font, r, &fmt, &brush);
}

// Nunito SemiBold from Launcher.pak (same font as the mockup and the Linux launcher); Segoe UI if
// the pak lacks it. Kept for the whole process on purpose: GDI+ objects must not be destroyed after
// GdiplusShutdown, which static destructors would do.
const FontFamily* UiFamily() {
    static const FontFamily* family = [] () -> const FontFamily* {
        auto* ttf = new std::vector<uint8_t>;  // AddMemoryFont needs the bytes alive
        if (!LauncherPakFile("Nunito-SemiBold.ttf", *ttf))
            return nullptr;
        auto* fonts = new PrivateFontCollection;
        auto* fam = new FontFamily;
        INT found = 0;
        if (fonts->AddMemoryFont(ttf->data(), (INT)ttf->size()) != Ok || fonts->GetFamilies(1, fam, &found) != Ok ||
            found != 1)
            return nullptr;
        return fam;
    }();
    return family;
}

// Text as a path: optional outline (round joins, `ow` px visible outside the letters), optional
// drop shadow 2 px down, then the fill. Long single lines get an ellipsis.
void PathText(Graphics& g, const std::wstring& s, float size, const Color& fill, const Color& line, float ow,
              const RectF& r, Align h, Align v, Fit fit = Fit::End, const Color* shadow = nullptr) {
    const FontFamily* fam = UiFamily();
    FontFamily segoe(L"Segoe UI");
    StringFormat fmt;
    fmt.SetAlignment(h == Align::Near ? StringAlignmentNear : h == Align::Center ? StringAlignmentCenter : StringAlignmentFar);
    fmt.SetLineAlignment(v == Align::Near ? StringAlignmentNear : v == Align::Center ? StringAlignmentCenter : StringAlignmentFar);
    if (fit != Fit::Wrap) {
        fmt.SetFormatFlags(StringFormatFlagsNoWrap);
        fmt.SetTrimming(fit == Fit::Path ? StringTrimmingEllipsisPath : StringTrimmingEllipsisCharacter);
    }
    GraphicsPath p;
    p.AddString(s.c_str(), (INT)s.size(), fam ? fam : &segoe, fam ? FontStyleRegular : FontStyleBold, size, r, &fmt);
    if (shadow) {
        SolidBrush sb(*shadow);
        g.TranslateTransform(0.f, 2.f);
        g.FillPath(&sb, &p);
        g.TranslateTransform(0.f, -2.f);
    }
    if (ow > 0.f) {
        Pen pen(line, ow * 2.f);
        pen.SetLineJoin(LineJoinRound);
        g.DrawPath(&pen, &p);
    }
    SolidBrush b(fill);
    g.FillPath(&b, &p);
}

// Advance width of s in the UI font, measured the way PathText lays it out (GraphicsPath::AddString
// with default formatting: includes the side bearings, unlike GenericTypographic).
float TextWidth(Graphics& g, const std::wstring& s, float size) {
    const FontFamily* fam = UiFamily();
    FontFamily segoe(L"Segoe UI");
    Font font(fam ? fam : &segoe, size, fam ? FontStyleRegular : FontStyleBold, UnitPixel);
    StringFormat fmt;
    fmt.SetFormatFlags(StringFormatFlagsNoWrap);
    RectF out;
    g.MeasureString(s.c_str(), (INT)s.size(), &font, RectF(0, 0, 4000.f, 200.f), &fmt, &out);
    return out.Width;
}

// Height of s wrapped into width w (as PathText with Fit::Wrap lays it out).
float WrappedHeight(Graphics& g, const std::wstring& s, float size, float w) {
    const FontFamily* fam = UiFamily();
    FontFamily segoe(L"Segoe UI");
    Font font(fam ? fam : &segoe, size, fam ? FontStyleRegular : FontStyleBold, UnitPixel);
    RectF out;
    g.MeasureString(s.c_str(), (INT)s.size(), &font, RectF(0, 0, w, 4000.f), nullptr, &out);
    return out.Height;
}

// Decoded image from encoded bytes (PNG/JPEG), or null. The pixels are copied out so the stream
// GDI+ decodes from is released right away (a Bitmap made from a stream reads it lazily for life).
std::unique_ptr<Image> DecodeImage(const std::vector<uint8_t>& bytes) {
    if (bytes.empty())
        return nullptr;
    HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE, bytes.size());
    if (mem == nullptr)
        return nullptr;
    std::memcpy(GlobalLock(mem), bytes.data(), bytes.size());
    GlobalUnlock(mem);
    IStream* stream = nullptr;
    if (CreateStreamOnHGlobal(mem, TRUE, &stream) != S_OK) {
        GlobalFree(mem);
        return nullptr;
    }
    std::unique_ptr<Bitmap> out;
    {
        Bitmap src(stream);
        const UINT w = src.GetWidth(), h = src.GetHeight();
        BitmapData in{}, dst{};
        Rect all(0, 0, (INT)w, (INT)h);
        if (src.GetLastStatus() == Ok && w > 0 && h > 0 &&
            src.LockBits(&all, ImageLockModeRead, PixelFormat32bppARGB, &in) == Ok) {
            out.reset(new Bitmap((INT)w, (INT)h, PixelFormat32bppARGB));
            if (out->LockBits(&all, ImageLockModeWrite, PixelFormat32bppARGB, &dst) == Ok) {
                for (UINT y = 0; y < h; y++)
                    std::memcpy((uint8_t*)dst.Scan0 + (size_t)y * dst.Stride,
                                (const uint8_t*)in.Scan0 + (size_t)y * in.Stride, (size_t)w * 4);
                out->UnlockBits(&dst);
            } else {
                out.reset();
            }
            src.UnlockBits(&in);
        }
    }
    stream->Release();  // frees mem too (CreateStreamOnHGlobal with TRUE)
    return out;
}

// Image from Launcher.pak (name = path inside the pak), or null.
std::unique_ptr<Image> PakImage(const std::string& name) {
    std::vector<uint8_t> bytes;
    if (!LauncherPakFile(name, bytes))
        return nullptr;
    return DecodeImage(bytes);
}

// Language flags (order = kLangNames), drawn in r with a thin dark edge.
void DrawFlag(Graphics& g, int lang, const RectF& r) {
    const GraphicsState st = g.Save();
    g.SetClip(r);
    auto band = [&](int i, int n, bool vertical, const Color& c) {
        SolidBrush b(c);
        if (vertical)
            g.FillRectangle(&b, r.X + r.Width * i / n, r.Y, r.Width / n + 0.5f, r.Height);
        else
            g.FillRectangle(&b, r.X, r.Y + r.Height * i / n, r.Width, r.Height / n + 0.5f);
    };
    switch (lang) {
    case 0: {  // United Kingdom
        band(0, 1, false, Rgba(1, 33, 105));
        const float k = r.Width / 60.f;
        Pen w(Rgba(255, 255, 255), 6.f * k), red(Rgba(200, 16, 46), 2.f * k);
        g.DrawLine(&w, r.X, r.Y, r.X + r.Width, r.Y + r.Height);
        g.DrawLine(&w, r.X + r.Width, r.Y, r.X, r.Y + r.Height);
        g.DrawLine(&red, r.X, r.Y, r.X + r.Width, r.Y + r.Height);
        g.DrawLine(&red, r.X + r.Width, r.Y, r.X, r.Y + r.Height);
        SolidBrush wb(Rgba(255, 255, 255)), rb(Rgba(200, 16, 46));
        const float cx = r.X + r.Width / 2, cy = r.Y + r.Height / 2;
        g.FillRectangle(&wb, cx - 5.f * k, r.Y, 10.f * k, r.Height);
        g.FillRectangle(&wb, r.X, cy - 5.f * k, r.Width, 10.f * k);
        g.FillRectangle(&rb, cx - 3.f * k, r.Y, 6.f * k, r.Height);
        g.FillRectangle(&rb, r.X, cy - 3.f * k, r.Width, 6.f * k);
        break;
    }
    case 1: band(0, 3, false, Rgba(0, 0, 0)), band(1, 3, false, Rgba(221, 0, 0)), band(2, 3, false, Rgba(255, 206, 0)); break;
    case 2: band(0, 3, true, Rgba(0, 38, 84)), band(1, 3, true, Rgba(255, 255, 255)), band(2, 3, true, Rgba(206, 17, 38)); break;
    case 3: {  // Spain: red, yellow (double height), red
        band(0, 1, false, Rgba(170, 21, 27));
        SolidBrush y(Rgba(241, 191, 0));
        g.FillRectangle(&y, r.X, r.Y + r.Height / 4, r.Width, r.Height / 2);
        break;
    }
    default: band(0, 3, true, Rgba(0, 146, 70)), band(1, 3, true, Rgba(255, 255, 255)), band(2, 3, true, Rgba(206, 43, 55)); break;
    }
    g.Restore(st);
    Pen edge(Rgba(0, 0, 0, 140), 1.f);
    g.DrawRectangle(&edge, r);
}

// Draws an image fitted into r (keeping aspect), or a placeholder box naming the expected file.
void ArtOrPlaceholder(Graphics& g, Image* img, const RectF& r, const wchar_t* file) {
    if (img) {
        const float iw = (float)img->GetWidth(), ih = (float)img->GetHeight();
        const float s = (std::min)(r.Width / iw, r.Height / ih);
        const float w = iw * s, h = ih * s;
        g.DrawImage(img, RectF(r.X + (r.Width - w) / 2, r.Y + (r.Height - h) / 2, w, h));
        return;
    }
    SolidBrush fill(Rgba(255, 255, 255, 34));
    FillRound(g, fill, r, 14.f);
    Pen cross(Rgba(255, 255, 255, 50), 2.f);
    g.DrawLine(&cross, r.X + 12, r.Y + 12, r.X + r.Width - 12, r.Y + r.Height - 12);
    g.DrawLine(&cross, r.X + r.Width - 12, r.Y + 12, r.X + 12, r.Y + r.Height - 12);
    Pen border(Rgba(255, 255, 255, 170), 2.5f);
    border.SetDashStyle(DashStyleDash);
    StrokeRound(g, border, r, 14.f);
    RectF top(r.X, r.Y + r.Height / 2 - 26, r.Width, 30);
    RectF bottom(r.X, r.Y + r.Height / 2 + 4, r.Width, 22);
    SolidBrush shade(Rgba(10, 20, 60, 150));
    FillRound(g, shade, RectF(r.X + r.Width / 2 - 82, r.Y + r.Height / 2 - 28, 164, 56), 10.f);
    Text(g, L"PLACEHOLDER", 20.f, FontStyleBold, Rgba(255, 255, 255), top, Align::Center);
    Text(g, file, 13.f, FontStyleRegular, Rgba(200, 215, 255), bottom, Align::Center);
}

// ------------------------------------------------------------------ launcher window
constexpr float kW = 1120.f, kH = 640.f;  // logical layout size (scaled by DPI)

// Left side layout: logo on top; character1 left, character2 centre (drawn last, in front),
// character3 right. Images are fitted into their box keeping their proportions.
const RectF kTitleBox(130.f, 14.f, 340.f, 230.f);
const RectF kCharBox[3] = {RectF(3.f, 245.f, 255.f, 340.f), RectF(130.f, 175.f, 340.f, 460.f),
                           RectF(300.f, 215.f, 300.f, 400.f)};
const wchar_t* const kCharStem[3] = {L"character1", L"character2", L"character3"};

// Default background: blue gradient, diagonal light bands (moving with t) and a glow behind the art.
void DefaultBackground(Graphics& g, float t) {
    LinearGradientBrush sky(PointF(0, 0), PointF(0, kH), Rgba(28, 92, 210), Rgba(8, 22, 84));
    g.FillRectangle(&sky, 0.f, 0.f, kW, kH);
    SolidBrush band(Rgba(255, 255, 255, 14));
    const float shift = std::fmod(t * 22.f, 160.f);
    for (float x = -kH - 160.f + shift; x < kW + 160.f; x += 160.f) {
        PointF pts[4] = {{x, kH}, {x + 60.f, kH}, {x + 60.f + kH, 0.f}, {x + kH, 0.f}};
        g.FillPolygon(&band, pts, 4);
    }
    GraphicsPath glow;
    glow.AddEllipse(RectF(40.f, 150.f, 520.f, 460.f));
    PathGradientBrush pg(&glow);
    pg.SetCenterColor(Rgba(120, 190, 255, 90));
    Color edge = Rgba(120, 190, 255, 0);
    INT count = 1;
    pg.SetSurroundColors(&edge, &count);
    g.FillPath(&pg, &glow);
}

// Placeholder art rendered at 2x into a bitmap (w x h logical units).
std::unique_ptr<Bitmap> RenderPlaceholder(float w, float h, const wchar_t* file, bool background) {
    auto bmp = std::make_unique<Bitmap>((INT)(w * 2), (INT)(h * 2), PixelFormat32bppARGB);
    Graphics g(bmp.get());
    g.Clear(Color(0, 0, 0, 0));
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
    g.ScaleTransform(2.f, 2.f);
    if (background)
        DefaultBackground(g, 0.f);
    else
        ArtOrPlaceholder(g, nullptr, RectF(1.5f, 1.5f, w - 3.f, h - 3.f), file);
    return bmp;
}

bool SamePixels(Bitmap& a, const fs::path& file) {
    Bitmap bf(file.c_str());
    Bitmap* b = &bf;
    if (b->GetLastStatus() != Ok || a.GetWidth() != b->GetWidth() || a.GetHeight() != b->GetHeight())
        return false;
    Rect all(0, 0, (INT)a.GetWidth(), (INT)a.GetHeight());
    BitmapData da, db;
    if (a.LockBits(&all, ImageLockModeRead, PixelFormat32bppARGB, &da) != Ok)
        return false;
    if (b->LockBits(&all, ImageLockModeRead, PixelFormat32bppARGB, &db) != Ok) {
        a.UnlockBits(&da);
        return false;
    }
    bool same = true;
    for (UINT y = 0; y < a.GetHeight() && same; y++)
        same = std::memcmp((const uint8_t*)da.Scan0 + y * da.Stride, (const uint8_t*)db.Scan0 + y * db.Stride,
                           a.GetWidth() * 4) == 0;
    a.UnlockBits(&da);
    b->UnlockBits(&db);
    return same;
}

bool SavePng(Image& img, const fs::path& p) {
    static const CLSID kPng = {0x557cf406, 0x1a04, 0x11d3, {0x9a, 0x73, 0x00, 0x00, 0xf8, 0x1e, 0xf3, 0x2e}};
    return img.Save(p.c_str(), &kPng, nullptr) == Ok;
}

constexpr UINT kMsgWorkerDone = WM_APP + 1;
constexpr UINT_PTR kTimerFrame = 1, kTimerLaunch = 2;

enum class Phase { Setup, Exporting, Verifying, Shaders, Done };
enum Target { kNone, kLangPrev, kLangNext, kBrowse, kPrepare, kCancel, kFullscreen, kClose };

struct Launcher {
    fs::path game_dir;
    HWND wnd = nullptr;
    float scale = 1.f;
    // Fullscreen: the layout is scaled to fit the monitor and centred (ox, oy device pixels);
    // the background covers the whole screen.
    bool fullscreen = false;
    float ox = 0.f, oy = 0.f;
    RECT windowed{};
    float LX(int px) const { return (px - ox) / scale; }
    float LY(int py) const { return (py - oy) / scale; }
    int lang = 0;
    bool installed = false;
    fs::path preset_image;  // --disc
    std::chrono::steady_clock::time_point t0 = std::chrono::steady_clock::now();

    // Disc selection.
    fs::path image;
    bool disc_ok = false;
    std::wstring disc_status;
    int status_kind = 0;  // 0 hint, 1 ok, 2 error

    // Worker.
    std::atomic<Phase> phase{Phase::Setup};
    std::atomic<uint32_t> done{0}, total{0};
    std::atomic<bool> cancel{false};
    std::mutex m;
    std::wstring current, failure;
    std::thread worker;
    bool closing = false;

    // Input.
    Target hover = kNone, pressed = kNone;
    RectF targets[kClose + 1];
    RectF tab_targets[kClose + 1];  // the tab above a button (empty when it has none)

    // Optional artwork.
    std::unique_ptr<Image> bg, title, chars[3];
    // Frame buffer kept between paints. While nothing but the characters moves, only the left
    // area is redrawn (the panel text and shapes are the expensive part).
    HDC frame_dc = nullptr;
    HBITMAP frame_bmp = nullptr;
    HGDIOBJ frame_old = nullptr;
    int frame_w = 0, frame_h = 0;
    size_t last_sig = 0;
    bool partial = false;
    static constexpr float kArtW = 600.f;  // left art area (panel starts here)

    // State the window depends on; card = only what the card layers show (hovering the full-screen and
    // close icons, outside the card, does not rebake them).
    size_t Signature(bool card = false) const {
        size_t h = std::hash<std::wstring>{}(disc_status) ^ (std::hash<std::wstring>{}(image.wstring()) << 1);
        const auto in_card = [&](Target t) { return card && t > kCancel ? (int)kNone : (int)t; };
        for (int v : {in_card(hover), in_card(pressed), lang, (int)phase.load(), status_kind, (int)disc_ok, (int)cancel.load()})
            h = h * 1000003u ^ (size_t)v;
        return h;
    }
    // Art pre-scaled once to its on-screen pixel size (0 bg, 1 title, 2..4 characters): redrawing
    // the full-size images with bicubic filtering every frame is far too slow.
    struct Scaled {
        std::unique_ptr<Bitmap> bmp;
        std::unique_ptr<CachedBitmap> fast;  // device-format copy: plain blit
        int w = 0, h = 0;
    } scaled[5];

    // Draws img fitted into r keeping aspect (placeholder box if missing), through the cache.
    void DrawArt(Graphics& g, int slot, Image* img, const RectF& r, const wchar_t* file) {
        if (!img) {
            ArtOrPlaceholder(g, nullptr, r, file);
            return;
        }
        const float iw = (float)img->GetWidth(), ih = (float)img->GetHeight();
        const float s = (std::min)(r.Width / iw, r.Height / ih);
        const float w = iw * s, h = ih * s;
        const int pw = (std::max)(1, (int)std::lround(w * scale)), ph = (std::max)(1, (int)std::lround(h * scale));
        Scaled& c = scaled[slot];
        if (!c.bmp || c.w != pw || c.h != ph) {
            c.bmp = std::make_unique<Bitmap>(pw, ph, PixelFormat32bppPARGB);
            Graphics bg2(c.bmp.get());
            bg2.Clear(Color(0, 0, 0, 0));
            bg2.SetInterpolationMode(InterpolationModeHighQualityBicubic);
            bg2.SetPixelOffsetMode(PixelOffsetModeHighQuality);
            bg2.DrawImage(img, RectF(0, 0, (REAL)pw, (REAL)ph));
            c.fast.reset();
            c.w = pw;
            c.h = ph;
        }
        // Snap to whole device pixels and blit 1:1.
        const float x = std::round((r.X + (r.Width - w) / 2) * scale) / scale;
        const float y = std::round((r.Y + (r.Height - h) / 2) * scale) / scale;
        if (!c.fast)
            c.fast = std::make_unique<CachedBitmap>(c.bmp.get(), &g);
        Matrix m;
        g.GetTransform(&m);
        g.ResetTransform();
        g.DrawCachedBitmap(c.fast.get(), (INT)std::lround(x * scale + ox), (INT)std::lround(y * scale + oy));
        g.SetTransform(&m);
    }

    const Strings& S() const { return kStrings[lang]; }
    bool shot = false;  // SH_LAUNCHER_SHOT: offscreen render (time frozen at 0)
    float Time() const {
        return shot ? 0.f : std::chrono::duration<float>(std::chrono::steady_clock::now() - t0).count();
    }

    // Tests: SH_LAUNCHER_SHOT=out.png renders one frame offscreen and quits. SH_LAUNCHER_LANG=n,
    // SH_LAUNCHER_HOVER=n (Target), SH_LAUNCHER_IMAGE=path, SH_LAUNCHER_STATE=ok|wrong|error|exporting|verifying|shaders|done
    // (same hooks in installer_posix.cpp).
    bool Shot() {
        const char* out = std::getenv("SH_LAUNCHER_SHOT");
        if (out == nullptr || !*out)
            return false;
        shot = true;
        scale = 1.f;
        if (const char* v = std::getenv("SH_LAUNCHER_LANG"))
            SetLanguage(std::atoi(v));
        if (const char* v = std::getenv("SH_LAUNCHER_HOVER"))
            hover = Target(std::atoi(v));
        const std::string st = std::getenv("SH_LAUNCHER_STATE") ? std::getenv("SH_LAUNCHER_STATE") : "";
        if (!st.empty() && st != "setup") {
            image = L"Sonic Heroes (USA).rvz";
            disc_ok = true;
            status_kind = 1;
            disc_status = S().disc_ok;
        }
        if (st == "wrong") {
            image = L"Other Game.iso";
            disc_ok = false;
            status_kind = 2;
            disc_status = Fmt(S().disc_wrong, L"PAL · G9SP8P");
        } else if (st == "error") {
            status_kind = 2;
            disc_status = Fmt(S().verify_fail, L"sys/main.dol");
        } else if (st == "exporting") {
            phase = Phase::Exporting, done = 412, total = 1063, current = L"files/stage03D.rel";
        } else if (st == "verifying") {
            phase = Phase::Verifying, done = 7, total = 19, current = L"files/stage05D.rel";
        } else if (st == "shaders") {
            phase = Phase::Shaders, done = 120, total = 300;
        } else if (st == "done") {
            phase = Phase::Done;
        }
        if (const char* v = std::getenv("SH_LAUNCHER_IMAGE"))  // a long path, to see how it is cut
            image = fs::u8path(v);
        Bitmap bmp((INT)kW, (INT)kH, PixelFormat32bppARGB);
        {
            Graphics g(&bmp);
            Paint(g);
        }
        SavePng(bmp, fs::path(std::string(out)));
        return true;
    }

    void LoadArt(const fs::path& dir) {
        std::error_code ec;
        fs::create_directories(dir, ec);
        // <stem>.png / .jpg / .jpeg; else Launcher.pak; none: write the placeholder as <stem>.png
        // (editable) and load it.
        // SH_NO_CUSTOM=1 (automated tests): ignore the folder, read the pak, write nothing.
        const bool no_folder = GetEnvironmentVariableA("SH_NO_CUSTOM", nullptr, 0) != 0;
        auto load = [&](const wchar_t* stem, const RectF& box, bool background) -> std::unique_ptr<Image> {
            fs::path p;
            for (const wchar_t* ext : {L".png", L".jpg", L".jpeg"})
                if (!no_folder && fs::exists(dir / (std::wstring(stem) + ext), ec)) {
                    p = dir / (std::wstring(stem) + ext);
                    break;
                }
            if (p.empty()) {
                std::string s;
                for (const wchar_t* c = stem; *c; ++c)
                    s += (char)*c;  // ASCII stems
                std::vector<uint8_t> bytes;
                for (const char* ext : {".png", ".jpg", ".jpeg"})
                    if (LauncherPakFile(s + ext, bytes))
                        break;
                if (auto img = DecodeImage(bytes)) {
                    Log("launcher: %s desde Launcher.pak (%ux%u)", s.c_str(), img->GetWidth(), img->GetHeight());
                    return img;
                }
            }
            if (p.empty()) {
                if (no_folder)
                    return nullptr;
                p = dir / (std::wstring(stem) + L".png");
                SavePng(*RenderPlaceholder(box.Width, box.Height, p.filename().c_str(), background), p);
            }
            auto img = std::unique_ptr<Image>(Image::FromFile(p.c_str()));
            if (!img || img->GetLastStatus() != Ok)
                return nullptr;
            if (background && p.extension() == L".png" && SamePixels(*RenderPlaceholder(kW, kH, nullptr, true), p))
                return nullptr;  // untouched default: keep the animated version
            return img;
        };
        bg = load(L"background", RectF(0, 0, kW, kH), true);
        title = load(L"title", kTitleBox, false);
        for (int i = 0; i < 3; i++)
            chars[i] = load(kCharStem[i], kCharBox[i], false);
        LoadCardArt();
    }

    void SetDiscStatus() {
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
            disc_status = Fmt(S().disc_err, Widen(error));
        } else if (info.game_id != "G9SE8P") {
            disc_ok = false;
            status_kind = 2;
            // Sonic Heroes of another region (G9S?..): name the region; any other game: its title.
            const std::string& id = info.game_id;
            if (id.rfind("G9S", 0) == 0 && id.size() >= 4) {
                const char* region = id[3] == 'E' ? "USA" : id[3] == 'P' ? "PAL" : id[3] == 'J' ? "JPN" : "?";
                disc_status = Fmt(S().disc_wrong, Widen(region) + L" · " + Widen(id));
            } else {
                disc_status = Fmt(S().disc_other, Widen(info.title) + L" · " + Widen(id));
            }
        } else {
            disc_ok = true;
            status_kind = 1;
            disc_status = S().disc_ok;
        }
    }

    void SetLanguage(int l) {
        lang = (l + kLangCount) % kLangCount;
        SetDiscStatus();  // re-localize the status line
    }

    void Browse() {
        wchar_t file[MAX_PATH * 4] = {};
        OPENFILENAMEW ofn{};
        ofn.lStructSize = sizeof(ofn);
        ofn.hwndOwner = wnd;
        ofn.lpstrFilter = L"GameCube (*.iso;*.rvz;*.ciso;*.gcm;*.gcz;*.wia)\0*.iso;*.rvz;*.ciso;*.gcm;*.gcz;*.wia\0*.*\0*.*\0";
        ofn.lpstrFile = file;
        ofn.nMaxFile = (DWORD)std::size(file);
        ofn.lpstrTitle = S().pick_title;
        ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY;
        if (!GetOpenFileNameW(&ofn))
            return;
        image = fs::path(file);
        SetDiscStatus();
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
        worker = std::thread([this] { Work(); });
    }

    void Fail(const std::wstring& why) {
        std::lock_guard lk(m);
        failure = why;
    }

    void Work() {
        const fs::path staging = game_dir.wstring() + L".partial";
        std::error_code ec;
        fs::remove_all(staging, ec);
        std::string error;
        const bool ok = heroes::ExportDisc(image, staging, "G9SE8P",
                                           [&](uint32_t d, uint32_t t, const std::string& path) {
                                               done = d;
                                               total = t;
                                               {
                                                   std::lock_guard lk(m);
                                                   current = Widen(path);
                                               }
                                               return !cancel.load();
                                           },
                                           &error);
        if (!ok) {
            fs::remove_all(staging, ec);
            Fail(cancel ? std::wstring() : Fmt(kStrings[lang].export_fail, Widen(error)));
            PostMessageW(wnd, kMsgWorkerDone, 0, 0);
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
                current = Widen(e.path);
            }
            if (Sha1Hex(staging / e.path) != e.sha1) {
                fs::remove_all(staging, ec);
                Fail(Fmt(kStrings[lang].verify_fail, Widen(e.path)));
                PostMessageW(wnd, kMsgWorkerDone, 0, 0);
                return;
            }
            ++done;
        }
        if (cancel) {
            fs::remove_all(staging, ec);
            Fail({});
            PostMessageW(wnd, kMsgWorkerDone, 0, 0);
            return;
        }
        RemoveGameDir(game_dir);
        fs::rename(staging, game_dir, ec);
        if (ec) {
            Fail(Fmt(kStrings[lang].export_fail, Widen(ec.message())));
            PostMessageW(wnd, kMsgWorkerDone, 0, 0);
            return;
        }
        Log("installed game data from %s", image.u8string().c_str());
        phase = Phase::Shaders;
        PrecompileShaders();
        phase = Phase::Done;
        PostMessageW(wnd, kMsgWorkerDone, 0, 0);
    }

    // Compiles the bundled pipeline seed list into the GPU shader cache with a hidden
    // "SonicHeroes.exe --precompile" (own desktop, never shown), so the first launch doesn't
    // build shaders while the menus wait. Progress comes as "done total" lines on its stdout.
    // Cancel / close skip it (the game then compiles them in the background as before).
    void PrecompileShaders() {
        wchar_t exe[MAX_PATH];
        if (GetModuleFileNameW(nullptr, exe, MAX_PATH) == 0)
            return;
        if (!fs::exists(fs::path(exe).parent_path() / "initial_pipeline_cache.db"))
            return;
        SECURITY_ATTRIBUTES sa{sizeof sa, nullptr, TRUE};
        HANDLE rd = nullptr, wr = nullptr;
        if (!CreatePipe(&rd, &wr, &sa, 0))
            return;
        SetHandleInformation(rd, HANDLE_FLAG_INHERIT, 0);
        static HDESK desk = CreateDesktopW(L"SHPrecompile", nullptr, nullptr, 0, GENERIC_ALL, nullptr);
        STARTUPINFOW si{};
        si.cb = sizeof si;
        si.lpDesktop = desk ? const_cast<wchar_t*>(L"SHPrecompile") : nullptr;
        si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
        si.wShowWindow = SW_HIDE;
        si.hStdOutput = wr;
        si.hStdError = wr;
        si.hStdInput = nullptr;
        std::wstring cmd = L"\"" + std::wstring(exe) + L"\" --precompile";
        PROCESS_INFORMATION pi{};
        const bool started = CreateProcessW(exe, cmd.data(), nullptr, nullptr, TRUE, BELOW_NORMAL_PRIORITY_CLASS,
                                            nullptr, fs::path(exe).parent_path().c_str(), &si, &pi) != 0;
        CloseHandle(wr);
        if (!started) {
            CloseHandle(rd);
            return;
        }
        CloseHandle(pi.hThread);
        done = 0;
        total = 0;
        {
            std::lock_guard lk(m);
            current.clear();
        }
        // Watchdog: cancel or a stuck child ends it (ReadFile returns once the child is gone).
        std::atomic<bool> finished{false};
        std::thread watchdog([&] {
            const auto start = std::chrono::steady_clock::now();
            while (!finished) {
                if (cancel || std::chrono::steady_clock::now() - start > std::chrono::minutes(5)) {
                    TerminateProcess(pi.hProcess, 1);
                    break;
                }
                if (WaitForSingleObject(pi.hProcess, 100) == WAIT_OBJECT_0)
                    break;
            }
        });
        std::string pending;
        char buf[256];
        DWORD got = 0;
        while (ReadFile(rd, buf, sizeof buf, &got, nullptr) && got > 0) {
            pending.append(buf, got);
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
        WaitForSingleObject(pi.hProcess, 10000);
        finished = true;
        watchdog.join();
        DWORD code = 0;
        GetExitCodeProcess(pi.hProcess, &code);
        Log("precompile: terminado (codigo %lu, %u/%u)", code, done.load(), total.load());
        CloseHandle(pi.hProcess);
        CloseHandle(rd);
    }

    void OnWorkerDone() {
        if (worker.joinable())
            worker.join();
        if (closing) {
            DestroyWindow(wnd);
            return;
        }
        if (phase == Phase::Done) {
            SetTimer(wnd, kTimerLaunch, 900, nullptr);
            return;
        }
        std::wstring why;
        {
            std::lock_guard lk(m);
            why = failure;
        }
        phase = Phase::Setup;
        if (!why.empty()) {
            status_kind = 2;
            disc_status = why;
        }
    }

    void Close() {
        if (phase == Phase::Exporting || phase == Phase::Verifying || phase == Phase::Shaders) {
            cancel = true;
            closing = true;  // window goes away once the worker has cleaned up
            return;
        }
        DestroyWindow(wnd);
    }

    void Activate(Target t) {
        switch (t) {
        case kLangPrev: if (phase == Phase::Setup) SetLanguage(lang - 1); break;
        case kLangNext: if (phase == Phase::Setup) SetLanguage(lang + 1); break;
        case kBrowse: if (phase == Phase::Setup) Browse(); break;
        case kPrepare: Prepare(); break;
        case kCancel:
            if (phase == Phase::Exporting || phase == Phase::Verifying || phase == Phase::Shaders)
                cancel = true;
            break;
        case kFullscreen: SetFullscreen(!fullscreen); break;
        case kClose: Close(); break;
        default: break;
        }
    }

    Target HitTest(float x, float y) const {
        for (int t = kLangPrev; t <= kClose; t++) {
            const RectF& r = targets[t];
            for (const RectF& z : {r, tab_targets[t]})
                if (r.Width > 0 && z.Width > 0 && x >= z.X && x < z.X + z.Width && y >= z.Y && y < z.Y + z.Height)
                    return (Target)t;
        }
        return kNone;
    }

    // ---- painting ----

    // Bare icon (no box): draw(g, rect, pen). Brighter with a soft glow on hover.
    template <class F>
    void IconButton(Graphics& g, Target id, const RectF& r, bool enabled, float width, F draw) {
        targets[id] = enabled ? r : RectF();
        const bool hot = enabled && hover == id;
        RectF b = r;
        if (hot && pressed == id)
            b.Offset(0, 1.5f);
        if (hot) {
            Pen glow(Rgba(140, 200, 255, 70), width + 5.f);
            glow.SetLineCap(LineCapRound, LineCapRound, DashCapRound);
            glow.SetLineJoin(LineJoinRound);
            draw(g, b, glow);
        }
        Pen pen(Rgba(255, 255, 255, !enabled ? 90 : hot ? 255 : 215), width);
        pen.SetLineCap(LineCapRound, LineCapRound, DashCapRound);
        pen.SetLineJoin(LineJoinRound);
        draw(g, b, pen);
    }

    // ---- Setup card (yellow, right). Layout = ENTREGA mockup, logical px relative to kCard.
    static constexpr float kM = 24.f;  // layer margin for the card shadow and the hover glow
    const RectF kCard{606.f, 61.f, 464.f, 519.f};
    // Card art: two layers baked at device scale only when something changes (under: shadow,
    // yellow, circle; over: words, buttons, texts, progress). Each frame blits them around the
    // moving "HEROES RECOMP" bands, so the animation costs two blits and two tile rows.
    struct Layer {
        std::unique_ptr<Bitmap> bmp;
        std::unique_ptr<CachedBitmap> fast;
    } under, over, band_tile;
    size_t card_key = 0;
    std::unique_ptr<Image> circle, folder_icon, band, words[kLangCount][4], nums[11];
    enum { kWordSetup, kWordLang, kWordDisc, kWordStart };

    void LoadCardArt() {
        circle = PakImage("circle.png");
        folder_icon = PakImage("folder.png");
        band = PakImage("words/band.png");
        const char* code[kLangCount] = {"en", "de", "fr", "es", "it"};
        const char* key[4] = {"setup", "lang", "disc", "start"};
        for (int l = 0; l < kLangCount; l++)
            for (int k = 0; k < 4; k++)
                words[l][k] = PakImage(std::string("words/") + code[l] + "_" + key[k] + ".png");
        for (int i = 0; i < 11; i++)
            nums[i] = PakImage(i < 10 ? "words/num_" + std::to_string(i) + ".png" : std::string("words/num_pct.png"));
    }

    // Word PNGs are rendered at 2x: drawn at half size. (x, cy) = left (or centre) and vertical centre.
    static void Word(Graphics& g, Image* img, float x, float cy, bool centred) {
        if (!img)
            return;
        const float w = img->GetWidth() / 2.f, h = img->GetHeight() / 2.f;
        g.DrawImage(img, RectF(centred ? x - w / 2 : x, cy - h / 2, w, h));
    }

    // Game-style bar button: 4 px navy frame (brighter on hover), blue-black-blue body, optional tab
    // (solapa) on the top left of width tab_w, one shape with the frame. Returns the body rect.
    RectF BarFrame(Graphics& g, const RectF& r, float tab_w, bool hot) {
        const Color frame = hot ? Rgba(0, 24, 200) : Rgba(0, 9, 129);
        GraphicsPath shape;
        if (tab_w > 0.f) {
            const float x0 = r.X, x1 = r.X + tab_w, top = r.Y - 12.f;
            PointF pts[5] = {{x0, r.Y + 4.f}, {x0, top}, {x1 - 12.f, top}, {x1, top + 12.f}, {x1, r.Y + 4.f}};
            shape.AddPolygon(pts, 5);
            shape.AddRectangle(r);
        } else {
            RoundRectPath(shape, r, 3.f);
        }
        shape.SetFillMode(FillModeWinding);
        if (hot)  // soft cyan glow around frame and tab
            for (float w : {10.f, 6.f, 3.f}) {
                Pen glow(Rgba(80, 200, 255, 40), w);
                glow.SetLineJoin(LineJoinRound);
                g.DrawPath(&glow, &shape);
            }
        SolidBrush fb(frame);
        g.FillPath(&fb, &shape);
        const RectF body(r.X + 4.f, r.Y + 4.f, r.Width - 8.f, r.Height - 8.f);
        LinearGradientBrush grad(PointF(0, body.Y - 0.5f), PointF(0, body.Y + body.Height + 0.5f), Rgba(0, 0, 0), Rgba(0, 0, 0));
        Color normal[5] = {Rgba(4, 32, 215), Rgba(2, 16, 112), Rgba(0, 5, 15), Rgba(3, 26, 92), Rgba(7, 53, 189)};
        REAL npos[5] = {0.f, 0.3f, 0.5f, 0.72f, 1.f};
        Color light[6] = {Rgba(42, 85, 255), Rgba(11, 47, 216), Rgba(0, 5, 16), Rgba(0, 18, 31), Rgba(18, 183, 234), Rgba(10, 127, 208)};
        REAL lpos[6] = {0.f, 0.28f, 0.48f, 0.6f, 0.8f, 1.f};
        if (hot)
            grad.SetInterpolationColors(light, lpos, 6);
        else
            grad.SetInterpolationColors(normal, npos, 5);
        g.FillRectangle(&grad, body);
        return body;
    }

    RectF BarButton(Graphics& g, Target id, RectF r, float tab_w, bool enabled) {
        targets[id] = enabled ? r : RectF();
        tab_targets[id] = enabled && tab_w > 0.f ? RectF(r.X, r.Y - 12.f, tab_w, 12.f) : RectF();
        const bool hot = enabled && hover == id;
        if (hot && pressed == id)
            r.Offset(0, 1.5f);
        return BarFrame(g, r, tab_w, hot);
    }

    template <class F>
    void Bake(Layer& l, F draw) {
        const RectF a(kCard.X - kM, kCard.Y - kM, kCard.Width + 2 * kM, kCard.Height + 2 * kM);
        l.bmp = std::make_unique<Bitmap>((INT)std::lround(a.Width * scale), (INT)std::lround(a.Height * scale),
                                         PixelFormat32bppPARGB);
        l.fast.reset();
        Graphics g(l.bmp.get());
        g.Clear(Color(0, 0, 0, 0));
        g.SetSmoothingMode(SmoothingModeAntiAlias);
        g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
        g.SetInterpolationMode(InterpolationModeHighQualityBicubic);
        g.SetPixelOffsetMode(PixelOffsetModeHighQuality);
        g.ScaleTransform(scale, scale);
        g.TranslateTransform(-a.X, -a.Y);
        draw(g);
    }

    void Blit(Graphics& g, Layer& l, float x, float y) {
        if (!l.bmp)
            return;
        if (!l.fast)
            l.fast = std::make_unique<CachedBitmap>(l.bmp.get(), &g);
        Matrix m;
        g.GetTransform(&m);
        g.ResetTransform();
        g.DrawCachedBitmap(l.fast.get(), (INT)std::lround(x * scale + ox), (INT)std::lround(y * scale + oy));
        g.SetTransform(&m);
    }

    void CardUnder(Graphics& g) {
        GraphicsPath card;
        RoundRectPath(card, kCard, 12.f);
        for (int i = 6; i >= 1; i--) {  // soft shadow (0 6 18 px, 35 %)
            SolidBrush sh(Rgba(0, 0, 0, 13));
            const float k = i * 3.f;
            FillRound(g, sh, RectF(kCard.X - k / 2, kCard.Y + 6.f - k / 2, kCard.Width + k, kCard.Height + k), 12.f + k / 2);
        }
        SolidBrush yellow(Rgba(255, 205, 48));
        g.FillPath(&yellow, &card);
        if (circle) {
            const GraphicsState st = g.Save();
            g.SetClip(&card);
            g.DrawImage(circle.get(), RectF(kCard.X + 215.f, kCard.Y + 282.f, 348.f, 348.f));
            g.Restore(st);
        }
    }

    void CardOver(Graphics& g, int pct) {
        const float X = kCard.X, Y = kCard.Y;
        const bool setup = phase == Phase::Setup;
        Word(g, words[lang][kWordSetup].get(), X + 232.f, Y + 81.f, true);
        SolidBrush red(Rgba(254, 36, 35));
        g.FillRectangle(&red, X + 122.f, Y + 112.f, 220.f, 5.f);
        const Color soft(77, 0, 0, 0);  // 1 px black outline at 30 %

        // Language: label + button (flag + name); a click goes to the next language.
        Word(g, words[lang][kWordLang].get(), X + 32.f, Y + 190.f, false);
        {
            const RectF body = BarButton(g, kLangNext, RectF(X + 262.f, Y + 170.f, 170.f, 40.f), 74.5f, setup);
            const std::wstring name = kLangNames[lang];
            const float nw = TextWidth(g, name, 22.f), gw = 27.f + 9.f + nw;
            const float fx = body.X + (body.Width - gw) / 2;
            DrawFlag(g, lang, RectF(fx, body.Y + (body.Height - 18.f) / 2, 27.f, 18.f));
            PathText(g, name, 22.f, Rgba(255, 255, 255), soft, 1.f, RectF(fx + 36.f, body.Y, nw + 2.f, body.Height),
                     Align::Near, Align::Center);
        }

        // Disc: label, formats line (2 px black outline; shrinks to fit), path box, folder button.
        Word(g, words[lang][kWordDisc].get(), X + 32.f, Y + 270.f, false);
        {
            const std::wstring hint = S().no_disc;
            float size = 13.f;
            while (size > 9.f && TextWidth(g, hint, size) > 340.f)
                size -= 0.5f;
            PathText(g, hint, size, Rgba(255, 255, 255), Rgba(0, 0, 0), 2.f, RectF(X + 32.f, Y + 294.f, 340.f, 20.f),
                     Align::Near, Align::Center);
        }
        {
            const RectF body = BarFrame(g, RectF(X + 32.f, Y + 316.f, 336.f, 40.f), 0.f, false);
            if (!image.empty())
                PathText(g, image.wstring(), 14.f, Rgba(255, 255, 255), soft, 1.f,
                         RectF(body.X + 12.f, body.Y, body.Width - 24.f, body.Height), Align::Center, Align::Center,
                         Fit::Path);
            const RectF fb = BarButton(g, kBrowse, RectF(X + 376.f, Y + 316.f, 56.f, 40.f), 28.f, setup);
            if (folder_icon)
                g.DrawImage(folder_icon.get(), RectF(fb.X + (fb.Width - 28.f) / 2, fb.Y + (fb.Height - 20.f) / 2, 28.f, 20.f));
        }
        // While installing, the status line names the phase (the disc line it replaces is settled).
        std::wstring status = disc_status;
        int kind = status_kind;
        if (const Phase ph = phase; ph != Phase::Setup) {
            kind = 1;
            status = ph == Phase::Done ? std::wstring(S().done)
                                       : Fmt(S().step, ph == Phase::Exporting ? L"1" : ph == Phase::Verifying ? L"2" : L"3") +
                                             (ph == Phase::Exporting ? S().exporting : ph == Phase::Verifying ? S().verifying : S().shaders);
        }
        if (kind != 0) {
            const Color shadow(153, 0, 0, 0);
            if (kind == 2) {
                // Up to two lines above the Begin tab (Y+408): long reasons get a smaller size first.
                float size = 14.f;
                while (size > 10.f && WrappedHeight(g, status, size, 400.f) > 40.f)
                    size -= 0.5f;
                PathText(g, status, size, Rgba(255, 43, 43), Color(77, 110, 0, 0), 1.f,
                         RectF(X + 32.f, Y + 366.f, 400.f, 40.f), Align::Near, Align::Near, Fit::Wrap, &shadow);
            } else {
                // Nunito has no ✓ (U+2713): the tick is drawn as lines, the text follows it.
                std::wstring text = status;
                float tx = X + 32.f;
                if (text.rfind(L"\u2713", 0) == 0) {
                    text.erase(0, text.find_first_not_of(L" ", 1));
                    const PointF tick[3] = {{tx + 1.f, Y + 376.f}, {tx + 5.f, Y + 380.5f}, {tx + 13.f, Y + 370.5f}};
                    GraphicsPath tp;
                    tp.AddLines(tick, 3);
                    Pen edge(Rgba(0, 0, 0), 6.2f), ink(Rgba(255, 255, 255), 2.2f);
                    for (Pen* pn : {&edge, &ink}) {
                        pn->SetLineJoin(LineJoinRound);
                        pn->SetStartCap(LineCapRound);
                        pn->SetEndCap(LineCapRound);
                    }
                    g.DrawPath(&edge, &tp);
                    g.DrawPath(&ink, &tp);
                    tx += 20.f;
                }
                // 2 px black edge, as the formats hint above: white on the yellow card stays readable.
                PathText(g, text, 14.f, Rgba(255, 255, 255), Rgba(0, 0, 0), 2.f,
                         RectF(tx, Y + 366.f, 400.f - (tx - X - 32.f), 20.f), Align::Near, Align::Near, Fit::End);
            }
        }

        if (setup) {
            if (disc_ok) {
                const RectF body = BarButton(g, kPrepare, RectF(X + 132.f, Y + 420.f, 200.f, 44.f), 88.f, true);
                Word(g, words[lang][kWordStart].get(), body.X + body.Width / 2, body.Y + body.Height / 2, true);
            } else {
                targets[kPrepare] = tab_targets[kPrepare] = RectF();
            }
            return;
        }
        // Progress: the logo, grey and see-through, fills with colour from the left; "N%" beside it.
        if (title) {
            const RectF box(X + 52.f, Y + 384.f, 280.f, 120.f);
            const float iw = (float)title->GetWidth(), ih = (float)title->GetHeight();
            const float s = (std::min)(box.Width / iw, box.Height / ih);
            const RectF r(box.X + (box.Width - iw * s) / 2, box.Y + (box.Height - ih * s) / 2, iw * s, ih * s);
            ColorMatrix grey = {{{0.299f * 1.4f, 0.299f * 1.4f, 0.299f * 1.4f, 0, 0},
                                 {0.587f * 1.4f, 0.587f * 1.4f, 0.587f * 1.4f, 0, 0},
                                 {0.114f * 1.4f, 0.114f * 1.4f, 0.114f * 1.4f, 0, 0},
                                 {0, 0, 0, 0.35f, 0},
                                 {0, 0, 0, 0, 1}}};
            ImageAttributes ia;
            ia.SetColorMatrix(&grey);
            g.DrawImage(title.get(), r, 0, 0, iw, ih, UnitPixel, &ia);
            const GraphicsState st = g.Save();
            g.SetClip(RectF(r.X, r.Y, r.Width * pct / 100.f, r.Height));
            g.DrawImage(title.get(), r);
            g.Restore(st);
        }
        const std::wstring text = std::to_wstring(pct);
        float x = X + 52.f + 286.f;
        for (wchar_t c : text + L"%") {
            Image* img = nums[c == L'%' ? 10 : c - L'0'].get();
            if (!img)
                continue;
            Word(g, img, x, Y + 384.f + 60.f, false);
            x += img->GetWidth() / 2.f - 2.f;
        }
    }

    void PaintCard(Graphics& g, float t) {
        int pct = -1;
        if (phase != Phase::Setup) {
            const uint32_t d = done, n = total;
            pct = phase == Phase::Done ? 100 : n ? (int)((float)d * 100.f / (float)n + 0.5f) : 0;
        }
        const size_t key = Signature(true) * 1000003u ^ (size_t)(pct + 1) ^ ((size_t)std::lround(scale * 1000.f) << 40);
        if (!under.bmp || key != card_key) {
            card_key = key;
            for (int i = kLangPrev; i <= kCancel; i++)  // card click targets are set while baking
                targets[i] = tab_targets[i] = RectF();
            Bake(under, [&](Graphics& lg) { CardUnder(lg); });
            Bake(over, [&](Graphics& lg) { CardOver(lg, pct); });
        }
        Blit(g, under, kCard.X - kM, kCard.Y - kM);
        // "HEROES RECOMP" bands (30 %), clipped to the card: top runs right, bottom runs left.
        if (band) {
            const float bw = band->GetWidth() / 2.f, bh = band->GetHeight() / 2.f, tw = bw + 28.f;
            const int pw = (int)std::lround(tw * scale), ph = (int)std::lround(60.f * scale);
            if (!band_tile.bmp || (int)band_tile.bmp->GetWidth() != pw) {
                band_tile.bmp = std::make_unique<Bitmap>(pw, ph, PixelFormat32bppPARGB);
                Graphics tg(band_tile.bmp.get());
                tg.Clear(Color(0, 0, 0, 0));
                tg.SetInterpolationMode(InterpolationModeHighQualityBicubic);
                ColorMatrix a30 = {{{1, 0, 0, 0, 0}, {0, 1, 0, 0, 0}, {0, 0, 1, 0, 0}, {0, 0, 0, 0.3f, 0}, {0, 0, 0, 0, 1}}};
                ImageAttributes ia;
                ia.SetColorMatrix(&a30);
                tg.DrawImage(band.get(), RectF(0, (ph - bh * scale) / 2, bw * scale, bh * scale), 0, 0,
                             (REAL)band->GetWidth(), (REAL)band->GetHeight(), UnitPixel, &ia);
                band_tile.fast.reset();
            }
            const GraphicsState st = g.Save();
            GraphicsPath card;
            RoundRectPath(card, kCard, 12.f);
            g.SetClip(&card, CombineModeIntersect);
            g.SetInterpolationMode(InterpolationModeNearestNeighbor);  // tile is already at device scale
            const float shift = std::fmod(t * 40.f, tw);
            for (int row = 0; row < 2; row++) {
                const float y = kCard.Y + (row == 0 ? 5.f : 451.f);
                for (float x = kCard.X - tw + (row == 0 ? shift : tw - shift); x < kCard.X + kCard.Width; x += tw)
                    g.DrawImage(band_tile.bmp.get(), RectF(x, y, tw, 60.f));
            }
            g.Restore(st);
        }
        Blit(g, over, kCard.X - kM, kCard.Y - kM);
    }

    void Paint(Graphics& g) {
        const float t = Time();
        g.SetSmoothingMode(SmoothingModeAntiAlias);
        g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
        g.SetInterpolationMode(InterpolationModeHighQualityBicubic);

        // Background.
        RECT rc{0, 0, (LONG)kW, (LONG)kH};
        if (!shot)
            GetClientRect(wnd, &rc);
        const RectF view(-ox / scale, -oy / scale, rc.right / scale, rc.bottom / scale);  // visible logical area
        if (bg) {
            const float s = (std::max)(view.Width / bg->GetWidth(), view.Height / bg->GetHeight());  // cover
            const float bw = bg->GetWidth() * s, bh = bg->GetHeight() * s;
            DrawArt(g, 0, bg.get(), RectF(view.X + (view.Width - bw) / 2, view.Y + (view.Height - bh) / 2, bw, bh),
                    L"background.png");
        } else {
            const GraphicsState st = g.Save();
            g.TranslateTransform(view.X, view.Y);
            g.ScaleTransform(view.Width / kW, view.Height / kH);
            DefaultBackground(g, t);
            g.Restore(st);
        }

        // Static logo; floating characters (left): vertical bob only; Sonic (character2) drawn last, on top.
        {
            DrawArt(g, 1, title.get(), kTitleBox,
                    L"title.png");
            const wchar_t* names[3] = {L"character1.png", L"character2.png", L"character3.png"};
            for (int i : {0, 2, 1}) {
                const float dy = std::sin(t * 1.6f + i * 2.1f) * 8.f;
                DrawArt(g, 2 + i, chars[i].get(),
                        RectF(kCharBox[i].X, kCharBox[i].Y + dy, kCharBox[i].Width, kCharBox[i].Height), names[i]);
            }
        }

        PaintCard(g, t);

        // Window chrome.
        IconButton(g, kFullscreen, RectF(kW - 90.f, 10.f, 36.f, 36.f), true, 2.5f,
                   [fs = fullscreen](Graphics& gg, const RectF& r, Pen& p) {
                       // Four corners: pointing out (enter) or in (leave fullscreen).
                       const float cx = r.X + r.Width / 2, cy = r.Y + r.Height / 2, d = 8.f, a = 4.f;
                       for (int sx : {-1, 1})
                           for (int sy : {-1, 1}) {
                               const float px = cx + sx * d, py = cy + sy * d;
                               const float k = fs ? 1.f : -1.f;  // leg direction from the corner
                               PointF pts[3] = {{px + sx * k * a, py}, {px, py}, {px, py + sy * k * a}};
                               if (fs) {
                                   const float ix = cx + sx * (d - a), iy = cy + sy * (d - a);
                                   pts[0] = {ix + sx * a, iy};
                                   pts[1] = {ix, iy};
                                   pts[2] = {ix, iy + sy * a};
                               }
                               gg.DrawLines(&p, pts, 3);
                           }
                   });
        IconButton(g, kClose, RectF(kW - 48.f, 10.f, 36.f, 36.f), true, 2.5f, [](Graphics& gg, const RectF& r, Pen& p) {
            const float cx = r.X + r.Width / 2, cy = r.Y + r.Height / 2, d = 7.5f;
            gg.DrawLine(&p, cx - d, cy - d, cx + d, cy + d);
            gg.DrawLine(&p, cx + d, cy - d, cx - d, cy + d);
        });
    }

    void SetFullscreen(bool on) {
        if (on == fullscreen)
            return;
        fullscreen = on;
        const UINT dpi = GetDpiForWindow(wnd);
        const float base = dpi / 96.f;
        DWORD corner;
        if (on) {
            GetWindowRect(wnd, &windowed);
            MONITORINFO mi{sizeof mi};
            GetMonitorInfoW(MonitorFromWindow(wnd, MONITOR_DEFAULTTONEAREST), &mi);
            const RECT& m = mi.rcMonitor;
            const float mw = float(m.right - m.left), mh = float(m.bottom - m.top);
            scale = (std::min)(mw / kW, mh / kH);
            ox = std::round((mw - kW * scale) / 2);
            oy = std::round((mh - kH * scale) / 2);
            corner = 1;  // DWMWCP_DONOTROUND
            DwmSetWindowAttribute(wnd, 33, &corner, sizeof corner);
            SetWindowPos(wnd, HWND_TOP, m.left, m.top, m.right - m.left, m.bottom - m.top, SWP_FRAMECHANGED);
        } else {
            scale = base;
            ox = oy = 0.f;
            corner = 2;  // DWMWCP_ROUND
            DwmSetWindowAttribute(wnd, 33, &corner, sizeof corner);
            SetWindowPos(wnd, nullptr, windowed.left, windowed.top, windowed.right - windowed.left,
                         windowed.bottom - windowed.top, SWP_NOZORDER | SWP_FRAMECHANGED);
        }
        hover = pressed = kNone;
        last_sig = ~size_t(0);  // full repaint
        InvalidateRect(wnd, nullptr, FALSE);
    }

    void FreeFrame() {
        if (!frame_dc)
            return;
        SelectObject(frame_dc, frame_old);
        DeleteObject(frame_bmp);
        DeleteDC(frame_dc);
        frame_dc = nullptr;
    }

    void OnPaint() {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(wnd, &ps);
        RECT rc;
        GetClientRect(wnd, &rc);
        const int cw = rc.right, ch = rc.bottom;
        bool full = false;
        if (!frame_dc || frame_w != cw || frame_h != ch) {
            FreeFrame();
            frame_dc = CreateCompatibleDC(hdc);
            frame_bmp = CreateCompatibleBitmap(hdc, cw, ch);
            frame_old = SelectObject(frame_dc, frame_bmp);
            frame_w = cw;
            frame_h = ch;
            full = true;
        }
        const size_t sig = Signature();
        // Animated default background or a running export: everything moves.
        full |= sig != last_sig || !bg || phase != Phase::Setup;
        last_sig = sig;
        partial = !full;
        {
            Graphics g(frame_dc);
            if (partial) {  // left art + the card (its bands move)
                g.SetClip(RectF(0, 0, ox + kArtW * scale, (REAL)ch));
                g.SetClip(RectF(ox + (kCard.X - kM) * scale, oy + (kCard.Y - kM) * scale, (kCard.Width + 2 * kM) * scale,
                                (kCard.Height + 2 * kM) * scale),
                          CombineModeUnion);
            }
            g.TranslateTransform(ox, oy);
            g.ScaleTransform(scale, scale);
            Paint(g);
        }
        partial = false;
        BitBlt(hdc, 0, 0, cw, ch, frame_dc, 0, 0, SRCCOPY);
        EndPaint(wnd, &ps);
    }

    static LRESULT CALLBACK Proc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
        auto* self = (Launcher*)GetWindowLongPtrW(h, GWLP_USERDATA);
        if (!self)
            return DefWindowProcW(h, msg, wp, lp);
        switch (msg) {
        case WM_PAINT:
            self->OnPaint();
            return 0;
        case WM_ERASEBKGND:
            return 1;
        case WM_TIMER:
            if (wp == kTimerLaunch) {
                KillTimer(h, kTimerLaunch);
                self->installed = true;
                DestroyWindow(h);
            } else {
                InvalidateRect(h, nullptr, FALSE);
            }
            return 0;
        case WM_NCHITTEST: {
            POINT p{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
            ScreenToClient(h, &p);
            return self->fullscreen || self->HitTest(self->LX(p.x), self->LY(p.y)) != kNone ? HTCLIENT : HTCAPTION;
        }
        case WM_MOUSEMOVE: {
            const Target t = self->HitTest(self->LX(GET_X_LPARAM(lp)), self->LY(GET_Y_LPARAM(lp)));
            if (t != self->hover) {
                self->hover = t;
                SetCursor(LoadCursorW(nullptr, t == kNone ? MAKEINTRESOURCEW(32512) : MAKEINTRESOURCEW(32649)));
            }
            TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, h, 0};
            TrackMouseEvent(&tme);
            return 0;
        }
        case WM_SETCURSOR:
            if (LOWORD(lp) == HTCLIENT) {
                SetCursor(LoadCursorW(nullptr, self->hover == kNone ? MAKEINTRESOURCEW(32512) : MAKEINTRESOURCEW(32649)));
                return TRUE;
            }
            break;
        case WM_MOUSELEAVE:
            self->hover = self->pressed = kNone;
            return 0;
        case WM_LBUTTONDOWN:
            self->pressed = self->hover =
                self->HitTest(self->LX(GET_X_LPARAM(lp)), self->LY(GET_Y_LPARAM(lp)));
            SetCapture(h);
            return 0;
        case WM_LBUTTONUP: {
            ReleaseCapture();
            const Target t = self->HitTest(self->LX(GET_X_LPARAM(lp)), self->LY(GET_Y_LPARAM(lp)));
            const Target p = self->pressed;
            self->pressed = kNone;
            if (t != kNone && t == p)
                self->Activate(t);
            return 0;
        }
        case WM_KEYDOWN:
            if (wp == VK_ESCAPE)
                self->fullscreen ? self->SetFullscreen(false) : self->Close();
            else if (wp == VK_F11)
                self->SetFullscreen(!self->fullscreen);
            else if (wp == VK_RETURN)
                self->disc_ok ? self->Prepare() : self->Activate(kBrowse);
            else if (wp == VK_LEFT)
                self->Activate(kLangPrev);
            else if (wp == VK_RIGHT)
                self->Activate(kLangNext);
            return 0;
        case kMsgWorkerDone:
            self->OnWorkerDone();
            return 0;
        case WM_CLOSE:
            self->Close();
            return 0;
        case WM_DESTROY:
            self->FreeFrame();
            PostQuitMessage(0);
            return 0;
        }
        return DefWindowProcW(h, msg, wp, lp);
    }

    bool Run() {
        using SetCtx = BOOL(WINAPI*)(HANDLE);
        if (auto set = (SetCtx)GetProcAddress(GetModuleHandleW(L"user32.dll"), "SetProcessDpiAwarenessContext"))
            set((HANDLE)-4);  // per-monitor v2 (no-op if already set)
        lang = (std::clamp)(g_settings.language, 0, kLangCount - 1);
        LoadArt(ExeDirectory() / "launcher");
        if (!preset_image.empty())
            image = preset_image;
        SetDiscStatus();
        if (Shot())
            return false;

        WNDCLASSW wc{};
        wc.style = CS_DROPSHADOW;
        wc.lpfnWndProc = Proc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
        wc.hIcon = LoadIconW(wc.hInstance, MAKEINTRESOURCEW(1));
        wc.lpszClassName = L"SonicHeroesLauncher";
        RegisterClassW(&wc);
        const UINT dpi = GetDpiForSystem();
        scale = dpi / 96.f;
        const int w = (int)(kW * scale), hgt = (int)(kH * scale);
        RECT work{};
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
        wnd = CreateWindowExW(WS_EX_APPWINDOW, wc.lpszClassName, L"Sonic Heroes", WS_POPUP | WS_MINIMIZEBOX,
                              work.left + (work.right - work.left - w) / 2,
                              work.top + (work.bottom - work.top - hgt) / 2, w, hgt, nullptr, nullptr, wc.hInstance,
                              nullptr);
        if (!wnd)
            return false;
        SetWindowLongPtrW(wnd, GWLP_USERDATA, (LONG_PTR)this);
        const DWORD corner = 2;  // DWMWCP_ROUND (Windows 11)
        DwmSetWindowAttribute(wnd, 33 /* DWMWA_WINDOW_CORNER_PREFERENCE */, &corner, sizeof corner);
        ShowWindow(wnd, SW_SHOW);
        SetForegroundWindow(wnd);
        SetTimer(wnd, kTimerFrame, 16, nullptr);
        if (!preset_image.empty())
            Prepare();  // no-op unless it's the right disc
        MSG msg;
        while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        if (worker.joinable())
            worker.join();
        return installed;
    }

    static fs::path ExeDirectory() {
        wchar_t buf[MAX_PATH * 4];
        GetModuleFileNameW(nullptr, buf, (DWORD)std::size(buf));
        return fs::path(buf).parent_path();
    }
};

}  // namespace

bool RunInstaller(const fs::path& game_dir, const fs::path& disc) {
    GdiplusStartupInput input;
    ULONG_PTR token = 0;
    if (GdiplusStartup(&token, &input, nullptr) != Ok)
        return false;
    bool installed;
    {
        Launcher launcher;
        launcher.game_dir = game_dir;
        launcher.preset_image = disc;
        installed = launcher.Run();
    }  // artwork (GDI+ objects) released before shutdown
    GdiplusShutdown(token);
    return installed;
}

}  // namespace sh
