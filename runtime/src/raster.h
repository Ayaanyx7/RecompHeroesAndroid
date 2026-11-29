// Minimal anti-aliased 2D fill (polygons, ellipses, rectangles under an affine transform) into an
// RGBA8 buffer, for art drawn at run time where Windows uses GDI+ (Linux build).
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <utility>
#include <vector>

namespace sh::raster {

struct Canvas {
    int w = 0, h = 0;
    std::vector<uint8_t> rgba;  // non-premultiplied
    float m[6] = {1, 0, 0, 1, 0, 0};  // x' = m0 x + m2 y + m4, y' = m1 x + m3 y + m5

    Canvas(int width, int height, const uint8_t clear[4]) : w(width), h(height), rgba(size_t(width) * height * 4) {
        for (size_t i = 0; i < rgba.size(); i += 4)
            std::copy(clear, clear + 4, &rgba[i]);
    }

    void ResetTransform() {
        m[0] = 1, m[1] = 0, m[2] = 0, m[3] = 1, m[4] = 0, m[5] = 0;
    }
    void Translate(float tx, float ty) {
        m[4] += m[0] * tx + m[2] * ty;
        m[5] += m[1] * tx + m[3] * ty;
    }
    void Rotate(float degrees) {
        const float r = degrees * 3.14159265f / 180.f, c = std::cos(r), s = std::sin(r);
        const float a = m[0], b = m[1], cc = m[2], d = m[3];
        m[0] = a * c + cc * s, m[1] = b * c + d * s;
        m[2] = -a * s + cc * c, m[3] = -b * s + d * c;
    }
    void Scale(float sx, float sy) {
        m[0] *= sx, m[1] *= sx;
        m[2] *= sy, m[3] *= sy;
    }

    void FillPolygon(const std::vector<std::pair<float, float>>& pts, const uint8_t color[4]) {
        if (pts.size() < 3)
            return;
        std::vector<std::pair<float, float>> p;
        p.reserve(pts.size());
        float y0 = 1e30f, y1 = -1e30f;
        for (auto [x, y] : pts) {
            const float X = m[0] * x + m[2] * y + m[4], Y = m[1] * x + m[3] * y + m[5];
            p.emplace_back(X, Y);
            y0 = std::min(y0, Y), y1 = std::max(y1, Y);
        }
        constexpr int kSS = 4;  // 4x4 samples per pixel
        const int r0 = std::max(0, (int)std::floor(y0)), r1 = std::min(h - 1, (int)std::ceil(y1));
        std::vector<float> cov(static_cast<size_t>(w));
        std::vector<float> xs;
        for (int row = r0; row <= r1; row++) {
            std::fill(cov.begin(), cov.end(), 0.f);
            bool any = false;
            for (int k = 0; k < kSS; k++) {
                const float yc = row + (k + 0.5f) / kSS;
                xs.clear();
                for (size_t i = 0, j = p.size() - 1; i < p.size(); j = i++) {
                    const auto [xa, ya] = p[j];
                    const auto [xb, yb] = p[i];
                    if ((ya <= yc) != (yb <= yc))
                        xs.push_back(xa + (yc - ya) / (yb - ya) * (xb - xa));
                }
                std::sort(xs.begin(), xs.end());
                for (size_t i = 0; i + 1 < xs.size(); i += 2) {
                    const float a = xs[i], b = xs[i + 1];
                    const int c0 = std::max(0, (int)std::floor(a)), c1 = std::min(w - 1, (int)std::floor(b));
                    for (int x = c0; x <= c1; x++)
                        for (int j = 0; j < kSS; j++) {
                            const float xc = x + (j + 0.5f) / kSS;
                            if (xc >= a && xc < b) {
                                cov[size_t(x)] += 1.f / (kSS * kSS);
                                any = true;
                            }
                        }
                }
            }
            if (!any)
                continue;
            for (int x = 0; x < w; x++)
                if (cov[size_t(x)] > 0.f)
                    Blend(&rgba[(size_t(row) * w + x) * 4], color, std::min(cov[size_t(x)], 1.f));
        }
    }

    void FillEllipse(float x, float y, float ew, float eh, const uint8_t color[4]) {
        std::vector<std::pair<float, float>> pts;
        const float cx = x + ew * 0.5f, cy = y + eh * 0.5f;
        for (int i = 0; i < 64; i++) {
            const float t = i * (6.2831853f / 64.f);
            pts.emplace_back(cx + std::cos(t) * ew * 0.5f, cy + std::sin(t) * eh * 0.5f);
        }
        FillPolygon(pts, color);
    }

    void FillRect(float x, float y, float rw, float rh, const uint8_t color[4]) {
        FillPolygon({{x, y}, {x + rw, y}, {x + rw, y + rh}, {x, y + rh}}, color);
    }

private:
    static void Blend(uint8_t* d, const uint8_t s[4], float coverage) {
        const float as = s[3] / 255.f * coverage, ad = d[3] / 255.f;
        const float ao = as + ad * (1.f - as);
        if (ao <= 0.f)
            return;
        for (int c = 0; c < 3; c++)
            d[c] = (uint8_t)std::lround((s[c] * as + d[c] * ad * (1.f - as)) / ao);
        d[3] = (uint8_t)std::lround(ao * 255.f);
    }
};

}  // namespace sh::raster
