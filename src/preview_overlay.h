#pragma once

#include <string>

namespace hdrgm {

struct OverlayRect {
    int x1 = 0;
    int y1 = 0;
    int x2 = 0;
    int y2 = 0;
};

// Draw a top-left translucent HUD pill badge directly onto an RGBA float PQ image
// indicating that the displayed frame is a plugin-rendered SDR preview.
//
// Parameters:
// - dstBasePtr: pointer to pixel (dstBounds.x1, dstBounds.y1)
// - dstRowBytes: byte stride between consecutive rows in dstBasePtr
// - dstBounds: full pixel bounds of the destination image
// - renderWindow: valid writable pixel rectangle (clipped against dstBounds)
// - bottomUp: true for OpenFX buffers (y increases upward), false for top-down buffers
// - title: highlighted badge title (e.g. "SDR PREVIEW (Plugin)")
// - detail: secondary status detail (e.g. "Auto SDR - P3 G2.2 @ 203 nits")
// - diffuseWhiteNits: preview diffuse white used to anchor HUD luminance in PQ space
void drawSdrPreviewOverlayRgba(
    void* dstBasePtr,
    int dstRowBytes,
    const OverlayRect& dstBounds,
    const OverlayRect& renderWindow,
    bool bottomUp,
    const std::string& title,
    const std::string& detail,
    float diffuseWhiteNits);

// Draw a prominent centered translucent warning/error card onto an RGBA float PQ image
// so capture/export errors (such as Proxy Resolution blocks) are unmistakably visible in
// the viewer for a short duration.
void drawCenterAlertOverlayRgba(
    void* dstBasePtr,
    int dstRowBytes,
    const OverlayRect& dstBounds,
    const OverlayRect& renderWindow,
    bool bottomUp,
    const std::string& title,
    const std::string& line1,
    const std::string& line2,
    float diffuseWhiteNits = 203.0f);

}  // namespace hdrgm
