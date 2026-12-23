# Dock Window for OBS

OBS Studio plugin that adds any number of separate top-level windows (**Tools → Dock Windows**) you
can put on other monitors. Each window holds its own docks, which you arrange with drag and drop
(split, tab, float):

| Dock | What it shows |
|------|---------------|
| **Canvas preview: Program** | Main output, like a "Program" projector |
| **Canvas preview: Preview** | Studio mode preview scene. Shows Program when studio mode is off |
| **Canvas preview: Scene / Source** | A given scene or source, like a scene or source projector |
| **Canvas preview: Other canvas output** | Output of an extra canvas (OBS 31+ multi-canvas, e.g. a vertical canvas plugin). The Scene menu also lists the scenes of extra canvases |
| **Browser panel** | Any URL (Twitch/YouTube popout chat, …) or a copy of an OBS custom browser dock |
| **Audio mixer** | A copy of the OBS mixer: meters, faders and mute for active audio sources |
| **Stats** | FPS, CPU, memory, disk, render/encode lag, stream and recording status and bitrate |

The original OBS docks stay in the main window. These docks are independent copies.

- **Canvas previews** render in the dock itself through an `obs_display`, the same way OBS' own preview
  does. They keep working when the dock is floated or re-docked.
- **Browser panels** reuse the cookie store of the current OBS profile. If you are logged in to a chat
  in an OBS browser dock, you are logged in here too.
- **Windows:** Tools → Dock Windows lists every window (tick to show/hide) and has New / Rename / Delete.
  The same actions are in each window's **Window** menu.
- **Move a dock to another window:** Docks → Move to window. The dock is re-created in the target
  window with the same settings.
- **Lock docks:** Docks → Lock docks (per window).
- **Display options** (per window, in the Window menu, on right-click and in Tools → Dock Windows →
  Display options):
  - *Always on top*: keep the window above all other windows.
  - *Hide dock title bars and menu bar*: cleaner look, docks and layout are kept. Right-click a canvas
    preview (or use the Tools menu) to show them again.
  - *Hide window title bar*: frameless window with a thin border to resize it. Alt+left-drag moves
    it, Alt+right-drag also resizes it (not over browser panels).
- **Manage docks:** Docks → Rename / Remove / Browser panels (reload, change URL).
- **Persistence:** windows, layouts, docks and visibility are saved to the plugin config:
  `%APPDATA%\obs-studio\plugin_config\obs-dock-window\dock-windows.json`. A v0.1 `dock-window.json`
  is migrated as the first window.
- **Window stacking:** windows are owned by the OBS main window, so they minimize with OBS and never
  go behind it.

## Requirements

- OBS Studio 31 or newer (developed against 33.0.1). Builds against the OBS 31.1.1 SDK from
  `buildspec.json`.
- Windows x64. Linux (X11) should also work. macOS and Wayland are untested.

## Download

Get the [latest release](https://github.com/thelan/obs-dock-window/releases/latest):

| System | File |
|---|---|
| Windows x64 | `obs-dock-window-<version>-windows-x64.zip` |
| Ubuntu 24.04 x86_64, per user | `obs-dock-window-<version>-ubuntu-24.04-x86_64-user.tar.gz` |
| Ubuntu 24.04 x86_64, system wide | `obs-dock-window-<version>-ubuntu-24.04-x86_64-system.tar.gz` |

## Build (Windows)

Detailed step-by-step guide, with a test checklist: [windows-build-instruction.md](windows-build-instruction.md).

Prerequisites: Visual Studio 2022 with the C++ workload, CMake 3.28+, and Git.

```powershell
cmake --preset windows-x64
cmake --build --preset windows-x64
cmake --install build_x64 --prefix release --config RelWithDebInfo
```

The first configure downloads the OBS sources, obs-deps and Qt6 listed in `buildspec.json`.

## Install

Full guide (update, uninstall, troubleshooting): [INSTALL.md](INSTALL.md).

### Windows

Close OBS. Extract the release zip (or take your own `release\` folder) and copy its content into `C:\ProgramData\obs-studio\plugins\`:

```
C:\ProgramData\obs-studio\plugins\obs-dock-window\obs-dock-window.dll
C:\ProgramData\obs-studio\plugins\obs-dock-window\data\locale\en-US.ini
C:\ProgramData\obs-studio\plugins\obs-dock-window\data\manifest.json
```

This is the OBS 32+ plugin layout (DLL in the plugin folder, `data\manifest.json` for the plugin
manager). The old `bin\64bit\` location is shown as **Legacy** by OBS 32+; delete it when upgrading
from an older install. OBS 31 only knows the old layout: put the DLL in `bin\64bit\` there.

Restart OBS, then use **Tools → Dock Windows → New window...**.

### Linux (Ubuntu 24.04 x86_64)

The Linux builds are made for OBS from the official PPA (`ppa:obsproject/obs-studio`).
Close OBS, download one of the two archives, then run the matching command.

Per user (recommended):

```sh
mkdir -p ~/.config/obs-studio/plugins
tar -xzf obs-dock-window-*-ubuntu-24.04-x86_64-user.tar.gz -C ~/.config/obs-studio/plugins
```

System wide:

```sh
sudo tar -xzf obs-dock-window-*-ubuntu-24.04-x86_64-system.tar.gz -C /
```

To uninstall a per-user install, delete `~/.config/obs-studio/plugins/obs-dock-window`.

## Layout

```
src/plugin-main.cpp   module entry, Tools menu, frontend events
src/window-manager.*  owns all windows, Tools > Dock Windows menu, config file
src/dock-window.*     one window: Add / Docks / Window menus, layout
src/base-dock.*       common QDockWidget base (id, kind, lock)
src/canvas-dock.*     obs_display based previews
src/browser-dock.*    obs-browser QCef panels
src/browser-panel.hpp vendored from obs-browser (OBS 33.0.1), do not edit
src/mixer-dock.*      volmeter/fader mixer
src/stats-dock.*      stats
```

Build system: [obs-plugintemplate](https://github.com/obsproject/obs-plugintemplate). License: GPL-2.0-or-later.
