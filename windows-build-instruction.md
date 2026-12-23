# Windows build instructions

These instructions are for building and installing **obs-dock-window** on a Windows 11 x64 machine.
They are written so that a Claude Code instance on that machine can follow them step by step.

- **Target:** OBS Studio **33.0.1** (64-bit), installed in the default location.
- **SDK:** the plugin builds against the OBS **31.1.1** SDK pinned in `buildspec.json`. OBS 33 loads
  plugins built against it, so don't change `buildspec.json`.
- **What has been checked:** the code compiled cleanly on Linux (GCC 14, OBS 33.0.1 headers,
  Qt 6.8 headers).
- **What has not:** it has never been built with MSVC or run in OBS. Expect possible MSVC-only
  compile errors. See [Fixing compile errors](#fixing-compile-errors).

---

## 1. Prerequisites

Install these if they are missing. Check each one first.

| Tool | Version | Check | Install |
|------|---------|-------|---------|
| Visual Studio 2022 (Community or Build Tools) | 17.x | `& "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -property displayName` | `winget install Microsoft.VisualStudio.2022.BuildTools --override "--quiet --wait --add Microsoft.VisualStudio.Workload.VCTools --add Microsoft.VisualStudio.Component.Windows11SDK.22621 --includeRecommended"` |
| Windows 11 SDK | **10.0.22621** exactly (the preset pins it) | `Test-Path "${env:ProgramFiles(x86)}\Windows Kits\10\Include\10.0.22621.0"` | Visual Studio Installer → Individual components → *Windows 11 SDK (10.0.22621.0)* |
| CMake | 3.28 to 3.30+ | `cmake --version` | `winget install Kitware.CMake` |
| Git | any | `git --version` | `winget install Git.Git` |

Notes:
- **Workload:** Visual Studio needs the *Desktop development with C++* workload (`VCTools`) with MSVC v143.
- **CMake:** Visual Studio's bundled CMake works if it is 3.28 or newer. Open a new terminal after
  installing, so `PATH` is updated.
- **Admin rights:** the build doesn't need any. Only the install step (copying into `C:\ProgramData`) does.

## 2. Get the sources

Clone the repository:

```powershell
cd $HOME\source   # or any work directory, avoid paths with spaces or non-ASCII characters
git clone https://github.com/thelan/obs-dock-window.git
cd obs-dock-window
```

## 3. Configure

```powershell
cmake --preset windows-x64
```

- **First run:** it downloads into `.deps\` (about 1 GB, several minutes) and checks each download
  against the hashes in `buildspec.json`:
  - the OBS sources (31.1.1)
  - prebuilt obs-deps
  - prebuilt Qt6
- **What it builds:** `libobs` and `obs-frontend-api` from the OBS sources, as import libraries only.
- **Output:** the build tree goes to `build_x64\`.

If configure fails:
- **`OBS requires Windows 10 SDK version 10.0.20348.0 or more recent`, or a message about SDK
  `10.0.22621` not found:** install Windows 11 SDK 10.0.22621 (see step 1).
- **`No CMAKE_CXX_COMPILER could be found` or a generator error:** the Visual Studio C++ workload is
  missing.
- **Hash mismatch or download error:** delete `.deps\` and retry. Do **not** edit the hashes in
  `buildspec.json`.
- **Stale cache after changing tools:** delete `build_x64\` and configure again.

## 4. Build

```powershell
cmake --build --preset windows-x64
```

This builds the `RelWithDebInfo` configuration. The result is:

```
build_x64\RelWithDebInfo\obs-dock-window.dll
build_x64\RelWithDebInfo\obs-dock-window.pdb
```

The `windows-x64` preset doesn't treat warnings as errors (`windows-ci-x64` does). Report warnings,
but they don't block the build.

## 5. Package (install to a staging folder)

```powershell
cmake --install build_x64 --prefix release --config RelWithDebInfo
```

That gives:

```
release\obs-dock-window\obs-dock-window.dll
release\obs-dock-window\obs-dock-window.pdb
release\obs-dock-window\data\locale\en-US.ini
release\obs-dock-window\data\manifest.json
```

## 6. Install into OBS

1. **Close OBS completely**, including the tray icon. Check with `Get-Process obs64 -ErrorAction SilentlyContinue`.
2. From an **elevated** PowerShell (Run as administrator), in the repo folder:

```powershell
$dest = "$env:ProgramData\obs-studio\plugins"
New-Item -ItemType Directory -Force $dest | Out-Null
Copy-Item -Recurse -Force .\release\obs-dock-window $dest
Get-ChildItem -Recurse "$dest\obs-dock-window"
```

To uninstall, delete `C:\ProgramData\obs-studio\plugins\obs-dock-window`. The saved layout is in
`%APPDATA%\obs-studio\plugin_config\obs-dock-window\` and can be deleted to reset everything.

## 7. Verify that it loads

1. Start OBS normally.
2. Open the latest log in `%APPDATA%\obs-studio\logs\`:

```powershell
$log = Get-ChildItem "$env:APPDATA\obs-studio\logs" | Sort-Object LastWriteTime | Select-Object -Last 1
Select-String -Path $log.FullName -Pattern "obs-dock-window|dock-window"
```

Expected:
- **Loaded:** a line like `[obs-dock-window] plugin loaded successfully (version 0.2.0)`.
- **Module list:** `obs-dock-window` in the "Loaded Modules" list at the end of startup.
- **Failure:** `Module '...obs-dock-window.dll' not loaded` or `failed to load module` means a
  missing dependency or ABI mismatch. Copy the surrounding log lines into the report.

## 8. Functional test checklist

Do these in OBS and note the result of each (OK / problem + what happened):

1. **Tools → Dock Windows** exists as a submenu with *New window...*. Create "Test 1".
2. In the new window, **Add → Canvas preview → Program (output)**: the program output shows and updates.
3. **Add → Canvas preview → Preview (studio mode)**:
   - With studio mode **off**, it shows the program.
   - With studio mode **on**, it follows the preview scene.
4. **Add → Canvas preview → Scene → (a scene)** and **Source → (a source)**: they render.
5. If Aitum Vertical is installed, check both:
   - **Add → Canvas preview → Other canvas output → Aitum Vertical** shows the vertical canvas.
   - **Scene** lists the vertical scenes under an "Aitum Vertical" section.
6. **Float and re-dock** a video dock (double-click its title bar, then drag it back). It must keep
   rendering: no black area, no freeze, no crash. Same when tabbing two video docks and switching tabs.
   **This is the most important test.**
7. **Add → Browser panel → Custom URL...** with a chat popout URL, for example
   `https://www.twitch.tv/popout/<channel>/chat`. It loads, and if the user is logged in to Twitch in
   OBS docks, it is logged in here too. Also test a copy from the "Copy of OBS browser dock" list.
8. **Add → Audio mixer**: active audio sources appear with moving meters. The fader and mute change
   the real source (check in the OBS mixer).
9. **Add → Stats**: values update every second.
10. **Window → New window...** creates "Test 2". **Docks → Move to window** moves a video dock and a
    browser dock from Test 1 to Test 2. Both work in the new window.
11. **Docks → Lock docks**: title bars can no longer be moved or closed.
12. Restart OBS: both windows come back at the same place with the same docks and layout.
13. **Tools → Dock Windows → Delete → Test 2**: the window disappears, and there is no crash on the
    next OBS exit.
14. **Exit OBS**: no crash dialog, and the log has no errors from `obs-dock-window` at shutdown.

If OBS crashes:
- **Crash report:** in `%APPDATA%\obs-studio\crashes\`. Include the newest one in the report.
- **Symbols:** the `.pdb` is installed next to the DLL, so stacks should have symbols.

## Fixing compile errors

The code has only been compiled with GCC. If MSVC rejects something:

- Keep fixes minimal and portable. The code must still build on Linux.
- Don't edit `src/browser-panel.hpp`. It is a verbatim copy of the obs-browser header, and its
  vtable layout must match the obs-browser plugin shipped with OBS.
- Don't change `buildspec.json`, `cmake/` or `CMakePresets.json` unless the error is clearly
  there.
- Commit fixes on a branch named `windows-build` and push it if this machine has write access:

```powershell
git checkout -b windows-build
git add -A
git commit -m "Fix MSVC build: <what>"
git push -u origin windows-build
```

  Without write access, run `git diff > windows-build.patch` and include the patch in the report.

## What to report back

Return one short report with:

1. **Tool versions:** Visual Studio and MSVC (`cl` banner), Windows SDK, CMake.
2. **Configure, build and install:** OK, or the first error lines.
3. **Code changes:** any changes made to get it to build (branch name or patch).
4. **Log:** the `obs-dock-window` lines from the OBS log, plus any error or warning near them.
5. **Checklist:** the result of each step of the functional test.
6. **Crash:** if any, the crash report file.
