<div align="center">
  <img src="images/appicon_256.png" alt="Logo" width="128px" align="center" />
  <p></p>
  <p align="center"><strong>Solidworks2Mayo</strong></p>
  <p align="center">SolidWorks-aligned lightweight 3D CAD viewer &amp; engineering inspection tool based on <a href="https://github.com/fougue/mayo">Fougue Mayo v0.10.0</a> (BSD-2-Clause)</p>
  <p align="center">
    <a href="https://github.com/Evgenyiiii1234/Solidworks2Mayo/releases/latest"><img src="https://img.shields.io/github/v/release/Evgenyiiii1234/Solidworks2Mayo?label=Release&color=blue" alt="Latest Release" /></a>
    <a href="https://github.com/Evgenyiiii1234/Solidworks2Mayo/actions/workflows/ci_windows.yml"><img src="https://github.com/Evgenyiiii1234/Solidworks2Mayo/actions/workflows/ci_windows.yml/badge.svg" alt="Windows x64 CI" /></a>
    <a href="LICENSE.txt"><img src="https://img.shields.io/badge/License-BSD--2--Clause-green.svg" alt="License" /></a>
  </p>
  <p align="center"><a href="README.md">简体中文</a> | <strong>English</strong> | <a href="CHANGELOG.md">Changelog</a></p>
</div>

## Overview

**Solidworks2Mayo** is a Windows-focused open-source fork of **[Mayo v0.10.0](https://github.com/fougue/mayo)** (Qt5 + OpenCASCADE), preserving upstream BSD-2-Clause licensing and attribution while adding SolidWorks-aligned navigation, radial mouse gestures, `Ctrl+K` command/part search, multi-threaded interference detection with translucent clash X-ray, 3D BRep geometry diff, assembly BOM export, persistent 3D measurement pinning, 3D print DFM overhang & build-volume pre-check, PBR metallic shading & dynamic rotation LOD, single-instance multi-tab IPC, external CAD/slicer workflows, silent hot-reload, and complete English / Simplified Chinese (`EN` / `ZH`) localization.

- **Upstream project**: [fougue/mayo](https://github.com/fougue/mayo) (v0.10.0)
- **License**: BSD-2-Clause (see [LICENSE.txt](LICENSE.txt))
- **Core stack**: Modern C++17, Qt 5.15+, OpenCASCADE 7.8.0, Assimp 6.0.5
- **Out-of-the-box defaults**: Defaults to **SolidWorks 3D navigation style** on first launch and automatically matches your OS language (`zh` on Chinese Windows, `en` otherwise).

## Quick Download (Portable Windows x64)

No compiler required — grab the ready-to-run portable archive from **[GitHub Releases](https://github.com/Evgenyiiii1234/Solidworks2Mayo/releases/latest)**:

1. Download `Solidworks2Mayo-v1.2.0-win64-portable.zip`, extract anywhere, and run **`mayo.exe`** (all Qt / OpenCASCADE / Assimp runtime DLLs bundled).
2. **Single-Instance Multi-Tab Reuse**: Double-clicking additional `.step` / `.stp` files opens them as new tabs in the running window (pass `--new-window` to launch a separate window).
3. **Optional Windows Explorer Integration (No Admin UAC — `HKCU` only)**:
   ```powershell
   # Add Explorer right-click "Open with Solidworks2Mayo"
   pwsh -NoProfile -File scripts/register-file-assoc.ps1

   # Also set as default double-click handler for .step/.stp/.iges/.igs/.brep/.stl
   pwsh -NoProfile -File scripts/register-file-assoc.ps1 -SetDefaultOpen

   # Remove all HKCU registry entries
   pwsh -NoProfile -File scripts/unregister-file-assoc.ps1
   ```
4. **Portable INI Settings Mode**: Place an empty `solidworks2mayo.ini` next to `mayo.exe` to automatically store all settings inside the portable folder instead of the Windows Registry.

## Screenshots

| Main UI & One-Click Auto Color Parts | Mass Properties & Material Presets |
| :---: | :---: |
| ![Main UI with Auto Color Parts](doc/screenshots/main_ui_autocolor.png) | ![Mass Properties Dialog](doc/screenshots/evaluation_mass_properties.png) |

| Assembly Bill of Materials (BOM) & Export | 3D Print DFM Overhang & Build Volume Box |
| :---: | :---: |
| ![Assembly BOM Dialog](doc/screenshots/v120_bom.png) | ![3D Print DFM Pre-Check](doc/screenshots/v120_print_dfm.png) |

<div align="center">
  <img src="doc/screenshots/evaluation_interference.png" alt="Assembly Interference Detection with Red Highlight" width="85%" />
  <p><sub>Multi-threaded static interference detection with BRep boolean clash volumes and automatic translucent X-ray mode</sub></p>
</div>

## Key Features

### 1. View, Rendering & SolidWorks Interaction
1. **Double-Click MMB Fit All & Click-to-Pivot Rotation**: Middle-double-click fits all visible geometry; middle-click any vertex, edge, or face to set the orbit pivot (middle-click background to reset).
2. **Standard Views (`Ctrl+1`..`Ctrl+7`) & Native Normal To (`Space`)**: Switch standard orientations cleanly; `Space` aligns normal to selected planar/curved faces (press again to flip 180°, or align to nearest orthogonal view when nothing is selected).
3. **SolidWorks Right-Click Mouse Gestures Wheel (v1.2.0)**: Short right-click still opens the unified context menu; **right-click drag** brings up a translucent 4-direction or 8-direction radial gesture wheel (configurable under *Tools -> Options -> Graphics*).
4. **Global Command & Part Quick-Search Palette (`Ctrl+K`, v1.2.0)**: Instantly search and execute commands or jump/zoom straight to any assembly part by name.
5. **PBR Metallic Shading, Dynamic Rotation LOD & Fast Preview (v1.2.0)**:
   - *Display -> PBR Metallic Shading* enables OpenCASCADE metallic-roughness PBR rendering (RealView style).
   - *Dynamic Rotation LOD* temporarily drops MSAA and enables depth prepass/frustum culling while dragging large assemblies, restoring crisp rendering upon release.
   - *Display -> Fast Preview Meshing* toggles coarse tessellation for faster loading of large models.
6. **Configurable Shortcut Presets & Visual Key Capture (v1.2.0)**: Switch live under *Tools -> Options -> Shortcuts* between **Solidworks2Mayo (Default)**, **Standard SolidWorks**, or **Custom** using visual `QKeySequenceEdit` capture with live conflict detection.
7. **Navigation Feel Options**: Invert wheel zoom, zoom toward cursor, and tune rotation damping (`[0.00, 0.95]`).

### 2. Assembly Inspection, Context Menu & BOM
8. **Unified Viewport & Model Tree Context Menu**: *Hide / Show*, *Isolate / Exit Isolate*, *Transparency* presets (`25% / 50% / 75% / Opaque`), *Zoom to Selected*, *Locate in Model Tree*, and *Show All Hidden* (`Shift+H`).
9. **Model Tree Search & One-Click Auto Color Parts**: Live case-insensitive part filtering preserving ancestor chains, plus non-destructive per-part coloring for monochrome STEP assemblies.
10. **Assembly Bill of Materials (BOM, v1.2.0)**: *Tools -> Assembly BOM...* aggregates duplicate part instances (`Qty`), computes unrotated local bounding-box dimensions, unit volume, unit/total mass across 6 engineering material presets, selects matching 3D parts on row click, and exports UTF-8 BOM CSV (Excel-ready) or Markdown tables.

### 3. Engineering Evaluation & 3D Printing DFM
11. **Mass Properties & Bounding Box**: Exact BRep dimensions (`L × W × H`), volume, surface area, centroid, inertia tensor, and density presets with one-click copy.
12. **Measurement Enhancements & Persistent 3D Pinning (PMI, v1.2.0)**: Shows `ΔX / ΔY / ΔZ` deltas, hole center distance, and cylindrical hole `Φ / R`, plus **Pin to 3D** / **Clear Pinned** so multiple dimensions stay anchored in the 3D viewport (and appear in `Ctrl+Shift+C` clean screenshots).
13. **Planar Face Sectioning & Flip**: Section along a selected planar face, flip direction in one click, and toggle with `S`.
14. **Multi-Threaded Static Interference Detection & Translucent Clash X-Ray (v1.2.0)**: Broad-phase AABB filtering + **multi-threaded BRep boolean intersections** with live pair progress and Cancel; defaults to making interfering parts 75% translucent so red clash solids shine straight through shaded models.
15. **3D Geometry Revision Diff (v1.2.0)**: *Tools -> Geometry Diff...* computes exact BRep differences between the active document and another STEP/IGES/BREP file (or two selected parts), displaying **Green (Added)**, **Red (Removed)**, and **Translucent Gray (Unchanged)** layers with volume delta and centroid shift.
16. **3D Print Pre-Check / DFM (v1.2.0)**: *Tools -> 3D Print Pre-Check (DFM)...* highlights downward overhang triangles exceeding an adjustable threshold (`20°`–`80°`, skipping flat bed-contact faces), overlays printer build-volume cages (`Bambu A1 mini / P1S·X1C·A1 / H2D / Prusa MK4S / Custom`), checks dimensional fit, and links directly to *Send to Bambu Studio*.

### 4. External CAD/Slicer Integration, Hot Reload & Desktop Integration
17. **Open with SolidWorks & Send to Bambu Studio**: Auto-detects the newest installed SolidWorks and Bambu Studio via Windows Registry (configurable under *Tools -> Options -> External Tools*), with single-part AP214 STEP and high-precision binary STL (`0.015 mm` / `8°`) export.
18. **Silent Hot-Reload**: Automatically reloads externally modified files while preserving camera pose, zoom, and visibility/isolation/transparency states.
19. **Clean UI-Free Clipboard Screenshot (`Ctrl+Shift+C`)**: Captures offscreen 3D view (pure white or transparent background) directly to clipboard while keeping pinned 3D measurement annotations.
20. **Single-Instance Multi-Tab IPC & Dynamic Window Title (v1.2.0)**: Reuses existing window on Explorer double-click and shows `<Document> - Solidworks2Mayo` in the title bar.

## Mouse & Keyboard Shortcuts

> Switch between **Solidworks2Mayo (Default)**, **Standard SolidWorks**, or **Custom** bindings live under *Tools -> Options -> Shortcuts* using visual key capture.

| Operation | Solidworks2Mayo (Default) | Standard SolidWorks Preset |
|---|---|---|
| Fit All visible | `Middle Mouse Double-Click` | `Middle Mouse Double-Click` or `F` |
| Set / Reset rotation pivot | `Middle Mouse Click` on geometry / background | Same |
| Context menu | `Short Right Mouse Click` (Viewport or Model Tree) | Same |
| Radial Mouse Gestures Wheel | `Right Mouse Drag` (4 or 8 directions) | Same |
| Command & Part Quick-Search Palette | `Ctrl+K` | `Ctrl+K` |
| Standard views (Front / Back / Left / Right / Top / Bottom / Iso) | `Ctrl+1` .. `Ctrl+7` | `Ctrl+1` .. `Ctrl+7` |
| Normal To selected face (or nearest orthogonal view) | `Space` | `Ctrl+8` |
| Show / Hide selected parts | `H` | `Tab` |
| Show All Hidden (and exit isolation) | `Shift+H` | `Shift+Tab` |
| Shaded with face boundaries | `X` | `X` |
| Wireframe | `Z` | `Z` |
| Toggle Section View (or section by selected planar face) | `S` | `S` |
| Toggle Measure panel / Exit Measure | `Ctrl+F` / `Esc` | `M` / `Esc` |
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
- Assimp 6.0.5 (optional, for `Mayo_BuildPluginAssimp=ON`)

### Drive Mapping Note (Paths with Spaces)
`cmake/OpenCascadeWin.cmake` does not allow spaces in the OpenCASCADE / source path. If your workspace lives under a path containing spaces, map a virtual drive letter with `subst`:

```powershell
subst W: "path\to\your\workspace"
```

### Configure, Build & Test (Ninja, Release)
```powershell
cmake -S W:/Solidworks2Mayo -B W:/Solidworks2Mayo/build -G Ninja `
  -DCMAKE_BUILD_TYPE=Release `
  -DQT_DIR="W:/deps/Qt/5.15.2/msvc2019_64/lib/cmake/Qt5" `
  -DOpenCASCADE_DIR="W:/deps/OpenCASCADE-7.8.0-vc14-64/opencascade-7.8.0" `
  -Dassimp_DIR="W:/deps/assimp-6.0.5/lib/cmake/assimp-6.0" `
  -DMayo_EnablePch=ON `
  -DMayo_BuildPluginAssimp=ON `
  -DMayo_BuildTests=ON

cmake --build W:/Solidworks2Mayo/build --parallel
ctest --test-dir W:/Solidworks2Mayo/build --output-on-failure
```

### Package Portable Windows x64 ZIP
Use `scripts/package-win64.ps1` to assemble a self-contained portable `.zip` and `.sha256` checksum (also automated on every `v*` tag via [.github/workflows/ci_windows.yml](.github/workflows/ci_windows.yml)):

```powershell
pwsh -NoProfile -File scripts/package-win64.ps1 `
  -BuildDir build `
  -QtDir "W:/deps/Qt/5.15.2/msvc2019_64" `
  -OcctRoot "W:/deps/OpenCASCADE-7.8.0-vc14-64" `
  -AssimpDir "W:/deps/assimp-6.0.5" `
  -OutputDir dist `
  -VersionTag v1.2.0
```

> Pass `-DSolidworks2Mayo_IssuesUrl="https://github.com/<owner>/Solidworks2Mayo/issues"` during CMake configure to customize *Help -> Report a Bug* (auto-populated in GitHub Actions CI).

### Updating & Compiling Translations (EN / ZH)
Ensure `lupdate` and `lrelease-pro` (from Qt `bin/`) are on `PATH`, then run:

```bat
scripts\update-i18n.bat
scripts\release-i18n.bat
```

Rebuild `mayo` and `test-mayo-widgets` afterward so `i18n/mayo.qrc` embeds the updated `i18n/mayo_zh.qm`.
