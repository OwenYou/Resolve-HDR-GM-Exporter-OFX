# Legal & Attribution Notices

HDR GainMap Exporter OFX
Copyright (c) 2026 HDR GainMap Exporter Contributors
Licensed under the GNU General Public License v3.0 or later (see `LICENSE`).

---

## Required Third-Party Attribution Notices

### Adobe Gain Map Technology (via `libultrahdr`)

This product includes Gain Map technology under license by Adobe.

*(Reproduced verbatim from `third_party/libultrahdr/adobe-hdr-gain-map-license/NOTICE` in accordance with Apache License 2.0 Section 4(d).)*

### Independent JPEG Group (via `libjpeg-turbo`)

This software is based in part on the work of the Independent JPEG Group.

*(Reproduced in accordance with the IJG License terms for binary and statically linked distributions.)*

---

## Summary of Modifications to Third-Party Software

In compliance with Section 4(b) of the Apache License, Version 2.0, the following
files in the vendored copy of `libultrahdr` (upstream v1.4.0,
https://github.com/google/libultrahdr) have been modified by HDR GainMap Exporter
Contributors:

1. `third_party/libultrahdr/lib/src/gainmapmath.cpp`
   - Replaced the IEC 61966-2-1 piecewise sRGB transfer curve in `srgbInvOetf` and
     `srgbOetf` with pure power-law gamma 2.2 (`pow(x, 2.2f)` and
     `pow(x, 1.0f / 2.2f)`) to match the pure gamma 2.2 Display P3 SDR encoding
     used by this plugin's color pipeline.

2. `third_party/libultrahdr/ultrahdr_api.h`
   - Added public encoder API declaration `uhdr_enc_set_force_rgb_gainmap_metadata(...)`
     to allow callers to force 3-channel ISO 21496-1 gain map metadata even when
     per-channel statistics collapse.

3. `third_party/libultrahdr/lib/include/ultrahdr/ultrahdrcommon.h`
   - Added `m_force_rgb_gainmap_metadata` state field to `uhdr_encoder_private`.

4. `third_party/libultrahdr/lib/include/ultrahdr/jpegr.h`
   - Added `mForceRgbGainmapMetadata` member and `setForceRgbGainmapMetadata` /
     `isForceRgbGainmapMetadata` accessors to `JpegR`.

5. `third_party/libultrahdr/lib/include/ultrahdr/gainmapmetadata.h`
   - Added optional `bool forceMultiChannel = false` parameter to
     `uhdr_gainmap_metadata_frac::encodeGainmapMetadata(...)`.

6. `third_party/libultrahdr/lib/src/gainmapmetadata.cpp`
   - Updated `encodeGainmapMetadata(...)` to emit 3-channel ISO 21496-1 metadata
     when `forceMultiChannel` is `true`, even if all channels are identical.

7. `third_party/libultrahdr/lib/src/jpegr.cpp`
   - Initialized `mForceRgbGainmapMetadata` to `false` and forwarded it to
     `encodeGainmapMetadata(...)`.

8. `third_party/libultrahdr/lib/src/ultrahdr_api.cpp`
   - Implemented `uhdr_enc_set_force_rgb_gainmap_metadata(...)`, propagated it to
     `JpegR` during encoding, and reset it in `uhdr_reset_encoder(...)`.

All other vendored components (`third_party/libultrahdr/third_party/image_io`,
`modp_b64`, `third_party/exiv2`, `third_party/openfx`, and
`third_party/prebuilt/win64` static `libjpeg-turbo`) are included unmodified
from their upstream releases (with non-library test/doc directories pruned).

---

## Technical Standards Referenced

The original C++17 color pipeline in `src/color_pipeline.cpp` independently
implements mathematical formulas from the following published technical standards:

- **SMPTE ST 2084** (Perceptual Quantizer EOTF/OETF)
- **ITU-R BT.2020** & **ITU-R BT.709** (color primaries and linear luma weights)
- **AMPAS S-2021-001** (ACES 1.3 Reference Gamut Compression default parameters)
- **ISO/IEC 21496-1** (Gain map metadata for HDR image coding)

---

For complete verbatim third-party licenses and copyright statements, see
`THIRD_PARTY_NOTICES.md`.
