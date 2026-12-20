#include "preview_overlay.h"

#include "color_pipeline.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace hdrgm {
namespace {

constexpr float kHdrPeakNits = 10000.0f;

// Crisp 5x7 ASCII bitmap font for printable characters 0x20 (' ') through 0x7E ('~').
// Each character has 7 rows; bits 4..0 correspond to columns 0..4 (MSB on the left).
constexpr int kGlyphW = 5;
constexpr int kGlyphH = 7;
constexpr int kGlyphAdvance = 6;  // 5px glyph + 1px spacing

// clang-format off
constexpr uint8_t kFont5x7[95][7] = {
    {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00}, // ' ' (0x20)
    {0x04, 0x04, 0x04, 0x04, 0x04, 0x00, 0x04}, // '!'
    {0x0A, 0x0A, 0x0A, 0x00, 0x00, 0x00, 0x00}, // '"'
    {0x0A, 0x0A, 0x1F, 0x0A, 0x1F, 0x0A, 0x0A}, // '#'
    {0x04, 0x0F, 0x14, 0x0E, 0x05, 0x1E, 0x04}, // '$'
    {0x18, 0x19, 0x02, 0x04, 0x08, 0x13, 0x03}, // '%'
    {0x0C, 0x12, 0x14, 0x08, 0x15, 0x12, 0x0D}, // '&'
    {0x06, 0x04, 0x08, 0x00, 0x00, 0x00, 0x00}, // '\''
    {0x02, 0x04, 0x08, 0x08, 0x08, 0x04, 0x02}, // '('
    {0x08, 0x04, 0x02, 0x02, 0x02, 0x04, 0x08}, // ')'
    {0x00, 0x04, 0x15, 0x0E, 0x15, 0x04, 0x00}, // '*'
    {0x00, 0x04, 0x04, 0x1F, 0x04, 0x04, 0x00}, // '+'
    {0x00, 0x00, 0x00, 0x00, 0x06, 0x04, 0x08}, // ','
    {0x00, 0x00, 0x00, 0x1F, 0x00, 0x00, 0x00}, // '-'
    {0x00, 0x00, 0x00, 0x00, 0x00, 0x06, 0x06}, // '.'
    {0x00, 0x01, 0x02, 0x04, 0x08, 0x10, 0x00}, // '/'
    {0x0E, 0x11, 0x13, 0x15, 0x19, 0x11, 0x0E}, // '0'
    {0x04, 0x0C, 0x04, 0x04, 0x04, 0x04, 0x0E}, // '1'
    {0x0E, 0x11, 0x01, 0x02, 0x04, 0x08, 0x1F}, // '2'
    {0x1F, 0x02, 0x04, 0x02, 0x01, 0x11, 0x0E}, // '3'
    {0x02, 0x06, 0x0A, 0x12, 0x1F, 0x02, 0x02}, // '4'
    {0x1F, 0x10, 0x1E, 0x01, 0x01, 0x11, 0x0E}, // '5'
    {0x06, 0x08, 0x10, 0x1E, 0x11, 0x11, 0x0E}, // '6'
    {0x1F, 0x01, 0x02, 0x04, 0x08, 0x08, 0x08}, // '7'
    {0x0E, 0x11, 0x11, 0x0E, 0x11, 0x11, 0x0E}, // '8'
    {0x0E, 0x11, 0x11, 0x0F, 0x01, 0x02, 0x0C}, // '9'
    {0x00, 0x06, 0x06, 0x00, 0x06, 0x06, 0x00}, // ':'
    {0x00, 0x06, 0x06, 0x00, 0x06, 0x04, 0x08}, // ';'
    {0x02, 0x04, 0x08, 0x10, 0x08, 0x04, 0x02}, // '<'
    {0x00, 0x00, 0x1F, 0x00, 0x1F, 0x00, 0x00}, // '='
    {0x08, 0x04, 0x02, 0x01, 0x02, 0x04, 0x08}, // '>'
    {0x0E, 0x11, 0x01, 0x02, 0x04, 0x00, 0x04}, // '?'
    {0x0E, 0x11, 0x17, 0x15, 0x17, 0x10, 0x0E}, // '@'
    {0x0E, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11}, // 'A'
    {0x1E, 0x11, 0x11, 0x1E, 0x11, 0x11, 0x1E}, // 'B'
    {0x0E, 0x11, 0x10, 0x10, 0x10, 0x11, 0x0E}, // 'C'
    {0x1C, 0x12, 0x11, 0x11, 0x11, 0x12, 0x1C}, // 'D'
    {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x1F}, // 'E'
    {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x10}, // 'F'
    {0x0E, 0x11, 0x10, 0x17, 0x11, 0x11, 0x0F}, // 'G'
    {0x11, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11}, // 'H'
    {0x0E, 0x04, 0x04, 0x04, 0x04, 0x04, 0x0E}, // 'I'
    {0x07, 0x02, 0x02, 0x02, 0x02, 0x12, 0x0C}, // 'J'
    {0x11, 0x12, 0x14, 0x18, 0x14, 0x12, 0x11}, // 'K'
    {0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x1F}, // 'L'
    {0x11, 0x1B, 0x15, 0x15, 0x11, 0x11, 0x11}, // 'M'
    {0x11, 0x11, 0x19, 0x15, 0x13, 0x11, 0x11}, // 'N'
    {0x0E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E}, // 'O'
    {0x1E, 0x11, 0x11, 0x1E, 0x10, 0x10, 0x10}, // 'P'
    {0x0E, 0x11, 0x11, 0x11, 0x15, 0x12, 0x0D}, // 'Q'
    {0x1E, 0x11, 0x11, 0x1E, 0x14, 0x12, 0x11}, // 'R'
    {0x0F, 0x10, 0x10, 0x0E, 0x01, 0x01, 0x1E}, // 'S'
    {0x1F, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04}, // 'T'
    {0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E}, // 'U'
    {0x11, 0x11, 0x11, 0x11, 0x11, 0x0A, 0x04}, // 'V'
    {0x11, 0x11, 0x11, 0x15, 0x15, 0x1B, 0x11}, // 'W'
    {0x11, 0x11, 0x0A, 0x04, 0x0A, 0x11, 0x11}, // 'X'
    {0x11, 0x11, 0x0A, 0x04, 0x04, 0x04, 0x04}, // 'Y'
    {0x1F, 0x01, 0x02, 0x04, 0x08, 0x10, 0x1F}, // 'Z'
    {0x0E, 0x08, 0x08, 0x08, 0x08, 0x08, 0x0E}, // '['
    {0x00, 0x10, 0x08, 0x04, 0x02, 0x01, 0x00}, // '\\'
    {0x0E, 0x02, 0x02, 0x02, 0x02, 0x02, 0x0E}, // ']'
    {0x04, 0x0A, 0x11, 0x00, 0x00, 0x00, 0x00}, // '^'
    {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x1F}, // '_'
    {0x08, 0x04, 0x02, 0x00, 0x00, 0x00, 0x00}, // '`'
    {0x00, 0x00, 0x0E, 0x01, 0x0F, 0x11, 0x0F}, // 'a'
    {0x10, 0x10, 0x1E, 0x11, 0x11, 0x11, 0x1E}, // 'b'
    {0x00, 0x00, 0x0E, 0x10, 0x10, 0x11, 0x0E}, // 'c'
    {0x01, 0x01, 0x0F, 0x11, 0x11, 0x11, 0x0F}, // 'd'
    {0x00, 0x00, 0x0E, 0x11, 0x1F, 0x10, 0x0E}, // 'e'
    {0x06, 0x08, 0x08, 0x1C, 0x08, 0x08, 0x08}, // 'f'
    {0x00, 0x00, 0x0F, 0x11, 0x0F, 0x01, 0x0E}, // 'g'
    {0x10, 0x10, 0x16, 0x19, 0x11, 0x11, 0x11}, // 'h'
    {0x04, 0x00, 0x0C, 0x04, 0x04, 0x04, 0x0E}, // 'i'
    {0x02, 0x00, 0x06, 0x02, 0x02, 0x12, 0x0C}, // 'j'
    {0x10, 0x10, 0x12, 0x14, 0x18, 0x14, 0x12}, // 'k'
    {0x0C, 0x04, 0x04, 0x04, 0x04, 0x04, 0x0E}, // 'l'
    {0x00, 0x00, 0x1A, 0x15, 0x15, 0x15, 0x15}, // 'm'
    {0x00, 0x00, 0x16, 0x19, 0x11, 0x11, 0x11}, // 'n'
    {0x00, 0x00, 0x0E, 0x11, 0x11, 0x11, 0x0E}, // 'o'
    {0x00, 0x00, 0x1E, 0x11, 0x1E, 0x10, 0x10}, // 'p'
    {0x00, 0x00, 0x0F, 0x11, 0x0F, 0x01, 0x01}, // 'q'
    {0x00, 0x00, 0x16, 0x19, 0x10, 0x10, 0x10}, // 'r'
    {0x00, 0x00, 0x0F, 0x10, 0x0E, 0x01, 0x1E}, // 's'
    {0x08, 0x08, 0x1C, 0x08, 0x08, 0x09, 0x06}, // 't'
    {0x00, 0x00, 0x11, 0x11, 0x11, 0x13, 0x0D}, // 'u'
    {0x00, 0x00, 0x11, 0x11, 0x11, 0x0A, 0x04}, // 'v'
    {0x00, 0x00, 0x11, 0x11, 0x15, 0x15, 0x0A}, // 'w'
    {0x00, 0x00, 0x11, 0x0A, 0x04, 0x0A, 0x11}, // 'x'
    {0x00, 0x00, 0x11, 0x11, 0x0F, 0x01, 0x0E}, // 'y'
    {0x00, 0x00, 0x1F, 0x02, 0x04, 0x08, 0x1F}, // 'z'
    {0x02, 0x04, 0x04, 0x08, 0x04, 0x04, 0x02}, // '{'
    {0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04}, // '|'
    {0x08, 0x04, 0x04, 0x02, 0x04, 0x04, 0x08}, // '}'
    {0x00, 0x08, 0x15, 0x02, 0x00, 0x00, 0x00}, // '~'
};
// clang-format on

struct LinearRgb {
    float r;
    float g;
    float b;
};

struct OverlaySurface {
    uint8_t* base = nullptr;
    int rowBytes = 0;
    OverlayRect bounds{};
    OverlayRect clip{};
    bool bottomUp = true;

    float* pixelAtTopDown(int tdX, int tdY) const {
        const int ofxX = bounds.x1 + tdX;
        const int ofxY = bottomUp ? (bounds.y2 - 1 - tdY) : (bounds.y1 + tdY);
        if (ofxX < clip.x1 || ofxX >= clip.x2 || ofxY < clip.y1 || ofxY >= clip.y2) {
            return nullptr;
        }
        auto* row = reinterpret_cast<float*>(
            base + static_cast<ptrdiff_t>(ofxY - bounds.y1) * rowBytes);
        return row + static_cast<ptrdiff_t>(ofxX - bounds.x1) * 4;
    }

    void blendLinearAtTopDown(int tdX, int tdY, const LinearRgb& fg, float alpha) const {
        if (alpha <= 0.0f) return;
        float* px = pixelAtTopDown(tdX, tdY);
        if (!px) return;
        const float a = std::clamp(alpha, 0.0f, 1.0f);
        if (a >= 0.999f) {
            px[0] = linearToPqFast(fg.r);
            px[1] = linearToPqFast(fg.g);
            px[2] = linearToPqFast(fg.b);
            return;
        }
        const float bgR = pqToLinearFast(px[0]);
        const float bgG = pqToLinearFast(px[1]);
        const float bgB = pqToLinearFast(px[2]);
        const float invA = 1.0f - a;
        px[0] = linearToPqFast(bgR * invA + fg.r * a);
        px[1] = linearToPqFast(bgG * invA + fg.g * a);
        px[2] = linearToPqFast(bgB * invA + fg.b * a);
    }
};

// Signed distance to a rounded rectangle centered at (cx, cy) with half-extents (hx, hy) and radius r.
inline float roundedBoxSdf(float px, float py, float cx, float cy, float hx, float hy, float r) {
    const float qx = std::fabs(px - cx) - (hx - r);
    const float qy = std::fabs(py - cy) - (hy - r);
    const float ox = std::max(qx, 0.0f);
    const float oy = std::max(qy, 0.0f);
    return std::sqrt(ox * ox + oy * oy) + std::min(std::max(qx, qy), 0.0f) - r;
}

void drawTextPass(
    const OverlaySurface& surf,
    int startX,
    int startY,
    int scale,
    const std::string& text,
    const LinearRgb& color,
    float alpha) {
    int cursorX = startX;
    for (unsigned char ch : text) {
        if (ch < 0x20 || ch > 0x7E) {
            ch = '?';
        }
        const uint8_t* rows = kFont5x7[ch - 0x20];
        for (int gy = 0; gy < kGlyphH; ++gy) {
            const uint8_t bits = rows[gy];
            if (bits == 0) continue;
            for (int gx = 0; gx < kGlyphW; ++gx) {
                if ((bits & (0x10u >> gx)) == 0) continue;
                const int px0 = cursorX + gx * scale;
                const int py0 = startY + gy * scale;
                for (int sy = 0; sy < scale; ++sy) {
                    for (int sx = 0; sx < scale; ++sx) {
                        surf.blendLinearAtTopDown(px0 + sx, py0 + sy, color, alpha);
                    }
                }
            }
        }
        cursorX += kGlyphAdvance * scale;
    }
}

void drawText(
    const OverlaySurface& surf,
    int startX,
    int startY,
    int scale,
    const std::string& text,
    const LinearRgb& color,
    const LinearRgb& shadowColor) {
    const int shadowOffset = std::max(1, scale / 2);
    drawTextPass(surf, startX, startY + shadowOffset, scale, text, shadowColor, 0.55f);
    drawTextPass(surf, startX, startY, scale, text, color, 1.0f);
}

int measureTextWidth(const std::string& text, int scale) {
    if (text.empty()) return 0;
    return (static_cast<int>(text.size()) * kGlyphAdvance - 1) * scale;
}

}  // namespace

void drawSdrPreviewOverlayRgba(
    void* dstBasePtr,
    int dstRowBytes,
    const OverlayRect& dstBounds,
    const OverlayRect& renderWindow,
    bool bottomUp,
    const std::string& title,
    const std::string& detail,
    float diffuseWhiteNits) {
    if (!dstBasePtr) return;

    const int frameW = dstBounds.x2 - dstBounds.x1;
    const int frameH = dstBounds.y2 - dstBounds.y1;
    if (frameW < 120 || frameH < 60) {
        // Skip tiny thumbnail buffers where text cannot be rendered legibly.
        return;
    }

    OverlaySurface surf;
    surf.base = static_cast<uint8_t*>(dstBasePtr);
    surf.rowBytes = dstRowBytes;
    surf.bounds = dstBounds;
    surf.clip.x1 = std::max(dstBounds.x1, renderWindow.x1);
    surf.clip.y1 = std::max(dstBounds.y1, renderWindow.y1);
    surf.clip.x2 = std::min(dstBounds.x2, renderWindow.x2);
    surf.clip.y2 = std::min(dstBounds.y2, renderWindow.y2);
    surf.bottomUp = bottomUp;
    if (surf.clip.x1 >= surf.clip.x2 || surf.clip.y1 >= surf.clip.y2) {
        return;
    }

    const int minDim = std::min(frameW, frameH);
    int scale = std::max(1, static_cast<int>(std::lround(static_cast<double>(minDim) / 540.0)));

    auto computeBadgeWidth = [&](int sc, bool includeDetail) -> int {
        const int padX = 6 * sc;
        const int dotW = 5 * sc;
        const int dotGap = 4 * sc;
        const int titleW = measureTextWidth(title, sc);
        int w = padX + dotW + dotGap + titleW + padX;
        if (includeDetail && !detail.empty()) {
            const int sepGap = 5 * sc;
            const int sepW = sc;
            const int detailW = measureTextWidth(detail, sc);
            w += sepGap + sepW + sepGap + detailW;
        }
        return w;
    };

    bool showDetail = !detail.empty();
    const int maxBadgeW = static_cast<int>(static_cast<double>(frameW) * 0.90);
    while (scale > 1 && computeBadgeWidth(scale, showDetail) > maxBadgeW) {
        --scale;
    }
    if (showDetail && computeBadgeWidth(scale, true) > maxBadgeW) {
        showDetail = false;
    }
    if (computeBadgeWidth(scale, showDetail) > frameW - 4) {
        return;
    }

    const int marginX = std::max(8, static_cast<int>(std::lround(static_cast<double>(minDim) * 0.018)));
    const int marginY = marginX;
    const int padX = 6 * scale;
    const int padY = 4 * scale;
    const int dotDiameter = 5 * scale;
    const int dotGap = 4 * scale;
    const int sepGap = 5 * scale;
    const int sepW = scale;

    const int badgeW = computeBadgeWidth(scale, showDetail);
    const int badgeH = kGlyphH * scale + padY * 2;
    const int boxX0 = marginX;
    const int boxY0 = marginY;
    const int boxX1 = std::min(frameW, boxX0 + badgeW);
    const int boxY1 = std::min(frameH, boxY0 + badgeH);

    // Anchor HUD luminance comfortably around the selected preview diffuse white,
    // clamped to [80, 250] nits so it remains readable without glaring on HDR monitors.
    const float hudWhiteNits = std::clamp(diffuseWhiteNits, 80.0f, 250.0f);
    const float whiteLin = hudWhiteNits / kHdrPeakNits;

    const LinearRgb bgTint = {0.00003f, 0.00003f, 0.000035f};  // ~0.3 nits charcoal floor
    const LinearRgb borderColor = {whiteLin * 0.30f, whiteLin * 0.30f, whiteLin * 0.32f};
    const LinearRgb dotColor = {whiteLin * 0.95f, whiteLin * 0.56f, whiteLin * 0.08f};  // Warm amber
    const LinearRgb titleColor = {whiteLin, whiteLin, whiteLin};
    const LinearRgb detailColor = {whiteLin * 0.78f, whiteLin * 0.80f, whiteLin * 0.82f};
    const LinearRgb dividerColor = {whiteLin * 0.36f, whiteLin * 0.36f, whiteLin * 0.38f};
    const LinearRgb shadowColor = {0.0f, 0.0f, 0.0f};

    // 1. Draw translucent rounded pill backdrop + subtle 1px border in linear light.
    const float cx = static_cast<float>(boxX0) + static_cast<float>(badgeW) * 0.5f;
    const float cy = static_cast<float>(boxY0) + static_cast<float>(badgeH) * 0.5f;
    const float hx = static_cast<float>(badgeW) * 0.5f;
    const float hy = static_cast<float>(badgeH) * 0.5f;
    const float cornerR = std::min(static_cast<float>(badgeH) * 0.28f, static_cast<float>(4 * scale));
    const float borderThick = std::max(1.0f, static_cast<float>(scale) * 0.5f);

    for (int y = boxY0; y < boxY1; ++y) {
        for (int x = boxX0; x < boxX1; ++x) {
            const float d = roundedBoxSdf(
                static_cast<float>(x) + 0.5f,
                static_cast<float>(y) + 0.5f,
                cx, cy, hx, hy, cornerR);
            const float cov = std::clamp(0.5f - d, 0.0f, 1.0f);
            if (cov <= 0.0f) continue;

            // Darken underlying image smoothly inside the pill.
            surf.blendLinearAtTopDown(x, y, bgTint, 0.78f * cov);

            // Subtle inner rim along the pill border.
            if (d > -borderThick - 0.5f) {
                const float borderAlpha =
                    cov * std::clamp((d + borderThick + 0.5f), 0.0f, 1.0f) * 0.75f;
                surf.blendLinearAtTopDown(x, y, borderColor, borderAlpha);
            }
        }
    }

    // 2. Draw warm amber status dot on the left.
    const float dotCx = static_cast<float>(boxX0 + padX) + static_cast<float>(dotDiameter) * 0.5f;
    const float dotCy = static_cast<float>(boxY0) + static_cast<float>(badgeH) * 0.5f;
    const float dotR = static_cast<float>(dotDiameter) * 0.45f;
    const int dotX0 = std::max(boxX0, static_cast<int>(std::floor(dotCx - dotR - 1.5f)));
    const int dotX1 = std::min(boxX1, static_cast<int>(std::ceil(dotCx + dotR + 1.5f)));
    const int dotY0 = std::max(boxY0, static_cast<int>(std::floor(dotCy - dotR - 1.5f)));
    const int dotY1 = std::min(boxY1, static_cast<int>(std::ceil(dotCy + dotR + 1.5f)));

    for (int y = dotY0; y < dotY1; ++y) {
        for (int x = dotX0; x < dotX1; ++x) {
            const float dx = static_cast<float>(x) + 0.5f - dotCx;
            const float dy = static_cast<float>(y) + 0.5f - dotCy;
            const float dist = std::sqrt(dx * dx + dy * dy) - dotR;
            const float cov = std::clamp(0.5f - dist, 0.0f, 1.0f);
            if (cov > 0.0f) {
                surf.blendLinearAtTopDown(x, y, dotColor, cov);
            }
        }
    }

    // 3. Draw title text ("SDR PREVIEW (Plugin)").
    const int textY = boxY0 + padY;
    const int titleX = boxX0 + padX + dotDiameter + dotGap;
    drawText(surf, titleX, textY, scale, title, titleColor, shadowColor);

    // 4. Draw subtle vertical divider and detail text (mode, SDR space, diffuse white).
    if (showDetail) {
        const int sepX = titleX + measureTextWidth(title, scale) + sepGap;
        const int sepY0 = textY - scale / 2;
        const int sepY1 = textY + kGlyphH * scale + scale / 2;
        for (int y = sepY0; y < sepY1; ++y) {
            for (int x = sepX; x < sepX + sepW; ++x) {
                surf.blendLinearAtTopDown(x, y, dividerColor, 0.85f);
            }
        }
        const int detailX = sepX + sepW + sepGap;
        drawText(surf, detailX, textY, scale, detail, detailColor, shadowColor);
    }
}

}  // namespace hdrgm
