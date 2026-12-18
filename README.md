# Gaaju

Free, open-source lens emulation for DaVinci Resolve. *Gaaju* (గాజు) is Telugu for glass.

Pick from 1,500+ measured lenses and character presets, then add their distortion, chromatic aberration, vignetting, bokeh, swirl and glow to your footage. You can take individual traits from different lenses and push them past what the real glass does.

Gaaju is built on [LensCharacter](https://github.com/kevintosi/LensCharacter) by Kevin Tosi and its [Windows fork](https://github.com/joukoh/LensCharacter) by Jouko. Their work is the foundation; see [Credits and licences](#credits-and-licences).

## Status

Early. Release 0.2.0 is for DaVinci Resolve on macOS and Windows: download the installer from [gaaju.ssaisreenivas.in](https://gaaju.ssaisreenivas.in) or the [releases page](https://github.com/Sreenivas1323/gaaju/releases).

What works today:

- **Measured lenses**: real distortion, lateral chromatic aberration and vignetting for 1,540 lenses from the [Lensfun](https://github.com/lensfun/lensfun) database
- **Character presets**: hand-built bokeh, cat-eye, swirl and glow for lenses like the Helios 44-2, Petzval, Trioplan and Super Takumar, linked to measured geometry where it exists
- **Lens browser**: search by name, maker or mount, with a preview of each lens's distortion and bokeh shape
- **Mix & Match**: take distortion from one lens and bokeh from another
- **Overdrive**: push any trait past the real lens without breaking the image
- **Real aperture behaviour**: stopping down shrinks the blur, fades cat-eye and swirl, and shows the iris blades
- **Coma**: bright points smear into comets toward the corners, strongest wide open
- **Fringing**: a coloured halo on bright, high-contrast edges, even where the image is in focus
- **Depth map focus**: connect a depth map to the second input and choose which depth stays sharp; sharp areas do not smear into blurred ones
- **Camera inputs**: Linear, DaVinci Intermediate, Rec.709 Gamma 2.4, sRGB, ACEScct, ACEScc, ARRI LogC3 and LogC4, Sony S-Log3, Panasonic V-Log, Canon Log 2 and 3, Blackmagic Film Gen 5, RED Log3G10, Fujifilm F-Log and F-Log2, Apple Log and DJI D-Log
- **Custom lenses**: build your own and save it to your library
- **GPU accelerated** with Metal on the Mac and CUDA on NVIDIA GPUs on Windows, plus Fast and Geometry Only modes for smooth playback

What is being added, in this order:

1. Faster full-quality playback. On an M4 Max a UHD frame takes roughly 25 to 30 ms in Fast quality, which plays in real time at 24 fps, and roughly 55 to 60 ms in Full. `make bench` shows where the time goes.
2. Bloom, colour cast, a master blend and the remaining controls a full lens simulator needs
3. Measured profiles for bokeh, coma, bloom and fringing, captured from real lenses

Everything above is checked by `make test` outside Resolve. Inside Resolve 21 (Apple silicon) the Mac build loads, shows its controls and renders through a Fusion composition, and that frame matches the standalone render. It has not yet had hands-on use on the Edit and Color pages, on older versions of Resolve or on Intel Macs, and the depth map input is untested in Resolve.

The Windows build (CUDA on NVIDIA GPUs, the CPU otherwise) is built and checked by GitHub Actions on every change: the self-test, the plugin binary, and an install and uninstall. Its CUDA path comes from the fork, where it was tested in Resolve 21.2 with an RTX 40-series GPU, but Gaaju's Windows build has not been tried in Resolve yet. See [`ofx/WINDOWS.md`](ofx/WINDOWS.md).

Known rough edge: very stretched bokeh, such as the Petzval's swirl and the anamorphic ovals, can show a faint weave of the sample pattern on pinpoint highlights.

## Install on macOS

1. Download `Gaaju-0.2.0-mac-universal.pkg` from the [latest release](https://github.com/Sreenivas1323/gaaju/releases/latest) and double-click it.
2. Gaaju is not yet signed with an Apple developer certificate, so macOS will say it cannot check the installer. Open System Settings → Privacy & Security, scroll to the message about Gaaju and choose **Open Anyway**. On macOS 14 or earlier, Control-click the installer and choose Open.
3. Follow the installer. It puts `Gaaju.ofx.bundle` in `/Library/OFX/Plugins`.
4. Restart Resolve. The effect is under **Effects → OpenFX → Gaaju**.

From Terminal, which skips the warning in step 2:

```bash
curl -LO https://github.com/Sreenivas1323/gaaju/releases/download/v0.2.0/Gaaju-0.2.0-mac-universal.pkg
sudo installer -pkg Gaaju-0.2.0-mac-universal.pkg -target /
```

It needs macOS 11 or later and runs on Apple silicon and Intel.

## Install on Windows

1. Download `Gaaju-0.2.0-windows-x64.exe` from the [latest release](https://github.com/Sreenivas1323/gaaju/releases/latest).
2. Close DaVinci Resolve and run the installer. It is not signed yet, so Windows may say it protected your PC: choose **More info**, then **Run anyway**.
3. The installer puts `Gaaju.ofx.bundle` in `C:\Program Files\Common Files\OFX\Plugins`.
4. Open Resolve. The effect is under **Effects → OpenFX → Gaaju**.

It needs 64-bit Windows 10 or 11. It renders on NVIDIA GPUs from the GTX 10 series on, with a driver from 2023 or later; on other GPUs Resolve runs it on the CPU, which is much slower. To remove it, uninstall **Gaaju** in Settings → Apps. A zip for installing by hand, build steps and troubleshooting are in [`ofx/WINDOWS.md`](ofx/WINDOWS.md).

## Build from source on macOS

You need the Xcode Command Line Tools and DaVinci Resolve, which ships the OpenFX SDK.

```bash
cd ofx
make            # build/Gaaju.ofx.bundle
make test       # CPU/GPU agreement, optics checks, camera curves, lens browser snapshots
make bench      # GPU time of each part of the look on a UHD frame
make showcase   # the pictures on the website, rendered by the plugin's own kernel
make pkg        # ../dist/Gaaju-<version>-mac-universal.pkg, the installer
sudo make install
```

Restart Resolve. The effect is under **Effects → OpenFX → Gaaju** on the Edit and Color pages.

To uninstall, open `/Library/OFX/Plugins` in Finder (⌘⇧G) and move `Gaaju.ofx.bundle` to the Bin.

## Quick start

1. Add **Gaaju** to a clip and set **Input Encoding** to match how the clip is encoded when it reaches the node: *Gamma 2.4* for a standard Rec.709 project, *DaVinci Intermediate* if you're colour managed, or the camera's own log curve if the node sits before any conversion. Put it early in the node tree, after the input colour transform and before grades, LUTs and film emulation, so highlights still carry their full brightness.
2. Click **Choose Lens…** and pick a lens. Choosing a lens sets **Aperture** wide open.
3. Use the **Look** sliders to scale each trait, including Coma and Fringing: 1 is the real lens, 0 turns it off, higher values overdrive it. Measured primes are subtle, so try 5–20 on Distortion and Chromatic Aberration to see them clearly.
4. Use **Focus** to set how much blur there is and where. Bokeh shape and swirl appear in the blurred areas and toward the corners. **Sharp Area Softness** adds a slight defocus to the sharp area too, for footage that looks too crisp.
5. For playback, set **Quality** to *Fast* or *Geometry Only*. Set it back to *Full* before you deliver.

**Focus Area** decides where the blur goes: the whole frame, a sharp centre, the clip's alpha, or a depth map. For a depth map, connect it to the node's second input, choose *From Depth Map*, and set **Depth In Focus** to the grey level of the subject. At the border between depths the blur can pick up a little of the sharp side.

## Code

[`site/`](site/) is the website at [gaaju.ssaisreenivas.in](https://gaaju.ssaisreenivas.in), plain HTML with no build step. See [`ofx/README.md`](ofx/README.md) for the code layout and how to regenerate the lens data, and [`docs/architecture.html`](docs/architecture.html) for the original design notes. [`dctl/`](dctl/) holds the original single-file DCTL prototype. The Windows build is described in [`ofx/WINDOWS.md`](ofx/WINDOWS.md) and runs in [GitHub Actions](.github/workflows/windows.yml).

## Credits and licences

- Code: MIT, see [LICENSE](LICENSE). Based on [LensCharacter](https://github.com/kevintosi/LensCharacter) by Kevin Tosi and the [Windows fork](https://github.com/joukoh/LensCharacter) by Jouko.
- Measured lens data: converted from the [Lensfun](https://github.com/lensfun/lensfun) database, CC BY-SA 3.0.
- [nlohmann/json](https://github.com/nlohmann/json), MIT.
- OpenFX Support library, BSD, The Open Effects Association.

Lens and brand names are used only to describe the lenses being emulated. Gaaju is not affiliated with or endorsed by any lens manufacturer. The character presets are artistic approximations, not measurements.
