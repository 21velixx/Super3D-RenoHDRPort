# Super3D HDR output

Enable HDR for the game display in Windows, turn on **HDR output** in F1 → Video and restart Super3D.
Set **Peak brightness** to the calibrated display peak. Start with **Paper white** at 203 nits and
**Highlights** and **Highlight start** at 100%. Compare 0% and 100% Highlights in a bright outdoor scene.
Menus and ordinary white text should stay near paper white. Some scenes have little or no light above white.

The game composites scene lighting and bloom into a 1920×1080 RGB10_A2 target before copying it to the
window. In HDR mode the Vulkan backend uses RGBA16F for that target and the window images, preserving
linear values above 1.0 until the scRGB presentation pass. Native highlights work independently of the optional grading shaders.

## Scene grading

With HDR active, F1 adjusts the linear scene after the game's color lookup and before the HUD and final
highlight rolloff. Set all five values to 100% to bypass grading. Exposure scales scene light, contrast
pivots around 18% grey and shadows adjust darker tones. Saturation scales OKLab chroma. Highlight
saturation multiplies that scale progressively between 0.35 and 1.5 linear luminance. At zero global
saturation, the scene is grey regardless of highlight saturation. Later HUD and menu draws keep their colors.

Setup uses spirv-cross and glslc to build local alHdrCompose variants in `spirv-renodx`. Existing
installations can rerun setup and restart. For a manual rebuild from the source checkout, run
`python tools/renodx_wonder.py --super3d --data "<data root>"`. The catalog in `spirv/results.tsv`
selects the fragment shaders. If tools are missing, base HDR remains available.
A non-neutral profile logs `nvn/hdr: scene grading on`. Check for `HDR replacement` as well.

Check `nx.log` for both `nvn/hdr: HDR output on` and `nvn/hdr: Super3D composite`.
If the Vulkan surface lacks the scRGB format, the runtime falls back to SDR.

## Settings

In the F1 menu, Video tab, section HDR (also `pc-settings.ini`):

| Row | ini key | Range | Default | Applies |
|---|---|---|---|---|
| HDR output | `hdr` | 0 / 1 | 0 (off) | after a restart |
| Peak brightness | `hdr_peak` | 400-4000 nits (ini: up to 10000) | 1000 | live |
| Paper white | `hdr_paper_white` | 80-500 nits | 203 | live |
| Highlights | `hdr_highlights` | 0-300 % | 100 | live |
| Highlight start | `hdr_highlight_start` | 50-300 % | 100 | live |

- **Peak brightness**: the display's brightest output; the highlights roll off smoothly into it. Use the value the
  Windows HDR Calibration app found (LG C-series OLEDs: about 1000).
- **Paper white**: the brightness of SDR white: the SDR part of the picture, the menus and text. 203 nits is the
  ITU-R BT.2408 reference; raise it in a bright room.
- **Highlights**: how far past white the recovered highlights go. 0 % shows them clipped, exactly as in SDR.
- **Highlight start** sets the onset of the boost relative to linear white. Lower values make the rise
  above white steeper. Higher values postpone the boost.
- **SDR EOTF** controls the display gamma of the base image. The default is 2.2.

For a regression test, capture the final floating-point swapchain image before presentation.
Compute 80 × (0.2126 R + 0.7152 G + 0.0722 B) for linear scRGB. With 203-nit paper white and a
1,000-nit peak, bright glints in Bowser’s Fury should exceed 203 nits while staying within the peak.
Repeat with Highlights set to zero to verify clipping at paper white. These values describe the
signal. Display calibration and Windows tone mapping can affect the actual panel output.
