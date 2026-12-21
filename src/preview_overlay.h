#pragma once

#include <string>
#include <vector>

namespace hdrgm {

struct OverlayRect {
    int x1 = 0;
    int y1 = 0;
    int x2 = 0;
    int y2 = 0;
};

enum class OverlayAlertStyle : int {
    Error = 0,
    Success = 1,
};

struct FrameFingerprint {
    int width = 0;
    int height = 0;
    std::vector<float> samples;  // 16x16 grid RGB float32 samples

    bool valid() const { return width > 0 && height > 0 && !samples.empty(); }
};

// Sample an evenly spaced 16x16 RGB grid from an RGBA float32 buffer so the plugin can detect
// when the host switches frames or the user adjusts color grading.
FrameFingerprint computeFrameFingerprintRgba(
    const void* basePtr,
    int rowBytes,
    int width,
    int height);

// Returns true when dimensions differ or any sampled RGB channel diverges beyond tolerance.
bool frameFingerprintChanged(
    const FrameFingerprint& baseline,
    const FrameFingerprint& current,
    float maxChannelTolerance = 1.5e-3f);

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

// Draw a prominent centered translucent status card (Error or Success) onto an RGBA float PQ
// image so export results and capture/export errors are clearly visible in the viewer.
void drawCenterAlertOverlayRgba(
    void* dstBasePtr,
    int dstRowBytes,
    const OverlayRect& dstBounds,
    const OverlayRect& renderWindow,
    bool bottomUp,
    const std::string& title,
    const std::string& line1,
    const std::string& line2,
    float diffuseWhiteNits = 203.0f,
    OverlayAlertStyle style = OverlayAlertStyle::Error);

}  // namespace hdrgm
