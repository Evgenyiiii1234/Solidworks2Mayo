<div align="center">
  <img src="images/appicon_256.png" alt="Logo" width="128px" align="center" />
  <p></p>
  <p align="center"><strong>Solidworks2Mayo</strong></p>
  <p align="center">SolidWorks-aligned 3D CAD viewer &amp; converter based on <a href="https://github.com/fougue/mayo">Fougue Mayo v0.10.0</a> (BSD-2-Clause)</p>
  <p align="center"><a href="README.md">简体中文</a> | <strong>English</strong></p>
</div>

## Overview

**Solidworks2Mayo** is an extended open-source fork of **Mayo v0.10.0** (Qt5 + OpenCASCADE), preserving upstream BSD-2-Clause licensing and attribution while adding 15 SolidWorks-aligned viewing, assembly inspection, engineering evaluation, and external CAD/slicer workflow features, along with complete English / Simplified Chinese (`EN` / `ZH`) localization.

- **Upstream project**: [fougue/mayo](https://github.com/fougue/mayo) (v0.10.0)
- **License**: BSD-2-Clause (see [LICENSE.txt](LICENSE.txt))
- **Core stack**: Modern C++17, Qt 5.15+, OpenCASCADE 7.8.0
- **Out-of-the-box defaults**: Defaults to **SolidWorks 3D navigation style** on first launch and automatically matches your OS language (`zh` on Chinese Windows, `en` otherwise).

## Screenshots

| Main UI & One-Click Auto Color Parts | Mass Properties & Material Presets |
| :---: | :---: |
| ![Main UI with Auto Color Parts](doc/screenshots/main_ui_autocolor.png) | ![Mass Properties Dialog](doc/screenshots/evaluation_mass_properties.png) |

<div align="center">
  <img src="doc/screenshots/evaluation_interference.png" alt="Assembly Interference Detection with Red Highlight" width="85%" />
  <p><sub>Assembly static interference detection: exact BRep boolean intersection volume with wireframe visibility into the red clash solid</sub></p>
</div>

## SolidWorks-Aligned Extensions (15 Features)

### 1. View & Navigation Alignment
1. **Double-Click MMB Fit All**: Double-clicking the middle mouse button fits all visible geometry without consuming any keyboard shortcut.
2. **Standard View Shortcuts (`Ctrl+1` .. `Ctrl+7`)**: Quickly switch to Front (`Ctrl+1`), Back (`Ctrl+2`), Left (`Ctrl+3`), Right (`Ctrl+4`), Top (`Ctrl+5`), Bottom (`Ctrl+6`), and Isometric (`Ctrl+7`) views alongside `Space` (Normal To).
3. **Click-to-Pivot Middle-Drag Rotation**: Middle-clicking a vertex, edge, or face sets that 3D point as the subsequent orbit rotation center (middle-clicking empty background resets the pivot).
4. **Navigation Feel & Configurable Shortcut Presets**: Defaults to **SolidWorks** navigation style on first launch, with options under *Tools -> Options -> Graphics* to invert mouse wheel zoom, zoom toward cursor, and tune rotation inertia damping (`[0.00, 0.95]`). Under *Tools -> Options -> Shortcuts*, switch live (no restart required) between **Solidworks2Mayo (Default)**, **Standard SolidWorks**, or **Custom** key bindings.

### 2. Assembly Inspection & Context Menu
5. **Unified Viewport & Model Tree Context Menu**: Right-click in either the 3D viewport or the model tree for *Hide / Show*, *Isolate* / *Exit Isolate* (restoring prior visibility states), *Transparency* presets (`50%`, `25%`, `75%`, `Opaque`), *Zoom to Selected*, *Locate in Model Tree*, and *Show All Hidden* (`Shift+H`).
6. **Model Tree Search & Filter**: Instant case-insensitive substring filter input at the top of the model tree that preserves ancestor chains of matching parts.
7. **One-Click Auto Color Parts**: Temporarily assign distinct colors to monochrome STEP assembly parts non-destructively (one click on the 3D toolbar or *Display -> Auto Color Parts* restores original colors).

### 3. Engineering Evaluation
8. **Mass Properties & Bounding Box**: Compute BRep bounding box dimensions (`L × W × H`), volume, surface area, centroid `(X, Y, Z)`, inertia tensor, and estimated mass using built-in material density presets (6061 Aluminum, 304 Stainless Steel, 45 Steel, PLA, PETG, Carbon Plate, or Custom) with one-click copy.
9. **Measurement Enhancements**: Display `ΔX / ΔY / ΔZ` deltas, hole center-to-center distance, and cylindrical hole diameter/radius (`Φ` / `R`), plus one-click copy and `Esc` to exit measurement.
10. **Planar Face Sectioning & Flip**: One-click sectioning along a selected planar face, one-click section direction flip, and `S` shortcut to toggle sectioning.
11. **Assembly Static Interference Detection**: Bounding-box broad-phase + OpenCASCADE BRep boolean intersection narrow-phase across selected parts or the full assembly, featuring live pair progress, a **Cancel** button, interference volumes, and translucent red 3D overlays.

### 4. External Tool Integration, Hot Reload & Clipboard Screenshot
12. **Open with SolidWorks**: Auto-detects the newest installed SolidWorks version via Windows Registry (not tied to a specific year) to open the active CAD document or export selected sub-part(s) to a temporary STEP file.
13. **High-Precision Single-Part STEP/STL Export & Send to Bambu Studio**: Export selected parts to AP214 STEP or high-precision binary STL (`0.015 mm` deflection / `8°` angular deflection), or send directly to Bambu Studio; executable paths are auto-detected via Windows Registry / standard install locations and configurable under *Tools -> Options -> External Tools* (no hardcoded personal paths).
14. **Silent Hot-Reload Preserving View State**: Automatically reload files modified externally on disk while preserving camera position/orientation, zoom level, and part visibility/isolation/transparency states.
15. **Clean UI-Free Clipboard Screenshot (`Ctrl+Shift+C`)**: Copy an offscreen 3D viewport capture (without HUD overlays or ViewCube) directly to the clipboard with configurable *Pure White* or *Transparent* background.

## Mouse & Keyboard Shortcuts

> Switch between **Solidworks2Mayo (Default)**, **Standard SolidWorks**, or **Custom** bindings live under *Tools -> Options -> Shortcuts*.

| Operation | Solidworks2Mayo (Default) | Standard SolidWorks Preset |
|---|---|---|
| Fit All visible | `Middle Mouse Double-Click` | `Middle Mouse Double-Click` or `F` |
| Set rotation pivot on geometry | `Middle Mouse Click` on vertex / edge / face | `Middle Mouse Click` on vertex / edge / face |
| Reset rotation pivot | `Middle Mouse Click` on empty background | `Middle Mouse Click` on empty background |
| Context menu | `Right Mouse Click` (3D viewport or Model Tree) | Same |
| Standard views (Front / Back / Left / Right / Top / Bottom / Iso) | `Ctrl+1` .. `Ctrl+7` | `Ctrl+1` .. `Ctrl+7` |
| Normal To selected face (or nearest orthogonal view) | `Space` | `Ctrl+8` |
| Show / Hide selected parts | `H` | `Tab` |
| Show All Hidden (and exit isolation) | `Shift+H` | `Shift+Tab` |
| Shaded with face boundaries | `X` | `X` |
| Wireframe | `Z` | `Z` |
| Toggle Section View (or section by selected planar face) | `S` | `S` |
| Toggle Measure panel | `Ctrl+F` | `M` |
| Exit Measure mode | `Esc` | `Esc` |
| Copy clean 3D screenshot to clipboard | `Ctrl+Shift+C` | `Ctrl+Shift+C` |

## Supported Formats

| Format | Import | Export | Notes |
|---|---|---|---|
| STEP | Yes | Yes | AP203, AP214, AP242 |
| IGES | Yes | Yes | v5.3 |
| BREP | Yes | Yes | OpenCASCADE format |
| STL | Yes | Yes | ASCII / Binary |
| OBJ / glTF / VRML / PLY / OFF / DXF / AMF | Yes | Partial | See upstream Mayo documentation |

## Building on Windows

### Prerequisites
- Visual Studio 2022 (MSVC v143 / C++17, Windows 10 SDK)
- CMake (>= 3.16) and Ninja
- Qt 5.15.2 (MSVC 2019 64-bit)
- OpenCASCADE 7.8.0 (64-bit MSVC build)
- Assimp (optional, for `Mayo_BuildPluginAssimp=ON`)

### Drive Mapping Note (Paths with Spaces)
`cmake/OpenCascadeWin.cmake` does not allow spaces in the OpenCASCADE / source path. If your workspace lives under a path containing spaces, map a virtual drive letter with `subst`:

```powershell
subst W: "path\to\your\workspace"
```

### Configure & Build (Ninja, Release)
```powershell
cmake -S W:/Solidworks2Mayo -B W:/Solidworks2Mayo/build -G Ninja `
  -DCMAKE_BUILD_TYPE=Release `
  -DQT_DIR="W:/deps/Qt/5.15.2/msvc2019_64/lib/cmake/Qt5" `
  -DOpenCASCADE_DIR="W:/deps/OpenCASCADE-7.8.0-vc14-64/opencascade-7.8.0" `
  -Dassimp_DIR="W:/deps/assimp-6.0.5/lib/cmake/assimp-6.0" `
  -DMayo_BuildPluginAssimp=ON `
  -DMayo_BuildTests=ON

cmake --build W:/Solidworks2Mayo/build --parallel
```

### Run Automated Tests
```powershell
ctest --test-dir W:/Solidworks2Mayo/build --output-on-failure
```

### Package Portable Windows x64 ZIP
Use `scripts/package-win64.ps1` to assemble a self-contained portable `.zip` and `.sha256` checksum (also automated on every `v*` tag via `.github/workflows/ci_windows.yml`):

```powershell
pwsh -NoProfile -File scripts/package-win64.ps1 `
  -BuildDir build `
  -QtDir "W:/deps/Qt/5.15.2/msvc2019_64" `
  -OcctRoot "W:/deps/OpenCASCADE-7.8.0-vc14-64" `
  -AssimpDir "W:/deps/assimp-6.0.5" `
  -OutputDir dist `
  -VersionTag v0.10.0
```

> Pass `-DSolidworks2Mayo_IssuesUrl="https://github.com/<owner>/Solidworks2Mayo/issues"` during CMake configure to customize the *Help -> Report a Bug* destination (auto-populated in GitHub Actions CI).

### Updating & Compiling Translations (EN / ZH)
Ensure `lupdate` and `lrelease-pro` (from Qt `bin/`) are on `PATH`, then run:

```bat
scripts\update-i18n.bat
scripts\release-i18n.bat
```

Rebuild `mayo` and `test-mayo-widgets` afterward so `i18n/mayo.qrc` embeds the updated `i18n/mayo_zh.qm`.
