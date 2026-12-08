# Yet Another Capture Utility (YACU)

A low-latency viewer for capture cards on Windows, for playing consoles and other devices through a PC monitor.
It runs on the OBS Studio engine (libobs) and adds frame generation, scaling filters and other
features inspired by Lossless Scaling, all in one keyboard-friendly window.

![YACU showing a MiSTer FPGA through an AVerMedia GC573 at 60 fps, with the status bar showing the frame rate, frame generation, renderer, delay and dropped frames](docs/images/yacu-main-window.png)

## Features

- **Capture:** any capture card that works in OBS Studio, as well as window, display and game capture.
  Sound plays through the output device you pick, with volume, mute and a sync offset.
- **Frame generation:** Video > Frame Generation offers Auto (x2), Always x2, fixed x3 and x4, and Adaptive (to a target
  frame rate). It uses the program's own generator or AMD's frame rate conversion, with Flow Scale and Performance Mode
  settings. A Driver mode is available for AMD Fluid Motion Frames.
- **Scaling filters:** Bilinear, Nearest, Integer, Sharp Bilinear, Lanczos, Bilinear + CAS, AMD FSR 1,
  NVIDIA Image Scaling, Snapdragon GSR, Anime4K and xBR, with adjustable sharpness and scale factor.
- **Video and audio filters:** OBS's own filters, VST 2 and VST 3 plugins, ReShade `.fx` effects, and third-party
  OBS plugins (from `%ProgramData%\obs-studio\plugins` or an installed OBS Studio).
- **Deinterlacing** for interlaced sources such as composite and S-Video cards.
- **Display:** Direct3D 11, 12 or 10 renderer, VSync, frame rate limit, crop, keep aspect ratio, zoom,
  fullscreen, always on top, preferred display and preferred GPU.
- **Recording:** MKV, MP4 or hybrid MP4, with x264, AMD, NVIDIA or Intel encoders. Simple and Advanced settings
  are available.
- **Screenshots:** raw (as captured), processed (as shown on screen), or both.
- **Profiles**, a sync test, a preview window, and an advanced status bar showing latency, jitter, frame rates and
  filter timing.
- **Accessibility:** every function is reachable from the keyboard and has an accessible name for screen readers.
  The program has dark and light themes, and follows Windows high contrast mode.

## Requirements

- Windows 10 or 11, 64-bit.
- The [Microsoft Visual C++ Redistributable](https://aka.ms/vs/17/release/vc_redist.x64.exe) (x64, latest). Most PCs
  already have it; without it Windows reports that `VCRUNTIME140.dll` was not found.
- A graphics card with Direct3D 11. AMD frame rate conversion and the Fluid Motion Frames mode need an AMD Radeon
  card.
- A capture card that works in OBS Studio, for the capture-card features.

## Download and run

Download the zip from [Releases](../../releases), unzip it anywhere and start `bin\64bit\yavcu.exe`. Choose your card
with File > Capture Source (Ctrl+D).

Settings are saved in `yavcu.ini` next to `yavcu.exe`, or in `%APPDATA%\YetAnotherVideoCaptureUtility` when that
folder can't be written (for example under Program Files). The log is in `%APPDATA%\YetAnotherVideoCaptureUtility`
(Help > Open Log Folder). The program file and that folder keep the project's first name, Yet Another Video Capture
Utility (YAVCU), so settings from earlier versions still work.

### For the lowest delay

Programs that tint, dim or draw over the whole screen, such as the eye-care utility CareUEyes, add a slight delay. While
one runs, Windows has to compose every frame instead of sending the picture straight to the screen, which costs about
one monitor refresh (17 ms at 60 Hz). Close them while you play. On the developer's PC (GC573, 1080p60, 60 Hz monitor),
the time from the capture card to the screen was 45 ms with CareUEyes running and 25 to 27 ms without it, in a window
and in fullscreen alike.

## Building from source

You need **Visual Studio 2026** with the "Desktop development with C++" workload and the **C++ ATL** component
(`Microsoft.VisualStudio.Component.VC.ATL`), plus Git. The build uses the CMake that comes with Visual Studio.

```powershell
git clone https://github.com/unwarymouse/YetAnotherCaptureUtility.git
cd YetAnotherCaptureUtility

# OBS Studio at the exact commit YACU is built against (33.0.1-33-gfe1ed7955), in the folder obs-studio
git clone --recurse-submodules https://github.com/obsproject/obs-studio.git obs-studio
git -C obs-studio checkout --recurse-submodules fe1ed7955f300efd17fc59f65938388e43d8bb06
git -C obs-studio submodule update --init --recursive

# First time only: build OBS (it applies YACU's patches in patches\obs-studio, then downloads about
# 1.7 GB of dependencies), copy its runtime into dist\,
# and fetch the AMF SDK headers
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\build-obs.ps1
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\make-dist.ps1
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\fetch-amf.ps1

# Build the program and run its tests
.\build.bat
```

The program goes into `dist\bin\64bit\yavcu.exe`. `run.bat` starts it.

`scripts\make-release.ps1 -Version 0.1.0` packages the release zips into `release\`. The program zip is a clean copy of
`dist\`, without your settings, caches, shaders or the test programs. The source zip holds every file git tracks.

The tests open short-lived windows and play through the default sound device. The `engine` test fails on its
audio monitoring line when another program is using the sound device exclusively.

## Licence

YACU is free software under the GNU General Public License, version 2 or (at your option) any later version. See
[`LICENSE`](LICENSE). It contains and ships third-party code under compatible licences. See
[`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md).
