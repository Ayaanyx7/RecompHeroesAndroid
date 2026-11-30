// Update window (Windows): shown at startup when GitHub has a newer release (updater.cpp).
// Background update.jpg (a "launcher" folder file wins, else Launcher.pak), Nunito SemiBold
// (Launcher.pak), translucent panel with the new version (a link to its release page), Yes / No /
// Don't ask again, and a language picker (flag, top right) that starts at the game's language.
// Yes runs the update on a worker thread with a spinner; an error stays in the panel (Yes retries).
#include "runtime.h"

#include <windows.h>
#include <windowsx.h>
#include <dwmapi.h>
#include <objidl.h>
#include <gdiplus.h>
#include <shellapi.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#ifndef SH_VERSION
#define SH_VERSION "0.0.0"
#endif

namespace sh {
namespace {

using namespace Gdiplus;
namespace fs = std::filesystem;

constexpr float kW = 640.f, kH = 444.f;  // logical size of the content (the background's), scaled by DPI
constexpr float kBar = 32.f;              // title bar above it (title, minimise, close)
constexpr int kLangs = 5;                 // IPL order: en, de, fr, es, it
const wchar_t* const kLangNames[kLangs] = {L"English", L"Deutsch", L"Français", L"Español", L"Italiano"};

struct Str {
    const wchar_t *current, *available, *question, *yes, *no, *never, *downloading, *err_download, *err_damaged, *err_apply;
};
const Str kStr[kLangs] = {
    {L"Current:", L"New version available", L"Update?", L"Yes", L"No", L"Don't ask again", L"Downloading update…",
     L"The update could not be downloaded.", L"The download is damaged.", L"The update could not be applied."},
    {L"Aktuell:", L"Neue Version verfügbar", L"Aktualisieren?", L"Ja", L"Nein", L"Nicht mehr fragen", L"Update wird heruntergeladen…",
     L"Das Update konnte nicht geladen werden.", L"Der Download ist beschädigt.", L"Das Update konnte nicht installiert werden."},
    {L"Actuelle :", L"Nouvelle version disponible", L"Mettre à jour ?", L"Oui", L"Non", L"Ne plus demander",
     L"Téléchargement de la mise à jour…", L"Impossible de télécharger la mise à jour.",
     L"Le téléchargement est endommagé.", L"Impossible d'appliquer la mise à jour."},
    {L"Actual:", L"Nueva versión disponible", L"¿Actualizar?", L"Sí", L"No", L"No preguntar de nuevo", L"Descargando actualización…",
     L"No se pudo descargar la actualización.", L"La descarga está dañada.", L"No se pudo aplicar la actualización."},
    {L"Attuale:", L"Nuova versione disponibile", L"Aggiornare?", L"Sì", L"No", L"Non chiedere più", L"Download dell'aggiornamento…",
     L"Impossibile scaricare l'aggiornamento.", L"Il download è danneggiato.", L"Impossibile applicare l'aggiornamento."},
};

Color Rgba(int r, int g, int b, int a = 255) { return Color((BYTE)a, (BYTE)r, (BYTE)g, (BYTE)b); }

void RoundPath(GraphicsPath& p, const RectF& r, float rad) {
    const float d = rad * 2.f;
    p.AddArc(r.X, r.Y, d, d, 180.f, 90.f);
    p.AddArc(r.X + r.Width - d, r.Y, d, d, 270.f, 90.f);
    p.AddArc(r.X + r.Width - d, r.Y + r.Height - d, d, d, 0.f, 90.f);
    p.AddArc(r.X, r.Y + r.Height - d, d, d, 90.f, 90.f);
    p.CloseFigure();
}

// GDI+ image from bytes (the stream lives as long as the image).
std::unique_ptr<Image> ImageFromBytes(const std::vector<uint8_t>& bytes) {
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
    auto img = std::unique_ptr<Image>(new Bitmap(stream));
    stream->Release();
    if (img->GetLastStatus() != Ok)
        return nullptr;
    return img;
}

// Flags, drawn (3:2).
void Flag(Graphics& g, int lang, const RectF& r) {
    GraphicsState st = g.Save();
    g.SetClip(r);
    auto band = [&](int i, int n, bool vertical, const Color& c) {
        SolidBrush b(c);
        if (vertical)
            g.FillRectangle(&b, RectF(r.X + r.Width * i / n, r.Y, r.Width / n + 0.5f, r.Height));
        else
            g.FillRectangle(&b, RectF(r.X, r.Y + r.Height * i / n, r.Width, r.Height / n + 0.5f));
    };
    switch (lang) {
    case 0: {  // United Kingdom
        SolidBrush blue(Rgba(1, 33, 105));
        g.FillRectangle(&blue, r);
        const float u = r.Height / 30.f;
        Pen wdiag(Rgba(255, 255, 255), 6.f * u), rdiag(Rgba(200, 16, 46), 2.f * u);
        g.DrawLine(&wdiag, r.X, r.Y, r.X + r.Width, r.Y + r.Height);
        g.DrawLine(&wdiag, r.X + r.Width, r.Y, r.X, r.Y + r.Height);
        g.DrawLine(&rdiag, r.X, r.Y, r.X + r.Width, r.Y + r.Height);
        g.DrawLine(&rdiag, r.X + r.Width, r.Y, r.X, r.Y + r.Height);
        SolidBrush w(Rgba(255, 255, 255)), red(Rgba(200, 16, 46));
        g.FillRectangle(&w, RectF(r.X + r.Width / 2 - 5.f * u, r.Y, 10.f * u, r.Height));
        g.FillRectangle(&w, RectF(r.X, r.Y + r.Height / 2 - 5.f * u, r.Width, 10.f * u));
        g.FillRectangle(&red, RectF(r.X + r.Width / 2 - 3.f * u, r.Y, 6.f * u, r.Height));
        g.FillRectangle(&red, RectF(r.X, r.Y + r.Height / 2 - 3.f * u, r.Width, 6.f * u));
        break;
    }
    case 1:
        band(0, 3, false, Rgba(0, 0, 0));
        band(1, 3, false, Rgba(221, 0, 0));
        band(2, 3, false, Rgba(255, 206, 0));
        break;
    case 2:
        band(0, 3, true, Rgba(0, 35, 149));
        band(1, 3, true, Rgba(255, 255, 255));
        band(2, 3, true, Rgba(237, 41, 57));
        break;
    case 3:
        band(0, 4, false, Rgba(170, 21, 27));
        band(1, 4, false, Rgba(241, 191, 0));
        band(2, 4, false, Rgba(241, 191, 0));
        band(3, 4, false, Rgba(170, 21, 27));
        break;
    default:
        band(0, 3, true, Rgba(0, 146, 70));
        band(1, 3, true, Rgba(255, 255, 255));
        band(2, 3, true, Rgba(206, 43, 55));
        break;
    }
    g.Restore(st);
    Pen edge(Rgba(0, 0, 0, 90), 1.f);
    g.DrawRectangle(&edge, r);
}

enum Target { kNone, kYes, kNo, kNever, kLink, kLangBtn, kMin, kClose, kLang0 };  // kLang0 + i: dropdown rows

class UpdateWnd {
public:
    std::wstring version, url;
    UpdateApply apply;
    bool preview = false;
    int result = 1;

    int Run() {
        using SetCtx = BOOL(WINAPI*)(HANDLE);
        if (auto set = (SetCtx)GetProcAddress(GetModuleHandleW(L"user32.dll"), "SetProcessDpiAwarenessContext"))
            set((HANDLE)-4);
        lang_ = std::clamp(g_settings.language, 0, kLangs - 1);
        LoadAssets();
        if (const char* shot = std::getenv("SH_UPDATE_SHOT"); shot != nullptr && *shot) {
            // Tests: render offscreen to a PNG and quit (SH_UPDATE_MENU=1 list open, SH_UPDATE_HOVER=n
            // target hovered, SH_UPDATE_LANG=n language, SH_UPDATE_STATE=busy|error).
            scale_ = 1.f;
            menu_ = std::getenv("SH_UPDATE_MENU") != nullptr;
            if (const char* hv = std::getenv("SH_UPDATE_HOVER")) hover_ = Target(std::atoi(hv));
            if (const char* lg = std::getenv("SH_UPDATE_LANG")) lang_ = std::clamp(std::atoi(lg), 0, kLangs - 1);
            if (const char* st = std::getenv("SH_UPDATE_STATE")) {
                busy_ = std::strcmp(st, "busy") == 0;
                error_ = std::strcmp(st, "error") == 0 ? 1 : 0;
            }
            Bitmap bmp((INT)kW, (INT)(kH + kBar), PixelFormat32bppARGB);
            {
                Graphics g(&bmp);
                Paint(g);
            }
            CLSID png{};
            UINT n = 0, size = 0;
            GetImageEncodersSize(&n, &size);
            std::vector<uint8_t> buf(size);
            auto* enc = reinterpret_cast<ImageCodecInfo*>(buf.data());
            GetImageEncoders(n, size, enc);
            for (UINT i = 0; i < n; ++i)
                if (std::wcscmp(enc[i].MimeType, L"image/png") == 0)
                    png = enc[i].Clsid;
            const std::string path = shot;
            bmp.Save(std::wstring(path.begin(), path.end()).c_str(), &png, nullptr);
            return 1;
        }
        WNDCLASSW wc{};
        wc.style = CS_DROPSHADOW;
        wc.lpfnWndProc = Proc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
        wc.hIcon = LoadIconW(wc.hInstance, MAKEINTRESOURCEW(1));
        wc.lpszClassName = L"SonicHeroesUpdate";
        RegisterClassW(&wc);
        scale_ = GetDpiForSystem() / 96.f;
        const int w = (int)(kW * scale_), h = (int)((kH + kBar) * scale_);
        RECT work{};
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
        wnd_ = CreateWindowExW(WS_EX_APPWINDOW, wc.lpszClassName, L"Heroes Recompiled", WS_POPUP | WS_MINIMIZEBOX,
                               work.left + (work.right - work.left - w) / 2, work.top + (work.bottom - work.top - h) / 2,
                               w, h, nullptr, nullptr, wc.hInstance, nullptr);
        if (!wnd_)
            return 1;
        SetWindowLongPtrW(wnd_, GWLP_USERDATA, (LONG_PTR)this);
        const DWORD corner = 2;  // DWMWCP_ROUND
        DwmSetWindowAttribute(wnd_, 33, &corner, sizeof corner);
        ShowWindow(wnd_, SW_SHOW);
        SetForegroundWindow(wnd_);
        MSG msg;
        while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        if (worker_.joinable())
            worker_.join();
        return result;
    }

private:
    static constexpr UINT kMsgDone = WM_APP + 1;
    static constexpr UINT_PTR kTimerSpin = 1;

    HWND wnd_ = nullptr;
    float scale_ = 1.f;
    int lang_ = 0;
    bool menu_ = false;      // language list open
    bool busy_ = false;      // updating
    int error_ = 0;          // last apply error (1 download, 2 damaged, 3 apply)
    Target hover_ = kNone, pressed_ = kNone;
    std::unique_ptr<Image> bg_;
    std::unique_ptr<PrivateFontCollection> fonts_;
    std::vector<uint8_t> font_bytes_;
    std::thread worker_;
    std::chrono::steady_clock::time_point t0_ = std::chrono::steady_clock::now();

    const Str& S() const { return kStr[lang_]; }

    // Layout (logical).
    static RectF Panel() { return RectF(30.f, 206.f, 580.f, 212.f); }
    static RectF Button(int i) {
        static const float x[3] = {42.f, 204.f, 366.f}, w[3] = {150.f, 150.f, 232.f};
        return RectF(x[i], 356.f, w[i], 48.f);
    }
    static RectF LangBtn() { return RectF(548.f, 10.f, 84.f, 38.f); }
    static RectF FlagRect() { return RectF(578.f, 12.f, 51.f, 34.f); }
    static RectF MenuRow(int i) { return RectF(440.f, 54.f + i * 40.f, 192.f, 40.f); }
    RectF LinkRect() const {
        // The version text box (measured) plus room for the icon.
        const float w = TextWidth(version, 58.f);
        return RectF(kW / 2 - w / 2 - 6.f, 252.f, w + 12.f + 34.f, 64.f);
    }

    void LoadAssets() {
        std::error_code ec;
        wchar_t buf[MAX_PATH * 4];
        GetModuleFileNameW(nullptr, buf, (DWORD)std::size(buf));
        const fs::path dir = fs::path(buf).parent_path() / "launcher";
        for (const wchar_t* ext : {L".png", L".jpg", L".jpeg"}) {
            const fs::path p = dir / (std::wstring(L"update") + ext);
            if (fs::exists(p, ec)) {
                bg_.reset(Image::FromFile(p.c_str()));
                if (bg_ && bg_->GetLastStatus() != Ok)
                    bg_.reset();
                break;
            }
        }
        std::vector<uint8_t> bytes;
        if (!bg_ && (LauncherPakFile("update.jpg", bytes) || LauncherPakFile("update.png", bytes)))
            bg_ = ImageFromBytes(bytes);
        if (LauncherPakFile("Nunito-SemiBold.ttf", font_bytes_) && !font_bytes_.empty()) {
            fonts_ = std::make_unique<PrivateFontCollection>();
            fonts_->AddMemoryFont(font_bytes_.data(), (INT)font_bytes_.size());
        }
    }

    std::unique_ptr<FontFamily> Family() const {
        if (fonts_ && fonts_->GetFamilyCount() > 0) {
            auto fam = std::make_unique<FontFamily>();
            INT found = 0;
            fonts_->GetFamilies(1, fam.get(), &found);
            if (found == 1)
                return fam;
        }
        return std::make_unique<FontFamily>(L"Segoe UI");
    }

    float TextWidth(const std::wstring& s, float size) const {
        auto fam = Family();
        GraphicsPath p;
        StringFormat fmt(StringFormat::GenericTypographic());
        p.AddString(s.c_str(), (INT)s.size(), fam.get(), FontStyleRegular, size, PointF(0, 0), &fmt);
        RectF b;
        p.GetBounds(&b);
        return b.Width;
    }

    // White text with a dark outline, centred in r. Returns the drawn bounds.
    RectF Outlined(Graphics& g, const std::wstring& s, float size, const RectF& r, const Color& fill = Rgba(255, 255, 255),
                   float outline = 4.f) const {
        auto fam = Family();
        GraphicsPath p;
        StringFormat fmt(StringFormat::GenericTypographic());
        fmt.SetFormatFlags(StringFormatFlagsNoWrap);
        p.AddString(s.c_str(), (INT)s.size(), fam.get(), FontStyleRegular, size, PointF(0, 0), &fmt);
        RectF b;
        p.GetBounds(&b);
        Matrix m;
        m.Translate(r.X + (r.Width - b.Width) / 2 - b.X, r.Y + (r.Height - b.Height) / 2 - b.Y);
        p.Transform(&m);
        Pen pen(Rgba(10, 14, 30, 230), outline);
        pen.SetLineJoin(LineJoinRound);
        g.DrawPath(&pen, &p);
        SolidBrush br(fill);
        g.FillPath(&br, &p);
        p.GetBounds(&b);
        return b;
    }

    void ExternalIcon(Graphics& g, float x, float y, float s) {
        // Box open at the top right, arrow out of it.
        Pen pen(Rgba(255, 255, 255), s * 0.11f);
        pen.SetLineJoin(LineJoinRound);
        pen.SetStartCap(LineCapRound);
        pen.SetEndCap(LineCapRound);
        Pen shadow(Rgba(10, 14, 30, 200), s * 0.24f);
        shadow.SetLineJoin(LineJoinRound);
        shadow.SetStartCap(LineCapRound);
        shadow.SetEndCap(LineCapRound);
        GraphicsPath box;
        box.AddLine(x + s * 0.45f, y + s * 0.12f, x + s * 0.12f, y + s * 0.12f);
        box.AddLine(x + s * 0.12f, y + s * 0.12f, x + s * 0.12f, y + s * 0.88f);
        box.AddLine(x + s * 0.12f, y + s * 0.88f, x + s * 0.88f, y + s * 0.88f);
        box.AddLine(x + s * 0.88f, y + s * 0.88f, x + s * 0.88f, y + s * 0.55f);
        GraphicsPath arrow;
        arrow.AddLine(x + s * 0.45f, y + s * 0.55f, x + s * 0.9f, y + s * 0.1f);
        GraphicsPath head;
        head.AddLine(x + s * 0.6f, y + s * 0.1f, x + s * 0.9f, y + s * 0.1f);
        head.AddLine(x + s * 0.9f, y + s * 0.1f, x + s * 0.9f, y + s * 0.4f);
        for (GraphicsPath* p : {&box, &arrow, &head})
            g.DrawPath(&shadow, p);
        for (GraphicsPath* p : {&box, &arrow, &head})
            g.DrawPath(&pen, p);
    }

    void DrawButton(Graphics& g, int i, const wchar_t* label) {
        const RectF r = Button(i);
        const Target t = Target(kYes + i);
        const bool hot = hover_ == t && !busy_, down = pressed_ == t && hot;
        GraphicsPath p;
        RoundPath(p, r, 12.f);
        SolidBrush fill(down ? Rgba(255, 255, 255, 90) : hot ? Rgba(255, 255, 255, 55) : Rgba(255, 255, 255, 18));
        g.FillPath(&fill, &p);
        Pen edge(Rgba(255, 255, 255, busy_ ? 90 : 235), hot ? 3.f : 2.4f);
        g.DrawPath(&edge, &p);
        float size = 25.f;  // shrunk until the label fits (long ones: "No preguntar de nuevo")
        while (size > 12.f && TextWidth(label, size) > r.Width - 22.f)
            size -= 1.f;
        Outlined(g, label, size, r, Rgba(255, 255, 255, busy_ ? 120 : 255), 3.f);
    }

    static RectF MinRect() { return RectF(kW - 92.f, 0.f, 46.f, kBar); }
    static RectF CloseRect() { return RectF(kW - 46.f, 0.f, 46.f, kBar); }

    void PaintBar(Graphics& g) {
        SolidBrush bar(Rgba(14, 20, 40));
        g.FillRectangle(&bar, RectF(0, 0, kW, kBar));
        auto fam = Family();
        Font f(fam.get(), 14.f, FontStyleRegular, UnitPixel);
        SolidBrush w(Rgba(225, 232, 255));
        StringFormat fmt;
        fmt.SetLineAlignment(StringAlignmentCenter);
        g.DrawString(L"Heroes Recompiled", -1, &f, RectF(12.f, 0.f, 300.f, kBar), &fmt, &w);
        if (hover_ == kMin || hover_ == kClose) {
            SolidBrush hl(hover_ == kClose ? Rgba(196, 43, 28) : Rgba(255, 255, 255, 40));
            g.FillRectangle(&hl, hover_ == kClose ? CloseRect() : MinRect());
        }
        Pen pen(Rgba(235, 240, 255), 1.2f);
        const RectF m = MinRect(), c = CloseRect();
        g.DrawLine(&pen, m.X + 18.f, kBar / 2, m.X + 28.f, kBar / 2);
        g.DrawLine(&pen, c.X + 18.f, kBar / 2 - 5.f, c.X + 28.f, kBar / 2 + 5.f);
        g.DrawLine(&pen, c.X + 28.f, kBar / 2 - 5.f, c.X + 18.f, kBar / 2 + 5.f);
    }

    void Paint(Graphics& g) {
        g.SetSmoothingMode(SmoothingModeAntiAlias);
        g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
        g.SetInterpolationMode(InterpolationModeHighQualityBicubic);
        g.SetPixelOffsetMode(PixelOffsetModeHalf);
        PaintBar(g);
        g.TranslateTransform(0.f, kBar);  // content below the bar
        if (bg_) {
            g.DrawImage(bg_.get(), RectF(0, 0, kW, kH));
        } else {
            LinearGradientBrush sky(PointF(0, 0), PointF(0, kH), Rgba(40, 70, 130), Rgba(120, 150, 200));
            g.FillRectangle(&sky, RectF(0, 0, kW, kH));
        }
        // Installed version, small, top left.
        {
            const char* cur = std::getenv("SH_VERSION_OVERRIDE");
            std::string v = cur != nullptr && *cur ? cur : SH_VERSION;
            const std::wstring line = std::wstring(S().current) + L" " + std::wstring(v.begin(), v.end());
            auto fam = Family();
            GraphicsPath tp;
            StringFormat fmt(StringFormat::GenericTypographic());
            tp.AddString(line.c_str(), (INT)line.size(), fam.get(), FontStyleRegular, 20.f, PointF(12.f, 9.f), &fmt);
            Pen pen(Rgba(10, 14, 30, 220), 3.f);
            pen.SetLineJoin(LineJoinRound);
            g.DrawPath(&pen, &tp);
            SolidBrush w(Rgba(255, 255, 255));
            g.FillPath(&w, &tp);
        }
        // Panel.
        SolidBrush panel(Rgba(8, 12, 28, 150));
        g.FillRectangle(&panel, Panel());
        Outlined(g, S().available, 28.f, RectF(30.f, 214.f, 580.f, 40.f));
        const RectF link = LinkRect();
        const bool link_hot = hover_ == kLink;
        const RectF vb = Outlined(g, version, 58.f, RectF(30.f, link.Y, 580.f, link.Height));
        {  // always a link: underline and external-link icon (thicker underline on hover)
            Pen underline(Rgba(255, 255, 255), link_hot ? 3.5f : 2.5f);
            g.DrawLine(&underline, vb.X, vb.GetBottom() + 4.f, vb.GetRight(), vb.GetBottom() + 4.f);
            ExternalIcon(g, vb.GetRight() + 10.f, vb.Y + 4.f, 22.f);
        }
        if (busy_ || error_ != 0) {
            const wchar_t* msg = busy_ ? S().downloading
                                 : error_ == 2 ? S().err_damaged
                                 : error_ == 3 ? S().err_apply
                                               : S().err_download;
            Outlined(g, msg, 21.f, RectF(30.f, 316.f, 580.f, 34.f), busy_ ? Rgba(255, 255, 255) : Rgba(255, 140, 140), 3.f);
        } else {
            Outlined(g, S().question, 28.f, RectF(30.f, 314.f, 580.f, 38.f));
        }
        if (busy_) {
            const float t = std::chrono::duration<float>(std::chrono::steady_clock::now() - t0_).count();
            Pen arc(Rgba(255, 255, 255), 4.f);
            arc.SetStartCap(LineCapRound);
            arc.SetEndCap(LineCapRound);
            g.DrawArc(&arc, RectF(kW / 2 - 18.f, 362.f, 36.f, 36.f), t * 360.f, 270.f);
        } else {
            DrawButton(g, 0, S().yes);
            DrawButton(g, 1, S().no);
            DrawButton(g, 2, S().never);
        }
        // Language picker.
        const RectF lb = LangBtn();
        if (hover_ == kLangBtn || menu_) {
            GraphicsPath p;
            RoundPath(p, lb, 8.f);
            SolidBrush hl(Rgba(255, 255, 255, 40));
            g.FillPath(&hl, &p);
        }
        {
            PointF tri[3] = {PointF(556.f, 22.f), PointF(574.f, 22.f), PointF(565.f, 34.f)};
            if (menu_) {
                tri[0] = PointF(556.f, 34.f);
                tri[1] = PointF(574.f, 34.f);
                tri[2] = PointF(565.f, 22.f);
            }
            Pen sh(Rgba(10, 14, 30, 200), 3.f);
            sh.SetLineJoin(LineJoinRound);
            g.DrawPolygon(&sh, tri, 3);
            SolidBrush w(Rgba(255, 255, 255));
            g.FillPolygon(&w, tri, 3);
        }
        Flag(g, lang_, FlagRect());
        if (menu_) {
            const RectF all(MenuRow(0).X, MenuRow(0).Y, MenuRow(0).Width, MenuRow(0).Height * kLangs);
            GraphicsPath p;
            RoundPath(p, all, 10.f);
            SolidBrush bgm(Rgba(8, 12, 28, 225));
            g.FillPath(&bgm, &p);
            for (int i = 0; i < kLangs; ++i) {
                const RectF r = MenuRow(i);
                if (hover_ == Target(kLang0 + i) || i == lang_) {
                    SolidBrush hl(hover_ == Target(kLang0 + i) ? Rgba(255, 255, 255, 50) : Rgba(255, 255, 255, 22));
                    g.FillRectangle(&hl, RectF(r.X + 4.f, r.Y + 2.f, r.Width - 8.f, r.Height - 4.f));
                }
                Flag(g, i, RectF(r.X + 12.f, r.Y + 9.f, 33.f, 22.f));
                auto fam = Family();
                Font f(fam.get(), 18.f, FontStyleRegular, UnitPixel);
                SolidBrush w(Rgba(255, 255, 255));
                StringFormat fmt;
                fmt.SetLineAlignment(StringAlignmentCenter);
                g.DrawString(kLangNames[i], -1, &f, RectF(r.X + 56.f, r.Y, r.Width - 60.f, r.Height), &fmt, &w);
            }
        }
    }

    Target HitTest(float x, float y0) const {
        if (y0 < kBar) {
            if (MinRect().Contains(PointF(x, y0)))
                return kMin;
            if (CloseRect().Contains(PointF(x, y0)))
                return kClose;
            return kNone;  // the rest of the bar drags the window
        }
        const float y = y0 - kBar;
        const PointF p(x, y);
        if (menu_) {
            for (int i = 0; i < kLangs; ++i)
                if (MenuRow(i).Contains(p))
                    return Target(kLang0 + i);
        }
        if (LangBtn().Contains(p))
            return kLangBtn;
        if (menu_)
            return kNone;
        if (LinkRect().Contains(p))
            return kLink;
        if (!busy_)
            for (int i = 0; i < 3; ++i)
                if (Button(i).Contains(p))
                    return Target(kYes + i);
        return kNone;
    }

    void Activate(Target t) {
        if (t >= kLang0) {
            lang_ = t - kLang0;
            menu_ = false;
            g_settings.language = lang_;  // the game's language too
            if (!preview)
                SettingsSave();
        } else if (t == kLangBtn) {
            menu_ = !menu_;
        } else if (t == kMin) {
            ShowWindow(wnd_, SW_MINIMIZE);
        } else if (t == kClose) {
            if (!busy_) {  // closing = No: the game starts
                result = 1;
                DestroyWindow(wnd_);
                return;
            }
        } else if (t == kLink) {
            ShellExecuteW(nullptr, L"open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        } else if (t == kYes && !busy_) {
            busy_ = true;
            error_ = 0;
            t0_ = std::chrono::steady_clock::now();
            SetTimer(wnd_, kTimerSpin, 16, nullptr);
            if (worker_.joinable())
                worker_.join();
            worker_ = std::thread([this] {
                const int code = apply ? apply() : 0;
                PostMessageW(wnd_, kMsgDone, (WPARAM)code, 0);
            });
        } else if ((t == kNo || t == kNever) && !busy_) {
            result = t == kNo ? 1 : 2;
            DestroyWindow(wnd_);
        }
        InvalidateRect(wnd_, nullptr, FALSE);
    }

    float LX(int px) const { return px / scale_; }
    float LY(int py) const { return py / scale_; }

    void OnPaint() {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(wnd_, &ps);
        RECT rc;
        GetClientRect(wnd_, &rc);
        HDC mem = CreateCompatibleDC(hdc);
        HBITMAP bmp = CreateCompatibleBitmap(hdc, rc.right, rc.bottom);
        HGDIOBJ old = SelectObject(mem, bmp);
        {
            Graphics g(mem);
            g.ScaleTransform(scale_, scale_);
            Paint(g);
        }
        BitBlt(hdc, 0, 0, rc.right, rc.bottom, mem, 0, 0, SRCCOPY);
        SelectObject(mem, old);
        DeleteObject(bmp);
        DeleteDC(mem);
        EndPaint(wnd_, &ps);
    }

    void SetHover(Target t) {
        if (t == hover_)
            return;
        hover_ = t;
        InvalidateRect(wnd_, nullptr, FALSE);
    }

    static LRESULT CALLBACK Proc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
        auto* self = (UpdateWnd*)GetWindowLongPtrW(h, GWLP_USERDATA);
        if (!self)
            return DefWindowProcW(h, msg, wp, lp);
        switch (msg) {
        case WM_PAINT:
            self->OnPaint();
            return 0;
        case WM_ERASEBKGND:
            return 1;
        case WM_TIMER:
            InvalidateRect(h, nullptr, FALSE);
            return 0;
        case WM_NCHITTEST: {
            POINT p{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
            ScreenToClient(h, &p);
            return self->HitTest(self->LX(p.x), self->LY(p.y)) != kNone || self->menu_ ? HTCLIENT : HTCAPTION;
        }
        case WM_MOUSEMOVE: {
            self->SetHover(self->HitTest(self->LX(GET_X_LPARAM(lp)), self->LY(GET_Y_LPARAM(lp))));
            TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, h, 0};
            TrackMouseEvent(&tme);
            return 0;
        }
        case WM_SETCURSOR:
            if (LOWORD(lp) == HTCLIENT) {
                SetCursor(LoadCursorW(nullptr, self->hover_ == kNone ? MAKEINTRESOURCEW(32512) : MAKEINTRESOURCEW(32649)));
                return TRUE;
            }
            break;
        case WM_MOUSELEAVE:
            self->pressed_ = kNone;
            self->SetHover(kNone);
            return 0;
        case WM_LBUTTONDOWN:
            self->pressed_ = self->HitTest(self->LX(GET_X_LPARAM(lp)), self->LY(GET_Y_LPARAM(lp)));
            if (self->pressed_ == kNone && self->menu_) {
                self->menu_ = false;  // click outside the list closes it
                InvalidateRect(h, nullptr, FALSE);
            }
            SetCapture(h);
            InvalidateRect(h, nullptr, FALSE);
            return 0;
        case WM_LBUTTONUP: {
            ReleaseCapture();
            const Target t = self->HitTest(self->LX(GET_X_LPARAM(lp)), self->LY(GET_Y_LPARAM(lp)));
            const Target p = self->pressed_;
            self->pressed_ = kNone;
            if (t != kNone && t == p)
                self->Activate(t);
            InvalidateRect(h, nullptr, FALSE);
            return 0;
        }
        case WM_KEYDOWN:
            if (wp == VK_ESCAPE)
                self->menu_ ? (void)(self->menu_ = false, InvalidateRect(h, nullptr, FALSE)) : self->Activate(kNo);
            else if (wp == VK_RETURN)
                self->Activate(kYes);
            return 0;
        case kMsgDone:
            KillTimer(h, kTimerSpin);
            self->busy_ = false;
            if (wp == 0) {
                self->result = 0;
                DestroyWindow(h);
            } else {
                self->error_ = (int)wp;
                InvalidateRect(h, nullptr, FALSE);
            }
            return 0;
        case WM_CLOSE:
            if (!self->busy_)
                self->Activate(kNo);
            return 0;
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
        }
        return DefWindowProcW(h, msg, wp, lp);
    }
};

std::wstring WidenUtf8(const std::string& s) {
    if (s.empty())
        return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    std::wstring w(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), w.data(), n);
    return w;
}

}  // namespace

int UpdateWindow(const std::string& version, const std::string& page_url, UpdateApply apply, bool preview) {
    GdiplusStartupInput input;
    ULONG_PTR token = 0;
    if (GdiplusStartup(&token, &input, nullptr) != Ok)
        return 1;
    int result;
    {
        UpdateWnd w;
        w.version = WidenUtf8(version);
        w.url = WidenUtf8(page_url);
        w.apply = std::move(apply);
        w.preview = preview;
        result = w.Run();
    }
    GdiplusShutdown(token);
    return result;
}

}  // namespace sh
