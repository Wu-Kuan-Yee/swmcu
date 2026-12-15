# Building swmcu

swmcu is a Qt 6 / QML / C++20 application. This guide covers desktop builds from
source: prerequisites, configure/build commands, build options, running, tests,
troubleshooting and architecture portability. Packaging is covered separately in
[PACKAGING.md](PACKAGING.md); platform support and limitations are listed in
[PLATFORMS.md](PLATFORMS.md).

## At a glance

| Item | Requirement |
| --- | --- |
| Qt | 6.8 or newer (CI reference kit: 6.8.3; also verified with Qt 6.12.x) |
| Qt modules | Core, Gui, Qml, Quick, QuickControls2, QuickDialogs2; Quick3D + Quick3DHelpers for the 3D workbench |
| CMake | 3.21+ for direct CMake builds; 3.25+ to use the checked-in `CMakePresets.json` (schema version 6) |
| Build tool | Ninja (recommended; presets use Ninja) |
| Compiler | C++20: Apple Clang from Xcode 15+, GCC 11+, Clang 15+, or MSVC 2022 (v143 toolset) |
| Target | `swmcu` (QML module URI `Swmcu`) |
| Options | `SWMCU_ENABLE_3D` (default `ON`), `SWMCU_BUILD_TESTS` (default `ON`) |

Qt 6.8 itself requires a working OpenGL stack for the Qt Quick scene graph (or
Qt's software renderer as a fallback); see [PLATFORMS.md](PLATFORMS.md).

## 1. Install the prerequisites

### Qt

The reference development kit is Qt 6.8 LTS (CI installs 6.8.3), and the project
also builds with newer Qt 6 releases such as 6.12.x. Install a desktop Qt kit
with at least these components:

- Qt Core, Qt GUI, Qt QML, Qt Quick, Qt Quick Controls 2, Qt Quick Dialogs 2;
- Qt Quick 3D and Qt Quick 3D Helpers (the `qtquick3d` add-on; used when
  `SWMCU_ENABLE_3D=ON`, the default);
- Qt Shader Tools (`qtshadertools`), which Qt Quick 3D requires transitively.

With Qt's online installer these are the desktop kit, "Qt Quick 3D" and "Qt
Shader Tools" items. With `jurplel/install-qt-action` (used by CI) they are
installed with:

```yaml
modules: 'qtquick3d qtshadertools'
```

On Linux distributions that ship Qt 6.8+, the distribution packages work as
well; make sure the Quick 3D and Shader Tools packages are installed if the
distribution splits them out. If you build without 3D (`SWMCU_ENABLE_3D=OFF`),
Quick 3D and Shader Tools are not needed.

Qt for Android, iOS, WebAssembly and HarmonyOS are separate kits; see
[PACKAGING.md](PACKAGING.md).

### CMake, Ninja and a C++20 compiler

- **macOS**: install Xcode 15 or newer (or the Command Line Tools) and
  `cmake`/`ninja` from Homebrew or CMake's installer. Qt 6.8 for macOS requires
  macOS 12+.
- **Windows**: install Visual Studio 2022 (Desktop development with C++, MSVC
  v143) or the Build Tools, plus CMake and Ninja. Run the build from an
  "x64 Native Tools Command Prompt for VS 2022" or a Developer PowerShell so the
  compiler environment is active, or let CMake generate a Visual Studio project.
  MinGW-w64 (GCC 13+) also works with a matching Qt MinGW kit.
- **Linux**: install a C++20 compiler, CMake, Ninja and the usual Qt/OpenGL
  development packages. On Debian/Ubuntu:

  ```bash
  sudo apt-get install -y build-essential cmake ninja-build pkg-config \
    libgl1-mesa-dev libegl1-mesa-dev libxkbcommon-dev libxkbcommon-x11-0 \
    libxcb-cursor0 libxcb-icccm4 libxcb-image0 libxcb-keysyms1 libxcb-randr0 \
    libxcb-render-util0 libxcb-shape0 libxcb-xinerama0 libxcb-xkb1 \
    libfontconfig1 libfreetype6 libdbus-1-3 libgl1-mesa-dri
  ```

  On Fedora/RHEL-like systems the equivalents are `gcc-c++ cmake ninja-build
  mesa-libGL-devel mesa-libEGL-devel libxkbcommon-devel libxkbcommon-x11
  xcb-util-cursor xcb-util-wm xcb-util-image xcb-util-keysyms
  xcb-util-renderutil fontconfig-devel freetype-devel dbus-libs mesa-dri-drivers`.
  On Arch: `base-devel cmake ninja mesa libxkbcommon xcb-util-cursor
  xcb-util-wm xcb-util-image xcb-util-keysyms xcb-util-renderutil fontconfig
  freetype2 dbus`.
- **FreeBSD / OpenBSD / NetBSD / illumos**: use the system Qt 6 packages and
  CMake/Ninja from packages; see [packaging/bsd/README.md](../packaging/bsd/README.md).

Python 3 is only needed for auxiliary tooling: `packaging/web/serve.py` (local
web server), `tools/avr_asm.py` (firmware assembly helper) and
`packaging/validate.py` (packaging checks).

## 2. Configure, build and test

The project provides CMake presets for the common desktop configurations. The
`desktop` preset reads the Qt prefix from the `QT_ROOT` environment variable:

```bash
export QT_ROOT=/path/to/Qt/6.8.3/macos     # Linux: gcc_64, Windows: C:\Qt\6.8.3\msvc2022_64
cmake --preset desktop
cmake --build --preset desktop
ctest --preset desktop
```

Presets:

| Preset | Build type | 3D | Tests | Build directory |
| --- | --- | --- | --- | --- |
| `desktop` | Release | ON | ON | `build/desktop` |
| `debug` | Debug | ON | ON | `build/debug` |
| `no-3d` | Release | OFF (2D fallback) | ON | `build/no-3d` |

`cmake --preset` requires CMake 3.25 or newer (the presets use schema version 6).
With CMake 3.21–3.24, configure directly instead.

### Direct CMake commands (any CMake 3.21+)

```bash
cmake -S . -B build -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_PREFIX_PATH=/path/to/Qt/6.8.3/gcc_64 \
  -DSWMCU_ENABLE_3D=ON \
  -DSWMCU_BUILD_TESTS=ON
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

- `CMAKE_PREFIX_PATH` must point at the Qt kit prefix that contains
  `lib/cmake/Qt6` (or pass `-DQt6_DIR=<prefix>/lib/cmake/Qt6`).
- `qt-cmake` from the Qt kit works too:
  `/path/to/Qt/6.8.3/gcc_64/bin/qt-cmake -S . -B build -G Ninja ...`.
- Without `-G Ninja`, CMake uses its default generator (Makefiles on Unix,
  Visual Studio on Windows). The presets always use Ninja.
- Use `-DCMAKE_BUILD_TYPE=Debug` (or `RelWithDebInfo`) for a debug build.
- Other generators (Xcode, Visual Studio) are supported for development; the
  packaging scripts look for the resulting app/executable in the usual
  per-configuration locations.

### Build options

| Option | Default | Effect |
| --- | --- | --- |
| `SWMCU_ENABLE_3D` | `ON` | Builds the 3D workbench with Qt Quick 3D; links `Qt6::Quick3D` and `Qt6::Quick3DHelpers`, defines `SWMCU_ENABLE_3D`, and includes `qml/workbench/`. When `OFF`, the 2D fallback workbench is built and Quick 3D is not required. |
| `SWMCU_BUILD_TESTS` | `ON` | Enables `CTest` and builds one test executable per `tests/test_*.cpp`, plus the firmware-driven RISC-V test when its firmware image is present. Packaging scripts configure with tests off. |

See `CMakeLists.txt` for the authoritative list of targets and asset files.

## 3. Run

| Platform | Command |
| --- | --- |
| Linux | `./build/desktop/swmcu` |
| macOS | `open build/desktop/swmcu.app` (or `./build/desktop/swmcu.app/Contents/MacOS/swmcu`) |
| Windows (Ninja) | `build\desktop\swmcu.exe` |
| Windows (Visual Studio generator) | `build\desktop\Release\swmcu.exe` |

The application starts in its workbench; firmware demos (`stm32-blinky`,
`pico-blinky`, `uno-counter`, `gd32-blinky`) and example `.swmcu` projects are
bundled as embedded resources and can be opened from the UI. Firmware images can
also be imported from local files (`.hex`, `.bin`, `.swmcu`).

Useful runtime environment variables:

- `QT_QPA_PLATFORM=xcb` or `wayland` on Linux to select the display backend;
- `QT_QPA_PLATFORM=offscreen` for headless runs and tests;
- `QT_QUICK_BACKEND=software` to force Qt Quick's software renderer (no 3D
  scene graph acceleration; use only as a fallback);
- `LIBGL_ALWAYS_SOFTWARE=1` to force Mesa's software GL (llvmpipe) on a headless
  Linux machine;
- `QT_DEBUG_PLUGINS=1` to diagnose platform plugin or QML import loading.

## 4. Tests

```bash
ctest --preset desktop                      # from the configure/build above
ctest --test-dir build --output-on-failure  # direct CMake build tree
ctest --test-dir build -R cpu --output-on-failure
ctest --test-dir build --output-on-failure -V
```

- Each `tests/test_*.cpp` becomes a Qt Test executable built against the
  `swmcu_sim` library (`test_arm_cpu`, `test_avr_cpu`, `test_riscv_cpu`). The
  `test_riscv_firmware` test runs the RISC-V core against
  `firmware/demos/gd32-blinky/firmware.hex` when both exist.
- The tests use the CPU cores and simulator library directly and do not require
  a display. CI runs them under `xvfb-run` on Linux and with
  `QT_QPA_PLATFORM=offscreen` on macOS/Windows, so future QML-oriented tests can
  use the same setup.
- The full CI matrix is in `.github/workflows/ci.yml`: Linux x86_64 (Ubuntu
  22.04 and 24.04), macOS arm64, Windows x64, plus non-blocking Linux arm64 and
  FreeBSD jobs.

## 5. Architecture portability

The application source, simulator cores and QML are architecture-neutral C++20
and Qt code: integer widths come from `<cstdint>`, memory images are byte arrays,
and no architecture-specific intrinsics or assembly are used at the application
level. Firmware targets (ARM Thumb, AVR, RISC-V) are emulated in portable C++.
The only architecture-dependent parts are the Qt runtime, the C++ toolchain and
the platform packaging tools.

### Supported and buildable architectures

| Architecture | Typical hosts / kits | Notes |
| --- | --- | --- |
| `x86_64` | Windows x64, macOS Intel, Linux x86_64, BSDs, illumos | Primary CI architecture (Linux, Windows, macOS via arm64 runner; Linux 22.04/24.04). |
| `arm64` / `aarch64` | macOS Apple Silicon, Linux arm64, Windows on Arm, Android arm64-v8a, iOS arm64 | Primary CI architecture on macOS (`macos-14`); Linux arm64 CI job uses `ubuntu-24.04-arm` and the `linux_gcc_arm64` kit; Windows on Arm needs a matching Qt `win64_msvc2022_arm64` kit. |
| `armv7` / `armeabi-v7a` | Android, 32-bit ARM Linux | Supported through Qt kits on Android/Linux; not a CI target. |
| `LoongArch64` | LoongArch Linux distributions | No prebuilt Qt binary from the Qt online installer; use the distribution's Qt 6.8+ packages or build Qt from source, then build swmcu natively or cross-compile against that Qt. |
| `RISC-V 64` | RISC-V Linux distributions (riscv64), embedded Linux boards | Same as LoongArch64: use a distribution Qt 6.8+ (or a Qt built from source for riscv64) and build natively or cross-compile. Tests can be run under `qemu-riscv64` when no hardware is available. |
| BSD / illumos / Solaris | FreeBSD, OpenBSD, NetBSD, OpenIndiana, OmniOS, SmartOS | Source builds against system Qt; see [packaging/bsd/README.md](../packaging/bsd/README.md). FreeBSD has a non-blocking CI smoke job. |

### Cross-compiling against a target Qt

Qt is the main external dependency, so cross-building swmcu means pointing CMake
at a Qt built (or packaged) for the target architecture and at a host Qt for the
tools Qt needs during the build (`moc`, `rcc`, `qmlcachegen`, `qmlimportscanner`,
`lrelease`, deploy tools):

```bash
# Example shape; adapt paths and toolchain to your target.
cmake -S . -B build-riscv64 -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE=/path/to/toolchain-riscv64.cmake \
  -DCMAKE_PREFIX_PATH=/path/to/Qt-riscv64 \
  -DQT_HOST_PATH=/path/to/Qt-host \
  -DCMAKE_BUILD_TYPE=Release \
  -DSWMCU_ENABLE_3D=OFF \
  -DSWMCU_BUILD_TESTS=ON
cmake --build build-riscv64 --parallel
```

- If you cross-built Qt with `qt-cmake`, use the target kit's `bin/qt-cmake`
  wrapper instead of plain `cmake`; it sets up the Qt toolchain file, and you
  still pass `-DQT_HOST_PATH=<host Qt prefix>`. Qt's iOS and Android kits work
  this way (see [PACKAGING.md](PACKAGING.md)).
- `SWMCU_ENABLE_3D=OFF` is the safe choice for cross targets or QEMU setups
  unless the target Qt includes Quick 3D, ShaderTools and a working OpenGL ES /
  GL stack.
- Tests are plain Qt Core executables. Under QEMU user-mode emulation run them
  with the target sysroot, for example `qemu-riscv64 -L /path/to/sysroot
  build-riscv64/test_riscv_cpu`; a GUI smoke run additionally needs a display
  (Xvfb with llvmpipe) or `QT_QPA_PLATFORM=offscreen`.
- The packaging scripts in `scripts/package-*.sh` target their respective
  platforms (Linux, macOS, Windows, Android, iOS, WebAssembly, HarmonyOS); for
  BSD/Solaris/LoongArch/RISC-V, build from source and package with the
  distribution's package tools.

## 6. Troubleshooting

| Symptom | Likely cause and fix |
| --- | --- |
| `Could not find a package configuration file provided by "Qt6"` | CMake cannot see Qt. Set `QT_ROOT` for presets, or pass `-DCMAKE_PREFIX_PATH=<Qt kit prefix>` / `-DQt6_DIR=<prefix>/lib/cmake/Qt6`. Verify with `qmake6 -query QT_VERSION`. |
| `Found unsuitable Qt version` or `find_package(Qt6 6.8 ...)` fails | The selected Qt is older than 6.8. Install a Qt 6.8+ desktop kit and point CMake at it. |
| `Could not find ... Qt6Quick3D` / `Qt6Quick3DHelpers` | The Qt kit lacks Quick 3D. Install the "Qt Quick 3D" component (and Qt Shader Tools), or configure with `-DSWMCU_ENABLE_3D=OFF` to build the 2D fallback. |
| `CMakePresets.json` rejected: `version 6` / unknown preset | CMake older than 3.25 cannot read preset schema 6. Upgrade CMake, or configure with direct `cmake` commands (section 2). |
| `swmcu: cannot execute binary file` or wrong Qt libraries at runtime | The kit architecture does not match the host (for example an x86_64 Qt kit on an arm64 machine). Use a matching kit or run under emulation. |
| Linux: `Could not load the Qt platform plugin "xcb"` | Missing X11/XCB runtime libraries (on Ubuntu: `libxcb-cursor0 libxcb-icccm4 libxcb-image0 libxcb-keysyms1 libxcb-randr0 libxcb-render-util0 libxcb-shape0 libxcb-xinerama0 libxcb-xkb1 libxkbcommon-x11-0`). For Wayland sessions install the Wayland platform plugins, or force `QT_QPA_PLATFORM=xcb`/`wayland`. |
| Linux remote/VM session: blank window or GL errors | No hardware GL. Try `LIBGL_ALWAYS_SOFTWARE=1`, a local X session, or `SWMCU_ENABLE_3D=OFF` with `QT_QUICK_BACKEND=software`. |
| Wayland: window decorations or popups misbehave | Try `QT_QPA_PLATFORM=xcb` (XWayland) to compare; make sure the desktop environment exposes the `xdg-desktop-portal` services used by file dialogs. |
| Missing glyphs / wrong fallback fonts in the UI | The application ships Space Grotesk, JetBrains Mono and Material Symbols Rounded in Qt resources. If a translation or scene uses characters outside those fonts, install a system fallback font (DejaVu, Noto) or rebuild resources with the needed font. |
| macOS: app runs from the build tree but not from Finder/another Mac | `swmcu.app` was not deployed (Qt frameworks missing) or is not signed/notarized. Run `scripts/package-macos.sh` (uses `macdeployqt`) and see [PACKAGING.md](PACKAGING.md). For local debugging, `xcrun dyld_info` / `otool -L` show unresolved Qt paths. |
| macOS 26+ SDK: `ld: framework 'AGL' not found` with the official Qt 6.8.x macOS kit | Qt 6.8's prebuilt `QtGui` links the legacy `AGL` framework, which is not in newer SDKs. Use a Qt 6.9+/6.10+ kit, link against a stub `AGL.framework` (unused by swmcu) with `-DCMAKE_EXE_LINKER_FLAGS=-F<stub-dir>`, or use a Homebrew/other Qt built against the current SDK. CI's macOS 14 runner still provides the framework. |
| macOS: Gatekeeper blocks the downloaded DMG | Expected for ad-hoc/unsigned builds. Use a Developer ID signature plus notarization and stapling as described in [PACKAGING.md](PACKAGING.md), or allow the app locally in System Settings. |
| Windows: `swmcu.exe` starts but exits immediately or reports missing DLLs | The Qt runtime was not deployed. Run `windeployqt --release --qmldir qml build\swmcu.exe` from the Qt kit (or use `scripts/package-windows.ps1`), and make sure the Qt `bin` directory is on `PATH` while developing. |
| Windows: CMake picks the wrong compiler or Ninja cannot find `cl.exe` | Start the build from an x64 Native Tools/Developer prompt, or run `cmake` without `-G Ninja` to use the Visual Studio generator. For MinGW, use a Qt MinGW kit and put `mingw64\bin` on `PATH`. |
| Windows: HiDPI scaling looks inconsistent | Qt 6 enables high-DPI scaling by default. Check display scaling and `QT_ENABLE_HIGHDPI_SCALING`/`QT_SCALE_FACTOR` overrides; avoid fixed pixel sizes in bug reports. |
| Tests fail to start on a headless Linux runner | Run them under `xvfb-run -a ctest --test-dir build --output-on-failure` with `LIBGL_ALWAYS_SOFTWARE=1`, or set `QT_QPA_PLATFORM=offscreen`. |
| `Ninja not found` when using presets | Install Ninja (`brew install ninja`, `choco install ninja`, `apt install ninja-build`) or use direct CMake commands with your preferred generator. |
| Stale build after switching Qt kits or options | Delete the build directory (for example `rm -rf build/desktop`) and configure again; changing `CMAKE_PREFIX_PATH` in an existing cache can keep stale Qt paths. |

## See also

- [PACKAGING.md](PACKAGING.md) — packaging per target, signing, artifacts, CI
- [PLATFORMS.md](PLATFORMS.md) — supported platforms, inputs, known limitations
- [packaging/README.md](../packaging/README.md) — packaging quick index and environment variables
- [packaging/bsd/README.md](../packaging/bsd/README.md) — FreeBSD/OpenBSD/NetBSD/illumos/Solaris notes
