# Supported platforms and capabilities

swmcu is designed to run on desktop, mobile and web platforms, and to be built
from source on BSD and illumos/Solaris systems. This page lists the supported
platform and architecture matrix, input capabilities, platform-specific Qt
notes and known limitations. Build instructions are in
[BUILDING.md](BUILDING.md); packaging and signing are in
[PACKAGING.md](PACKAGING.md).

## Platform and architecture matrix

Status keys:

- **CI-tested** — built and tested by the CI workflows in this repository.
- **Supported** — supported target with packaging or build instructions; CI
  builds it in the release pipeline and/or it is validated locally as described
  in [PACKAGING.md](PACKAGING.md).
- **Build from source** — no binary artifacts; build against the system Qt.
- **Technology preview** — best-effort scaffolding for a preview Qt platform.
- **Not supported** — explicitly out of scope.

| Platform | Architecture | Qt platform / kit | Status | Artifacts / entry point |
| --- | --- | --- | --- | --- |
| macOS 12+ | `arm64`, `x86_64` | Qt 6.8+ for macOS | Supported (CI: macOS 14 arm64) | `.dmg` / `.zip` via `scripts/package-macos.sh` |
| Windows 10/11 | `x86_64`; `arm64` with a matching Qt kit | Qt 6.8+ MSVC 2022 (or MinGW) | Supported (CI: Windows 2022 x64) | `.zip`, NSIS `.exe` via `scripts/package-windows.ps1` |
| Linux (glibc) | `x86_64`, `arm64`; `armv7`, `riscv64`, `loongarch64` via system/cross Qt | Qt 6.8+ for Linux | Supported (CI: Ubuntu 22.04/24.04 x86_64; best-effort arm64) | `.tar.gz`, `.AppImage`, `.deb`, `.rpm` via `scripts/package-linux.sh`; Flatpak manifest |
| FreeBSD | `amd64`, `arm64` (ports) | System Qt 6.8+ | Build from source (best-effort CI smoke job) | `packaging/bsd/README.md`, port skeleton |
| OpenBSD / NetBSD | `amd64`, `arm64` | System Qt 6.8+ | Build from source | `packaging/bsd/README.md` |
| illumos / Solaris (OpenIndiana, OmniOS, SmartOS) | `x86_64` | Distribution/pkgsrc Qt 6.8+ | Build from source | `packaging/bsd/README.md` |
| Android 9+ (API 28+) | `arm64-v8a`; `armeabi-v7a`, `x86_64`, `x86` | Qt 6.8+ for Android | Supported (CI: arm64 debug APK; release if secrets) | `.apk` / `.aab` via `scripts/package-android.sh` |
| iOS 16+ / iPadOS 16+ | `arm64` (device), `x86_64` (Simulator) | Qt 6.8+ for iOS | Supported (gated CI; signing required for devices) | `.ipa` / `.zip` via `scripts/package-ios.sh` |
| HarmonyOS NEXT (6.1.0 / API 23+) | `arm64-v8a` | Qt 6.12+ for HarmonyOS (tech preview) | Technology preview, untested | `.hap` via `scripts/package-harmony.sh` |
| Web (browsers) | WebAssembly (wasm32) | Qt 6.8+ for WebAssembly, Emscripten 3.1.56 | Supported (CI: wasm_singlethread) | `dist/swmcu-web/` via `scripts/package-web.sh` |

### Application architecture support

The application and simulator code are architecture-neutral C++20 and QML. Qt
provides the platform abstraction; swmcu does not contain architecture-specific
code, intrinsics or assembly. The firmware instruction sets that are emulated
(ARM Thumb, AVR, RISC-V RV32I) are implemented in portable C++ and behave the
same on every host architecture, subject to the emulated memory model.

| Host architecture | Notes |
| --- | --- |
| `x86_64` | Primary desktop and CI architecture; prebuilt Qt kits from the Qt online installer. |
| `arm64` / `aarch64` | macOS Apple Silicon, Linux arm64, Windows on Arm, Android, iOS, HarmonyOS. `qtquick3d qtshadertools` modules must be available in the arm64 Qt kit. |
| `armv7` | Android `armeabi-v7a` and 32-bit ARM Linux with a matching Qt kit. |
| `LoongArch64` | No Qt online-installer binary; use distribution Qt 6.8+ or build Qt from source. Build natively or cross-compile with a target Qt + host Qt (`QT_HOST_PATH`). |
| `RISC-V 64` | Same as LoongArch64: distribution Qt 6.8+ or self-built Qt for riscv64; test under QEMU if needed. `SWMCU_ENABLE_3D=OFF` is a safe default for minimal target systems. |

Cross-build guidance and a generic toolchain example are in
[BUILDING.md](BUILDING.md#architecture-portability). The packaging scripts do
not produce BSD/Solaris/LoongArch/RISC-V artifacts; package those builds with
the distribution's package tooling.

## Input capabilities

swmcu's UI is Qt Quick (with Qt Quick 3D for the workbench when
`SWMCU_ENABLE_3D=ON`, and a 2D fallback when it is `OFF`). Input support comes
from Qt's platform plugins and the Qt Quick pointer/wheel/key handlers, so the
same UI works with mouse, touch screens, styluses and trackpads. Specific
shortcuts and gesture bindings are defined by the UI; use the in-app controls
and documentation as the authoritative reference.

| Input | Desktop (macOS / Windows / Linux) | Android | iOS / iPadOS | Web | HarmonyOS |
| --- | --- | --- | --- | --- | --- |
| Mouse (move, click, drag, wheel, hover) | Yes | With mouse/OTG (hover depends on device) | With trackpad/mouse on iPadOS | Yes (Pointer Events) | Yes (with mouse) |
| Keyboard (typing, shortcuts) | Yes | With external/Bluetooth keyboard | With external keyboard | Yes (browser focus rules apply; Cmd/Ctrl mapping handled by Qt) | Yes (with keyboard) |
| Multi-touch (tap, pinch, pan, rotate) | Touchscreens/laptops with touch | Yes (primary input) | Yes (primary input) | Yes (touch browsers; Pointer Events / Touch Events) | Yes |
| Stylus / pen | Wacom/tablet/pen displays via Qt tablet events on Windows/macOS/Linux | Android stylus (treated as pointer input) | Apple Pencil (touch/pointer input) | Limited: browser-dependent (Pointer Events pen; no hover on most touch devices) | Stylus input via system |
| Trackpad gestures | macOS trackpad, Windows Precision Touchpad, Linux libinput (scroll, pinch/pan where Qt and the platform provide them) | N/A | iPadOS trackpad/mouse via `UIApplicationSupportsIndirectInputEvents` | Browser trackpad scroll/pinch; no raw gesture API | System trackpad |
| Hover / tooltips | Yes | No (unless mouse) | With trackpad/mouse | Yes (mouse/pen) | With mouse |
| Drag and drop from OS file manager | Yes | No (use file picker) | No (use Files app / document picker) | No (use file input) | No (use file picker) |

File import is available everywhere through the application's file dialog:
native dialogs on desktop (macOS/Windows/Linux via the platform theme or Qt's
dialog), the Storage Access Framework on Android, the document picker / Files
app on iOS/iPadOS, the `<input type="file">` picker on the web, and the system
file picker on HarmonyOS. Supported firmware/project inputs are `.swmcu`
projects and `.hex`/`.bin` firmware images.

## Qt platform notes

### macOS

- **HiDPI / Retina**: Qt 6 enables high-DPI rendering automatically; the bundle
  declares `NSHighResolutionCapable`. Fractional scaling is handled by macOS and
  Qt's device-pixel-ratio logic.
- **Bundle and code signing**: the app is a proper `swmcu.app` bundle with a
  custom `Info.plist` (category, document types, minimum system version 12.0).
  `scripts/package-macos.sh` runs `macdeployqt` and can sign/notarize; see
  [PACKAGING.md](PACKAGING.md).
- **File handling**: `.swmcu` and `.hex` are registered as alternate handlers
  ("Open With"); `.bin` is deliberately not registered at OS level to avoid
  claiming all binary files. The app can still import `.bin` from its own file
  dialog. `UIFileSharingEnabled`/`LSSupportsOpeningDocumentsInPlace` are iOS-only
  keys and are not in the macOS plist.
- **GPU**: Qt uses Metal/OpenGL depending on the Qt build and scene graph
  backend; `NSSupportsAutomaticGraphicsSwitching` is declared so macOS can pick
  the integrated GPU on dual-GPU Macs. Software rendering is available via
  `QT_QUICK_BACKEND=software` for troubleshooting.
- **Apple Silicon vs Intel**: build against the Qt kit matching the host (or use
  a universal Qt build). The packaging script names artifacts by host
  architecture (`arm64` or `x86_64`).
- **No App Sandbox**: the app is not sandboxed; Mac App Store distribution would
  need sandbox entitlements and App Store signing in addition to
  `SWMCU_APPSTORE_COMPLIANT=1`.

### Windows

- **DPI**: Qt 6 is per-monitor DPI aware by default. Multi-monitor setups with
  mixed scaling are handled by Qt; report scaling issues with display
  configurations and `QT_SCALE_FACTOR`/`QT_ENABLE_HIGHDPI_SCALING` overrides.
- **Compiler/runtime**: MSVC 2022 (v143) with the matching Qt MSVC kit is the
  primary configuration; MinGW-w64 with a Qt MinGW kit is also supported. The
  `WIN32_EXECUTABLE` target property is enabled, so release builds do not open a
  console window; use a debugger, `QT_LOGGING_RULES`, or run the debug build from
  a terminal to see logs.
- **Deployment**: `windeployqt` copies Qt DLLs, platform/style plugins, QML
  imports and (for MSVC) the compiler runtime into the staging folder. On a
  development machine, the Qt `bin` directory must be on `PATH` or the app must
  be started from a Qt-aware environment. `scripts/package-windows.ps1` handles
  this for packaged builds; NSIS installers are per-user and need no elevation.
- **File dialogs and drag and drop**: native Windows dialogs and Explorer
  drag-and-drop work through the Qt platform plugin.
- **Stylus/touch**: Windows Ink/tablet events and touchscreens are exposed via
  Qt's tablet and pointer events; Windows Precision Touchpads provide
  scroll/pinch/pan gestures through Qt.

### Linux

- **X11 vs Wayland**: Qt 6 supports both. On Wayland desktops Qt uses the
  `wayland` platform plugin; when the plugin or a compositor feature is missing
  (for example certain window-management or file-dialog protocol services), set
  `QT_QPA_PLATFORM=xcb` to run through XWayland. On X11 the `xcb` plugin needs
  the XCB libraries and `libxcb-cursor0` (Qt 6.5+); the CI apt list and
  [BUILDING.md](BUILDING.md) include the required packages.
- **Desktop portal / file dialogs**: under Flatpak and many Wayland sessions,
  native file dialogs go through `xdg-desktop-portal`; make sure a portal backend
  is installed. Qt's own fallback dialog is used when no platform dialog is
  available.
- **OpenGL / Mesa**: the 3D workbench needs OpenGL (ES) 3.0+; without a GPU or
  with a headless session, use Mesa llvmpipe (`LIBGL_ALWAYS_SOFTWARE=1`) or
  build with `SWMCU_ENABLE_3D=OFF` (`cmake --preset no-3d`) and/or
  `QT_QUICK_BACKEND=software`.
- **AppImage / Flatpak**: AppImage bundles Qt and QML modules with
  `linuxdeploy`; Flatpak uses the KDE Qt 6.8 runtime (optional manifest). DEB/RPM
  packages rely on the distribution's Qt 6.8+ runtime; see
  [PACKAGING.md](PACKAGING.md).
- **Fonts**: the bundled fonts cover the UI and typical Latin/CJK text; install
  distribution font packages (DejaVu, Noto) if translations need extra glyphs or
  if the font fallback in your environment is minimal.

### Android

- **API and ABI**: Qt 6.8 supports Android 9 (API 28) and newer. The packaging
  template builds `arm64-v8a` by default; add other ABIs with
  `QT_ANDROID_BUILD_ALL_ABIS=ON` (sibling Qt kits) or `QT_ANDROID_ABIS`.
- **Storage access and file import**: swmcu requests **no storage permissions**.
  Firmware import uses the Storage Access Framework; Qt returns `content://` URIs
  and its content file engine lets `QFile`/`QFileInfo` read the selected files.
  Copy imported firmware into app storage if it must be reopened later or
  accessed through POSIX file APIs. There is no direct access to arbitrary
  shared-storage paths.
- **Lifecycle**: Android may pause/stop the app when it is backgrounded. Qt
  delivers application state changes; keep long-running simulation work
  resumable rather than assuming the process keeps running in the background.
- **Input**: touch is the primary input; external keyboards, mice and styluses
  are supported through Android's input system. Hover events depend on the
  device. The system Back gesture/button is handled by Qt's Android integration.
- **Orientation and resizing**: the manifest keeps Qt's default `configChanges`
  list so the activity handles rotation, multi-window and foldable resizes
  without being recreated; the UI should remain usable in portrait and
  landscape.
- **Icons and theme**: the adaptive icon supplies background, foreground and
  monochrome layers; the start-window background is dark (`#0F172A`) to match the
  launch screen. Qt 6.8's Android template defines no `NormalTheme`, so the
  manifest sets no `android:theme` (removing a stale `@style/NormalTheme`
  reference fixed resource linking on current SDKs).

### iOS and iPadOS

- **Document types and Files app**: `.swmcu`, `.hex` and `.bin` are declared as
  document types; `UIFileSharingEnabled` and `LSSupportsOpeningDocumentsInPlace`
  expose the app's Documents directory in the Files app and allow "Open in
  swmcu". Imported files can be read in place or copied into app storage.
- **Orientations**: iPhone supports portrait and both landscape orientations;
  iPad supports all four. The UI should adapt to split view, Slide Over and
  external displays; `UIApplicationSupportsIndirectInputEvents` enables
  trackpad/mouse events on iPadOS.
- **Deployment target**: Qt 6.8 defaults to iOS 16.0; `Info.plist.in` deliberately
  does not set `LSMinimumSystemVersion` for iOS (the deployment target comes
  from the Qt toolchain). Raise `CMAKE_OSX_DEPLOYMENT_TARGET` only if the app
  needs newer APIs.
- **Simulator**: Qt 6.8's simulator libraries are `x86_64`; on Apple Silicon the
  Simulator runs them through Rosetta, and Xcode 26+ requires the universal iOS
  platform component (`xcodebuild -downloadPlatform iOS -architectureVariant
  universal`). Simulator builds are unsigned/ad-hoc and can be installed with
  `xcrun simctl`.
- **Devices**: installing on a device or distributing via TestFlight/App Store
  requires signing with an Apple Developer certificate and provisioning profile.
  The packaging script exports signed `.ipa` files when `TEAM_ID` is set and
  produces an unsigned `.app` zip otherwise.
- **Icons**: the AppIcon asset set is single-size (1024x1024, opaque RGB); Xcode
  generates the rest. Transparent icons are rejected by the App Store.

### HarmonyOS NEXT

- **Technology preview**: Qt for HarmonyOS is a Qt 6.12+ technology preview;
  the template in `packaging/harmony/` is best-effort and has not been built in
  this environment. Expect changes in Qt releases.
- **Ability model**: the template reuses Qt's `QAbility`/`QAbilityStage` shell
  with a single entry ability (`QAbility`), `stageMode`, device types
  `phone`, `tablet` and `2in1`, and no requested permissions.
- **Input and files**: touch, mouse, keyboard and stylus input are provided by
  HarmonyOS and Qt's platform plugin; file opening uses the system picker. The
  template's `skills` keep Qt's default `general.text`/`general.png`/
  `general.jpeg` URI associations.
- **SDK/API**: Qt 6.12 documents HarmonyOS 6.1.0 (API 23) and later for
  arm64-v8a. The template's `compatibleSdkVersion` is `6.1.1(24)`; set
  `QT_HARMONYOS_COMPATIBLE_SDK_VERSION`/`QT_HARMONYOS_TARGET_SDK_VERSION`/
  `QT_HARMONYOS_COMPILE_SDK_VERSION` (or edit `build-profile.json5`) to match
  your installed SDK.

### WebAssembly

- **WebGL requirement**: Qt for WebAssembly renders through WebGL. The 3D
  workbench (`SWMCU_ENABLE_3D=ON`) requires **WebGL 2** (OpenGL ES 3.0) and a
  GPU/browser that exposes it; WebGL 1-only browsers/devices can use a
  `SWMCU_ENABLE_3D=OFF` build (2D fallback). Qt recommends targeting WebGL
  2-capable devices.
- **Browsers**: current Chrome, Edge, Firefox and Safari on desktop are tested
  by Qt; mobile Safari and Android Chrome also run Qt WebAssembly apps.
  WebAssembly and WebGL support are prerequisites.
- **Serving and headers**: a web server is required; `file://` does not work.
  Multi-threaded Qt WebAssembly builds need `SharedArrayBuffer`, which requires
  a secure context (HTTPS or `http://localhost`) and cross-origin isolation
  (`Cross-Origin-Opener-Policy: same-origin`, `Cross-Origin-Embedder-Policy:
  require-corp`). `packaging/web/serve.py` sends these headers; the CI bundle
  uses the single-threaded kit and runs without them. Serve `.wasm` as
  `application/wasm` and compress `.wasm`/`.js`/`.data` with gzip or brotli.
- **Files**: the browser sandbox exposes local files only through the file
  picker (`<input type="file">`). Imported firmware is read into an in-memory
  filesystem for the session and is not written back to disk; persistent storage
  needs IndexedDB (not enabled by default). Drag-and-drop from the OS is not
  available; use the in-app import action.
- **Fonts**: system fonts are not accessible; swmcu's bundled fonts are embedded
  in the Qt resources. Text outside those fonts falls back to Qt's bundled
  fallback font.
- **Event loop and threading**: the default build is single-threaded; blocking
  the browser main thread is not allowed, and nested event loops
  (`QDialog::exec`, `QEventLoop::exec`) are not supported unless the Qt build is
  configured with asyncify/JSPI. The multi-threaded build requires cross-origin
  isolation and does not support the Qt Quick threaded render loop.
- **Networking**: same-origin/CORS HTTP(S) requests and WebSockets are
  available; raw TCP/UDP sockets and DNS lookups are not. The simulator itself
  works offline.
- **Memory**: Qt's default WebAssembly initial memory is 50 MB with a 4 GB
  maximum; large projects may need `QT_WASM_INITIAL_MEMORY` adjusted in the
  build configuration. Debug builds produce very large `.wasm` files; deploy
  Release builds.
- **Accessibility**: Qt for WebAssembly offers basic screen-reader support
  (shadow DOM elements) enabled by the user; complex views may lack complete
  support.

### BSD, illumos and Solaris

- Build from source against the system Qt 6.8+; see
  [packaging/bsd/README.md](../packaging/bsd/README.md).
- On systems without Wayland, Qt uses the X11 (`xcb`) platform plugin; set
  `QT_QPA_PLATFORM=xcb` where needed. Mesa provides OpenGL; on minimal or
  headless systems use `SWMCU_ENABLE_3D=OFF` and/or `QT_QUICK_BACKEND=software`.
- Input support (mouse, keyboard, touch/stylus where the X server and drivers
  expose them) comes from Qt's X11/Wayland plugins; drag-and-drop and file
  dialogs work through Qt's platform integration.
- FreeBSD has a non-blocking CI smoke job; OpenBSD, NetBSD and
  illumos/Solaris builds are supported from source but not automated.

## Known limitations

Cross-platform:

- The 3D workbench depends on Qt Quick 3D and a working OpenGL (ES) 3.0 /
  WebGL 2 stack. Build with `SWMCU_ENABLE_3D=OFF` for the 2D fallback when 3D is
  unavailable.
- Software rendering and llvmpipe are supported for testing but are considerably
  slower than GPU rendering, especially with the 3D scene.
- Firmware files are imported into the application; there is no live connection
  to physical hardware over USB/serial in this version.
- `.swmcu` project files reference bundled or imported firmware; if a project
  refers to an external firmware path that is not available on another machine,
  re-import the firmware.
- `i18n/languages.json` lists English plus 30 translations (including
  Belarusian, Catalan, Chinese Simplified/Traditional, Czech, Danish, Dutch,
  Esperanto, Finnish, French, Georgian, German, Greek, Hungarian, Indonesian,
  Italian, Japanese, Korean, Norwegian, Polish, Portuguese (Portugal/Brazil),
  Romanian, Russian, Serbian, Spanish, Swedish, Thai, Turkish, Ukrainian and
  Vietnamese). Missing strings fall back to English. The bundled fonts may not
  cover every glyph in every language, in which case system fallback fonts are
  used on desktop and Qt's fallback font on the web.
- High-DPI and multi-monitor behavior follows Qt 6 defaults; unusual display
  configurations may need `QT_SCALE_FACTOR`, `QT_SCREEN_SCALE_FACTORS` or
  `QT_ENABLE_HIGHDPI_SCALING`.

Platform-specific:

- **macOS**: unsigned/ad-hoc builds trigger Gatekeeper warnings on other Macs.
  The DMG is unsigned unless a Developer ID identity and notarization profile
  are supplied. `.bin` is not registered as an OS file association.
- **Windows**: binaries and installers are unsigned unless you sign them; expect
  SmartScreen warnings for new unsigned downloads. Release builds have no
  console window. Windows on Arm requires an arm64 Qt kit and is not in CI.
- **Linux**: `.deb`/`.rpm` packages require the distribution's Qt 6.8+ runtime
  and therefore target newer distributions; older distributions should use the
  AppImage or Flatpak. AppImage bundling depends on `linuxdeploy` and its Qt
  plugin. Flatpak is an untested optional manifest.
- **Android**: no storage permission is requested, so arbitrary paths outside
  SAF-selected files are not accessible; imported files arrive as `content://`
  URIs. Only the `arm64-v8a` ABI is built in CI. The debug APK is signed with
  the debug keystore; Play Store uploads need a signed release AAB and your own
  keystore. API 28+ only.
- **iOS/iPadOS**: device installs and TestFlight/App Store distribution require
  Apple signing; unsigned builds are only useful for inspection. The Qt 6.8
  simulator is x86_64 (Rosetta on Apple Silicon). Only `arm64` device builds are
  produced by the packaging script (no universal device+simulator binary).
- **HarmonyOS**: untested technology preview; requires Qt for HarmonyOS 6.12+,
  OpenHarmony SDK and hvigor, and matching SDK versions; signing is required to
  install on a device.
- **WebAssembly**: no system fonts, no raw sockets, no write access to the local
  filesystem, no nested event loops in the default build, no native desktop
  styles; WebGL 2 needed for 3D; multi-threaded builds require cross-origin
  isolation; memory size is fixed by the build configuration.
- **BSD/Solaris/LoongArch/RISC-V**: source builds only; no binary artifacts or
  CI coverage for LoongArch/RISC-V/OpenBSD/NetBSD/illumos. Quick 3D/ShaderTools
  availability depends on the system Qt packages.

## Reporting platform issues

When reporting an issue, include the platform, architecture, Qt version and
source (online installer, distribution package, self-built), build options
(`SWMCU_ENABLE_3D`, `SWMCU_BUILD_TESTS`), display/GPU stack, input device
(mouse/touch/stylus/trackpad), and whether the problem reproduces in a
`SWMCU_ENABLE_3D=OFF` build. Use the bug report template in
`.github/ISSUE_TEMPLATE/bug_report.md`.
