# Super3D

[![Version](https://img.shields.io/badge/version-v0.8.0-e60012?style=flat-square)](https://github.com/vfjoo888/Super3D/releases)
[![Platforms](https://img.shields.io/badge/platforms-Windows%20%7C%20Linux-0078d4?style=flat-square)](#supported-platforms)
[![Graphics](https://img.shields.io/badge/graphics-Vulkan%201.3-ac162c?style=flat-square)](#requirements)
[![License](https://img.shields.io/badge/license-MIT-green?style=flat-square)](LICENSE)

A static recompilation of **Super Mario 3D World + Bowser's Fury** (`010028600EBDA000`, `v1.0.0` & `v1.2.2`) for PC using a native Vulkan / NVN runtime.

> [!WARNING]
> **Beware of fake fixes in GitHub comments.** Never paste an unverified command into PowerShell or a terminal, especially if it downloads and immediately runs a script. A comment claiming to fix setup or clear a cache could install malware.
>
> Follow the instructions in this README and download builds from [official Super3D releases](https://github.com/vfjoo888/Super3D/releases). If you see a suspicious comment, report it to GitHub and alert the maintainers without reposting the command.

> **Disclaimer:** This repository contains **no copyrighted game assets, binaries, shaders, or keys**. You must supply your own legally dumped Nintendo Switch copy (ExeFS & RomFS).

---

## Project Status & Testing

- **Tested Hardware & Performance:** Tested on **NVIDIA RTX 5060 Ti (16 GB VRAM)**:
  - **Linux:** Tested in **World 1** and the first levels of **World Star** at a stable **240 FPS**.
  - **Windows:** Tested up to **World 2** at **200–240 FPS**.
- **Other GPUs:** Other graphics cards (AMD, Intel, and other NVIDIA models) are currently **largely untested** — performance may vary depending on your PC.
- **Game Coverage:** Later worlds and ***Bowser's Fury*** have not been fully tested yet.

## Supported Platforms

- **Windows (x64)** and **Linux (x64)**, supporting **16:9**, **16:10**, **21:9**, and **32:9** (including `2.39:1` / `2.40:1` cinema ultrawide).

## Built On

[vfjoo888](https://github.com/vfjoo888) created Super3D using the **ToTK recomp** framework and [**SuperWonders**](https://github.com/vfjoo888/SuperWonders). The [license](LICENSE) preserves the credit for BelmanteGu’s original code inherited through SuperWonders.

---

## Features

### Graphics & Display
- **Native Vulkan 1.3 Backend** — Full NVN-to-Vulkan translation with Maxwell-to-SPIR-V shader translation, GPU ASTC decoding, async pipeline compilation, and internal resolution scaling (up to **4K+** with crisp 1x bloom/blur passes).
- **High-FPS Support** — Fixed 60 Hz simulation timestep with interpolated camera and skeletal animations (`30 / 60 / 72 / 80 / 90 / 120 / 144 / 240 FPS / Uncapped`).
  - **Uncapped (experimental)** removes the software limiter. Set VSync to **On** to follow the display refresh rate or **Off** for maximum throughput. Uncapped falls back to 60 FPS during LAN sessions or when high-FPS interpolation is unavailable. Scene-specific limits still apply.
- **GPU scheduling** — Early GPU submission defaults to Auto and compares frame times in stable scenes. Optional low latency uses NVIDIA Reflex or AMD Anti-Lag 2 on supported Vulkan drivers. Shadow resolution is relative to the original shadow map, independent of internal resolution.
- **Ultrawide & 16:10 Support** — Native camera/projection scaling, widened render targets, cinema `2.39:1` / `2.40:1` HUD overscan, and automatic UI layout mods.
- **HDR & Visual Enhancements** — Optional scRGB HDR output with scene grading, FSR 1 / Mitchell-Netravali / Bilinear upscaling (with linear-space Box/Area downscaling), 3D-only FXAA/SMAA anti-aliasing (keeping 2D UI crisp), anisotropic filtering (`up to 16x`), and shadow resolution scaling (`1x / 2x / 4x`).

### Controls, Camera & Online
- **Mouse Camera, Touch Pointer & Keyboard Rebinding** — Smooth direct mouse camera control in both *3D World* and *Bowser's Fury*, customizable left/right click actions, optional **Right Stick touch pointer** (`R` + Right Stick with `R3` click and adjustable sensitivity), auto-hiding cursor after inactivity, and full keyboard movement (`WASD` / custom) + controller remapping with per-stick deadzones.
- **Controller-Friendly Software Keyboard (`swkbd`)** — Built-in Switch-style on-screen keyboard navigable with both gamepad and mouse/keyboard, localized in 13 languages.
- **Experimental LAN for 2–4 PCs** — In Launcher → Settings → LAN / Tailscale or F1 → Network, enter the private IPv4 addresses of **all other PCs**, separated by commas. Leave your local IP blank for automatic routing. Save and restart on every PC. For Tailscale, connect all PCs first and use their Tailscale IPv4 addresses. Only add trusted peers.
  - For three PCs ending in .1, .2 and .3, PC 1 enters `100.64.0.2,100.64.0.3`, PC 2 enters `100.64.0.1,100.64.0.3` and PC 3 enters `100.64.0.1,100.64.0.2`. Replace these examples with your actual addresses.
  - Use the same build and game version on all PCs. Select Local Wireless Play, have one PC create the room and let the others join. The game supports up to four players in total.
  - For best stability, set every PC to **60 FPS**. During a LAN session at this cap, the game skips extra simulation steps after slow frames. Offline timing is unchanged.
  - **Test connection** checks  - **Test connection** checks UDP 39822 with every configured PC and displays the slowest reply. Gameplay also needs UDP 12345 between each pair. A missing PC can cause a ping timeout.
  - LAN disables cheats, Wii U movement, 360° analog movement and Disable Depth of Field. Disable LAN and restart to restore offline preferences.

### Gameplay, Cheats & QoL
- **In-Game Overlay (`F1`)** — Dear ImGui menu (`13` languages) for display, graphics, audio, controller remapping, performance metrics, and speedrun timer.
- **Built-in Cheats & Physics Tweaks** — **Inf time**, **999 lives**, **Max green stars (380)**, **Invincibility**, **Disable Depth of Field**, **360° analog movement**, **Wii U physics**, **Camera speed**, and **FOV scale**.
- **Profiles & Emulator Save Import** — Multiple user profiles with automatic save detection (`GameData.bin`) from Eden, Ryujinx, Ryubing, Yuzu, Sudachi, Suyu, and Citron.
- **Polished Windows Experience** — Native GUI application (no background console window), clear fatal-error dialogs, and automatic runtime DLL discovery.

---

## Requirements

- **Your own dumped copy** of *Super Mario 3D World + Bowser's Fury* (`v1.0.0` or `v1.2.2`, `ExeFS` + `RomFS`)
- **OS:** Windows 10/11 (64-bit) or Linux (x86-64)
- **GPU:** Vulkan 1.3 capable GPU with up-to-date drivers *(older Vulkan 1.2 GPUs such as NVIDIA Kepler GTX 600/700 series are not supported)*

Windows and Linux builds select x86-64-v3 (AVX2) or x86-64-v2 (including SSE4.2 and POPCNT) at startup. Keep both runtime modules beside the executable. If you move an installation between CPU tiers, run game setup again on the destination PC.

### Estimated Hardware Requirements

> **Note:** These specs are approximate estimates based on how the runtime behaves — only an RTX 5060 Ti has been extensively tested so far.

**Minimum (720p / 60 FPS):**
- **CPU:** Modern 4+ core x86-64 CPU with SSE4.2 (e.g., Intel Core i5-8400 / AMD Ryzen 5 2600 or newer — single-thread performance matters most)
- **GPU:** Vulkan 1.3 GPU with 2–4 GB VRAM (e.g., NVIDIA GTX 950/1050+, AMD RX 460/560+, or Intel Iris Xe / Arc). On 2–4 GB VRAM GPUs, enable **Low VRAM profile** in **Settings → System**
- **RAM:** 8 GB minimum (16 GB recommended, as the game allocates ~3.1 GB guest heap plus Vulkan/driver memory)
- **Storage:** ~5 GB free space for extracted game files and shader/pipeline cache

**Recommended (1080p–1440p / High FPS):**
- **CPU:** AMD Ryzen 5 5600 / Intel Core i5-12400 or better (single-thread speed is the main bottleneck for 120–240 FPS)
- **GPU:** NVIDIA RTX 2060 / AMD RX 6600 or better (6+ GB VRAM)
- **RAM:** 16 GB+

**Build Toolchain (building from source only):**
- CMake `>= 3.25` & Ninja
- Clang / LLVM-MinGW (Windows) or Clang (Linux)
- Vulkan SDK (`glslc` / `glslangValidator`)
- Python 3 (`capstone`, `lz4`, `zstandard`, `fontTools`) + .NET SDK (for `spirv_harness`)

---

## How to Install

1. Download the latest release archive from **GitHub Releases** (e.g., `Super3D-v0.8.0-Windows-x64.zip` on Windows, or the Linux release) and extract it to a folder — or install Super3D directly via **RecompLauncher**.
2. Launch `Super3D-launcher.exe` (Windows) or the Linux AppImage.
3. Open the **Game files** tab and select your legal dump of *Super Mario 3D World + Bowser's Fury* (`v1.0.0` or `v1.2.2`, `ExeFS` + `RomFS`) so the launcher can extract and prepare the game data and shaders.
4. Click **Play**.

---

## How to Update

- **Built-in Updater (Recommended):** Open the **Updates** tab in the launcher (or click the update-available notification banner). Super3D downloads the release, verifies its SHA-256 checksum, installs over the existing copy, and restarts automatically while keeping your saves, settings, mods, and game files intact.
- **RecompLauncher:** If you installed Super3D through **RecompLauncher**, let RecompLauncher manage updates automatically.
- **Manual Update:** Download the newer release archive from GitHub Releases and extract it over your existing Super3D folder.

---

## Building from Source

Configure and build with `NX_GAME=super3d`:

```bash
cmake -B build-super3d -G Ninja -DNX_GAME=super3d -DCMAKE_BUILD_TYPE=Release
cmake --build build-super3d -j
```

Then prepare your game data (ExeFS + RomFS) using `tools/setup_game.py` or the built-in launcher UI.

---

## Project Layout

| Path | Description |
| :--- | :--- |
| [`games/super3d/`](games/super3d/) | Game-specific entry point & hooks (`super3d`) |
| [`runtime/`](runtime/) | HLE kernel, OS/SDK services, audio, input, overlay, and Vulkan NVN backend |
| [`recomp/`](recomp/) | Static AArch64-to-C++ recompiler & `nso2bin` |
| [`tools/`](tools/) | Game setup (`setup_game.py`), Maxwell shader extraction/translation, and packaging scripts |
| [`docs/`](docs/) | Technical documentation for the runtime, NVN backend, and shader translator |

---

## License

This project is licensed under the **MIT License** — see [LICENSE](LICENSE) for details.


### Troubleshooting and profiling

- **Windows error 126** — From the extracted release folder, run `game-build\python\python.exe -I game-build\check_game_dll.py`. For a custom data folder, append `--data-root "D:\My Super3D data"`. This checks imported DLLs without executing the game library.
- **Vulkan compatibility** — Intel desktop GPUs use static uniform buffers with pipelined submissions. NVIDIA keeps dynamic buffers by default. Try `NX_NVIDIA_STATIC_UBO=1` for driver issues. The first launch after switching may rebuild graphics pipelines.
- **Renderer CPU timings** — Set `NX_REPLAY_PROFILE=1` before launch. Look for `replay CPU phase` in `nx.log` after 600 frames. Draw and compute totals include nested phases, so do not sum them.
- **LAN** — Use matching builds. The connection test requires both launchers or games to be open with each other configured. Copy your IP with the button next to the resolved address. A successful ping does not guarantee that the gameplay port is reachable.

## RenoDX HDR Port

Experimental native RenoDX HDR integration for Super3D.

### Credits

- [vfjoo888](https://github.com/vfjoo888/Super3D) - Original Super3D recompilation project.
- [souperman9](https://gamebanana.com/mods/693904) - Original game-specific RenoDX HDR mod.
- [ShortFuse](https://github.com/clshortfuse/renodx) - Creator of RenoDX.
- Ritsu - Creator of RenoVK.
- All original upstream and third-party contributors.
- 21velixx - AI-assisted porting and manual testing.

This port was largely vibe-coded using ChatGPT and has not been
tested throughout the entire game.

### Experimental Status

The source contains unfinished DLSS and temporal rendering code.
DLSS is not supported by this release and should remain disabled.

This is an unofficial experimental fork.

