#include "color_pipeline.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <thread>
#include <vector>

namespace hdrgm {
namespace {

// ST.2084 (PQ) constants matching libultrahdr/lib/src/gainmapmath.cpp and color.py.
constexpr double kPqM1 = 2610.0 / 16384.0;
constexpr double kPqM2 = 2523.0 / 4096.0 * 128.0;
constexpr double kPqInvM1 = 1.0 / kPqM1;
constexpr double kPqInvM2 = 1.0 / kPqM2;
constexpr double kPqC1 = 3424.0 / 4096.0;
constexpr double kPqC2 = 2413.0 / 4096.0 * 32.0;
constexpr double kPqC3 = 2392.0 / 4096.0 * 32.0;

constexpr float kHdrPeakNits = 10000.0f;

// BT.709 linear-light luma coefficients (matches color.py).
constexpr float kLumaR = 0.2126f;
constexpr float kLumaG = 0.7152f;
constexpr float kLumaB = 0.0722f;

// ACES 1.3 Reference Gamut Compression default parameters (AMPAS S-2021-001).
constexpr double kRgcLim[3] = {1.147, 1.264, 1.312};
constexpr double kRgcThr[3] = {0.815, 0.803, 0.880};
constexpr double kRgcPwr = 1.2;

struct Mat3 {
    double m[3][3];
};

struct Vec3 {
    double v[3];
};

struct Primaries {
    double rx, ry;
    double gx, gy;
    double bx, by;
    double wx, wy;
};

constexpr Primaries kBT2020   = {0.708, 0.292, 0.170, 0.797, 0.131, 0.046, 0.3127,  0.3290};
constexpr Primaries kDisplayP3 = {0.680, 0.320, 0.265, 0.690, 0.150, 0.060, 0.3127,  0.3290};
constexpr Primaries kBT709    = {0.640, 0.330, 0.300, 0.600, 0.150, 0.060, 0.3127,  0.3290};
constexpr Primaries kACEScg   = {0.713, 0.293, 0.165, 0.830, 0.128, 0.044, 0.32168, 0.33767};

constexpr Mat3 kBradford = {{
    { 0.8951,  0.2664, -0.1614},
    {-0.7502,  1.7135,  0.0367},
    { 0.0389, -0.0685,  1.0296},
}};

Vec3 xyToXYZ(double x, double y) {
    return {{x / y, 1.0, (1.0 - x - y) / y}};
}

Vec3 mulMatVec(const Mat3& a, const Vec3& x) {
    Vec3 r{};
    for (int i = 0; i < 3; ++i) {
        r.v[i] = a.m[i][0] * x.v[0] + a.m[i][1] * x.v[1] + a.m[i][2] * x.v[2];
    }
    return r;
}

Mat3 mulMat(const Mat3& a, const Mat3& b) {
    Mat3 r{};
    for (int i = 0; i < 3; ++i) {
        for (int j = 0; j < 3; ++j) {
            r.m[i][j] = a.m[i][0] * b.m[0][j] +
                        a.m[i][1] * b.m[1][j] +
                        a.m[i][2] * b.m[2][j];
        }
    }
    return r;
}

Mat3 invertMat3(const Mat3& a) {
    const double c00 =  (a.m[1][1] * a.m[2][2] - a.m[1][2] * a.m[2][1]);
    const double c01 = -(a.m[1][0] * a.m[2][2] - a.m[1][2] * a.m[2][0]);
    const double c02 =  (a.m[1][0] * a.m[2][1] - a.m[1][1] * a.m[2][0]);

    const double c10 = -(a.m[0][1] * a.m[2][2] - a.m[0][2] * a.m[2][1]);
    const double c11 =  (a.m[0][0] * a.m[2][2] - a.m[0][2] * a.m[2][0]);
    const double c12 = -(a.m[0][0] * a.m[2][1] - a.m[0][1] * a.m[2][0]);

    const double c20 =  (a.m[0][1] * a.m[1][2] - a.m[0][2] * a.m[1][1]);
    const double c21 = -(a.m[0][0] * a.m[1][2] - a.m[0][2] * a.m[1][0]);
    const double c22 =  (a.m[0][0] * a.m[1][1] - a.m[0][1] * a.m[1][0]);

    const double det = a.m[0][0] * c00 + a.m[0][1] * c01 + a.m[0][2] * c02;
    const double invDet = 1.0 / det;

    Mat3 inv{};
    inv.m[0][0] = c00 * invDet; inv.m[0][1] = c10 * invDet; inv.m[0][2] = c20 * invDet;
    inv.m[1][0] = c01 * invDet; inv.m[1][1] = c11 * invDet; inv.m[1][2] = c21 * invDet;
    inv.m[2][0] = c02 * invDet; inv.m[2][1] = c12 * invDet; inv.m[2][2] = c22 * invDet;
    return inv;
}

Mat3 rgbToXYZMatrix(const Primaries& p) {
    const Vec3 r = xyToXYZ(p.rx, p.ry);
    const Vec3 g = xyToXYZ(p.gx, p.gy);
    const Vec3 b = xyToXYZ(p.bx, p.by);
    const Vec3 w = xyToXYZ(p.wx, p.wy);

    Mat3 m = {{
        {r.v[0], g.v[0], b.v[0]},
        {r.v[1], g.v[1], b.v[1]},
        {r.v[2], g.v[2], b.v[2]},
    }};
    const Mat3 mInv = invertMat3(m);
    const Vec3 s = mulMatVec(mInv, w);

    Mat3 out{};
    for (int i = 0; i < 3; ++i) {
        out.m[i][0] = m.m[i][0] * s.v[0];
        out.m[i][1] = m.m[i][1] * s.v[1];
        out.m[i][2] = m.m[i][2] * s.v[2];
    }
    return out;
}

Mat3 bradfordCAT(const Vec3& srcWhite, const Vec3& dstWhite) {
    const Vec3 srcCone = mulMatVec(kBradford, srcWhite);
    const Vec3 dstCone = mulMatVec(kBradford, dstWhite);
    Mat3 diag = {{
        {dstCone.v[0] / srcCone.v[0], 0.0, 0.0},
        {0.0, dstCone.v[1] / srcCone.v[1], 0.0},
        {0.0, 0.0, dstCone.v[2] / srcCone.v[2]},
    }};
    return mulMat(invertMat3(kBradford), mulMat(diag, kBradford));
}

struct FloatMat3 {
    float m[3][3];
};

FloatMat3 computeRgbToRgb(const Primaries& src, const Primaries& dst) {
    const Mat3 mSrc = rgbToXYZMatrix(src);
    const Mat3 mDstInv = invertMat3(rgbToXYZMatrix(dst));

    Mat3 combined{};
    if (std::abs(src.wx - dst.wx) < 1e-9 && std::abs(src.wy - dst.wy) < 1e-9) {
        combined = mulMat(mDstInv, mSrc);
    } else {
        const Mat3 cat = bradfordCAT(xyToXYZ(src.wx, src.wy), xyToXYZ(dst.wx, dst.wy));
        combined = mulMat(mDstInv, mulMat(cat, mSrc));
    }

    FloatMat3 out{};
    for (int i = 0; i < 3; ++i) {
        for (int j = 0; j < 3; ++j) {
            out.m[i][j] = static_cast<float>(combined.m[i][j]);
        }
    }
    return out;
}

struct ColorMatrices {
    FloatMat3 bt2020ToAcescg;
    FloatMat3 acescgToP3;
    FloatMat3 bt2020ToP3;
    FloatMat3 bt709ToP3;
    FloatMat3 p3ToBt2020;
    FloatMat3 bt709ToBt2020;
    float rgcScl[3];
    float rgcThr[3];
    float rgcPwr;
    float rgcInvPwr;

    ColorMatrices() {
        bt2020ToAcescg = computeRgbToRgb(kBT2020, kACEScg);
        acescgToP3 = computeRgbToRgb(kACEScg, kDisplayP3);
        bt2020ToP3 = computeRgbToRgb(kBT2020, kDisplayP3);
        bt709ToP3 = computeRgbToRgb(kBT709, kDisplayP3);
        p3ToBt2020 = computeRgbToRgb(kDisplayP3, kBT2020);
        bt709ToBt2020 = computeRgbToRgb(kBT709, kBT2020);

        rgcPwr = static_cast<float>(kRgcPwr);
        rgcInvPwr = static_cast<float>(1.0 / kRgcPwr);
        for (int c = 0; c < 3; ++c) {
            const double lim = kRgcLim[c];
            const double thr = kRgcThr[c];
            const double scl =
                (lim - thr) / std::pow(std::pow((1.0 - thr) / (lim - thr), -kRgcPwr) - 1.0,
                                       1.0 / kRgcPwr);
            rgcScl[c] = static_cast<float>(scl);
            rgcThr[c] = static_cast<float>(thr);
        }
    }
};

const ColorMatrices& getColorMatrices() {
    static const ColorMatrices kMatrices;
    return kMatrices;
}

inline void applyMat3(const FloatMat3& mat, float r, float g, float b,
                      float& outR, float& outG, float& outB) {
    outR = mat.m[0][0] * r + mat.m[0][1] * g + mat.m[0][2] * b;
    outG = mat.m[1][0] * r + mat.m[1][1] * g + mat.m[1][2] * b;
    outB = mat.m[2][0] * r + mat.m[2][1] * g + mat.m[2][2] * b;
}

inline float clamp01(float x) {
    return std::clamp(x, 0.0f, 1.0f);
}

// AMPAS S-2021-001 / OCIO FIXED_FUNCTION_ACES_GAMUT_COMP_13
inline void applyAces13Rgc(const ColorMatrices& cm, float& r, float& g, float& b) {
    const float ach = std::max(r, std::max(g, b));
    const float absAch = std::fabs(ach);
    if (absAch == 0.0f) {
        return;
    }

    float rgb[3] = {r, g, b};
    for (int c = 0; c < 3; ++c) {
        const float dist = (ach - rgb[c]) / absAch;
        float cd = dist;
        if (dist > cm.rgcThr[c]) {
            const float nd = (dist - cm.rgcThr[c]) / cm.rgcScl[c];
            cd = cm.rgcThr[c] +
                 cm.rgcScl[c] * nd / std::pow(1.0f + std::pow(nd, cm.rgcPwr), cm.rgcInvPwr);
        }
        rgb[c] = ach - cd * absAch;
    }
    r = rgb[0];
    g = rgb[1];
    b = rgb[2];
}

template <typename Fn>
void parallelForRows(int height, Fn&& fn) {
    if (height <= 0) return;
    const unsigned int hw = std::thread::hardware_concurrency();
    const int numThreads = std::max(1, std::min(height, static_cast<int>(hw ? hw : 4)));
    if (numThreads <= 1 || height < 64) {
        fn(0, height);
        return;
    }
    std::vector<std::thread> workers;
    workers.reserve(static_cast<size_t>(numThreads - 1));
    const int chunk = (height + numThreads - 1) / numThreads;
    for (int t = 0; t < numThreads - 1; ++t) {
        const int y0 = t * chunk;
        const int y1 = std::min(height, y0 + chunk);
        if (y0 >= y1) break;
        workers.emplace_back([y0, y1, &fn]() { fn(y0, y1); });
    }
    const int lastY0 = (numThreads - 1) * chunk;
    if (lastY0 < height) {
        fn(lastY0, height);
    }
    for (auto& w : workers) {
        w.join();
    }
}

struct RcmDrtConstants {
    bool bypassClip = false;
    float dst = 120.0f;
    float c2 = 0.0f;
    float c3 = 0.0f;
};

RcmDrtConstants makeRcmDrtConstants(float peakNits, float sdrTmWhiteNits, float adaptation) {
    RcmDrtConstants c{};
    const double src = static_cast<double>(peakNits);
    const double dst = static_cast<double>(sdrTmWhiteNits);
    c.dst = static_cast<float>(dst);
    if (src <= dst) {
        c.bypassClip = true;
        return c;
    }
    const double x1 = std::min(0.95 * src, std::min(0.6 * dst, std::max(static_cast<double>(adaptation), 0.1)));
    const double y1 = std::min(3.0 * std::sqrt(x1), 0.95 * dst);
    const double c3 = (y1 / x1 - dst / src) / ((dst - y1) / 100.0);
    const double c2 = y1 / x1 + c3 * y1 / 100.0;
    c.c2 = static_cast<float>(c2);
    c.c3 = static_cast<float>(c3);
    return c;
}

inline float evalToneCurve(float y, float headroom, ToneMapAlgorithm algo, const RcmDrtConstants& rcm) {
    switch (algo) {
        case ToneMapAlgorithm::Reinhard: {
            const float h2 = headroom * headroom;
            return y * (1.0f + y / h2) / (1.0f + y);
        }
        case ToneMapAlgorithm::Clip:
            return std::min(y, 1.0f);
        case ToneMapAlgorithm::RcmDrt: {
            if (rcm.bypassClip) {
                return std::min(y, 1.0f);
            }
            const float x = std::max(y, 0.0f) * (rcm.dst / 100.0f);
            const float out = rcm.c2 * x / (1.0f + rcm.c3 * x);
            return out * (100.0f / rcm.dst);
        }
    }
    return std::min(y, 1.0f);
}

inline uint32_t packRgba8888Pixel(float r, float g, float b) {
    const uint32_t ru = static_cast<uint32_t>(std::clamp(r * 255.0f + 0.5f, 0.0f, 255.0f));
    const uint32_t gu = static_cast<uint32_t>(std::clamp(g * 255.0f + 0.5f, 0.0f, 255.0f));
    const uint32_t bu = static_cast<uint32_t>(std::clamp(b * 255.0f + 0.5f, 0.0f, 255.0f));
    return ru | (gu << 8) | (bu << 16) | (0xFFu << 24);
}

// Fast transfer-function 1D LUTs for real-time interactive preview.
// - pqToLinear / gamma22 / gamma24 use 4096-segment uniform LUTs on [0, 1].
// - linearToPq uses IEEE-754 float bit indexing over [2^-24, 1.0] (256 buckets/octave)
//   for sub-1e-5 PQ accuracy across the entire shadow-to-highlight dynamic range.
constexpr int kUniformLutSegments = 4096;
constexpr uint32_t kLinToPqMinBits = 0x33800000u;  // 2^-24 (~0.0006 nits)
constexpr uint32_t kLinToPqMaxBits = 0x3F800000u;  // 1.0f (10,000 nits)
constexpr uint32_t kLinToPqShift = 15u;            // 8 mantissa bits -> 256 steps/octave
constexpr uint32_t kLinToPqMask = (1u << kLinToPqShift) - 1u;
constexpr float kLinToPqInvStep = 1.0f / static_cast<float>(1u << kLinToPqShift);
constexpr size_t kLinToPqSize =
    static_cast<size_t>((kLinToPqMaxBits - kLinToPqMinBits) >> kLinToPqShift) + 1u;

struct TransferLuts {
    std::array<float, kUniformLutSegments + 1> pqToLin{};
    std::array<float, kUniformLutSegments + 1> gamma22ToLin{};
    std::array<float, kUniformLutSegments + 1> gamma24ToLin{};
    std::array<float, kLinToPqSize> linToPq{};

    TransferLuts() {
        for (int i = 0; i <= kUniformLutSegments; ++i) {
            const double x = static_cast<double>(i) / static_cast<double>(kUniformLutSegments);
            pqToLin[static_cast<size_t>(i)] = pqToLinear(static_cast<float>(x));
            gamma22ToLin[static_cast<size_t>(i)] = static_cast<float>(std::pow(x, 2.2));
            gamma24ToLin[static_cast<size_t>(i)] = static_cast<float>(std::pow(x, 2.4));
        }
        for (size_t i = 0; i < kLinToPqSize; ++i) {
            const uint32_t bits = kLinToPqMinBits + (static_cast<uint32_t>(i) << kLinToPqShift);
            float lin = 0.0f;
            std::memcpy(&lin, &bits, sizeof(lin));
            linToPq[i] = linearToPq(lin);
        }
    }
};

const TransferLuts& getTransferLuts() {
    static const TransferLuts kLuts;
    return kLuts;
}

inline float evalUniformLut(const std::array<float, kUniformLutSegments + 1>& lut, float x) {
    if (!(x > 0.0f)) return 0.0f;
    if (x >= 1.0f) return 1.0f;
    const float pos = x * static_cast<float>(kUniformLutSegments);
    const int idx = std::min(static_cast<int>(pos), kUniformLutSegments - 1);
    const float frac = pos - static_cast<float>(idx);
    return lut[static_cast<size_t>(idx)] +
           (lut[static_cast<size_t>(idx + 1)] - lut[static_cast<size_t>(idx)]) * frac;
}

inline float evalLinearToPqLut(const TransferLuts& luts, float linear) {
    if (!(linear > 0.0f)) return 0.0f;
    if (linear >= 1.0f) return 1.0f;
    uint32_t bits = 0;
    std::memcpy(&bits, &linear, sizeof(bits));
    if (bits < kLinToPqMinBits) {
        return linearToPq(linear);
    }
    const uint32_t offset = bits - kLinToPqMinBits;
    const size_t idx = static_cast<size_t>(offset >> kLinToPqShift);
    const float frac = static_cast<float>(offset & kLinToPqMask) * kLinToPqInvStep;
    return luts.linToPq[idx] + (luts.linToPq[idx + 1] - luts.linToPq[idx]) * frac;
}

}  // namespace

float pqToLinear(float signal) {
    const double s = static_cast<double>(clamp01(signal));
    if (s <= 0.0) return 0.0f;
    const double val = std::pow(s, kPqInvM2);
    const double num = std::max(val - kPqC1, 0.0);
    const double den = kPqC2 - kPqC3 * val;
    if (den <= 0.0) return 1.0f;
    return static_cast<float>(std::pow(std::max(num / den, 0.0), kPqInvM1));
}

float linearToPq(float linear) {
    if (linear <= 0.0f) return 0.0f;
    const double lm1 = std::pow(static_cast<double>(linear), kPqM1);
    const double ratio = (kPqC1 + kPqC2 * lm1) / (1.0 + kPqC3 * lm1);
    return clamp01(static_cast<float>(std::pow(std::max(ratio, 0.0), kPqM2)));
}

float pqToLinearFast(float signal) {
    return evalUniformLut(getTransferLuts().pqToLin, signal);
}

float linearToPqFast(float linear) {
    return evalLinearToPqLut(getTransferLuts(), linear);
}

void convertHdrToP3Pq(
    const float* srcRgb,
    float* dstP3PqRgb,
    int width,
    int height,
    HdrInputSpace inputSpace,
    GamutMapping gamutMapping) {
    const ColorMatrices& cm = getColorMatrices();

    parallelForRows(height, [&](int y0, int y1) {
        for (int y = y0; y < y1; ++y) {
            const float* srcRow = srcRgb + static_cast<size_t>(y) * width * 3;
            float* dstRow = dstP3PqRgb + static_cast<size_t>(y) * width * 3;

            if (inputSpace == HdrInputSpace::DisplayP3_PQ) {
                const int count = width * 3;
                for (int i = 0; i < count; ++i) {
                    dstRow[i] = clamp01(srcRow[i]);
                }
            } else if (gamutMapping == GamutMapping::CompressACES13) {
                for (int x = 0; x < width; ++x) {
                    const float lr = pqToLinear(srcRow[x * 3 + 0]);
                    const float lg = pqToLinear(srcRow[x * 3 + 1]);
                    const float lb = pqToLinear(srcRow[x * 3 + 2]);

                    float ar, ag, ab;
                    applyMat3(cm.bt2020ToAcescg, lr, lg, lb, ar, ag, ab);
                    applyAces13Rgc(cm, ar, ag, ab);

                    float pr, pg, pb;
                    applyMat3(cm.acescgToP3, ar, ag, ab, pr, pg, pb);

                    dstRow[x * 3 + 0] = linearToPq(std::max(pr, 0.0f));
                    dstRow[x * 3 + 1] = linearToPq(std::max(pg, 0.0f));
                    dstRow[x * 3 + 2] = linearToPq(std::max(pb, 0.0f));
                }
            } else {
                // Direct BT.2020 -> Display P3 + clip [0, inf)
                for (int x = 0; x < width; ++x) {
                    const float lr = pqToLinear(srcRow[x * 3 + 0]);
                    const float lg = pqToLinear(srcRow[x * 3 + 1]);
                    const float lb = pqToLinear(srcRow[x * 3 + 2]);

                    float pr, pg, pb;
                    applyMat3(cm.bt2020ToP3, lr, lg, lb, pr, pg, pb);

                    dstRow[x * 3 + 0] = linearToPq(std::max(pr, 0.0f));
                    dstRow[x * 3 + 1] = linearToPq(std::max(pg, 0.0f));
                    dstRow[x * 3 + 2] = linearToPq(std::max(pb, 0.0f));
                }
            }
        }
    });
}

void packRgba1010102(
    const float* p3PqRgb,
    uint32_t* dstPacked,
    int width,
    int height) {
    parallelForRows(height, [&](int y0, int y1) {
        for (int y = y0; y < y1; ++y) {
            const float* srcRow = p3PqRgb + static_cast<size_t>(y) * width * 3;
            uint32_t* dstRow = dstPacked + static_cast<size_t>(y) * width;
            for (int x = 0; x < width; ++x) {
                const uint32_t r = static_cast<uint32_t>(std::clamp(srcRow[x * 3 + 0] * 1023.0f + 0.5f, 0.0f, 1023.0f));
                const uint32_t g = static_cast<uint32_t>(std::clamp(srcRow[x * 3 + 1] * 1023.0f + 0.5f, 0.0f, 1023.0f));
                const uint32_t b = static_cast<uint32_t>(std::clamp(srcRow[x * 3 + 2] * 1023.0f + 0.5f, 0.0f, 1023.0f));
                dstRow[x] = r | (g << 10) | (b << 20) | 0xC0000000u;
            }
        }
    });
}

void toneMapP3PqToSdrRgba8888(
    const float* p3PqRgb,
    uint32_t* dstRgba8888,
    int width,
    int height,
    const ColorPipelineConfig& cfg) {
    const float tmWhite = std::max(cfg.sdrTmWhiteNits, 1.0f);
    const float headroom = kHdrPeakNits / tmWhite;
    const RcmDrtConstants rcm = makeRcmDrtConstants(cfg.peakNits, tmWhite, cfg.rcmAdaptation);
    constexpr float kInvGamma22 = 1.0f / 2.2f;

    parallelForRows(height, [&](int y0, int y1) {
        for (int y = y0; y < y1; ++y) {
            const float* srcRow = p3PqRgb + static_cast<size_t>(y) * width * 3;
            uint32_t* dstRow = dstRgba8888 + static_cast<size_t>(y) * width;

            for (int x = 0; x < width; ++x) {
                const float lr = pqToLinear(srcRow[x * 3 + 0]) * headroom;
                const float lg = pqToLinear(srcRow[x * 3 + 1]) * headroom;
                const float lb = pqToLinear(srcRow[x * 3 + 2]) * headroom;

                const float yMax = std::max(lr, std::max(lg, lb));
                float scale = 0.0f;
                if (yMax > 0.0f) {
                    float yMaxSdr = evalToneCurve(yMax, headroom, cfg.toneMap, rcm);
                    if (cfg.monoGainmap) {
                        yMaxSdr = std::min(yMaxSdr, 1.0f);
                    }
                    scale = yMaxSdr / yMax;
                }

                float sr = clamp01(lr * scale);
                float sg = clamp01(lg * scale);
                float sb = clamp01(lb * scale);

                if (cfg.bwSdr) {
                    const float luma = clamp01(sr * kLumaR + sg * kLumaG + sb * kLumaB);
                    sr = sg = sb = luma;
                }

                // Pure gamma 2.2 OETF matching patched libultrahdr (NOTICE.md).
                const float gr = (sr > 0.0f) ? std::pow(sr, kInvGamma22) : 0.0f;
                const float gg = (sg > 0.0f) ? std::pow(sg, kInvGamma22) : 0.0f;
                const float gb = (sb > 0.0f) ? std::pow(sb, kInvGamma22) : 0.0f;

                dstRow[x] = packRgba8888Pixel(gr, gg, gb);
            }
        }
    });
}

void convertManualSdrToP3Rgba8888(
    const float* srcRgb,
    uint32_t* dstRgba8888,
    int width,
    int height,
    SdrInputSpace inputSpace) {
    const ColorMatrices& cm = getColorMatrices();
    constexpr float kInvGamma22 = 1.0f / 2.2f;

    parallelForRows(height, [&](int y0, int y1) {
        for (int y = y0; y < y1; ++y) {
            const float* srcRow = srcRgb + static_cast<size_t>(y) * width * 3;
            uint32_t* dstRow = dstRgba8888 + static_cast<size_t>(y) * width;

            if (inputSpace == SdrInputSpace::DisplayP3_Gamma22) {
                // Already Display P3 pure gamma 2.2 -> quantize directly.
                for (int x = 0; x < width; ++x) {
                    dstRow[x] = packRgba8888Pixel(
                        clamp01(srcRow[x * 3 + 0]),
                        clamp01(srcRow[x * 3 + 1]),
                        clamp01(srcRow[x * 3 + 2]));
                }
            } else {
                // Rec.709 (G2.4) or sRGB (G2.2): decode pure power -> Rec.709/sRGB -> Display P3 -> pure G2.2.
                const float srcGamma = (inputSpace == SdrInputSpace::Rec709_Gamma24) ? 2.4f : 2.2f;
                for (int x = 0; x < width; ++x) {
                    const float sr = clamp01(srcRow[x * 3 + 0]);
                    const float sg = clamp01(srcRow[x * 3 + 1]);
                    const float sb = clamp01(srcRow[x * 3 + 2]);

                    const float lr = (sr > 0.0f) ? std::pow(sr, srcGamma) : 0.0f;
                    const float lg = (sg > 0.0f) ? std::pow(sg, srcGamma) : 0.0f;
                    const float lb = (sb > 0.0f) ? std::pow(sb, srcGamma) : 0.0f;

                    float pr, pg, pb;
                    applyMat3(cm.bt709ToP3, lr, lg, lb, pr, pg, pb);
                    pr = clamp01(pr);
                    pg = clamp01(pg);
                    pb = clamp01(pb);

                    const float gr = (pr > 0.0f) ? std::pow(pr, kInvGamma22) : 0.0f;
                    const float gg = (pg > 0.0f) ? std::pow(pg, kInvGamma22) : 0.0f;
                    const float gb = (pb > 0.0f) ? std::pow(pb, kInvGamma22) : 0.0f;

                    dstRow[x] = packRgba8888Pixel(gr, gg, gb);
                }
            }
        }
    });
}

void copyOfxRgbaToTopDownRgb(
    const void* srcBasePtr,
    int srcRowBytes,
    int width,
    int height,
    std::vector<float>& dstRgb) {
    dstRgb.resize(static_cast<size_t>(width) * height * 3);
    const auto* base = static_cast<const uint8_t*>(srcBasePtr);

    parallelForRows(height, [&](int y0, int y1) {
        for (int dstY = y0; dstY < y1; ++dstY) {
            // OFX origin is bottom-left: dstY=0 (top row) reads from srcY=(height - 1).
            const int srcY = height - 1 - dstY;
            const auto* srcRow = reinterpret_cast<const float*>(
                base + static_cast<ptrdiff_t>(srcY) * srcRowBytes);
            float* dstRow = dstRgb.data() + static_cast<size_t>(dstY) * width * 3;
            for (int x = 0; x < width; ++x) {
                dstRow[x * 3 + 0] = srcRow[x * 4 + 0];
                dstRow[x * 3 + 1] = srcRow[x * 4 + 1];
                dstRow[x * 3 + 2] = srcRow[x * 4 + 2];
            }
        }
    });
}

void renderAutoSdrPreviewRgba(
    const void* srcRgbaPtr,
    int srcRowBytes,
    void* dstRgbaPtr,
    int dstRowBytes,
    int width,
    int height,
    const PreviewConfig& cfg) {
    if (!srcRgbaPtr || !dstRgbaPtr || width <= 0 || height <= 0) return;

    const ColorMatrices& cm = getColorMatrices();
    const TransferLuts& luts = getTransferLuts();

    const bool inputIsBt2020 = (cfg.color.hdrInputSpace == HdrInputSpace::BT2020_PQ);
    const bool useAcesRgc = inputIsBt2020 && (cfg.color.gamutMapping == GamutMapping::CompressACES13);

    const float tmWhite = std::max(cfg.color.sdrTmWhiteNits, 1.0f);
    const float headroom = kHdrPeakNits / tmWhite;
    const RcmDrtConstants rcm =
        makeRcmDrtConstants(cfg.color.peakNits, tmWhite, cfg.color.rcmAdaptation);
    const float whiteScale =
        std::clamp(cfg.diffuseWhiteNits, 1.0f, kHdrPeakNits) / kHdrPeakNits;

    const auto* srcBase = static_cast<const uint8_t*>(srcRgbaPtr);
    auto* dstBase = static_cast<uint8_t*>(dstRgbaPtr);

    parallelForRows(height, [&](int y0, int y1) {
        for (int y = y0; y < y1; ++y) {
            const auto* srcRow = reinterpret_cast<const float*>(
                srcBase + static_cast<ptrdiff_t>(y) * srcRowBytes);
            auto* dstRow = reinterpret_cast<float*>(
                dstBase + static_cast<ptrdiff_t>(y) * dstRowBytes);

            for (int x = 0; x < width; ++x) {
                const float pqR = srcRow[x * 4 + 0];
                const float pqG = srcRow[x * 4 + 1];
                const float pqB = srcRow[x * 4 + 2];
                const float alpha = srcRow[x * 4 + 3];

                // 1. Decode HDR PQ -> linear Display P3 in [0, 1] (1.0 = 10,000 nits),
                //    matching convertHdrToP3Pq().
                float p3R = evalUniformLut(luts.pqToLin, pqR);
                float p3G = evalUniformLut(luts.pqToLin, pqG);
                float p3B = evalUniformLut(luts.pqToLin, pqB);

                if (inputIsBt2020) {
                    if (useAcesRgc) {
                        float ar, ag, ab;
                        applyMat3(cm.bt2020ToAcescg, p3R, p3G, p3B, ar, ag, ab);
                        applyAces13Rgc(cm, ar, ag, ab);
                        applyMat3(cm.acescgToP3, ar, ag, ab, p3R, p3G, p3B);
                    } else {
                        float pr, pg, pb;
                        applyMat3(cm.bt2020ToP3, p3R, p3G, p3B, pr, pg, pb);
                        p3R = pr;
                        p3G = pg;
                        p3B = pb;
                    }
                    p3R = clamp01(p3R);
                    p3G = clamp01(p3G);
                    p3B = clamp01(p3B);
                }

                // 2. Software tone map to Display P3-D65 linear SDR [0, 1]
                //    (equivalent to Display P3-D65 pure gamma 2.2 decoded to linear),
                //    matching toneMapP3PqToSdrRgba8888().
                const float lr = p3R * headroom;
                const float lg = p3G * headroom;
                const float lb = p3B * headroom;

                const float yMax = std::max(lr, std::max(lg, lb));
                float scale = 0.0f;
                if (yMax > 0.0f) {
                    float yMaxSdr = evalToneCurve(yMax, headroom, cfg.color.toneMap, rcm);
                    if (cfg.color.monoGainmap) {
                        yMaxSdr = std::min(yMaxSdr, 1.0f);
                    }
                    scale = yMaxSdr / yMax;
                }

                float sr = clamp01(lr * scale);
                float sg = clamp01(lg * scale);
                float sb = clamp01(lb * scale);

                if (cfg.color.bwSdr) {
                    const float luma = clamp01(sr * kLumaR + sg * kLumaG + sb * kLumaB);
                    sr = sg = sb = luma;
                }

                // 3. Color-manage Display P3-D65 SDR to configured HDR input space at diffuseWhiteNits.
                float outLinR = sr;
                float outLinG = sg;
                float outLinB = sb;
                if (inputIsBt2020) {
                    applyMat3(cm.p3ToBt2020, sr, sg, sb, outLinR, outLinG, outLinB);
                    outLinR = std::max(outLinR, 0.0f);
                    outLinG = std::max(outLinG, 0.0f);
                    outLinB = std::max(outLinB, 0.0f);
                }

                dstRow[x * 4 + 0] = evalLinearToPqLut(luts, outLinR * whiteScale);
                dstRow[x * 4 + 1] = evalLinearToPqLut(luts, outLinG * whiteScale);
                dstRow[x * 4 + 2] = evalLinearToPqLut(luts, outLinB * whiteScale);
                dstRow[x * 4 + 3] = alpha;
            }
        }
    });
}

void renderManualSdrPreviewRgba(
    const void* sdrRgbaPtr,
    int sdrRowBytes,
    void* dstRgbaPtr,
    int dstRowBytes,
    int width,
    int height,
    const PreviewConfig& cfg) {
    if (!sdrRgbaPtr || !dstRgbaPtr || width <= 0 || height <= 0) return;

    const ColorMatrices& cm = getColorMatrices();
    const TransferLuts& luts = getTransferLuts();

    const bool sdrIsP3 = (cfg.color.sdrInputSpace == SdrInputSpace::DisplayP3_Gamma22);
    const bool sdrIsGamma24 = (cfg.color.sdrInputSpace == SdrInputSpace::Rec709_Gamma24);
    const bool hdrIsBt2020 = (cfg.color.hdrInputSpace == HdrInputSpace::BT2020_PQ);

    const auto& eotfLut = sdrIsGamma24 ? luts.gamma24ToLin : luts.gamma22ToLin;
    const bool useIdentityGamut = (sdrIsP3 && !hdrIsBt2020);
    const FloatMat3& gamutMat =
        sdrIsP3 ? cm.p3ToBt2020 : (hdrIsBt2020 ? cm.bt709ToBt2020 : cm.bt709ToP3);

    const float whiteScale =
        std::clamp(cfg.diffuseWhiteNits, 1.0f, kHdrPeakNits) / kHdrPeakNits;

    const auto* srcBase = static_cast<const uint8_t*>(sdrRgbaPtr);
    auto* dstBase = static_cast<uint8_t*>(dstRgbaPtr);

    parallelForRows(height, [&](int y0, int y1) {
        for (int y = y0; y < y1; ++y) {
            const auto* srcRow = reinterpret_cast<const float*>(
                srcBase + static_cast<ptrdiff_t>(y) * sdrRowBytes);
            auto* dstRow = reinterpret_cast<float*>(
                dstBase + static_cast<ptrdiff_t>(y) * dstRowBytes);

            for (int x = 0; x < width; ++x) {
                const float lr = evalUniformLut(eotfLut, srcRow[x * 4 + 0]);
                const float lg = evalUniformLut(eotfLut, srcRow[x * 4 + 1]);
                const float lb = evalUniformLut(eotfLut, srcRow[x * 4 + 2]);
                const float alpha = srcRow[x * 4 + 3];

                float outLinR = lr;
                float outLinG = lg;
                float outLinB = lb;
                if (!useIdentityGamut) {
                    applyMat3(gamutMat, lr, lg, lb, outLinR, outLinG, outLinB);
                    outLinR = std::max(outLinR, 0.0f);
                    outLinG = std::max(outLinG, 0.0f);
                    outLinB = std::max(outLinB, 0.0f);
                }

                dstRow[x * 4 + 0] = evalLinearToPqLut(luts, outLinR * whiteScale);
                dstRow[x * 4 + 1] = evalLinearToPqLut(luts, outLinG * whiteScale);
                dstRow[x * 4 + 2] = evalLinearToPqLut(luts, outLinB * whiteScale);
                dstRow[x * 4 + 3] = alpha;
            }
        }
    });
}

}  // namespace hdrgm
