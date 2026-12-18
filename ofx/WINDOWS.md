# Gaaju on Windows

The Windows plugin renders with CUDA on NVIDIA GPUs and falls back to the CPU on other GPUs. The lens maths is the same `LensKernel.h` the Mac build uses, so both platforms give the same picture.

> **Status:** every release is built and checked by [GitHub Actions](../.github/workflows/windows.yml): the self-test, the plugin's exports, and an install and uninstall with the installer. The runners have no GPU, so the CPU-vs-CUDA comparison runs only when you build on a PC with an NVIDIA GPU. The CUDA path this comes from was tested in DaVinci Resolve 21.2 on Windows 11 with an RTX 40-series GPU; Gaaju's Windows build itself has not been tried in Resolve yet. Please [report](https://github.com/Sreenivas1323/gaaju/issues) anything that fails.

To use the plugin, install the download (below). You only need the build steps further down to change the code.

## Install the download

You need a 64-bit Windows 10 or 11 PC and DaVinci Resolve. For GPU rendering you need an NVIDIA GPU, GTX 10 series or newer, with a driver from 2023 or later (version 527 or newer). Nothing else: the CUDA runtime is built into the plugin. On other GPUs Resolve renders Gaaju on the CPU, which works but is much slower.

1. Download `Gaaju-…-windows-x64.exe` from the [latest release](https://github.com/Sreenivas1323/gaaju/releases/latest).
2. Close DaVinci Resolve and run the installer.
3. The installer is not signed yet, so Windows may say it protected your PC. Choose **More info**, then **Run anyway**.
4. Accept the licence and choose **Install**. It puts `Gaaju.ofx.bundle` in `C:\Program Files\Common Files\OFX\Plugins\`, replacing any earlier Gaaju.
5. Open Resolve. The effect is under **Effects → OpenFX → Gaaju** on the Edit and Color pages. Check **Preferences → System → Memory and GPU → GPU Processing Mode** is *CUDA* or *Auto*.

To uninstall, remove **Gaaju** in **Settings → Apps → Installed apps**.

**Without the installer:** download `Gaaju-…-windows-x64.zip` instead, extract it, and move the `Gaaju.ofx.bundle` folder into `C:\Program Files\Common Files\OFX\Plugins\` (create `OFX` and `Plugins` if they are missing; Windows asks for administrator permission).

If Windows' **Smart App Control** is on, it may stop Resolve from loading the unsigned plugin.

## Build from source

### What you need (one time)

1. **An OpenFX SDK.** If DaVinci Resolve is installed, the build uses the SDK it ships: Resolve 21 puts it in
   `C:\ProgramData\Blackmagic Design\DaVinci Resolve\Support\Developer\OpenFX`, older versions in
   `C:\Program Files\Blackmagic Design\DaVinci Resolve\Developer\OpenFX`. Otherwise it downloads the
   open-source [OpenFX 1.5.1](https://github.com/AcademySoftwareFoundation/openfx), which has the same GPU
   extensions; the release builds use that one.
2. **Visual Studio 2022 Community** with the **Desktop development with C++** workload: [visualstudio.microsoft.com](https://visualstudio.microsoft.com/downloads/).
3. **CMake 3.20 or newer:** `winget install Kitware.CMake`, or use the copy that comes with Visual Studio by building from the *Developer Command Prompt for VS 2022*.
4. **NVIDIA CUDA Toolkit 12.x** (12.9 for release builds): [developer.nvidia.com/cuda-downloads](https://developer.nvidia.com/cuda-downloads).
   - Install it **after** Visual Studio, so it adds its Visual Studio integration.
   - Build from a terminal opened **after** the install. An older terminal lacks the `CUDA_PATH` variables, and the build then says the CUDA render path is OFF.
   - Use a 12.x toolkit. `winget install Nvidia.CUDA` installs the newest one (13.x), which can't build for GTX 10-series GPUs and needs a newer driver. Pick a 12.x version with `winget install -e --id Nvidia.CUDA --version 12.9`.
   - Your NVIDIA driver must support the toolkit version. Run `nvidia-smi`: the "CUDA Version" it shows must be at least the toolkit's version. If it's lower, update the driver.
   - People who only *use* the plugin need just the NVIDIA driver. The CUDA runtime is built into the plugin.

### Build and test

Double-click `ofx\build-windows.bat`, or run it from a Command Prompt. It configures the build, compiles into `ofx\build-win\` and runs the self-test.

A good run includes lines like:

```
  CUDA device: NVIDIA GeForce RTX 4070 Ti (compute 8.9)
  ok    CUDA kernel compiled and ran (rc=0)
  ok    CPU vs CUDA: mean |diff| ..., 0 of 2073600 values differ by > 0.01
  CUDA time per UHD frame, Helios, Sharp Centre (best of 4): ...
All checks passed
```

The test images (`*.ppm`, `browser_preview_sw.ppm`) go to `ofx\build-win\`.

On a PC without an NVIDIA GPU the self-test says `skip  no CUDA device on this machine` and runs the GPU checks on the CPU. Set `GAAJU_REQUIRE_GPU=1` to make that a failure instead.

### Build the downloads

With [Inno Setup 6](https://jrsoftware.org/isinfo.php) installed (`winget install JRSoftware.InnoSetup`):

```
cmake --build build-win --config Release --target installer release_zip
```

Both go to `ofx\build-win\dist\`. The version comes from `ofx\VERSION`, which the Mac build reads too. Pushing a tag `v<version>` makes GitHub Actions build them and attach them to that release.

**Shared folder with the Mac:** the Windows build writes only to `ofx\build-win\` and the Mac build only to `ofx/build/`, so one folder can serve both machines. Run `git` from one machine only. If the folder is a network share, the script still works: `pushd` maps a temporary drive letter.

### Install your build

Close Resolve, then from an **administrator** Command Prompt:

```
ofx\build-windows.bat install
```

Or copy `ofx\build-win\Gaaju.ofx.bundle` into `C:\Program Files\Common Files\OFX\Plugins\` yourself.

In Resolve, check **Preferences → System → Memory and GPU → GPU Processing Mode** is *CUDA* (or *Auto*). The effect is under **Effects → OpenFX → Gaaju**.

To uninstall, delete `C:\Program Files\Common Files\OFX\Plugins\Gaaju.ofx.bundle`.

## Where things go

| What | Where |
|---|---|
| Saved custom lenses | `%APPDATA%\Gaaju\Profiles\` |
| Plugin log (render modes, CUDA errors) | `%LOCALAPPDATA%\Gaaju\Gaaju.log` |

## Troubleshooting

- **"CUDA Toolkit not found: building without the CUDA render path"**: the toolkit, or its Visual Studio integration, is missing, or the terminal was opened before the toolkit was installed. Open a new terminal; if that doesn't help, reinstall the CUDA Toolkit after Visual Studio. Then delete `ofx\build-win` and build again. Without CUDA, the plugin still works but renders on the CPU, which is much slower.
- **"No OpenFX SDK in …"**: the `OFX_SDK` you passed isn't an SDK folder. Point it at Resolve's `Developer\OpenFX` folder or an openfx checkout, or pass `-DOFX_SDK=` to find or download one.
- **The self-test says `no CUDA device on this machine`** on a PC with an NVIDIA GPU: update the NVIDIA driver.
- **The effect doesn't appear in Resolve**: check the bundle is at `C:\Program Files\Common Files\OFX\Plugins\Gaaju.ofx.bundle\Contents\Win64\Gaaju.ofx`, then restart Resolve. If Resolve flagged the plugin as failed, it skips it until you reset its plugin cache.
- **A render error in Resolve**: look for `CUDA render failed (error N)` in the plugin log, and include it when reporting. To rule out the plugin's GPU memory pool, set the environment variable `GAAJU_CUDA_NOPOOL=1` (System Properties → Environment Variables), restart Resolve, and try again.

## GPU support

The build compiles machine code for GTX 10 (Pascal), RTX 20 (Turing), RTX 30 (Ampere), RTX 40 (Ada) and, with CUDA 12.8 or newer, RTX 50 (Blackwell) GPUs. It also includes PTX of the newest of those, which later GPUs compile when the plugin first loads. To target other GPUs, pass for example `-DLC_CUDA_ARCHITECTURES="75-real;86-real;89-virtual"` when configuring.
