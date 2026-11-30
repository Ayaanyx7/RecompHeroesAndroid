// Update window (Linux): a copy of update_window.cpp drawn with SDL3 + ImGui's draw list
// (ui_posix.h). Background update.jpg ("launcher" folder file wins, else Launcher.pak), Nunito
// SemiBold, translucent panel with the new version (a link to its release page), Yes / No / Don't ask
// again, and a language picker (flag, top right) that starts at the game's language. Yes runs the
// update on a worker thread with a spinner; an error stays in the panel (Yes retries).
// Same test hooks: SH_UPDATE_SHOT=png (+ SH_UPDATE_MENU, SH_UPDATE_HOVER, SH_UPDATE_LANG, SH_UPDATE_STATE).
#include "runtime.h"
#include "platform.h"
#include "ui_posix.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

#ifndef SH_VERSION
#define SH_VERSION "0.0.0"
#endif

namespace sh {
namespace {

namespace fs = std::filesystem;
using ui::Align;
using ui::Pt;
using ui::Rect;
using ui::Rgba;

constexpr float kW = 640.f, kH = 444.f;  // logical size of the content (the background's)
constexpr float kBar = 32.f;              // title bar above it (title, minimise, close)
constexpr int kLangs = 5;                 // IPL order: en, de, fr, es, it
const char* const kLangNames[kLangs] = {"English", "Deutsch", "Français", "Español", "Italiano"};

struct Str {
    const char *current, *available, *question, *yes, *no, *never, *downloading, *err_download, *err_damaged, *err_apply;
};
const Str kStr[kLangs] = {
    {"Current:", "New version available", "Update?", "Yes", "No", "Don't ask again", "Downloading update…",
     "The update could not be downloaded.", "The download is damaged.", "The update could not be applied."},
    {"Aktuell:", "Neue Version verfügbar", "Aktualisieren?", "Ja", "Nein", "Nicht mehr fragen", "Update wird heruntergeladen…",
     "Das Update konnte nicht geladen werden.", "Der Download ist beschädigt.", "Das Update konnte nicht installiert werden."},
    {"Actuelle :", "Nouvelle version disponible", "Mettre à jour ?", "Oui", "Non", "Ne plus demander",
     "Téléchargement de la mise à jour…", "Impossible de télécharger la mise à jour.",
     "Le téléchargement est endommagé.", "Impossible d'appliquer la mise à jour."},
    {"Actual:", "Nueva versión disponible", "¿Actualizar?", "Sí", "No", "No preguntar de nuevo", "Descargando actualización…",
     "No se pudo descargar la actualización.", "La descarga está dañada.", "No se pudo aplicar la actualización."},
    {"Attuale:", "Nuova versione disponibile", "Aggiornare?", "Sì", "No", "Non chiedere più", "Download dell'aggiornamento…",
     "Impossibile scaricare l'aggiornamento.", "Il download è danneggiato.", "Impossibile applicare l'aggiornamento."},
};

constexpr ui::Color kLine = Rgba(10, 14, 30, 230);

enum Target { kNone, kYes, kNo, kNever, kLink, kLangBtn, kMin, kClose, kLang0 };  // kLang0 + i: dropdown rows

class UpdateWnd {
public:
    std::string version, url;
    UpdateApply apply;
    bool preview = false;
    int result = 1;

    int Run() {
        lang_ = std::clamp(g_settings.language, 0, kLangs - 1);
        if (const char* shot = std::getenv("SH_UPDATE_SHOT"); shot != nullptr && *shot) {
            // Tests: render offscreen to a PNG and quit (SH_UPDATE_MENU=1 list open, SH_UPDATE_HOVER=n
            // target hovered, SH_UPDATE_LANG=n language, SH_UPDATE_STATE=busy|error).
            if (!c_.OpenOffscreen((int)kW, (int)(kH + kBar)))
                return 1;
            LoadAssets();
            menu_ = std::getenv("SH_UPDATE_MENU") != nullptr;
            if (const char* hv = std::getenv("SH_UPDATE_HOVER")) hover_ = Target(std::atoi(hv));
            if (const char* lg = std::getenv("SH_UPDATE_LANG")) lang_ = std::clamp(std::atoi(lg), 0, kLangs - 1);
            if (const char* st = std::getenv("SH_UPDATE_STATE")) {
                busy_ = std::strcmp(st, "busy") == 0;
                error_ = std::strcmp(st, "error") == 0 ? 1 : 0;
            }
            Paint();
            if (!c_.SavePng(shot))
                Log("update: no se pudo guardar %s (%s)", shot, SDL_GetError());
            return 1;
        }
        if (!c_.OpenWindow("Heroes Recompiled", (int)kW, (int)(kH + kBar)))
            return 1;
        const float cs = SDL_GetDisplayContentScale(SDL_GetDisplayForWindow(c_.Window()));
        if (c_.PixelDensity() < 1.05f && cs > 1.05f)
            SDL_SetWindowSize(c_.Window(), (int)(kW * cs), (int)((kH + kBar) * cs));
        SDL_SetWindowPosition(c_.Window(), SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
        Relayout();
        LoadAssets();
        SDL_SetWindowHitTest(c_.Window(), HitTestCb, this);
        arrow_ = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_DEFAULT);
        hand_ = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_POINTER);
        Paint();
        SDL_ShowWindow(c_.Window());
        SDL_RaiseWindow(c_.Window());
        while (running_) {
            SDL_Event e;
            if (SDL_WaitEventTimeout(&e, busy_ ? 16 : 100)) {
                OnEvent(e);
                while (running_ && SDL_PollEvent(&e))
                    OnEvent(e);
            }
            if (worker_done_) {
                worker_done_ = false;
                if (worker_.joinable())
                    worker_.join();
                busy_ = false;
                if (worker_code_ == 0) {
                    result = 0;
                    running_ = false;
                } else {
                    error_ = worker_code_;
                }
            }
            if (running_)
                Paint();
        }
        if (worker_.joinable())
            worker_.join();
        SDL_SetCursor(SDL_GetDefaultCursor());
        if (arrow_ != nullptr)
            SDL_DestroyCursor(arrow_);
        if (hand_ != nullptr)
            SDL_DestroyCursor(hand_);
        return result;
    }

private:
    ui::Canvas c_;
    float scale_ = 1.f;
    int lang_ = 0;
    bool running_ = true;
    bool menu_ = false;  // language list open
    bool busy_ = false;  // updating
    int error_ = 0;      // last apply error (1 download, 2 damaged, 3 apply)
    Target hover_ = kNone, pressed_ = kNone;
    ui::Image bg_;
    std::thread worker_;
    std::atomic<bool> worker_done_{false};
    std::atomic<int> worker_code_{0};
    std::chrono::steady_clock::time_point t0_ = std::chrono::steady_clock::now();
    SDL_Cursor* arrow_ = nullptr;
    SDL_Cursor* hand_ = nullptr;

    const Str& S() const { return kStr[lang_]; }

    // Layout (logical).
    static Rect Panel() { return {30.f, 206.f, 580.f, 212.f}; }
    static Rect Button(int i) {
        static const float x[3] = {42.f, 204.f, 366.f}, w[3] = {150.f, 150.f, 232.f};
        return {x[i], 356.f, w[i], 48.f};
    }
    static Rect LangBtn() { return {548.f, 10.f, 84.f, 38.f}; }
    static Rect FlagRect() { return {578.f, 12.f, 51.f, 34.f}; }
    static Rect MenuRow(int i) { return {440.f, 54.f + i * 40.f, 192.f, 40.f}; }
    Rect LinkRect() {
        // The version text box (measured) plus room for the icon.
        const float w = c_.Ink(version, 58.f).w;
        return {kW / 2 - w / 2 - 6.f, 252.f, w + 12.f + 34.f, 64.f};
    }
    static Rect MinRect() { return {kW - 92.f, 0.f, 46.f, kBar}; }
    static Rect CloseRect() { return {kW - 46.f, 0.f, 46.f, kBar}; }

    void LoadAssets() {
        std::error_code ec;
        const fs::path dir = plat::ExeDir() / "launcher";
        for (const char* ext : {".png", ".jpg", ".jpeg"}) {
            const fs::path p = dir / (std::string("update") + ext);
            if (fs::exists(p, ec)) {
                ui::LoadImageFile(p, bg_);
                break;
            }
        }
        std::vector<uint8_t> bytes;
        if (!bg_ && (LauncherPakFile("update.jpg", bytes) || LauncherPakFile("update.png", bytes)))
            ui::DecodeImage(bytes, bg_);
        std::vector<uint8_t> ttf;
        LauncherPakFile("Nunito-SemiBold.ttf", ttf);
        std::vector<float> sizes = {14.f, 18.f, 20.f, 21.f, 28.f, 58.f};
        for (float s = 12.f; s <= 25.f; s += 1.f)
            sizes.push_back(s);
        c_.SetFont(std::move(ttf), std::move(sizes));
    }

    // Flags, drawn (3:2).
    void Flag(int lang, const Rect& r) {
        c_.PushClip(r);
        auto band = [&](int i, int n, bool vertical, ui::Color col) {
            if (vertical)
                c_.FillPoly(ui::Canvas::RectPts({r.x + r.w * i / n, r.y, r.w / n + 0.5f, r.h}), col, false);
            else
                c_.FillPoly(ui::Canvas::RectPts({r.x, r.y + r.h * i / n, r.w, r.h / n + 0.5f}), col, false);
        };
        switch (lang) {
        case 0: {  // United Kingdom
            c_.FillPoly(ui::Canvas::RectPts(r), Rgba(1, 33, 105), false);
            const float u = r.h / 30.f;
            for (ui::Color col : {Rgba(255, 255, 255), Rgba(200, 16, 46)}) {
                const float wd = col.r == 255 ? 6.f * u : 2.f * u;
                c_.Line({r.x, r.y}, {r.R(), r.B()}, col, wd);
                c_.Line({r.R(), r.y}, {r.x, r.B()}, col, wd);
            }
            c_.FillPoly(ui::Canvas::RectPts({r.x + r.w / 2 - 5.f * u, r.y, 10.f * u, r.h}), Rgba(255, 255, 255), false);
            c_.FillPoly(ui::Canvas::RectPts({r.x, r.y + r.h / 2 - 5.f * u, r.w, 10.f * u}), Rgba(255, 255, 255), false);
            c_.FillPoly(ui::Canvas::RectPts({r.x + r.w / 2 - 3.f * u, r.y, 6.f * u, r.h}), Rgba(200, 16, 46), false);
            c_.FillPoly(ui::Canvas::RectPts({r.x, r.y + r.h / 2 - 3.f * u, r.w, 6.f * u}), Rgba(200, 16, 46), false);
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
        c_.PopClip();
        c_.Stroke(ui::Canvas::RectPts(r), true, Rgba(0, 0, 0, 90), 1.f);
    }

    void ExternalIcon(float x, float y, float s) {
        // Box open at the top right, arrow out of it.
        const std::vector<std::vector<Pt>> paths = {
            {{x + s * 0.45f, y + s * 0.12f}, {x + s * 0.12f, y + s * 0.12f}, {x + s * 0.12f, y + s * 0.88f},
             {x + s * 0.88f, y + s * 0.88f}, {x + s * 0.88f, y + s * 0.55f}},
            {{x + s * 0.45f, y + s * 0.55f}, {x + s * 0.9f, y + s * 0.1f}},
            {{x + s * 0.6f, y + s * 0.1f}, {x + s * 0.9f, y + s * 0.1f}, {x + s * 0.9f, y + s * 0.4f}}};
        for (const auto& p : paths)
            c_.Stroke(p, false, Rgba(10, 14, 30, 200), s * 0.24f, true);
        for (const auto& p : paths)
            c_.Stroke(p, false, Rgba(255, 255, 255), s * 0.11f, true);
    }

    void DrawButton(int i, const char* label) {
        const Rect r = Button(i);
        const Target t = Target(kYes + i);
        const bool hot = hover_ == t && !busy_, down = pressed_ == t && hot;
        c_.FillRound(r, 12.f, down ? Rgba(255, 255, 255, 90) : hot ? Rgba(255, 255, 255, 55) : Rgba(255, 255, 255, 18));
        c_.StrokeRound(r, 12.f, Rgba(255, 255, 255, busy_ ? 90 : 235), hot ? 3.f : 2.4f);
        float size = 25.f;  // shrunk until the label fits (long ones: "No preguntar de nuevo")
        while (size > 12.f && c_.Ink(label, size).w > r.w - 22.f)
            size -= 1.f;
        c_.Outlined(label, size, r, Rgba(255, 255, 255, busy_ ? 120 : 255), 3.f, kLine);
    }

    void PaintBar() {
        c_.FillRect({0, 0, kW, kBar}, Rgba(14, 20, 40));
        c_.Text("Heroes Recompiled", 14.f, false, Rgba(225, 232, 255), {12.f, 0.f, 300.f, kBar});
        if (hover_ == kMin || hover_ == kClose)
            c_.FillRect(hover_ == kClose ? CloseRect() : MinRect(), hover_ == kClose ? Rgba(196, 43, 28) : Rgba(255, 255, 255, 40));
        const ui::Color pen = Rgba(235, 240, 255);
        const Rect m = MinRect(), cl = CloseRect();
        c_.Line({m.x + 18.f, kBar / 2}, {m.x + 28.f, kBar / 2}, pen, 1.2f);
        c_.Line({cl.x + 18.f, kBar / 2 - 5.f}, {cl.x + 28.f, kBar / 2 + 5.f}, pen, 1.2f);
        c_.Line({cl.x + 28.f, kBar / 2 - 5.f}, {cl.x + 18.f, kBar / 2 + 5.f}, pen, 1.2f);
    }

    void Paint() {
        c_.Begin();
        c_.SetTransform(scale_, 0.f, 0.f);
        PaintBar();
        c_.SetTransform(scale_, 0.f, kBar * scale_);  // content below the bar
        if (bg_)
            c_.DrawImage(bg_, {0, 0, kW, kH});
        else
            c_.FillPolyGrad(ui::Canvas::RectPts({0, 0, kW, kH}), {0, 0}, {0, kH}, Rgba(40, 70, 130), Rgba(120, 150, 200));
        // Installed version, small, top left.
        {
            const char* cur = std::getenv("SH_VERSION_OVERRIDE");
            const std::string line = std::string(S().current) + " " + (cur != nullptr && *cur ? cur : SH_VERSION);
            c_.OutlinedAt(line, 20.f, {12.f, 9.f}, Rgba(255, 255, 255), 3.f, Rgba(10, 14, 30, 220));
        }
        // Panel.
        c_.FillRect(Panel(), Rgba(8, 12, 28, 150));
        c_.Outlined(S().available, 28.f, {30.f, 214.f, 580.f, 40.f}, Rgba(255, 255, 255), 4.f, kLine);
        const Rect link = LinkRect();
        const bool link_hot = hover_ == kLink;
        const Rect vb = c_.Outlined(version, 58.f, {30.f, link.y, 580.f, link.h}, Rgba(255, 255, 255), 4.f, kLine);
        // Always a link: underline and external-link icon (thicker underline on hover).
        c_.Line({vb.x, vb.B() + 4.f}, {vb.R(), vb.B() + 4.f}, Rgba(255, 255, 255), link_hot ? 3.5f : 2.5f);
        ExternalIcon(vb.R() + 10.f, vb.y + 4.f, 22.f);
        if (busy_ || error_ != 0) {
            const char* msg = busy_ ? S().downloading
                              : error_ == 2 ? S().err_damaged
                              : error_ == 3 ? S().err_apply
                                            : S().err_download;
            c_.Outlined(msg, 21.f, {30.f, 316.f, 580.f, 34.f}, busy_ ? Rgba(255, 255, 255) : Rgba(255, 140, 140), 3.f, kLine);
        } else {
            c_.Outlined(S().question, 28.f, {30.f, 314.f, 580.f, 38.f}, Rgba(255, 255, 255), 4.f, kLine);
        }
        if (busy_) {
            const float t = std::chrono::duration<float>(std::chrono::steady_clock::now() - t0_).count();
            c_.Arc({kW / 2 - 18.f, 362.f, 36.f, 36.f}, t * 360.f, 270.f, Rgba(255, 255, 255), 4.f);
        } else {
            DrawButton(0, S().yes);
            DrawButton(1, S().no);
            DrawButton(2, S().never);
        }
        // Language picker.
        if (hover_ == kLangBtn || menu_)
            c_.FillRound(LangBtn(), 8.f, Rgba(255, 255, 255, 40));
        {
            std::vector<Pt> tri = {{556.f, 22.f}, {574.f, 22.f}, {565.f, 34.f}};
            if (menu_)
                tri = {{556.f, 34.f}, {574.f, 34.f}, {565.f, 22.f}};
            c_.Stroke(tri, true, Rgba(10, 14, 30, 200), 3.f, true);
            c_.FillPoly(tri, Rgba(255, 255, 255));
        }
        Flag(lang_, FlagRect());
        if (menu_) {
            const Rect all{MenuRow(0).x, MenuRow(0).y, MenuRow(0).w, MenuRow(0).h * kLangs};
            c_.FillRound(all, 10.f, Rgba(8, 12, 28, 225));
            for (int i = 0; i < kLangs; ++i) {
                const Rect r = MenuRow(i);
                if (hover_ == Target(kLang0 + i) || i == lang_)
                    c_.FillRect({r.x + 4.f, r.y + 2.f, r.w - 8.f, r.h - 4.f},
                                hover_ == Target(kLang0 + i) ? Rgba(255, 255, 255, 50) : Rgba(255, 255, 255, 22));
                Flag(i, {r.x + 12.f, r.y + 9.f, 33.f, 22.f});
                c_.Text(kLangNames[i], 18.f, false, Rgba(255, 255, 255), {r.x + 56.f, r.y, r.w - 60.f, r.h});
            }
        }
        c_.End();
    }

    Target HitTest(float x, float y0) {
        if (y0 < kBar) {
            if (MinRect().Contains(x, y0))
                return kMin;
            if (CloseRect().Contains(x, y0))
                return kClose;
            return kNone;  // the rest of the bar drags the window
        }
        const float y = y0 - kBar;
        if (menu_)
            for (int i = 0; i < kLangs; ++i)
                if (MenuRow(i).Contains(x, y))
                    return Target(kLang0 + i);
        if (LangBtn().Contains(x, y))
            return kLangBtn;
        if (menu_)
            return kNone;
        if (LinkRect().Contains(x, y))
            return kLink;
        if (!busy_)
            for (int i = 0; i < 3; ++i)
                if (Button(i).Contains(x, y))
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
            SDL_MinimizeWindow(c_.Window());
        } else if (t == kClose) {
            if (!busy_) {  // closing = No: the game starts
                result = 1;
                running_ = false;
            }
        } else if (t == kLink) {
            SDL_OpenURL(url.c_str());
        } else if (t == kYes && !busy_) {
            busy_ = true;
            error_ = 0;
            t0_ = std::chrono::steady_clock::now();
            if (worker_.joinable())
                worker_.join();
            worker_done_ = false;
            worker_ = std::thread([this] {
                worker_code_ = apply ? apply() : 0;
                worker_done_ = true;
            });
        } else if ((t == kNo || t == kNever) && !busy_) {
            result = t == kNo ? 1 : 2;
            running_ = false;
        }
    }

    void Relayout() {
        int pw = 0, ph = 0;
        SDL_GetWindowSizeInPixels(c_.Window(), &pw, &ph);
        if (pw > 0)
            scale_ = pw / kW;
    }

    Target TargetAt(float wx, float wy) {
        const float d = c_.PixelDensity();
        return HitTest(wx * d / scale_, wy * d / scale_);
    }

    static SDL_HitTestResult HitTestCb(SDL_Window*, const SDL_Point* p, void* user) {
        auto* self = static_cast<UpdateWnd*>(user);
        return self->TargetAt((float)p->x, (float)p->y) != kNone || self->menu_ ? SDL_HITTEST_NORMAL
                                                                                  : SDL_HITTEST_DRAGGABLE;
    }

    void OnEvent(const SDL_Event& e) {
        switch (e.type) {
        case SDL_EVENT_QUIT:
        case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
            if (!busy_)
                Activate(kNo);
            break;
        case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
        case SDL_EVENT_WINDOW_RESIZED:
            Relayout();
            break;
        case SDL_EVENT_MOUSE_MOTION: {
            const Target t = TargetAt(e.motion.x, e.motion.y);
            if (t != hover_) {
                hover_ = t;
                SDL_SetCursor(t == kNone ? arrow_ : hand_);
            }
            break;
        }
        case SDL_EVENT_WINDOW_MOUSE_LEAVE:
            pressed_ = kNone;
            hover_ = kNone;
            break;
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
            if (e.button.button == SDL_BUTTON_LEFT) {
                pressed_ = TargetAt(e.button.x, e.button.y);
                if (pressed_ == kNone && menu_)
                    menu_ = false;  // click outside the list closes it
            }
            break;
        case SDL_EVENT_MOUSE_BUTTON_UP:
            if (e.button.button == SDL_BUTTON_LEFT) {
                const Target t = TargetAt(e.button.x, e.button.y);
                const Target p = pressed_;
                pressed_ = kNone;
                if (t != kNone && t == p)
                    Activate(t);
            }
            break;
        case SDL_EVENT_KEY_DOWN:
            if (e.key.key == SDLK_ESCAPE)
                menu_ ? (void)(menu_ = false) : Activate(kNo);
            else if (e.key.key == SDLK_RETURN || e.key.key == SDLK_KP_ENTER)
                Activate(kYes);
            break;
        default:
            break;
        }
    }
};

}  // namespace

int UpdateWindow(const std::string& version, const std::string& page_url, UpdateApply apply, bool preview) {
    UpdateWnd w;
    w.version = version;
    w.url = page_url;
    w.apply = std::move(apply);
    w.preview = preview;
    return w.Run();
}

}  // namespace sh
