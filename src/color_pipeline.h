#pragma once

#include <cstdint>
#include <vector>

namespace hdrgm {

enum class HdrInputSpace : int {
    BT2020_PQ = 0,
    DisplayP3_PQ = 1,
};

enum class SdrInputSpace : int {
    DisplayP3_Gamma22 = 0,
    Rec709_Gamma24 = 1,
    sRGB_Gamma22 = 2,
};

enum class GamutMapping : int {
    CompressACES13 = 0,  // ACES 1.3 Reference Gamut Compression via ACEScg
    Clip = 1,            // Direct BT.2020 -> Display P3 matrix + clip >= 0
};

enum class ToneMapAlgorithm : int {
    Reinhard = 0,
    Clip = 1,
    RcmDrt = 2,
};

struct ColorPipelineConfig {
    HdrInputSpace hdrInputSpace = HdrInputSpace::BT2020_PQ;
    SdrInputSpace sdrInputSpace = SdrInputSpace::DisplayP3_Gamma22;
    GamutMapping gamutMapping = GamutMapping::CompressACES13;
    ToneMapAlgorithm toneMap = ToneMapAlgorithm::RcmDrt;

    float peakNits = 1000.0f;      // [203, 10000]
    float sdrTmWhiteNits = 120.0f; // > 0, default 120 (Auto SDR tone-map white only)
    float rcmAdaptation = 9.0f;    // [0.01, 30], RCM DRT mid-anchor nits
    bool bwSdr = false;            // Auto SDR only: BT.709 luma greyscale in linear light
    bool monoGainmap = false;      // Clamps tone curve <= 1.0 before max-channel scale
};

struct PreviewConfig {
    ColorPipelineConfig color;
    float diffuseWhiteNits = 203.0f;  // [50, 400], SDR-to-HDR preview diffuse white (preview only)
};

// Scalar transfer functions matching libultrahdr (gainmapmath.cpp) and color.py.
// PQ signal [0, 1] <-> linear [0, 1] where 1.0 = 10,000 nits.
float pqToLinear(float signal);
float linearToPq(float linear);

// Fast LUT-accelerated PQ transfer functions for interactive viewer preview & HUD rendering.
float pqToLinearFast(float signal);
float linearToPqFast(float linear);

// Convert top-down interleaved float32 RGB (size = width * height * 3) from
// configured HDR input space (BT.2020 PQ or Display P3 PQ) into Display P3 PQ
// float32 in [0, 1].
void convertHdrToP3Pq(
    const float* srcRgb,
    float* dstP3PqRgb,
    int width,
    int height,
    HdrInputSpace inputSpace,
    GamutMapping gamutMapping);

// Pack Display P3 PQ float32 RGB in [0, 1] -> RGBA1010102 uint32 (R[9:0] G[19:10] B[29:20] A=3).
void packRgba1010102(
    const float* p3PqRgb,
    uint32_t* dstPacked,
    int width,
    int height);

// Auto-generate Display P3 pure-gamma-2.2 SDR RGBA8888 uint32 from Display P3 PQ float32 RGB.
// Matches color.py::p3_pq_to_sdr_rgba8888 (parametric path, zero LUT error).
void toneMapP3PqToSdrRgba8888(
    const float* p3PqRgb,
    uint32_t* dstRgba8888,
    int width,
    int height,
    const ColorPipelineConfig& cfg);

// Convert manually captured SDR float32 RGB (Display P3 G2.2 / Rec.709 G2.4 / sRGB G2.2)
// into Display P3 pure-gamma-2.2 RGBA8888 uint32 expected by patched libultrahdr.
void convertManualSdrToP3Rgba8888(
    const float* srcRgb,
    uint32_t* dstRgba8888,
    int width,
    int height,
    SdrInputSpace inputSpace);

// Helper: copy OFX bottom-up RGBA float buffer into top-down interleaved RGB float buffer.
void copyOfxRgbaToTopDownRgb(
    const void* srcBasePtr,
    int srcRowBytes,
    int width,
    int height,
    std::vector<float>& dstRgb);

// Render software-downconverted (Auto SDR, Display P3-D65 pure gamma 2.2) preview directly
// from an RGBA float HDR buffer into an RGBA float buffer color-managed to
// cfg.color.hdrInputSpace at cfg.diffuseWhiteNits. Supports arbitrary row strides.
void renderAutoSdrPreviewRgba(
    const void* srcRgbaPtr,
    int srcRowBytes,
    void* dstRgbaPtr,
    int dstRowBytes,
    int width,
    int height,
    const PreviewConfig& cfg);

// Render dual-input manual SDR preview directly from an RGBA float SDR buffer into an
// RGBA float buffer color-managed from cfg.color.sdrInputSpace to cfg.color.hdrInputSpace
// at cfg.diffuseWhiteNits. Supports arbitrary row strides.
void renderManualSdrPreviewRgba(
    const void* sdrRgbaPtr,
    int sdrRowBytes,
    void* dstRgbaPtr,
    int dstRowBytes,
    int width,
    int height,
    const PreviewConfig& cfg);

}  // namespace hdrgm
