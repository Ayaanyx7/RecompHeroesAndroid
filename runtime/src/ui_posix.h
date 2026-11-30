// Linux startup windows (launcher, update window): GDI+-like 2D drawing on SDL3 with Dear ImGui's
// draw list (antialiased shapes and text) and an own font atlas (Nunito from Launcher.pak). No ImGui
// context: nothing is shared with the game's renderer, everything is gone once the window closes.
// Coordinates are logical (the Windows layout units); device = logical * scale + (ox, oy).
#pragma once

#include <SDL3/SDL.h>

#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <string>
#include <vector>

struct ImDrawList;
struct ImDrawListSharedData;
struct ImFontAtlas;
struct ImFont;

namespace sh::ui {

struct Color {
    uint8_t r, g, b, a;
};
constexpr Color Rgba(int r, int g, int b, int a = 255) { return {(uint8_t)r, (uint8_t)g, (uint8_t)b, (uint8_t)a}; }

struct Pt {
    float x, y;
};

struct Rect {
    float x = 0, y = 0, w = 0, h = 0;
    float R() const { return x + w; }
    float B() const { return y + h; }
    bool Contains(float px, float py) const { return w > 0 && px >= x && px < x + w && py >= y && py < y + h; }
    Rect Offset(float dx, float dy) const { return {x + dx, y + dy, w, h}; }
};

enum class Align { Near, Center, Far };

// RGBA image (straight alpha) plus a texture pre-scaled to its on-screen pixel size (owned by the
// canvas' renderer: gone with it).
struct Image {
    std::vector<uint8_t> rgba;
    int w = 0, h = 0;
    SDL_Texture* tex = nullptr;
    int tw = 0, th = 0;
    explicit operator bool() const { return w > 0; }
};
bool DecodeImage(const std::vector<uint8_t>& bytes, Image& out);  // PNG or JPEG
bool LoadImageFile(const std::filesystem::path& path, Image& out);

class Canvas {
public:
    Canvas();
    ~Canvas();

    // Visible window (borderless), or offscreen: software renderer on a surface (tests, no display).
    bool OpenWindow(const char* title, int w, int h);
    bool OpenOffscreen(int w, int h);
    SDL_Window* Window() const { return win_; }
    float PixelDensity() const;

    // Font for Text/Outlined; em sizes (logical px) baked into the atlas, others scale the nearest.
    void SetFont(std::vector<uint8_t> ttf, std::vector<float> em_sizes);
    void SetTransform(float scale, float ox, float oy);
    float scale = 1.f, ox = 0.f, oy = 0.f;
    float shape_offset = 0.f;  // GDI+ PixelOffsetModeNone: pixel centres on integers (0.5 shifts shapes)

    void Begin();
    void End();  // renders (and presents a window)
    bool SavePng(const char* path);

    // Shapes. Gradients are linear from p0 (c0) to p1 (c1), clamped.
    void FillPoly(const std::vector<Pt>& pts, Color c, bool aa = true);
    void FillPolyGrad(const std::vector<Pt>& pts, Pt p0, Pt p1, Color c0, Color c1, bool aa = true);
    void FillRect(const Rect& r, Color c) { FillPoly(RectPts(r), c); }
    void FillRound(const Rect& r, float rad, Color c) { FillPoly(RoundPts(r, rad), c); }
    void FillRoundGrad(const Rect& r, float rad, Pt p0, Pt p1, Color c0, Color c1) {
        FillPolyGrad(RoundPts(r, rad), p0, p1, c0, c1);
    }
    void FillRadial(const Rect& ellipse, Color centre, Color edge);  // GDI+ PathGradientBrush on an ellipse
    void Stroke(const std::vector<Pt>& pts, bool closed, Color c, float width, bool round = false);
    void StrokeRound(const Rect& r, float rad, Color c, float width) { Stroke(RoundPts(r, rad), true, c, width); }
    void StrokeDashed(const std::vector<Pt>& pts, Color c, float width, float dash, float gap);
    void Line(Pt a, Pt b, Color c, float width, bool round = false) { Stroke({a, b}, false, c, width, round); }
    void Arc(const Rect& r, float start_deg, float sweep_deg, Color c, float width);  // round caps
    void DrawImage(Image& img, const Rect& r);  // stretched into r, snapped to whole pixels
    void PushClip(const Rect& r);
    void PopClip();

    static std::vector<Pt> RectPts(const Rect& r) { return {{r.x, r.y}, {r.R(), r.y}, {r.R(), r.B()}, {r.x, r.B()}}; }
    std::vector<Pt> RoundPts(const Rect& r, float rad) const;

    // Text like GDI+ DrawString with a layout rectangle (1/6 em side padding, line centred).
    void Text(const std::string& s, float em, bool bold, Color c, const Rect& r, Align h = Align::Near,
              Align v = Align::Center, bool ellipsis = false, bool wrap = false);
    float TextWidth(const std::string& s, float em);  // advance width
    // Ink bounds of s drawn with its line top-left at (0, 0) (GraphicsPath::GetBounds of AddString).
    Rect Ink(const std::string& s, float em);
    // Text filled with an outline (GDI+ path stroked then filled), ink centred in r. Returns its ink.
    Rect Outlined(const std::string& s, float em, const Rect& r, Color fill, float outline, Color line);
    // Same, ink top-left placed so the line top-left is at p (AddString at a point).
    void OutlinedAt(const std::string& s, float em, Pt p, Color fill, float outline, Color line);
    float LineHeight(float em) const { return em * em_to_px_; }

private:
    SDL_Window* win_ = nullptr;
    SDL_Renderer* ren_ = nullptr;
    SDL_Surface* surface_ = nullptr;
    SDL_Texture* font_tex_ = nullptr;
    std::unique_ptr<ImDrawListSharedData> shared_;
    std::unique_ptr<ImDrawList> dl_;
    std::unique_ptr<ImFontAtlas> atlas_;
    std::vector<uint8_t> ttf_;
    std::vector<float> sizes_;
    std::map<float, ImFont*> fonts_;  // logical em -> font baked at em * scale
    float font_scale_ = 0.f;
    float em_to_px_ = 1.f;  // ImGui sizes are ascent - descent; GDI+ sizes are the em
    std::vector<Rect> clips_;

    Pt D(Pt p) const { return {p.x * scale + ox + shape_offset, p.y * scale + oy + shape_offset}; }
    void BuildFonts();
    ImFont* FontFor(float em, float* draw_px);
    void Shade(int from, Pt p0, Pt p1, Color c0, Color c1);
    void DrawRun(const std::string& s, float em, Color c, float x, float y, bool bold);
    std::vector<std::string> Wrap(const std::string& s, float em, float width);
    std::string Ellipsize(const std::string& s, float em, float width);
};

}  // namespace sh::ui
