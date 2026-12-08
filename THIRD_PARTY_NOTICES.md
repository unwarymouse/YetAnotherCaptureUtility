# Third-party notices

Yet Another Video Capture Utility (YAVCU) is free software under the GNU General Public License, version 2 or (at your
option) any later version. The full text is in `LICENSE`.

YAVCU contains or ships the third-party software below. Each keeps its own licence; every licence listed is compatible
with GPL-2.0-or-later. In the program's download the licence texts are in the folder `third-party-licences` beside
`yavcu.exe`; in the source they are beside each component in `third_party/`.

## Compiled into yavcu.exe

| Component | Source | Licence | Licence text |
|---|---|---|---|
| OBS Studio properties panel (`shared/properties-view` and helpers) | [obsproject/obs-studio](https://github.com/obsproject/obs-studio) at `fe1ed79` (33.0.1) | GPL-2.0-or-later | `obs-studio.txt` |
| AMD FidelityFX Super Resolution 1 (FSR 1) | [GPUOpen-Effects/FidelityFX-FSR](https://github.com/GPUOpen-Effects/FidelityFX-FSR) | MIT | `fidelityfx-fsr.txt`, `fidelityfx-fsr-ffx_a-header.txt` |
| AMD FidelityFX Contrast Adaptive Sharpening (CAS) | [GPUOpen-Effects/FidelityFX-CAS](https://github.com/GPUOpen-Effects/FidelityFX-CAS) | MIT | `fidelityfx-cas.txt`, `fidelityfx-cas-ffx_a-header.txt` |
| NVIDIA Image Scaling | [NVIDIAGameWorks/NVIDIAImageScaling](https://github.com/NVIDIAGameWorks/NVIDIAImageScaling) | MIT | `nvidia-image-scaling.txt` |
| Qualcomm Snapdragon Game Super Resolution 1 | [SnapdragonGameStudios/snapdragon-gsr](https://github.com/SnapdragonGameStudios/snapdragon-gsr) | BSD-3-Clause | `snapdragon-gsr.txt` |
| Anime4K by bloc97 | [bloc97/Anime4K](https://github.com/bloc97/Anime4K) | MIT | `anime4k.txt` |
| xBR level 2 by Hyllian (ported to HLSL) | [libretro/slang-shaders](https://github.com/libretro/slang-shaders) | MIT | `xbr.txt` |
| ReShade FX effect compiler by Patrick Mours | [crosire/reshade](https://github.com/crosire/reshade) | BSD-3-Clause | `reshadefx.txt` |
| AMD Advanced Media Framework (AMF) SDK headers (frame rate conversion) | [GPUOpen-LibrariesAndSDKs/AMF](https://github.com/GPUOpen-LibrariesAndSDKs/AMF) v1.5.3 | MIT | `amf.txt` |

The pinned commit and SHA-256 of each shader file are in `third_party/<component>/NOTE.txt`.

## Shipped beside yavcu.exe

The program runs on the OBS Studio engine and ships its runtime, built from OBS Studio 33.0.1 (commit `fe1ed79`) and
OBS's prebuilt dependency packs dated 2026-10-23:

- **OBS Studio** (libobs, the graphics back ends and the plugins in `core`), GPL-2.0-or-later: `obs-studio.txt`.
  Source: <https://github.com/obsproject/obs-studio/tree/fe1ed7955f300efd17fc59f65938388e43d8bb06>.
  YAVCU's `obs.dll` is modified: the patches in `patches/obs-studio/` are applied to that commit (a fix for a
  crash when the video settings are reset while sound plays).
- **Qt 6.11.1** (Core, Gui, Widgets, Network, Svg, Xml and plugins), used under the GPL: `obs-deps/qt6/`.
  Source: <https://download.qt.io/archive/qt/6.11/6.11.1/single/>.
- **FFmpeg** (built with GPL parts enabled), **x264** (GPL-2.0-or-later), **libcurl**, **zlib**, **librist**, **SRT**,
  **libdatachannel**, **mbedtls** and the other libraries of OBS's dependency pack: each licence in `obs-deps/<name>/`.
  Sources: <https://github.com/obsproject/obs-deps> (release 2026-10-23), which names each library's upstream source.

## Source code

The complete source of YAVCU for each release is the matching tag of this repository. `README.md` says how to get
the exact OBS Studio commit above; OBS's own build fetches the dependency packs. If you
received only the program and cannot reach those sources, open an issue on this repository and a copy of the source will
be provided.

Trademarks (AMD, FidelityFX, NVIDIA, Qualcomm, Snapdragon, OBS) belong to their owners. YAVCU is not made or endorsed by
any of them.
