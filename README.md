<div align="center">

<img src="https://winstellar.fr/assets/logo.png" alt="WinStellar" width="150">

# WinStellar

### Your subs, raw and revealed — a fast FITS, XISF & camera-RAW viewer that lives right inside your file manager, on Windows and Linux.

[![Version](https://img.shields.io/github/v/release/caelo-works/winstellar?style=for-the-badge&labelColor=0f172a&color=22d3ee&label=version)](https://github.com/caelo-works/winstellar/releases/latest)
[![Windows](https://img.shields.io/badge/Windows-10%20%2F%2011%20x64-67e8f9?style=for-the-badge&labelColor=0f172a)](https://winstellar.fr/)
[![Linux](https://img.shields.io/badge/Linux-Ubuntu%2026.04%20%2F%20Debian%2013-67e8f9?style=for-the-badge&labelColor=0f172a)](#linux)
[![Downloads](https://img.shields.io/github/downloads/caelo-works/winstellar/total?style=for-the-badge&labelColor=0f172a&color=34d399&label=downloads)](https://github.com/caelo-works/winstellar/releases)
[![License](https://img.shields.io/badge/license-GPL--3.0-94a3b8?style=for-the-badge&labelColor=0f172a)](LICENSE)
[![Website](https://img.shields.io/badge/%E2%86%92%20winstellar.fr-0f172a?style=for-the-badge&labelColor=22d3ee)](https://winstellar.fr/)

<a href="https://winstellar.fr/"><img src="https://winstellar.fr/captures/viewer-1800.jpg" alt="The WinStellar viewer" width="85%"></a>

</div>

---

## Overview

**WinStellar** is a native viewer for astrophotography frames — **FITS**, **XISF** and
**camera RAW** — built around one idea: you shouldn't have to launch a heavy application to look
at your subs. It plugs straight into your **file manager** with thumbnails and sortable quality
columns, so you can triage a night's capture the moment you open the folder. When you want a closer
look, a fast standalone viewer adds stretch, histogram and a full **inspection suite** (tilt,
aberration, background).

On Linux it is called **NuxStellar**: a native Qt 6 application with the same viewer, the same
measurements and the same inspection tools, built from the same source and released together.

> 🌐 **Downloads, screenshots & details:** **[winstellar.fr](https://winstellar.fr/)**

## Features

| | |
|---|---|
| 🗂️ **File manager integration** | **Thumbnails** with automatic stretch and **sortable metadata + quality columns** for FITS/XISF. On Windows, a **preview pane** (Alt+P) too. Triage your subs without opening anything. |
| 📊 **Quality metrics** | Per-file **HFR**, **FWHM**, **eccentricity**, **star count** and pixel stats, exposed as native columns. Sort a folder by HFR to surface your sharpest frames instantly. |
| 🔬 **Inspection suite** | **Star annotation**, **tilt & field-curvature** detection, an **optical-aberration** PSF plate, and a **background / illumination** map — to diagnose your optical train at a glance. |
| 🖼️ **Standalone viewer** | Smooth **zoom / pan / rotate**, non-linear **auto-stretch**, histogram & stretch controls, a clean **dark UI**, and **export** to JPG / PNG / TIFF / FITS. |
| 🌈 **Color & RAW** | One-shot-color **Bayer debayering** and **camera-RAW** decoding across all major manufacturers, rendered in color through the same pipeline as FITS. |
| ⚡ **Light & native** | A small native app: **Win32 / Direct2D** on Windows, **Qt 6** on Linux. A **SQLite** analysis cache makes re-browsing a folder instant. |
| 🔄 **Stays current** | On Windows, checks once a day for a new release and offers to install it, verifying the download against its published SHA-256; can be turned off in the About window. On Linux, updates come with the system's, from a signed apt repository. |
| 🐧 **Folder table** *(Linux)* | The whole folder in a sortable table inside the viewer (`T`), with headers and measurements: move from row to row and the image follows. |
| ✨ **Finished touches** | An **About** window with version, build, links and shortcuts; a **right-click menu** to copy the measurements or reveal the file in its folder; dark menus throughout; inspection windows that remember where you put them. |

## Supported formats

- **FITS** — `.fit`, `.fits` (mono, OSC/Bayer, and 3-plane RGB cubes)
- **XISF** — PixInsight `.xisf`
- **Camera RAW** — NEF/NRW (Nikon), CR2/CR3 (Canon), ARW/SR2 (Sony), DNG (Adobe), RAF (Fuji), ORF (Olympus), RW2 (Panasonic), PEF (Pentax), SRW (Samsung), IIQ (Phase One)

**Export** — JPG and PNG carry the image as displayed (stretch applied); TIFF
(16-bit) and FITS carry the linear, unstretched data. The FITS export keeps the
original headers and, for one-shot-colour frames, the original CFA mosaic. The
opened file is never modified.

## Installation

### Windows

Download the latest installer from **[winstellar.fr](https://winstellar.fr/)** or the
**[Releases page](https://github.com/caelo-works/winstellar/releases/latest)**, then run it.
**Windows 10 or 11, 64-bit.**

The installer registers the shell extensions, restarts Explorer, and adds an entry to
**Apps & features** for a clean uninstall.

> **SmartScreen note** — WinStellar isn't code-signed yet, so Windows may show a
> *"publisher unknown"* warning on first run. Click **More info → Run anyway**. The warning
> fades as the release builds reputation.

### Linux

**Ubuntu 26.04 or Debian 13, x64 or arm64.** Copy this once into a terminal; new versions then
arrive with your system updates:

```bash
. /etc/os-release
sudo wget -O /etc/apt/keyrings/nuxstellar.gpg https://apt.winstellar.fr/nuxstellar.gpg
sudo wget -O /etc/apt/sources.list.d/nuxstellar.sources https://apt.winstellar.fr/${UBUNTU_CODENAME:-$VERSION_CODENAME}.sources
sudo apt update
sudo apt install nuxstellar
```

The `.deb` files are also on the
**[Releases page](https://github.com/caelo-works/winstellar/releases/latest)**, without automatic
updates.

| File manager | Thumbnails | Columns |
|---|---|---|
| GNOME Files, Nemo, Caja | ✓ | ✓ |
| Dolphin, Thunar | ✓ | not possible there: use the viewer's folder table |

Nemo only makes thumbnails of files under 1 MB until you raise **Only for files smaller than** in
its preferences.

Thumbnails and columns come from the package itself, so a Flatpak or an AppImage could not provide
them.

## Getting started

### On Windows

1. **Install**, then open any folder of `.fit` / `.fits` / `.xisf` / RAW files in Explorer.
2. Switch Explorer to a **thumbnail** view, or open the **preview pane** with **Alt+P**.
3. **Add the quality columns**: right-click a column header → **More…**, search for *HFR*,
   *Stars*, *Object*… — then **sort by HFR** to bring your sharpest subs to the top.
4. **Double-click** a frame to open the viewer. Use the **Inspection** menu for tilt,
   aberration and background analysis.
5. **Export** the frame with **Ctrl+S** — JPG/PNG for what you see, TIFF/FITS for
   the unstretched data.

### On Linux

1. **Install**, then open a folder of frames in your file manager: the thumbnails appear.
2. **Add the columns** in GNOME Files, Nemo or Caja: switch to the list view, then pick *HFR*,
   *Stars*, *Filter*… in the list of visible columns.
3. **Measure**: select the frames, right-click → **Measure with NuxStellar**, then sort by HFR.
4. On any desktop, **double-click** a frame and press **T** for the folder table; **Measure all**
   goes through the whole night.

## Screenshots

<div align="center">

**Thumbnails in Explorer**
<img src="https://winstellar.fr/captures/thumbs-1800.jpg" alt="FITS/XISF thumbnails in Windows Explorer" width="85%">

**Sortable quality columns**
<img src="https://winstellar.fr/captures/columns-1800.jpg" alt="Sortable HFR / Stars / metadata columns" width="85%">

**Inspection suite**
<img src="https://winstellar.fr/captures/inspection-1800.jpg" alt="Tilt, aberration and background inspection tools" width="85%">

</div>

## Links

- 🌐 **Website:** [winstellar.fr](https://winstellar.fr/)
- 📦 **Releases:** [github.com/caelo-works/winstellar/releases](https://github.com/caelo-works/winstellar/releases)
- 🐛 **Issues & feedback:** [github.com/caelo-works/winstellar/issues](https://github.com/caelo-works/winstellar/issues)

---

<details>
<summary><b>🛠️ Building from source</b> (for developers)</summary>

<br>

### Windows

The toolchain is **MSVC + CMake + vcpkg**.

**Prerequisites** (one-time, on the Windows host):

1. **Visual Studio 2022** with the *Desktop development with C++* workload (MSVC v143 + Windows 11 SDK).
2. **vcpkg** — clone to `C:\dev\vcpkg`, run `bootstrap-vcpkg.bat`, then set `VCPKG_ROOT=C:\dev\vcpkg`.
3. **CMake ≥ 3.21** and **Ninja** (both ship with the VS C++ workload).
4. **Inno Setup 6** — only for building the installer: `winget install --id JRSoftware.InnoSetup`

Run `scripts\check_env.cmd` to validate the toolchain.

**Build:**

```powershell
.\scripts\build.cmd -Config Release
```

Outputs land in `build\bin\Release\`:

- `WinStellar.exe` — the standalone viewer
- `WinStellarShellExt.dll` — the Explorer shell-extensions DLL

**Register the shell extension** (to test without the installer):

```powershell
.\scripts\register.cmd       # admin required (auto-elevates)
.\scripts\unregister.cmd     # to undo
```

**Build an installer:**

```powershell
.\installer\build_installer.cmd                       # unsigned
.\installer\build_installer.cmd -SigningCert <THUMB>  # signed
```

**Release** (maintainers):

```powershell
.\scripts\release.cmd -Patch                 # 0.1.2 -> 0.1.3
.\scripts\release.cmd -Minor                 # 0.1.2 -> 0.2.0
.\scripts\release.cmd -Major -Push           # 0.1.2 -> 1.0.0 + git push
.\scripts\release.cmd -Set 1.2.3 -SigningCert <THUMB>
```

The script bumps `CMakeLists.txt` + `vcpkg.json`, commits, tags `vX.Y.Z`, rebuilds and packages
the installer. The VERSIONINFO of every binary embeds version, git short SHA and build date.

### Linux

The libraries come from the distribution. On Ubuntu 26.04 or Debian 13:

```bash
sudo apt build-dep ./linux/packaging      # build dependencies
cmake --preset linux
cmake --build --preset linux
ctest --preset linux
```

`linux/packaging/build_deb.sh` builds the `.deb`. Packages, apt repository and the release of both
systems are described in [linux/packaging/README.md](linux/packaging/README.md).

### Project layout

```
fits_core/    Static library — FITS / XISF / RAW loading, stretch, analysis, export
shell_ext/    Preview / Property / Thumbnail handlers (a single COM DLL)
viewer/       Standalone Win32 + Direct2D viewer
linux/        NuxStellar: Qt 6 viewer, thumbnails, file manager columns, packages
scripts/      PowerShell helpers (build, register, release, version bump)
installer/    Inno Setup script + signing pipeline
tools/        Side utilities (benchmarks)
```

</details>

## License

[GPL-3.0](LICENSE) — free and open source.

## Acknowledgements

- [CFITSIO](https://heasarc.gsfc.nasa.gov/fitsio/) — FITS I/O
- [LibRaw](https://www.libraw.org/) — camera-RAW decoding
- [pugixml](https://pugixml.org/) — XISF XML header parsing
- [SQLite](https://sqlite.org/) — the analysis cache
- [Qt](https://www.qt.io/) — the Linux viewer
- PixInsight's AutoSTF approach — the auto-stretch model

---

<div align="center">

### 🌌 More astrophotography software by CaeloWorks

**[caelo.works](https://caelo.works)**

<sub>© WinStellar · a <a href="https://caelo.works">CaeloWorks</a> creation · astrophotography software, firmware & hardware · GPL-3.0</sub>

</div>
