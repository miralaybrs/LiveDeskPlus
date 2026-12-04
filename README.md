# LIVEDESK PLUS v1.2

Ultra-lightweight, native Windows 10 & Windows 11 (24H2+) live wallpaper & real-time HLSL shader studio built with **C++20, Win32 API, DirectX 11, Direct2D/DirectWrite, WIC, and WASAPI** — with **zero external dependencies** (no Electron, no CEF, no Qt, no third-party audio/image libraries).

> **Author:** Hakan GERMAN · [www.markadestek.com](https://www.markadestek.com)  
> **Version:** `1.2`

---

## Features / Özellikler

- **Native Win32 Desktop Injection (`WorkerW`):** Compatible with both classic Windows 10/11 and Windows 11 24H2+ `Progman` / `WorkerW` hierarchies. Cleanly restores the static Windows wallpaper on exit.
- **DirectX 11 Shader Engine:** Zero-vertex-buffer `SV_VertexID` full-screen triangle rendering, dual `RGBA16F` Ping-Pong feedback buffers (`iPrevFrame : register(t0)`), and mipmapped photo texture support (`iBackground : register(t1)`).
- **Live HLSL Hot-Reload:** Edit any `.hlsl` shader or `common.hlsli` and save — changes recompile and hot-swap seamlessly within ~500 ms without crashing on syntax errors.
- **Modern Direct2D + DirectWrite Studio UI:**
  - Bilingual **TR / EN** live language switcher.
  - **Live Photo Preview** + **5 built-in wallpapers** (`wallpapers/`) + native Windows photo picker (`PNG`, `JPG`, `BMP`, `WEBP`, `GIF`).
  - **8 Real-Time GPU Sliders:** Speed, Intensity, Scale/Density, Mouse React, Audio React, Blur/Glow, Color Shift (with explicit **ON/OFF** toggle to preserve original photo colors), and Vignette.
  - **10 Background Gradient Presets** (vibrant dark + bright pastel) + custom **Color 1 / Color 2** Windows color picker for all non-photo effects.
  - **`+ New Custom`** shader generator and one-click **`Edit HLSL`** button.
- **WASAPI Loopback Audio + Radix-2 FFT:** Background audio capture with a self-contained 1024-point Hann-windowed Radix-2 FFT producing 64 logarithmic frequency bands and bass/mid/treble energy.
- **100% Anti-Cheat Safe Input:** Tracks mouse position and clicks strictly via `GetCursorPos` and `GetAsyncKeyState` (no low-level hooks).
- **Smart Pause (`PerformanceGuard`):** Automatically pauses GPU rendering and audio FFT (~0% CPU/GPU) whenever a fullscreen game, app, or video is active.
- **Auto-Start with Windows:** Automatically registers in `HKCU\Software\Microsoft\Windows\CurrentVersion\Run` on first launch (can be toggled ON/OFF anytime from the Studio header).

---

## Included Effects (15 Built-in HLSL Shaders)

| # | Shader | Category | Description |
|---|--------|----------|-------------|
| 01 | `01_plasma.hlsl` | Shader | Interactive neon plasma & volumetric light pillars over customizable gradient |
| 02 | `02_rain_on_glass.hlsl` | Shader | Procedural downward rain droplets on foggy glass with bokeh city lights |
| 03 | `03_audio_visualizer.hlsl` | Audio | 64-band circular neon spectrum & bass shockwave pulse |
| 04 | `04_fluid_feedback.hlsl` | Fluid | Interactive curl-noise fluid/ink trails using `RGBA16F` Ping-Pong feedback |
| 05 | `05_photo_rain.hlsl` | Photo | Realistic downward raindrops & mouse glass wiper over your photo |
| 06 | `06_photo_water_ripples.hlsl` | Photo | *(Default)* Interactive water ripples & wake refraction over your photo |
| 07 | `07_photo_parallax_3d.hlsl` | Photo | 3D pseudo-depth mouse parallax + floating atmospheric particles |
| 08 | `08_photo_audio_pulse.hlsl` | Photo | Audio-reactive bass zoom, chromatic kick, neon edges & spectrum bar |
| 09 | `09_custom_studio.hlsl` | Studio | All-in-one customizable photo mixer (Parallax + Rain + Embers + Audio) |
| 10 | `10_pastel_silk_waves.hlsl` | Shader | Bright pearlescent pastel silk ribbons |
| 11 | `11_sunlit_clouds.hlsl` | Shader | Bright daylight azure sky & volumetric sunlit FBM clouds |
| 12 | `12_prism_caustics.hlsl` | Shader | Sunlit turquoise lagoon & shimmering rainbow water caustics |
| 13 | `13_photo_sunbeams.hlsl` | Photo | Warm volumetric sunlit god-rays & falling sakura/light petals |
| 14 | `14_matrix_rain.hlsl` | Shader | Classic cascading phosphor green Matrix digital code rain |
| 15 | `15_photo_snowfall.hlsl` | Photo | Multi-layer soft bokeh snowfall drifting downward over your photo |
| 16 | `16_cyber_synthwave.hlsl` | Shader | Retro-futuristic neon Synthwave sun, laser grid & horizon mountains |
| 17 | `17_cosmic_blackhole.hlsl` | Shader | Interstellar swirling accretion disk & gravitational-lensing starfield |
| 18 | `18_neon_aurora.hlsl` | Shader | Shimmering Northern Lights (Aurora Borealis) & glossy lake reflection |

---

## Project Architecture

```text
LiveShaderEngine/
├── CMakeLists.txt
├── src/
│   ├── main.cpp                   # wWinMain, high-precision frame limiter, startup & main loop
│   ├── core/
│   │   ├── DesktopWindow.h/cpp    # Win32 WorkerW injection (Win10 & Win11 24H2+)
│   │   ├── TrayIcon.h/cpp         # Custom 32-bit ARGB neon tray icon & minimal menu
│   │   ├── ControlPanel.h/cpp     # Hardware-accelerated Direct2D + DirectWrite Studio UI
│   │   └── PerformanceGuard.h/cpp # Smart Pause on fullscreen games/videos
│   ├── graphics/
│   │   ├── DX11Renderer.h/cpp     # Device, SwapChain, SV_VertexID full-screen triangle
│   │   ├── PingPongBuffer.h/cpp   # Dual RGBA16F RenderTarget/SRV feedback textures
│   │   ├── ShaderManager.h/cpp    # Runtime D3DCompileFromFile + 500ms Hot-Reload
│   │   └── TextureLoader.h/cpp    # Native WIC photo loader with GPU mipmap generation
│   └── input/
│       ├── MouseTracker.h/cpp     # Anti-cheat safe mouse polling
│       └── AudioAnalyzer.h/cpp    # WASAPI Loopback capture + 1024-pt Radix-2 FFT
├── shaders/                       # common.hlsli + 15 ready-to-use HLSL pixel shaders
└── wallpapers/                    # 5 bundled high-resolution wallpapers
```

---

## Building from Source

### Option 1: CMake + MSVC (Visual Studio 2022)
```powershell
cmake -S . -B build -A x64
cmake --build build --config Release
```

### Option 2: MSYS2 UCRT64 (`g++` standalone static build)
```powershell
g++ -std=c++20 -O2 -Wall -Wextra -municode -mwindows -static `
    -DUNICODE -D_UNICODE -DNOMINMAX -DWIN32_LEAN_AND_MEAN `
    -Isrc src/main.cpp src/core/*.cpp src/graphics/*.cpp src/input/*.cpp `
    -o build/LiveDeskPlus.exe `
    -ld3d11 -ldxgi -ld3dcompiler -ld2d1 -ldwrite -luser32 -lgdi32 -lshell32 -ladvapi32 -lole32 -lavrt -lwindowscodecs -lcomdlg32
```

---

## Security & Privacy Policy

- **Reproducible Open-Source Builds:** Official release binaries are built directly from this public repository's source code via GitHub Actions (`windows-latest`, MSVC x64).
- **Windows SmartScreen Note:** Because the binary is currently unsigned, Windows SmartScreen may show a one-time warning on first launch (*More info → Run anyway*). You can also inspect the code and build from source in seconds.
- **Privacy Policy:** LIVEDESK PLUS runs 100% locally on your Windows PC. It does not collect, store, or transmit any personal data, telemetry, or audio recordings. Audio captured via WASAPI loopback is processed strictly in-memory for real-time FFT visualization and is never saved or sent over the network.

---

## License

MIT License — Copyright (c) 2026 Hakan GERMAN ([www.markadestek.com](https://www.markadestek.com))
