# Building window-manager

## Prerequisites

- [CMake 3.21+](https://cmake.org/download/) - `C:/Program Files/CMake/bin/cmake.exe`
- [Qt 6.11.1 MSVC 64-bit](https://www.qt.io/download) - `C:/Qt/6.11.1/msvc2022_64`
  (the *Qt Test* module is part of the standard install; it is needed for the tests)
- [Visual Studio 2022 Build Tools](https://visualstudio.microsoft.com/downloads/#build-tools-for-visual-studio-2022) - `C:/Program Files (x86)/Microsoft Visual Studio/2022/BuildTools`
- LLVM / clang-cl - available on PATH
- Ninja (ships with the VS Build Tools CMake integration)

If Qt is installed elsewhere or at another version, edit `CMAKE_PREFIX_PATH` and
`Qt6_DIR` in `CMakePresets.json` (and `WINDEPLOYQT` in `scripts/build.cmd`).

---

## Build (clean, self-contained)

Double-click **`scripts\build.cmd`**, or run it from any terminal:

```cmd
C:\development\window-manager\scripts\build.cmd
```

The script will:
1. Load the MSVC environment (clang-cl needs it)
2. Delete the previous build output (guarantees nothing is stale)
3. Configure with CMake
4. Compile
5. Run `windeployqt6` to copy the Qt DLLs next to the exe
6. Open the output folder in Explorer

The runnable executable is:

```
build\windows-clang-debug\window-manager.exe
```

### Qt DLLs are deployed on every build

CMake runs `windeployqt` as a post-build step, so the exe starts by double-click
without Qt's `bin` folder on `PATH`. If you ever see *"Qt6Widgetsd.dll was not found"*,
rebuild once so that step runs.

### Build number and date

Every build regenerates `build_stamp.h` in the build folder (`cmake/BuildInfo.cmake`). The window
title and *Help > About* show the version, the build number and the date. The number is the GitHub
Actions run number in CI and the commit count locally; a `+` after the commit in *About* means
uncommitted changes.

---

## Incremental build (after code changes)

From a VS Developer Command Prompt:

```cmd
cd C:\development\window-manager
cmake --build build\windows-clang-debug --target window-manager
```

Or from any prompt, load the environment first:

```cmd
call "%ProgramFiles(x86)%\Microsoft Visual Studio\2022\BuildTools\Common7\Tools\VsDevCmd.bat" -arch=x64
cmake --preset windows-clang-debug
cmake --build build\windows-clang-debug
```

---

## Tests

Tests are built by default (turn off with `-DWINDOW_MANAGER_BUILD_TESTS=OFF`).

```cmd
cmake --build build\windows-clang-debug
ctest --test-dir build\windows-clang-debug --output-on-failure
```

The QtTest suites (`tst_*`) run; `ctest -N` lists them.
Run one directly with `build\windows-clang-debug\tst_killplanner.exe`, or one case with
`tst_killplanner.exe unrelatedLoaderIsSpared`. See [Code layout](../ARCHITECTURE.md)
for what each covers.

---

## When to do a clean build

| Situation | Clean build needed? |
|-----------|-------------------|
| Edited `.cpp` / `.h` files | No |
| Added/removed a source file or changed `CMakeLists.txt` | Reconfigure only: `cmake --preset windows-clang-debug` |
| Changed Qt version or moved the project folder | Yes - delete `build\<preset>` (the cache stores absolute paths) |
| Ninja reports "no work to do" but the binary is stale | Yes - delete and reconfigure |
| Switched presets | No, each preset has its own folder |

---

## Line endings

The repository stores every text file with LF line endings, except `.cmd` and `.bat` scripts, which keep CRLF
(`.gitattributes`). `.editorconfig` tells editors the same, so they don't save files with CRLF. A file saved
with CRLF anyway makes Git warn *"CRLF will be replaced by LF the next time Git touches it"*: harmless, the
file is stored with LF on the next `git add`.

---

## Available presets

| Preset | Compiler | Config |
|--------|----------|--------|
| `windows-clang-debug` | clang-cl | Debug |
| `windows-clang-release` | clang-cl | Release |
| `windows-msvc-debug` | cl.exe | Debug |
| `windows-msvc-release` | cl.exe | Release |

Build directory for each preset: `build\<preset-name>\`

---

## Linux (work in progress)

The app builds on Linux and controls X11 / XWayland windows (see `docs/ARCHITECTURE.md` and
`docs/LINUX_PORT.md`). Tested on Bazzite (KDE Plasma Wayland) with Proton games, and on Ubuntu 26.04
under WSL2 with WSLg.

**Bazzite / Fedora Atomic.** The system is read-only, so build in a distrobox:

```
distrobox create -n wm-dev -i registry.fedoraproject.org/fedora-toolbox:44
distrobox enter wm-dev
sudo dnf install -y cmake ninja-build clang gcc-c++ qt6-qtbase-devel qt6-qtbase-private-devel \
    qt6-qttools-devel libX11-devel libXrandr-devel libXext-devel libxcb-devel xterm git
```

Then build and test as below and run `./build/linux/window-manager` from the container. Steam games
are started on the host through `distrobox-host-exec xdg-open steam://...`. With little RAM, run
`scripts/free-memory.sh` (`--close` closes browsers and IDEs) before starting a game.

**Ubuntu:**

```
sudo apt install build-essential cmake ninja-build pkg-config qt6-base-dev libxcb1-dev x11-utils xterm
cmake -S . -B build/linux -G Ninja -DCMAKE_BUILD_TYPE=Debug
cmake --build build/linux
ctest --test-dir build/linux --output-on-failure
```

`tst_x11backend` needs a display and `xterm`; without them it skips itself. Building from a
Windows drive (`/mnt/c/...`) works, but put the build directory on the Linux side
(for example `-B ~/wm-build`) for speed.

---

## Versioning and releases

The version lives in one place: `set(APP_VERSION "x.y.z")` at the top of
`CMakeLists.txt`. It is shown in *Help > About* and read by the release workflow to
name the tag. The GitHub workflows install their own Qt (`.github/workflows/*.yml`),
which is set independently of your local install.
