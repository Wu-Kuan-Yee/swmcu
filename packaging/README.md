# swmcu packaging and release tooling

This directory owns the per-platform packaging metadata, templates and helper
scripts for swmcu. The top-level `CMakeLists.txt` wires the pieces that CMake
needs at configure time; `scripts/package-*.sh` (and
`scripts/package-windows.ps1`) build or reuse a build tree and produce artifacts
under `dist/`.

## Quick index

| Platform | Metadata | Build/package entry point | Artifacts (default: `dist/`) |
| --- | --- | --- | --- |
| macOS | [`macos/`](macos/README.md) (`Info.plist.in`, entitlements) | `scripts/package-macos.sh` | `swmcu-<version>-macos-<arch>.dmg`, optional `.zip` |
| Windows | [`windows/`](windows/README.md) (`swmcu.nsi`) | `scripts/package-windows.ps1` | `swmcu-<version>-windows-<arch>.zip`, optional `-setup.exe` |
| Linux | [`linux/`](linux/README.md) (desktop, AppStream, CPack, Flatpak) | `scripts/package-linux.sh` | `.tar.gz`, `.AppImage`, `.deb`, `.rpm` |
| BSD / illumos / Solaris | [`bsd/`](bsd/README.md) (notes + FreeBSD port skeleton) | build from source with system Qt | distribution packages (source build) |
| Android | [`android/`](android/README.md) (manifest, adaptive icons, resources) | `scripts/package-android.sh` | `swmcu-<version>-android-<abi>-debug.apk`, optional release `.apk`/`.aab` |
| iOS / iPadOS | [`ios/`](ios/README.md) (`Info.plist.in`, `LaunchScreen.storyboard`, `Assets.xcassets`, export options) | `scripts/package-ios.sh` | `swmcu-<version>-ios-arm64.ipa`, unsigned `.ipa`/`.zip`, simulator `.zip` |
| HarmonyOS NEXT | [`harmony/`](harmony/README.md) (full Qt HarmonyOS template, customized) | `scripts/package-harmony.sh` | `swmcu-<version>-harmony-<debug|release>-<signed|unsigned>.hap` |
| WebAssembly | [`web/`](web/README.md) (`shell.html`, `serve.py`) | `scripts/package-web.sh` | `dist/swmcu-web/`, `swmcu-<version>-web.zip` |

Shared helpers live in [`common/common.sh`](common/common.sh); the dependency-free
validator is [`validate.py`](validate.py).

## CMake integration (already present in `CMakeLists.txt`)

| Target property / variable | Value | Purpose |
| --- | --- | --- |
| `MACOSX_BUNDLE_INFO_PLIST` (macOS) | `packaging/macos/Info.plist.in` | macOS bundle metadata, document types, category, icon |
| `MACOSX_BUNDLE_INFO_PLIST` + `QT_IOS_LAUNCH_SCREEN` + `XCODE_ATTRIBUTE_ASSETCATALOG_COMPILER_APPICON_NAME` (iOS) | `packaging/ios/...` | iOS Info.plist, launch screen and app icon catalog |
| `QT_ANDROID_PACKAGE_SOURCE_DIR` | `packaging/android` | Custom Android manifest, resources and adaptive icon overlaid on Qt's template |
| `QT_HARMONYOS_PACKAGE_SOURCE_DIR` | `packaging/harmony` | Complete HarmonyOS project template (Qt 6.12+) |

The app identity is `org.swmcu.swmcu` on all platforms (Android package, Apple
bundle ID, HarmonyOS bundle name, Linux desktop/AppImage/Flatpak app ID), the
display name is `swmcu`, and the version comes from `project(swmcu VERSION ...)`
in `CMakeLists.txt` unless overridden with `SWMCU_VERSION` or `--version`.
Packaging scripts that configure CMake pass `-DSWMCU_ENABLE_3D=ON` by default
(override with `SWMCU_ENABLE_3D=OFF`) and disable tests for packaged builds
(`SWMCU_BUILD_TESTS=OFF`), while CI builds and tests with both enabled.

## Environment variables at a glance

All scripts accept `--build-dir`, `--dist-dir`, `--version`, `--help` (Windows:
`-BuildDir`, `-DistDir`, `-Version`); see each script's `--help` for the full
list. No script uses `$HOME`, a hard-coded user path or a host name.

| Variable | Used by | Meaning |
| --- | --- | --- |
| `QT_ROOT_DIR` | all | Fallback Qt prefix, set by `jurplel/install-qt-action` in CI |
| `QT_MACOS_PATH`, `QT_WINDOWS_PATH`, `QT_LINUX_PATH` | desktop scripts | Explicit Qt prefix for the desktop kit |
| `QT_ANDROID_PATH` | Android | Qt for Android kit (e.g. `.../android_arm64_v8a`) |
| `QT_IOS_PATH`, `QT_HOST_PATH` | iOS | Qt for iOS kit and host Qt (auto-detected sibling `macos` kit) |
| `QT_WASM_PATH`, `EMSDK` | Web | Qt for WebAssembly kit and Emscripten SDK root |
| `QT_HARMONY_PATH`, `OHOS_SDK_ROOT` / `DEVECO_SDK_HOME`, `QT_HARMONYOS_HVIGOR` | HarmonyOS | Qt for HarmonyOS kit, SDK root and `hvigorw` |
| `SWMCU_VERSION`, `SWMCU_APP_ID`, `SWMCU_ENABLE_3D` | all | Version override (default from CMake), app ID (`org.swmcu.swmcu`), 3D switch |
| `SWMCU_BUILD_DIR`, `SWMCU_DIST_DIR`, `SWMCU_ARCH` | all | Build/output directories and artifact architecture override |
| `SWMCU_APP_ID` | all | Expected reverse-DNS app ID (default `org.swmcu.swmcu`) |
| `SWMCU_PACKAGE_CONTACT`, `SWMCU_HOMEPAGE_URL` | Linux | DEB/RPM maintainer and homepage (defaults: `swmcu maintainers <maintainers@swmcu.invalid>`, `https://swmcu.org`) |
| `LINUXDEPLOY`, `LINUXDEPLOY_QT_PLUGIN` | Linux | `linuxdeploy` and Qt plugin paths for AppImage |
| `CODESIGN_IDENTITY`, `SWMCU_NOTARY_PROFILE` | macOS | Developer ID identity and notarytool keychain profile |
| `TEAM_ID`, `CODESIGN_IDENTITY`, `SWMCU_IOS_*` | iOS | Apple team, signing style/profile, export method |
| `QT_HARMONYOS_SIGNING_*` | HarmonyOS | Signing material consumed by `harmonydeployqt` |
| `QT_ANDROID_KEYSTORE_*` | Android | Release signing material consumed by `androiddeployqt` |

## Typical local runs

```bash
# macOS .dmg (or --format zip)
QT_MACOS_PATH=/path/to/Qt/6.8.3/macos scripts/package-macos.sh

# Windows zip + optional NSIS installer (PowerShell)
$env:QT_WINDOWS_PATH = "C:\Qt\6.8.3\msvc2022_64"; .\scripts\package-windows.ps1

# Linux tar.gz + AppImage + deb + rpm
QT_LINUX_PATH=/path/to/Qt/6.8.3/gcc_64 scripts/package-linux.sh

# Android debug APK (release: --release with QT_ANDROID_KEYSTORE_*)
QT_ANDROID_PATH=/path/to/Qt/6.8.3/android_arm64_v8a \
  ANDROID_SDK_ROOT=/path/to/android-sdk scripts/package-android.sh

# iOS simulator zip (add --ninja for a CMake/Ninja build without an Xcode project)
QT_IOS_PATH=/path/to/Qt/6.8.3/ios scripts/package-ios.sh --simulator
QT_IOS_PATH=/path/to/Qt/6.8.3/ios scripts/package-ios.sh --simulator --ninja
QT_IOS_PATH=/path/to/Qt/6.8.3/ios scripts/package-ios.sh --ninja --unsigned
TEAM_ID=ABCDE12345 scripts/package-ios.sh

# WebAssembly bundle + local server
QT_WASM_PATH=/path/to/Qt/6.8.3/wasm_singlethread EMSDK=/path/to/emsdk \
  scripts/package-web.sh --serve

# HarmonyOS HAP (Qt 6.12+ for HarmonyOS, technology preview)
QT_HARMONY_PATH=/path/to/Qt/6.12.1/harmonyos OHOS_SDK_ROOT=/path/to/sdk/default \
  QT_HARMONYOS_HVIGOR=/path/to/hvigorw scripts/package-harmony.sh
```

## Validation

```bash
python3 packaging/validate.py
```

The validator checks shell syntax with `bash -n`, PowerShell syntax when `pwsh`
is installed, YAML for workflows and the Flatpak manifest, XML/plist structure
(and `plutil -lint` on macOS), JSON/JSON5 syntax, the Android/iOS/HarmonyOS/web/
Linux layouts, the inline JavaScript in `packaging/web/shell.html` (when Node is
installed), workflow presence, and repository hygiene (no host-specific paths or
user names). See `docs/PACKAGING.md` for the full validation
matrix and which artifacts were actually built in which environment.

## Status summary

| Area | Locally validated in the development environment | Requires target SDK / CI |
| --- | --- | --- |
| Metadata, templates, scripts, workflows | Syntax/format checks, `actionlint`, icon/storyboard/plist/actool checks, CPack TGZ layout check, PowerShell parser | — |
| macOS DMG/zip | Zip path exercised on a copy of a locally built `swmcu.app` with Qt 6.12.1 (icon copy, `macdeployqt`, `codesign --verify`, zip); DMG blocked by sandboxed disk-image restrictions | DMG creation on a normal macOS session/runner; Developer ID signing and notarization need an Apple identity |
| Windows zip/NSIS | NSIS and PowerShell sources reviewed; PowerShell parsed | MSVC/MinGW build, `windeployqt`, `makensis` |
| Linux tar.gz/AppImage/deb/rpm/Flatpak | CPack config validated with a TGZ build | Linux build, `linuxdeploy`, `dpkg-dev`, `rpmbuild`, `flatpak-builder` |
| Android APK/AAB | Manifest/resources compiled and linked with Android SDK `aapt2` | Qt for Android kit + Android SDK/NDK/JDK |
| Android debug APK | Built locally with Qt 6.8.3 + Quick3D; `aapt2` badging and `apksigner` verification passed | Release signing/AAB and emulator run need keystore/AVD |
| iOS device/simulator artifacts | Arm64 device app (3D), unsigned `.ipa`/`.zip`, and x86_64 simulator `.zip` built locally with Qt 6.8.3 + Quick3D via `--ninja`; icon catalog, plist metadata and ad-hoc simulator signing verified | Signed IPA/device install need Apple credentials; simulator launch needs the universal Rosetta runtime on Apple Silicon |
| macOS deployment zip | Built locally with Qt 6.8.3 + Quick3D; `macdeployqt` deployment, ad-hoc signature, strict verification and launch from the unzipped bundle verified | DMG creation and Developer ID notarization need a normal macOS session/certificates |
| HarmonyOS HAP | Template JSON5/layout validated; local `harmonydeployqt`/`hvigorw` tools inspected | Qt for HarmonyOS 6.12+ kit, OpenHarmony SDK, hvigor, device/emulator |
| WebAssembly bundle | `serve.py` compiled; shell and script checked | Qt for WebAssembly kit + Emscripten 3.1.56, browser run |

See [`docs/PACKAGING.md`](../docs/PACKAGING.md),
[`docs/BUILDING.md`](../docs/BUILDING.md) and
[`docs/PLATFORMS.md`](../docs/PLATFORMS.md) for the detailed guides.
