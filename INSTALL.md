# Installing Dock Window in OBS

How to install, update and remove the **Dock Window** plugin on Windows.

## Requirements

- Windows 10 or 11, 64-bit
- OBS Studio **32 or newer** (tested with 33.0.1)
- The plugin files: a `obs-dock-window` folder, either from a release zip or built yourself
  (`release\obs-dock-window\`, see [windows-build-instruction.md](windows-build-instruction.md))

The folder must contain:

```text
obs-dock-window\
├── obs-dock-window.dll
├── obs-dock-window.pdb          (optional, debug symbols)
└── data\
    ├── manifest.json
    └── locale\
        └── en-US.ini
```

## Install

1. **Close OBS.** Windows locks the DLL while OBS is running.
2. Copy the whole `obs-dock-window` folder into `C:\ProgramData\obs-studio\plugins\`.

   You should end up with:

   ```text
   C:\ProgramData\obs-studio\plugins\obs-dock-window\obs-dock-window.dll
   C:\ProgramData\obs-studio\plugins\obs-dock-window\data\manifest.json
   C:\ProgramData\obs-studio\plugins\obs-dock-window\data\locale\en-US.ini
   ```

   From PowerShell (run as administrator if access is denied):

   ```powershell
   Copy-Item -Recurse -Force .\obs-dock-window C:\ProgramData\obs-studio\plugins\
   ```

3. Start OBS. The plugin adds **Tools → Dock Windows**. Use **New window...** to create your first
   window, then its **Add** menu to add docks.

> `C:\ProgramData` is hidden in Explorer. Paste the path into the address bar to open it.

### Where *not* to install it

- **Not** in `C:\Program Files\obs-studio\bin\64bit\` (the OBS program folder): OBS does not load
  plugins from there and the plugin will silently not appear.
- **Not** in `...\plugins\obs-dock-window\bin\64bit\`: this is the old layout, OBS shows the plugin
  as **Legacy** ("installed to a location that will stop working in the future").

## Update

1. Close OBS.
2. Copy the new DLL over the old one:

   ```powershell
   Copy-Item -Force .\obs-dock-window\obs-dock-window.dll C:\ProgramData\obs-studio\plugins\obs-dock-window\
   Copy-Item -Force .\obs-dock-window\data\manifest.json C:\ProgramData\obs-studio\plugins\obs-dock-window\data\
   ```

   This keeps your installed `data\locale\en-US.ini` untouched. To copy everything except the
   files you already have, use instead:

   ```powershell
   robocopy .\obs-dock-window C:\ProgramData\obs-studio\plugins\obs-dock-window /E /XC /XN /XO
   ```

   (then copy `obs-dock-window.dll` and `manifest.json` with the commands above, since robocopy
   skipped them too).

3. Start OBS. Your windows, docks and layouts are kept.

### Updating from an older version (Legacy warning)

Older builds installed the DLL in `obs-dock-window\bin\64bit\`. After installing the new version,
delete that folder so OBS stops showing the plugin as Legacy:

```powershell
Remove-Item -Recurse -Force C:\ProgramData\obs-studio\plugins\obs-dock-window\bin
```

## Uninstall

1. Close OBS.
2. Delete `C:\ProgramData\obs-studio\plugins\obs-dock-window\`.
3. Optional, to also remove your windows and layouts, delete
   `%APPDATA%\obs-studio\plugin_config\obs-dock-window\`.

## Linux (Ubuntu 24.04)

Each [release](https://github.com/thelan/obs-dock-window/releases) has two archives, built for OBS from
the official PPA (`ppa:obsproject/obs-studio`):

- **Per user** (recommended), `...-user.tar.gz`:

  ```sh
  mkdir -p ~/.config/obs-studio/plugins
  tar -xzf obs-dock-window-*-user.tar.gz -C ~/.config/obs-studio/plugins
  ```

  Gives `~/.config/obs-studio/plugins/obs-dock-window/bin/64bit/obs-dock-window.so` and `data/`.
  Uninstall: delete `~/.config/obs-studio/plugins/obs-dock-window`.

- **System wide**, `...-system.tar.gz`:

  ```sh
  sudo tar -xzf obs-dock-window-*-system.tar.gz -C /
  ```

  Gives `/usr/lib/x86_64-linux-gnu/obs-plugins/obs-dock-window.so` and
  `/usr/share/obs/obs-plugins/obs-dock-window/`.

Canvas previews need X11 (Wayland is untested). Settings are in
`~/.config/obs-studio/plugin_config/obs-dock-window/`.

## Your settings

Windows, docks, layouts and display options (always on top, hidden title bars, ...) are saved in:

```text
%APPDATA%\obs-studio\plugin_config\obs-dock-window\dock-windows.json
```

Updating or reinstalling the plugin does not touch this file. Back it up to move your setup to
another PC.

## Troubleshooting

**The plugin does not appear in Tools.**
Check the install path (see above), then open the OBS log: **Help → Log Files → View Current Log**,
or the newest file in `%APPDATA%\obs-studio\logs\`. Search for `obs-dock-window`:

- No line at all: OBS did not find the plugin, it is in the wrong folder.
- `Failed to load module` / `Failed to initialize module`: the DLL was found but could not load,
  usually because the OBS version is too old. Check the requirements.

**Shown as Legacy in the plugin manager.**
The DLL is in `bin\64bit\`. Move it to the plugin folder and delete `bin` (see
[Updating from an older version](#updating-from-an-older-version-legacy-warning)).

**A window has no title bar or menu and I can't get them back.**
Use **Tools → Dock Windows → Display options → *window name*** and untick the options, or
right-click a canvas preview in that window.

**Browser panels say "not available".**
The OBS browser plugin (obs-browser) is missing or disabled. Use the full OBS installer, which
includes it.
