# Packaging swmcu

This guide describes how to build release artifacts for every supported target,
which environment variables and signing inputs each target needs, what the CI
workflows do, and which parts of the pipeline have been validated locally versus
which require a target SDK or CI runner.

- Build prerequisites and source builds: [BUILDING.md](BUILDING.md)
- Platform support and limitations: [PLATFORMS.md](PLATFORMS.md)
- Packaging metadata index: [packaging/README.md](../packaging/README.md)

## Identity and versioning

| Item | Value |
| --- | --- |
| Display name | `swmcu` |
| Version | `project(swmcu VERSION ...)` in `CMakeLists.txt` (currently `1.0.0`); override with `SWMCU_VERSION` or `--version`/`-Version` |
| App ID / bundle ID / package | `org.swmcu.swmcu` (Android, Apple, HarmonyOS, Linux desktop/AppImage/Flatpak) |
| Android version code | `1000000` |
| Main executable / target | `swmcu` |
| QML module URI | `Swmcu` |

The packaging scripts resolve the version in this order: explicit `--version` or
`SWMCU_VERSION`, then the `project(... VERSION ...)` declaration in
`CMakeLists.txt`, then `1.0.0`. Artifacts are written to `dist/` by default
(`SWMCU_DIST_DIR` overrides) and use the pattern
`swmcu-<version>-<platform>-<arch>.<ext>`. Build outputs are ignored by
`.gitignore`; never commit `dist/`, `build*/`, keystores, certificates or
profiles.

## Artifact overview

| Target | Script | Artifacts | Tooling required | Status |
| --- | --- | --- | --- | --- |
| macOS | `scripts/package-macos.sh` | `swmcu-<v>-macos-<arch>.dmg`, optional `.zip` | Qt for macOS kit, `macdeployqt`, `hdiutil`, `codesign` | Metadata validated; full run needs a built app + macOS Qt kit |
| Windows | `scripts/package-windows.ps1` | `swmcu-<v>-windows-<arch>.zip`, optional `-setup.exe` | Qt for Windows kit, `windeployqt`, optional NSIS `makensis` | Scripts validated for syntax; build needs Windows Qt kit |
| Linux | `scripts/package-linux.sh` | `.tar.gz`, `.AppImage`, `.deb`, `.rpm` | Qt for Linux kit, `linuxdeploy` + Qt plugin, `cpack` + `dpkg-dev`/`rpmbuild` | CPack layout validated; full run needs a Linux Qt kit + tools |
| BSD / illumos | build from source; see [packaging/bsd/README.md](../packaging/bsd/README.md) | Distribution packages | System Qt 6.8+ | Not built |
| Android | `scripts/package-android.sh` | debug APK; optional signed release APK/AAB | Qt for Android kit, Android SDK/NDK, JDK 17, Gradle | Debug APK built and signature-verified locally with Qt 6.8.3 + Quick3D; release signing/AAB left to CI |
| iOS / iPadOS | `scripts/package-ios.sh` | signed `.ipa`, unsigned device `.ipa`/`.zip`, simulator `.zip` | Qt for iOS kit + host Qt, Xcode, signing for device installs | Device app built for arm64 with Qt 6.8.3 + Quick3D; unsigned `.ipa`/`.zip` produced; signed IPA and simulator launch need Apple signing / universal runtime |
| HarmonyOS NEXT | `scripts/package-harmony.sh` | `swmcu-<v>-harmony-<debug\|release>-<signed\|unsigned>.hap` | Qt for HarmonyOS 6.12+ kit, OpenHarmony SDK, `hvigorw` | Template/tool layout validated; best-effort/untested |
| Web | `scripts/package-web.sh` | `dist/swmcu-web/` + `swmcu-<v>-web.zip` | Qt for WebAssembly kit, Emscripten 3.1.56 | `serve.py`/shell validated; bundle needs a Qt wasm kit |

Every script supports `--help`. Common options are `--build-dir`, `--dist-dir`,
`--version`, `--skip-build` (where the build can be reused), `--reconfigure`;
Windows uses `-BuildDir`, `-DistDir`, `-Version`, `-SkipBuild`, `-Reconfigure`.
Scripts accept the Qt prefix from a target-specific variable
(`QT_MACOS_PATH`, `QT_WINDOWS_PATH`, `QT_LINUX_PATH`, `QT_ANDROID_PATH`,
`QT_IOS_PATH`, `QT_WASM_PATH`, `QT_HARMONY_PATH`) or from `QT_ROOT_DIR` (set by
`jurplel/install-qt-action` in CI). No script relies on a hard-coded home
directory or host name.

---

## Desktop

### macOS

**Metadata** (`packaging/macos/`): `Info.plist.in` is wired through the target
property `MACOSX_BUNDLE_INFO_PLIST` in `CMakeLists.txt`; `resources/icons/swmcu.icns`
is added to `Contents/Resources` and referenced as `CFBundleIconFile`. The plist
sets the bundle ID, display name, version (`${PROJECT_VERSION}`), executable
(`${MACOSX_BUNDLE_EXECUTABLE_NAME}`), `LSMinimumSystemVersion` 12.0,
`NSHighResolutionCapable`, `LSApplicationCategoryType`
(`public.app-category.developer-tools`), and optional "Open With" document types
for `.swmcu` and `.hex` (`UTExportedTypeDeclarations` / `UTImportedTypeDeclarations`,
`LSHandlerRank: Alternate`). `.bin` is intentionally not registered at OS level
on macOS because a generic binary handler is too broad; firmware import from
inside the app still accepts it.

**Build and package:**

```bash
QT_MACOS_PATH=/path/to/Qt/6.8.3/macos scripts/package-macos.sh
scripts/package-macos.sh --format zip          # CI-friendly zip instead of DMG
scripts/package-macos.sh --format both         # DMG + zip
scripts/package-macos.sh --skip-build --app build/desktop/swmcu.app
```

The script configures a Release build with `SWMCU_ENABLE_3D=ON` and tests off
(unless an existing build directory is reused with `--skip-build`), locates
`swmcu.app`, copies `swmcu.icns` if the CMake build did not, checks/fills the
Info.plist, runs `macdeployqt` (with `-qmldir qml` and `-always-overwrite`),
verifies the signature, and creates a DMG with an `/Applications` symlink and
`LICENSE` (or a zip with `ditto`). `hdiutil` absence automatically falls back to
zip.

**Signing and notarization:**

- Default: `macdeployqt` ad-hoc signs the bundle; suitable for local testing
  only. Other Macs will show Gatekeeper warnings.
- Developer ID:

  ```bash
  export CODESIGN_IDENTITY="Developer ID Application: Your Name (TEAMID)"
  export SWMCU_NOTARY_PROFILE="swmcu-notary"   # keychain profile created with xcrun notarytool store-credentials
  export SWMCU_HARDENED_RUNTIME=1
  export SWMCU_CODESIGN_TIMESTAMP=1
  scripts/package-macos.sh
  ```

  With `SWMCU_NOTARY_PROFILE` set, the script submits the DMG with
  `xcrun notarytool submit --wait` and staples it with `xcrun stapler staple`
  and `stapler validate`. Credentials live in the macOS keychain, never in the
  repository.
- Optional `SWMCU_ENTITLEMENTS` applies an extra `codesign --options runtime
  --entitlements ...` pass after `macdeployqt`; the default
  `packaging/macos/swmcu.entitlements` is an empty dictionary because the Qt
  Quick stack does not need Hardened Runtime exemptions.
- App Store distribution needs `SWMCU_APPSTORE_COMPLIANT=1` (skips private-API
  plugins) plus App Store signing/provisioning; submission itself is not
  automated.
- CI: `release.yml` builds `--format both` and uploads the DMG/zip unsigned
  (ad-hoc). Signed/notarized releases should run on a machine or runner with
  the Developer ID identity and notarytool profile.

### Windows

**Metadata** (`packaging/windows/swmcu.nsi`): a per-user NSIS installer
(`%LOCALAPPDATA%\Programs\swmcu`, Start Menu and desktop shortcuts, uninstaller
and `HKCU` uninstall registry entry, `/S` silent mode). No file associations are
registered.

**Build and package** (from a Developer PowerShell/Command Prompt with CMake and
the MSVC or MinGW environment active):

```powershell
$env:QT_WINDOWS_PATH = "C:\Qt\6.8.3\msvc2022_64"
.\scripts\package-windows.ps1
.\scripts\package-windows.ps1 -NoInstaller      # zip only
.\scripts\package-windows.ps1 -SkipBuild -BuildDir build -BuildConfig Release
```

The script configures/builds with CMake (Ninja or Visual Studio generator; it
also reuses an existing build tree with `-SkipBuild`), copies `swmcu.exe` into a
staging directory, runs:

```text
windeployqt --release --qmldir <repo>\qml --dir <stage> --compiler-runtime <stage>\swmcu.exe
```

(`--debug` for Debug builds; `--compiler-runtime` only for MSVC kits), copies
`LICENSE`, and creates `dist/swmcu-<v>-windows-<arch>.zip`. When `makensis` is
available (`PATH`, `SWMCU_MAKENSIS`, or the standard NSIS install directory), it
builds `dist/swmcu-<v>-windows-<arch>-setup.exe` using `swmcu.nsi` and the
`resources/icons/swmcu.ico` icon; otherwise the installer step is skipped with a
warning (`-RequireInstaller` turns that into an error).

**Signing:** the script does not sign binaries or the installer. Use
`signtool sign /fd SHA256 /tr <timestamp-url> /td SHA256 ...` on `swmcu.exe`,
DLLs and the final `.exe`, or configure signing in the release pipeline with
certificate secrets. Unsigned builds trigger SmartScreen warnings.

**CMake/CPack notes:** `CMakeLists.txt` already defines shared CPack metadata
and `include(CPack)`. `packaging/windows/README.md` documents the equivalent
`CPACK_GENERATOR "ZIP;NSIS"` configuration and how to pair it with
`windeployqt`/`qt_generate_deploy_app_script()` if you later move deployment
into `cmake --install`. The standalone PowerShell script is the supported path
today.

### Linux

**Metadata** (`packaging/linux/`):

- `swmcu.desktop` — installed as `org.swmcu.swmcu.desktop` (reverse-DNS desktop
  ID matching the app ID); `Exec=swmcu %F`, `Icon=org.swmcu.swmcu`,
  `Categories=Development;Electronics;Science;`.
- `org.swmcu.swmcu.metainfo.xml` — AppStream metadata (id, homepage, MIT
  project license, launchable desktop ID, binary `swmcu`).
- `CPackConfig.cmake` — standalone CPack configuration for DEB and RPM, reading
  `SWMCU_STAGE_DIR`, `SWMCU_REPO_ROOT`, `SWMCU_VERSION`, `SWMCU_ARCH`,
  `SWMCU_PACKAGE_CONTACT` and `SWMCU_HOMEPAGE_URL` from the environment (CPack's
  `-D` is evaluated after the config file, so environment variables are used).
- `flatpak/org.swmcu.swmcu.yml` — optional, untested Flatpak manifest for local
  builds with `org.kde.Platform//6.8`.
- `package-description.txt` — long description for DEB/RPM metadata.

**Build and package:**

```bash
QT_LINUX_PATH=/path/to/Qt/6.8.3/gcc_64 scripts/package-linux.sh
scripts/package-linux.sh --formats tar.gz              # only tar.gz
scripts/package-linux.sh --formats tar.gz,deb          # fail if dpkg tools are missing
scripts/package-linux.sh --formats appimage             # requires linuxdeploy + plugin
scripts/package-linux.sh --skip-build --build-dir build
```

Steps performed:

1. Configure/build (Release, `SWMCU_ENABLE_3D=ON`, tests off; skipped with
   `--skip-build`) and `cmake --install --prefix <stage>/usr`.
2. Normalize desktop integration: replace the CMake-installed
   `swmcu.desktop`/`swmcu.png` with `org.swmcu.swmcu.desktop`,
   `org.swmcu.swmcu.metainfo.xml`, `org.swmcu.swmcu.png` for every available
   size in `resources/icons/swmcu-{16,32,48,64,128,256,512}.png` (plus the SVG
   scalable icon when present), and `share/doc/swmcu/LICENSE`.
3. **tar.gz**: staged `/usr` tree under `swmcu-<v>-linux-<arch>/` with a
   `README.txt`; requires a compatible Qt 6.8+ runtime on the target system.
4. **AppImage**: `linuxdeploy --plugin qt` on an AppDir copy of the stage.
   `LINUXDEPLOY` and `LINUXDEPLOY_QT_PLUGIN` select the tools; the script sets
   `QMAKE`, `QML_SOURCES_PATHS=<repo>/qml` and `APPIMAGE_EXTRACT_AND_RUN=1`
   (no FUSE needed in containers/CI). The Qt plugin deploys Qt libraries,
   plugins, QML imports and Quick 3D modules via `qmlimportscanner`.
5. **DEB/RPM**: `cpack --config packaging/linux/CPackConfig.cmake -G DEB|RPM`
   over the staged `/usr` tree, then copies the package to
   `dist/swmcu-<v>-linux-<arch>.deb|.rpm`. DEB uses
   `CPACK_DEBIAN_PACKAGE_SHLIBDEPS` (`dpkg-shlibdeps`); RPM uses automatic
   dependency generation (`rpmbuild`).

**Deb vs. AppImage/Flatpak:** the `.deb`/`.rpm` packages install into `/usr`
and rely on the distribution's Qt 6.8+ runtime. `CPACK_DEBIAN_PACKAGE_SHLIBDEPS`
and RPM's automatic dependency generation record the Qt libraries the binary
links against, so the package is installable on distributions that actually
provide Qt 6.8+ (for example Ubuntu 25.04+, Debian trixie, Fedora 42+, or a
distribution where you installed Qt 6.8+ system-wide). Older distributions
(Ubuntu 22.04 ships Qt 6.2; Ubuntu 24.04 ships Qt 6.4) cannot satisfy those
dependencies, and the `.deb`/`.rpm` produced by CI on Ubuntu 24.04 against the
Qt online-installer kit inherit the same caveat. Build the DEB/RPM on your
target distribution against its Qt packages, or use the AppImage/Flatpak for
portable Linux bundles.

**Flatpak:** optional and untested; build with `flatpak-builder` using the
commands in the manifest header. The manifest uses the local repository as a
`type: dir` source and installs desktop, AppStream and icon metadata in
`post-install`. If Quick 3D is missing from the runtime, set
`-DSWMCU_ENABLE_3D=OFF`. A Flathub submission needs a git/archive source and a
verified app ID.

**CI:** `release.yml` installs `linuxdeploy` and
`linuxdeploy-plugin-qt` from their continuous release AppImages, plus
`dpkg-dev`, `rpm`, `patchelf`, `file` and `binutils`, then runs the script with
`--formats tar.gz,appimage,deb,rpm`. `ci.yml` only produces the tar.gz smoke
artifact.

### BSD, illumos and Solaris

No binary artifacts are produced in this repository. Build from source against
the system Qt 6.8+ with the recipe in
[packaging/bsd/README.md](../packaging/bsd/README.md); a FreeBSD port skeleton
lives in `packaging/bsd/freebsd/Makefile`. Quick 3D and ShaderTools may not be
packaged on every BSD release; configure `-DSWMCU_ENABLE_3D=OFF` in that case.
CI has a non-blocking FreeBSD smoke job (`vmactions/freebsd-vm`).

---

## Mobile

### Android

**Requirements**

- Qt 6.8+ for Android kit (e.g. `<Qt>/6.8.3/android_arm64_v8a`; additional ABI
  kits `android_armv7`, `android_x86_64`, `android_x86` for multi-ABI builds).
- Android SDK: Qt 6.8 supports Android 9 (API 28) through Android 15/16,
  depending on the patch release; CI uses `platforms;android-35` and
  `build-tools;35.0.0`.
- Android NDK: r26b or r27c (`26.1.10909125` / `27.2.12479018`); CI uses
  `27.2.12479018`. Use the same NDK major version as the Qt kit to avoid
  missing-symbol errors.
- JDK 17 (`JAVA_HOME`).
- Gradle 8.x / Android Gradle Plugin 8.x are supplied/configured by Qt's
  Android package template (Qt 6.8.0 ships AGP 8.6.0); do not override them
  unless the Qt kit requires it. The first build downloads Gradle and AndroidX
  artifacts from the network.

**Package source** (`packaging/android/`, wired with
`QT_ANDROID_PACKAGE_SOURCE_DIR`): `AndroidManifest.xml` is based on Qt 6.8's
template and keeps the `package="org.qtproject.example"` literal that
`androiddeployqt` rewrites to `QT_ANDROID_PACKAGE_NAME`, the `-- %%INSERT_*%% --`
placeholders (`APP_LIB_NAME`, version code/name), `<!-- %%INSERT_PERMISSIONS -->`
and `<!-- %%INSERT_FEATURES -->`, Qt's `QtApplication`/`QtActivity`, the
`androidx.core.content.FileProvider` with `qtprovider_paths`. Qt 6.8's template
defines no `NormalTheme`, so the manifest intentionally sets no `android:theme`
(an earlier `@style/NormalTheme` reference caused resource linking to fail with
modern Android SDKs and was removed). Below Qt's template, `build.gradle`,
`libs.xml` and Qt's Java sources remain as shipped by the kit; `gradle.properties`,
`local.properties` and `gradlew` are generated in `build-android/android-build/`.

`res/` adds:

- `values/strings.xml` — `app_name` filled by `androiddeployqt` with the target
  name (`swmcu`) because the manifest label is `@string/app_name`.
- `values/colors.xml` — dark launcher background and start-window background
  (`#0F172A`).
- `mipmap-anydpi-v26/ic_launcher.xml` — adaptive icon (background colour + chip
  vector foreground + monochrome layer for Android 13+ themed icons). Qt 6.8
  supports API 28+, so `anydpi-v26` always applies and no legacy bitmap mipmaps
  are required. `resources/icons/swmcu-android-*.png` are available if you
  prefer bitmap artwork; see `packaging/android/README.md`.
- `drawable/ic_launcher_foreground.xml`, `drawable/ic_launcher_monochrome.xml`,
  `xml/qtprovider_paths.xml`.

**Permissions and firmware import:** no `uses-permission` entries are declared.
Qt's Android file dialog uses the Storage Access Framework (`ACTION_OPEN_DOCUMENT`
/ `ACTION_OPEN_DOCUMENT_TREE`), so users grant access to individual firmware
files without broad storage permissions. Selected files are returned as
`content://` URIs; Qt 6.8's Android content file engine lets `QFile`/`QFileInfo`
open them directly. Copy imported firmware into app storage if it must be
reopened later or accessed with POSIX APIs.

**Build and package:**

```bash
export QT_ANDROID_PATH=/path/to/Qt/6.8.3/android_arm64_v8a
export ANDROID_SDK_ROOT=/path/to/android-sdk
export ANDROID_NDK_ROOT=/path/to/android-sdk/ndk/27.2.12479018
export JAVA_HOME=/path/to/jdk-17

scripts/package-android.sh                    # debug APK (debug keystore)
scripts/package-android.sh --all-abis         # QT_ANDROID_BUILD_ALL_ABIS=ON (sibling kits)
scripts/package-android.sh --abis "arm64-v8a;x86_64"
scripts/package-android.sh --aab              # release AAB (implies --release)
```

- Debug builds (`--debug`, default, `CMAKE_BUILD_TYPE=Debug`) produce
  `swmcu-<v>-android-<abi>-debug.apk`, signed with the automatically generated
  debug keystore.
- Release APKs (`--release`) require the keystore environment variables and pass
  `QT_ANDROID_SIGN_APK=ON` to CMake; release AABs (`--aab`) pass
  `QT_ANDROID_SIGN_AAB=ON`:
  `QT_ANDROID_KEYSTORE_PATH`, `QT_ANDROID_KEYSTORE_ALIAS`,
  `QT_ANDROID_KEYSTORE_STORE_PASS`, `QT_ANDROID_KEYSTORE_KEY_PASS`.
  `--aab` always builds Release; without complete keystore variables the script
  fails unless `SWMCU_ANDROID_ALLOW_UNSIGNED=1` is set.
- The script finds the newest `.apk`/`.aab` under the build tree (preferring
  `/debug/` or `/release/` and `-signed` names for release), copies it to
  `dist/`, and — when Android build-tools are present — prints `aapt2 dump
  badging` output, verifies the signature with `apksigner`, and warns if the
  package name or `versionName` does not match the expected values
  (`org.swmcu.swmcu`, project version).
- `QT_ANDROID_PACKAGE_NAME`, `QT_ANDROID_VERSION_NAME` and
  `QT_ANDROID_VERSION_CODE` are set on the target in `CMakeLists.txt`, so the
  APK metadata matches the rest of the packaging tree.
- `--host-qt PATH`/`QT_HOST_PATH` can be passed for kits that need a host Qt.

**CI:** `android.yml` (also called by `release.yml` with `build_type: Release`)
sets up JDK 17, installs `platforms;android-35`, `build-tools;35.0.0` and
`ndk;27.2.12479018` via `android-actions/setup-android`, installs Qt 6.8.3 for
Android (`target: android`, `arch: android_arm64_v8a`, modules `qtquick3d
qtshadertools`), caches Gradle, and runs `scripts/package-android.sh`. Release
signing uses the optional secrets `ANDROID_KEYSTORE_BASE64`,
`ANDROID_KEYSTORE_PASSWORD`, `ANDROID_KEY_ALIAS`, `ANDROID_KEY_PASSWORD`; if a
release build is requested without them, the workflow warns and builds a debug
APK instead.

### iOS and iPadOS

**Requirements**

- macOS host with Xcode 15 or newer (Qt 6.8 supports iOS 16+; Apple Clang).
  Qt 6.8's iOS simulator libraries are `x86_64`; on Apple Silicon Macs the
  Simulator runs them through Rosetta. Xcode 26+ requires installing the
  universal iOS platform component:
  `xcodebuild -downloadPlatform iOS -architectureVariant universal`.
- Qt for iOS kit (e.g. `<Qt>/6.8.3/ios`) and a matching host Qt
  (`<Qt>/6.8.3/macos`; the script auto-detects the sibling `macos` kit or reads
  `QT_HOST_PATH`). Qt 6.8 cross-builds require `QT_HOST_PATH`.
- Apple Developer Program membership, a development or distribution
  certificate, an App ID for `org.swmcu.swmcu` and a provisioning profile for
  real-device installs and App Store uploads.

**Bundle metadata** (`packaging/ios/`, wired in `CMakeLists.txt`):

- `Info.plist.in` — wired via `MACOSX_BUNDLE_INFO_PLIST`. It sets the bundle ID
  (`org.swmcu.swmcu`), display name, executable, version (`${PROJECT_VERSION}`),
  `UILaunchStoryboardName=LaunchScreen`, iPhone orientations (portrait +
  landscape), iPad orientations (all four), `UIApplicationSupportsIndirectInputEvents`
  (trackpad/mouse on iPadOS), `UIFileSharingEnabled` +
  `LSSupportsOpeningDocumentsInPlace` (Files app access), document types for
  `.swmcu` (Owner), `.hex` and `.bin` (Alternate) with exported
  `org.swmcu.firmware` / `org.swmcu.firmware-bin` and imported
  `org.swmcu.intelhex` UTIs, and `ITSAppUsesNonExemptEncryption=false`.
- `LaunchScreen.storyboard` — dark launch screen with the `swmcu` wordmark;
  wired via `QT_IOS_LAUNCH_SCREEN` (absolute path; file name matches
  `UILaunchStoryboardName`).
- `Assets.xcassets/AppIcon.appiconset/` — single-size Xcode 14+ app icon set
  containing `AppIcon-1024.png` (1024x1024 opaque RGB, generated from
  `resources/icons/swmcu-1024.png`). The asset catalog is added to the target
  with `target_sources` + `MACOSX_PACKAGE_LOCATION Resources` and
  `XCODE_ATTRIBUTE_ASSETCATALOG_COMPILER_APPICON_NAME=AppIcon` (the approach
  documented in Qt's iOS platform notes); Xcode then generates all required
  icons and adds `CFBundleIcons`/`CFBundleIconName` to the processed Info.plist.
- `ExportOptions.plist.in` — template for `xcodebuild -exportArchive`; the
  script substitutes the export method, team ID, signing style and optional
  identity, and adds a `provisioningProfiles` entry for manual signing.

**Build and package:**

```bash
export QT_IOS_PATH=/path/to/Qt/6.8.3/ios
export QT_HOST_PATH=/path/to/Qt/6.8.3/macos   # optional; auto-detected sibling

scripts/package-ios.sh --simulator             # simulator .app zipped
scripts/package-ios.sh --simulator --ninja     # same, built with Ninja
scripts/package-ios.sh                         # unsigned device build (.zip + .ipa)
scripts/package-ios.sh --ninja --unsigned      # same, built with Ninja
TEAM_ID=ABCDE12345 scripts/package-ios.sh      # signed archive + IPA export
scripts/package-ios.sh --export-method app-store-connect
scripts/package-ios.sh --export-method ad-hoc
scripts/package-ios.sh --archive dist/swmcu-1.0.0-ios.xcarchive
```

- **Simulator**: configures with `-DQT_APPLE_SDK=iphonesimulator` and
  `-DCMAKE_OSX_SYSROOT=iphonesimulator`; the default architecture is the host
  architecture and `SWMCU_IOS_SIM_ARCH` can override it. With the default Xcode
  generator it builds with `xcodebuild build`; with `--ninja` (or
  `SWMCU_IOS_GENERATOR=Ninja`) it builds with CMake/Ninja, injects the platform
  metadata iOS expects, compiles the icon catalog with `actool` and ad-hoc
  signs the bundle. Output: `dist/swmcu-<v>-ios-simulator-<arch>.zip`. Run it
  by opening the `.app` in Xcode's Simulator or `xcrun simctl install booted
  <app>`. Qt 6.8's iOS simulator libraries are `x86_64`; on Apple Silicon run
  the Simulator under Rosetta with the universal iOS platform component (see
  Requirements).
- **Unsigned device**: when `TEAM_ID` is empty (or `--unsigned`), configures for
  `iphoneos` and builds with `CODE_SIGNING_ALLOWED=NO` (Xcode generator) or
  `--ninja`; produces `dist/swmcu-<v>-ios-arm64-unsigned.zip` and
  `dist/swmcu-<v>-ios-arm64-unsigned.ipa` (`Payload/swmcu.app`). The Ninja path
  also injects `MinimumOSVersion`, `UIDeviceFamily`,
  `CFBundleSupportedPlatforms`, `DTPlatformName` and `DTSDKName`, compiles the
  icon catalog and copies `LaunchScreen.storyboard`. It is not installable on a
  device until signed with a development/distribution identity and a matching
  provisioning profile (`codesign` + `xcodebuild -exportArchive`).
- **Signed device**: configures `iphoneos`, runs `xcodebuild archive` into a
  temporary `.xcarchive` (automatic signing with `-allowProvisioningUpdates` and
  `DEVELOPMENT_TEAM=$TEAM_ID`, or manual signing with
  `SWMCU_IOS_SIGNING_STYLE=Manual` and `SWMCU_IOS_PROVISIONING_PROFILE`), then
  `xcodebuild -exportArchive` with the generated options plist and copies the
  resulting `.ipa` to `dist/swmcu-<v>-ios-arm64.ipa`. `--keep-xcarchive` also
  copies the `.xcarchive` into `dist/` for symbolication/upload.
- Export methods: `development` (default), `ad-hoc`, `app-store-connect`
  (Xcode 15+; use `app-store` on older Xcode), `release-testing`. Uploading to
  App Store Connect is left to Xcode Organizer, Transporter or your
  `xcrun altool`/App Store Connect API workflow.
- `--ninja` (`SWMCU_IOS_GENERATOR=Ninja`) is supported for simulator and
  unsigned device builds. It avoids generating an Xcode project and is useful
  in headless/CI environments where Xcode's DerivedData directory is not
  writable. Signed archives still require the Xcode generator.
- If the Xcode build did not compile `Assets.xcassets`, the script falls back to
  `xcrun actool` with `packaging/ios/Assets.xcassets` (or a copy filled from
  `resources/icons/swmcu-1024.png`, or an upscaled `swmcu-512.png`), merges the
  partial Info.plist and re-signs simulator/unsigned builds ad-hoc. The CMake
  asset-catalog wiring is the recommended path for signed archives.

**Signing notes:** store certificates, provisioning profiles and passwords in
the macOS keychain or CI secret storage. Never commit `.p12`, `.mobileprovision`
or passwords. App Store icons must be opaque; the committed 1024 icon is RGB
without alpha.

**CI:** `release.yml` has an iOS job gated behind the `build_ios` dispatch input
(disabled for tag pushes). It installs host Qt and Qt for iOS, optionally imports
`APPLE_CERTIFICATE_P12` / `APPLE_CERTIFICATE_PASSWORD` /
`APPLE_PROVISIONING_PROFILE_BASE64` / `APPLE_KEYCHAIN_PASSWORD` into a temporary
keychain and provisioning profile directory, and runs the script with
`TEAM_ID=$APPLE_TEAM_ID` when set, otherwise unsigned. Automatic signed exports
in CI may need an App Store Connect API key or manual signing; treat signed iOS
CI as opt-in and verify it on your Apple account before relying on it.

### HarmonyOS NEXT

> **Status: technology preview / best effort / not built in this repository.**
> Qt for HarmonyOS is a Qt **6.12+** technology preview and does not exist in
> Qt 6.8 LTS. No Qt for HarmonyOS kit is installed in the primary development
> environment.

**Requirements**

- Qt for HarmonyOS kit (6.12+) with `bin/qt-cmake`, the `libqohos.so` platform
  plugin and the Qt modules used by swmcu; Qt documents HarmonyOS 6.1.0
  (API 23) and later, arm64-v8a.
- A matching host Qt (`QT_HOST_PATH`) that provides `harmonydeployqt`.
- OpenHarmony/HarmonyOS SDK command-line tools and `hvigor`:
  `OHOS_SDK_ROOT` (or `DEVECO_SDK_HOME`), and `hvigorw` from DevEco Studio or
  the command-line tools (`QT_HARMONYOS_HVIGOR`, `PATH`, or the standard
  locations the script checks relative to the SDK).
- Optional: DevEco Studio to open the generated project and run/debug on a
  device or emulator.
- Signing material for device installs, passed via `QT_HARMONYOS_SIGNING_*`
  (see below).

**Template** (`packaging/harmony/`, wired with
`QT_HARMONYOS_PACKAGE_SOURCE_DIR`): unlike Android, `harmonydeployqt` treats the
package source as a **complete** HarmonyOS project template (it copies it
wholesale and requires `entry/src/main/module.json5`). The directory therefore
contains the full Qt HarmonyOS shell — `AppScope/app.json5`, `build-profile.json5`,
`hvigorfile.ts`, `hvigor/hvigor-config.json5`, `oh-package.json5`, the `entry`
module (`ets` abilities, `cpp` NAPI placeholder, `qt` type declarations,
resources, manifests) — customized for swmcu:

- bundle `org.swmcu.swmcu`, label `swmcu`, version `1.0.0` / code `1000000`;
- `compatibleSdkVersion` `6.1.1(24)` (Qt's upstream template ships `26.0.0` for
  newer SDKs; adjust `packaging/harmony/build-profile.json5` or set
  `QT_HARMONYOS_COMPATIBLE_SDK_VERSION` if your SDK differs);
- `entry/src/main/ets/common/QtAppConstants.ets` uses `libswmcu.so` and log tag
  `swmcu` (harmonydeployqt rewrites the library name at deploy time);
- swmcu placeholder icons (`AppScope/resources/base/media/app_icon.png`,
  `background.png`/`foreground.png`/`startIcon.png`) and dark start-window
  colour; `CMakeLists.txt` also sets `QT_HARMONYOS_APP_ICON` to
  `resources/icons/swmcu-512.png`, which `harmonydeployqt` copies into both media
  directories and wires into the manifests;
- no permissions are requested; `deviceTypes`, `description`, orientation,
  SDK-version and permission sentinels remain for `harmonydeployqt`'s
  `QT_HARMONYOS_*` target properties.

The Qt-derived shell files are distributed under BSD-3-Clause; see
`packaging/harmony/NOTICE.md`.

**Build and package:**

```bash
export QT_HARMONY_PATH=/path/to/Qt/6.12.1/harmonyos_arm64
export QT_HOST_PATH=/path/to/Qt/6.12.1/macos      # or sibling host kit
export OHOS_SDK_ROOT=/path/to/deveco/sdk/default  # or DEVECO_SDK_HOME
export QT_HARMONYOS_HVIGOR=/path/to/hvigorw
scripts/package-harmony.sh                        # debug HAP
scripts/package-harmony.sh --release              # release HAP (pass signing env)
```

The script configures the kit (`-DOHOS_SDK_ROOT`, `-G Ninja`), builds the
`swmcu` target, and invokes `harmonydeployqt --input
<build>/swmcu-harmony-deployment-settings.json --output
<build>/harmonyos-build-swmcu --hvigor <hvigorw> [--release]`. (The CMake
`swmcu_make_hap` target created by Qt 6.12 is the normal in-IDE entry point; the
script calls `harmonydeployqt` directly so it can pass `--release` and choose the
output directory.) It copies the resulting signed or unsigned HAP to
`dist/swmcu-<v>-harmony-<debug|release>-<signed|unsigned>.hap`. The generated
DevEco project stays in `<build>/harmonyos-build-swmcu/` for debugging in DevEco
Studio or `hdc install`.

**Signing** (handled by `harmonydeployqt`, all-or-nothing; encrypted or plain
passwords, not both):

| Variable | Meaning |
| --- | --- |
| `QT_HARMONYOS_SIGNING_CERT_PATH` | `.cer` certificate |
| `QT_HARMONYOS_SIGNING_PROFILE` | `.p7b` provisioning profile |
| `QT_HARMONYOS_SIGNING_STORE_FILE` | `.p12` keystore |
| `QT_HARMONYOS_SIGNING_KEY_ALIAS` | key alias |
| `QT_HARMONYOS_SIGNING_KEY_PASSWORD` / `QT_HARMONYOS_SIGNING_STORE_PASSWORD` | hvigor-encrypted passwords (signs through hvigor) |
| `QT_HARMONYOS_SIGNING_PLAIN_KEY_PASSWORD` / `QT_HARMONYOS_SIGNING_PLAIN_STORE_PASSWORD` | plain passwords (signs with the SDK's `hap-sign-tool`; requires `QT_HARMONYOS_JAVA`/`JAVA_HOME`/`java`) |

With no signing variables the HAP is left unsigned
(`SWMCU_HARMONY_REQUIRE_SIGNING=1` makes that an error). `hap-sign-tool` is
located under the SDK root or via `QT_HARMONYOS_HAP_SIGN_TOOL`.

**CI:** `release.yml` has a HarmonyOS job gated behind the `build_harmony`
dispatch input. It runs only on a self-hosted runner with labels
`[self-hosted, harmonyos]` that has the Qt for HarmonyOS kit, SDK, hvigor and
signing material configured in its environment; it is skipped by default and on
tag pushes.

---

## Web (WebAssembly)

**Requirements**

- Qt 6.8+ for WebAssembly kit (single-threaded or multi-threaded component),
  including the `qtquick3d` and `qtshadertools` add-on modules when
  `SWMCU_ENABLE_3D=ON`. Qt 6.8 binary packages are built with Emscripten
  **3.1.56**; match the emsdk version to the Qt kit.
- Emscripten SDK (`emsdk`) on `PATH`, or `EMSDK` pointing at the emsdk root so
  the script can source `emsdk_env.sh`.
- CMake 3.21+, Ninja (recommended), Python 3 for the local server.
- Browsers: current Chrome, Edge, Firefox and Safari on desktop; mobile Safari
  and Android Chrome also work. WebGL is required; **WebGL 2** is additionally
  required when built with `SWMCU_ENABLE_3D=ON` (Qt Quick 3D does not support
  WebGL 1).

**Build and package:**

```bash
export QT_WASM_PATH=/path/to/Qt/6.8.3/wasm_singlethread
export EMSDK=/path/to/emsdk
scripts/package-web.sh
scripts/package-web.sh --serve                  # start the local server afterwards
```

The script sources the Emscripten environment if `em++` is not already on
`PATH`, configures a Release build (`-DSWMCU_ENABLE_3D=ON` by default, tests
off) with the Qt WebAssembly kit, and assembles `dist/swmcu-web/`:

| File | Description |
| --- | --- |
| `index.html` | Custom loading page rendered from `packaging/web/shell.html` (swmcu loader UI; placeholder export function and preload list detected from Qt's generated HTML) |
| `swmcu.html` | Qt-generated default loader page (kept as fallback) |
| `swmcu.js`, `swmcu.wasm`, `swmcu.data`, `.worker.js` | Emscripten runtime and statically linked Qt application |
| `qtloader.js` | Qt loader API (`qtLoad`, Qt 6.6+ style) |
| `serve.py` | Local static server with COOP/COEP headers |
| `favicon.png`, `LICENSE`, `README.txt` | Icon (from `resources/icons/swmcu-512.png`), license and deployment notes |

It also creates `dist/swmcu-<v>-web.zip` when `zip` or `python3` is available.
The custom shell needs `window.<target>_entry` (for target `swmcu`,
`swmcu_entry`) unless `QT_WASM_EXPORT_NAME` is overridden; the script detects
the actual entry function name and preload line from Qt's generated HTML.

**Serving, COOP/COEP and browser behavior:**

- WebAssembly cannot run from `file://`; serve the directory over HTTP(S).
- `serve.py` (or `python3 dist/swmcu-web/serve.py --port 8080 --bind 127.0.0.1`)
  sends `Cross-Origin-Opener-Policy: same-origin` and
  `Cross-Origin-Embedder-Policy: require-corp` and maps `.wasm` to
  `application/wasm`. The headers are required for `SharedArrayBuffer` in
  multi-threaded builds; single-threaded builds work without them (pass
  `--no-isolation` to disable them if you embed cross-origin resources).
- `http://localhost` is a secure context, so no TLS certificate is needed for
  local testing; production must use HTTPS.
- File import: Qt's file dialog on the web uses `<input type="file">`; selected
  files are read into the browser's in-memory filesystem. swmcu cannot open
  arbitrary local paths or write back to the user's disk; persistence across
  reloads requires IndexedDB (not enabled by default in this project).
- Fonts: the sandbox has no system fonts; swmcu's bundled fonts (Space Grotesk,
  JetBrains Mono, Material Symbols Rounded) are embedded in the Qt resources.
- Known Qt WebAssembly limitations: no nested event loops (asyncify/JSPI can
  lift this), no raw TCP/UDP sockets, limited networking (same-origin/CORS HTTP,
  WebSockets), no Qt Quick threaded render loop, and native styles are not
  available. See [PLATFORMS.md](PLATFORMS.md).
- Debug builds produce very large `.wasm` files; deploy Release builds and
  enable gzip/brotli compression for `.wasm`, `.js` and `.data`, and serve
  `.wasm` as `application/wasm`.

**CI:** `web.yml` (also called by `release.yml`) installs Emscripten 3.1.56 via
`mymindstorm/setup-emsdk`, installs Qt 6.8.3 for WebAssembly (`target: wasm`,
`arch: wasm_singlethread`, modules `qtquick3d qtshadertools`), runs
`scripts/package-web.sh`, and smoke-tests `serve.py` with `curl` (index page,
`.wasm` MIME type and both COOP/COEP headers).

---

## CI workflows

| Workflow | Triggers | Jobs |
| --- | --- | --- |
| `ci.yml` | Push to `main`/`master`, pull requests, `workflow_dispatch` | `desktop` matrix (Ubuntu 22.04, Ubuntu 24.04, macOS 14 arm64, Windows 2022 x64), `linux-arm64` (best effort, `ubuntu-24.04-arm`), `freebsd` (best effort, `vmactions/freebsd-vm`). Each desktop job builds with `SWMCU_ENABLE_3D=ON`, `SWMCU_BUILD_TESTS=ON`, runs `ctest`, builds a smoke package and uploads it. |
| `android.yml` | `workflow_call`, `workflow_dispatch`, path-filtered pull requests and `main` pushes | Builds a debug APK, or a signed release APK if keystore secrets are configured; uploads `android-<type>` artifact. |
| `web.yml` | `workflow_call`, `workflow_dispatch`, path-filtered pull requests and `main` pushes | Builds `dist/swmcu-web/`, smoke-tests the server, uploads `web-bundle`. |
| `release.yml` | Tags matching `v*`, `workflow_dispatch` | Desktop packages (Linux AppImage/DEB/RPM/tar.gz, macOS DMG+zip, Windows zip+NSIS), Android (release if secrets exist, else debug), WebAssembly, gated iOS (`build_ios`), gated HarmonyOS (`build_harmony`), and a `publish` job that attaches all artifacts to a GitHub Release on tag pushes. |

All workflows pin Qt via `env.QT_VERSION` (`6.8.3`) and modules via
`env.QT_MODULES` (`qtquick3d qtshadertools`). `ci.yml` and `release.yml` run
tests under `xvfb-run` on Linux and with `QT_QPA_PLATFORM=offscreen` on
macOS/Windows. `release.yml` publishes only when `needs.desktop`,
`needs.android` and `needs.web` succeed; the iOS and HarmonyOS jobs are
conditional and do not block publishing. The publish step attaches the release
archives (`.dmg`, `.zip`, `.tar.gz`, `.AppImage`, `.deb`, `.rpm`, `.apk`, `.aab`,
`.ipa`, `.hap`); the full web directory remains available as the `web-bundle`
workflow artifact.

### CI secrets

| Secret | Workflow | Required for |
| --- | --- | --- |
| `ANDROID_KEYSTORE_BASE64` | `android.yml`, `release.yml` | Signed release APK/AAB |
| `ANDROID_KEYSTORE_PASSWORD` | `android.yml`, `release.yml` | Signed release APK/AAB |
| `ANDROID_KEY_ALIAS` | `android.yml`, `release.yml` | Signed release APK/AAB |
| `ANDROID_KEY_PASSWORD` | `android.yml`, `release.yml` | Signed release APK/AAB |
| `APPLE_TEAM_ID` | `release.yml` (iOS job) | Signed iOS build |
| `APPLE_CERTIFICATE_P12` | `release.yml` (iOS job) | Signing certificate (base64 `.p12`) |
| `APPLE_CERTIFICATE_PASSWORD` | `release.yml` (iOS job) | Certificate password |
| `APPLE_KEYCHAIN_PASSWORD` | `release.yml` (iOS job) | Temporary keychain password (optional) |
| `APPLE_PROVISIONING_PROFILE_BASE64` | `release.yml` (iOS job) | Provisioning profile (base64 `.mobileprovision`) |

HarmonyOS signing is configured on the self-hosted runner's environment, not in
GitHub secrets. Desktop macOS/Windows signing/notarization and Linux package
signing are intentionally not automated in the workflows; run the scripts on a
signing-capable machine or add signing steps with your own credentials.

### CI runner notes

- `ubuntu-24.04-arm` is a GitHub-hosted arm64 runner available for public
  repositories; the job is marked `continue-on-error` so forks or private
  repositories without arm64 runners do not break CI. For a qemu/container
  approach, run the same configure/build/test steps inside an arm64 container
  (for example `docker/setup-qemu-action` + `docker/setup-buildx-action` +
  `docker buildx build --platform linux/arm64`), which is slower than native.
- The FreeBSD job installs `qt6-base qt6-declarative qt6-quick3d` and Mesa from
  packages inside the VM and is non-blocking; package names can change between
  FreeBSD releases.
- Android/Web/iOS jobs download large SDKs/Qt kits; expect 10–25 minute runs.
  Gradle and Qt installations are cached.

---

## Validation and verified status

The packaging scaffolding is validated with the dependency-free checker:

```bash
python3 packaging/validate.py
```

It checks shell syntax (`bash -n`), PowerShell syntax when `pwsh` is installed,
YAML for workflows and the Flatpak manifest, XML/plist structure (and
`plutil -lint` on macOS), JSON/JSON5 syntax, structural requirements for the
Android/iOS/HarmonyOS/web/Linux/Windows/macOS layouts, workflow presence, and
hygiene (no host-specific paths or user names).

### Validated locally in the development environment

Real artifacts built on the development host with Qt 6.8.3 kits (installed
outside the repository for validation) are listed first. Paths are relative to
the build output directory `dist/`, which is git-ignored.

| Artifact | How it was built and verified |
| --- | --- |
| **Android debug APK** (`swmcu-1.0.0-android-arm64-v8a-debug.apk`, 35 MB) | `scripts/package-android.sh --debug` with Qt 6.8.3 `android_arm64_v8a` + `qtquick3d`/`qtshadertools`, Android SDK platform 36, build-tools 36.0.0, NDK 27.0.12077973 and JDK 21. The APK contains `libswmcu_arm64-v8a.so`, Qt 6.8.3 Core/Gui/Qml/Quick/QuickControls2/Quick3D libraries and the embedded QML module; `aapt2 dump badging` reports `org.swmcu.swmcu`, versionName `1.0.0`, native-code `arm64-v8a`, launchable `org.qtproject.qt.android.bindings.QtActivity`; `apksigner verify` passes. The Android manifest's obsolete `@style/NormalTheme` reference was removed after resource linking failed on the Qt 6.8.3 template. Not launched here: no Android emulator/AVD system image is installed. |
| **iOS arm64 device app + unsigned IPA/ZIP** (`swmcu-1.0.0-ios-arm64-unsigned.ipa`, `.zip`, 22 MB each) | `scripts/package-ios.sh --ninja --unsigned` with Qt 6.8.3 iOS + Quick3D + Qt 6.8.3 macOS host. Built a statically linked arm64 iOS device app (`LC_BUILD_VERSION platform 2`, minimum iOS 16.0) with the full 3D workbench, compiled `Assets.xcassets` to `Assets.car` + icons, compiled `LaunchScreen.storyboard`, injected platform metadata, and produced both a `.zip` and a `Payload/swmcu.app` unsigned `.ipa` (`org.swmcu.swmcu`, version 1.0.0). Unsigned/unprovisioned: requires an Apple development/distribution identity and provisioning profile before device installation or App Store upload. No physical device was available for installation. |
| **iOS simulator x86_64 app** (`swmcu-1.0.0-ios-simulator-x86_64.zip`, 25 MB) | `scripts/package-ios.sh --simulator --ninja` with `SWMCU_IOS_SIM_ARCH=x86_64`, Qt 6.8.3 iOS + Quick3D, Ninja generator and ad-hoc signing. Qt 6.8 iOS simulator libraries are x86_64 only; on Apple Silicon, Xcode 26+ requires the universal iOS platform runtime (`xcodebuild -downloadPlatform iOS -architectureVariant universal`) to run x86_64 simulator apps under Rosetta. The default arm64-only simulator runtime in this environment rejected the x86_64 binary at install (`Failed to find matching arch`), so simulator launch was not verified. |
| **macOS deployment package** (`swmcu-1.0.0-macos-arm64.zip`, 61 MB, 2870 files) | Built the Qt 6.8.3 + Quick3D 3D app with the official monolithic macOS kit, linked with a local stub for the legacy `AGL` framework (absent from the macOS 26+ SDK, unused by swmcu), then ran `scripts/package-macos.sh --app … --format zip`: `macdeployqt` deployed Qt frameworks, plugins and QML modules; the script ad-hoc signed the outer bundle with sealed resources; `codesign --verify --deep --strict` passed; extracting the zip and launching the app produced a 3D workbench screenshot. DMG creation was skipped in this sandbox (disk-image creation is restricted here). |
### Packaging and metadata checks

| Check | Result |
| --- | --- |
| All shell scripts (`scripts/package-*.sh`, `packaging/common/common.sh`) | `bash -n` passes |
| `scripts/package-windows.ps1` | Parsed with PowerShell 7 parser (no errors) |
| Workflows + Flatpak manifest | Parsed with PyYAML; `actionlint` 1.7.7 reports no errors (`.github/actionlint.yaml` declares the `harmonyos` self-hosted runner label) |
| Plists, entitlements, storyboard, Android XML, AppStream, vector drawables | XML well-formed (`xmllint`/ElementTree), `plutil -lint` passes for Apple plists |
| `LaunchScreen.storyboard` | Compiles with `xcrun ibtool` (no errors/warnings/notices) |
| iOS asset catalog | `xcrun actool` compiles the single-size 1024 icon catalog to `Assets.car` + `AppIcon60x60@2x.png` + `AppIcon76x76@2x~ipad.png` + partial Info.plist; partial plist merge into `Info.plist` and ad-hoc `codesign --force --sign -` verified on probe and simulator bundles |
| iOS build script | `--ninja` path builds simulator and unsigned device bundles without an Xcode project: CMake with `-DQT_APPLE_SDK` and `-DCMAKE_OSX_SYSROOT`, `actool` icon compilation, platform metadata injection (`MinimumOSVersion`, `UIDeviceFamily`, `CFBundleSupportedPlatforms`, `DTPlatformName`, `DTSDKName`), simulator arch selection (`SWMCU_IOS_SIM_ARCH`), ad-hoc signing for simulator bundles and unsigned `.ipa` + `.zip` output. The Xcode-generator signed path remains for archives/exports. |
| macOS Info.plist template | Configured into a CMake probe bundle; `CFBundleIdentifier`, versions, executable and `LSApplicationCategoryType` were substituted correctly. A locally built `swmcu.app` from the project's CMake build also contained the expected template values (`org.swmcu.swmcu`, `1.0.0`, `LSMinimumSystemVersion` 12.0, `CFBundleIconFile` `swmcu.icns`). |
| macOS packaging script (zip path) | Run with `--app` on a copy of a locally built `swmcu.app` using a Homebrew Qt 6.12.1 installation: `swmcu.icns` was copied into `Contents/Resources`, `macdeployqt` deployed Qt frameworks/plugins/QML modules, `codesign --verify --deep --strict` passed, and `swmcu-1.0.0-macos-arm64.zip` (53 MB, 704 framework files, signed `swmcu.app`) was produced. A second run with the official Qt 6.8.3 macOS kit + Quick3D is described in the artifact table above. The script now explicitly signs the outer application bundle after `macdeployqt` (ad-hoc by default or with the configured identity/hardened runtime/entitlements), because a linker-signed executable left by some Qt installations otherwise fails strict verification. DMG creation could not be validated in the sandboxed environment because disk image creation (`hdiutil create`/`diskutil image create`) is blocked there; `hdiutil` works on normal macOS sessions and GitHub macOS runners. |
| Android package source | `aapt2 compile` + `aapt2 link` against `android.jar` (API 36) succeeded; `aapt2 dump badging` reported package `org.swmcu.swmcu`, versionName `1.0.0`, adaptive icon `res/mipmap-anydpi-v26/ic_launcher.xml`, launchable activity `org.qtproject.qt.android.bindings.QtActivity`, and label `swmcu` once the `app_name` placeholder was filled; the full Gradle build with Qt 6.8.3 succeeded after removing the stale `NormalTheme` theme reference |
| CPack configuration | Generated a TGZ with the expected `swmcu-1.0.0-linux-x86_64/usr/...` layout; `cpack` and `debian`/`rpm` builders are not available on the macOS development host, so DEB/RPM generation was not executed locally |
| HarmonyOS template | JSON5 parses after comment/trailing-comma normalization; required files (`entry/src/main/module.json5`, `AppScope/app.json5`, `build-profile.json5`, hvigor config, resources/icons) present; local `harmonydeployqt` (Qt 6.12.1) `--help` and DevEco `hvigorw --version` checked |
| Web shell/server | `serve.py` passes `python3 -m py_compile`; shell placeholders and `qtLoad` usage checked by `validate.py` |
| Repository hygiene | `validate.py` scans packaging, scripts, docs and `.github` for host-specific paths and user names |

### Not built / requires target SDK or CI

| Item | Why it was not built here |
| --- | --- |
| macOS DMG, Windows zip/NSIS, Linux AppImage/DEB/RPM/Flatpak | The macOS `.app` and zip path were built locally (see above). DMG creation could not be validated in the sandbox (`hdiutil`/`diskutil image create` restrictions); Windows and Linux packages require those hosts/toolchains and are exercised by the CI matrix |
| Android release APK/AAB, emulator/device run | The debug APK was built and signature-verified (see above). Release signing needs a keystore; AAB generation and running on an emulator/device were not performed here (no AVD system image was installed) and are covered by `android.yml`/`release.yml` |
| iOS signed `.ipa`, simulator launch, device install | The arm64 device app and unsigned `.ipa`/`.zip` were built; signing/export needs an Apple Developer team and provisioning profile, and device installation needs hardware. The x86_64 simulator bundle was built and ad-hoc signed; launching it requires the universal iOS platform runtime (Rosetta) on Apple Silicon, which is not installed by default in this environment |
| WebAssembly bundle | No Qt for WebAssembly kit or emsdk installed; CI's `web.yml`/`release.yml` builds it |
| HarmonyOS HAP | Qt for HarmonyOS (6.12+ tech preview) kit not installed; require Qt for HarmonyOS kit + OpenHarmony SDK + hvigor |
| Signed/notarized macOS or Authenticode-signed Windows builds | Require signing certificates and identities; scripts support them, CI leaves them opt-in |
| GitHub Actions runs | Workflows were linted (`actionlint`, PyYAML) but not executed on GitHub |

## Known gaps and follow-ups

- **iOS signed CI:** the gated job can import a certificate/profile and run
  automatic signing, but App Store Connect API keys, manual signing profiles and
  `xcodebuild -exportArchive` behavior on hosted runners should be verified with
  a real Apple Developer account. The `app-store-connect` export method requires
  Xcode 15+. For local headless builds, `scripts/package-ios.sh --ninja
  --unsigned` produces an arm64 device app and unsigned `.ipa`/`.zip` without
  an Xcode project; sign those with `codesign`/`xcodebuild -exportArchive` and a
  provisioning profile before installing.
- **iOS simulator on Apple Silicon:** Qt 6.8's simulator libraries are x86_64.
  Xcode 26+ requires the universal iOS platform component
  (`xcodebuild -downloadPlatform iOS -architectureVariant universal`) and
  running the Simulator under Rosetta; the arm64-only default runtime rejects
  x86_64 simulator apps. `SWMCU_IOS_SIM_ARCH` selects the build architecture.
- **HarmonyOS:** the vendored template is based on Qt's HarmonyOS template for
  Qt 6.12 and assumes a compatible SDK; `compatibleSdkVersion` is set to
  `6.1.1(24)` while Qt's upstream default is `26.0.0`. Adjust it to your
  installed DevEco/HarmonyOS SDK before the first HAP build.
- **macOS/Windows/Linux signing** is documented and supported by the scripts but
  not automated in `release.yml` (only Android and opt-in iOS signing exist in
  CI).
- **macOS Qt kits:** the zip-path validation used a Homebrew Qt 6.12.1 install,
  whose libraries are split across multiple Homebrew prefixes. `macdeployqt`
  reported unresolved-rpath errors for unrelated QML modules (Qt StateMachine,
  Qt PDF, Qt 3D) pulled in by QML import scanning, although it still completed
  and the resulting ad-hoc bundle verified. Use the official monolithic Qt
  online-installer macOS kit for release artifacts; the script passes `-qmldir
  qml` as usual. On newer macOS releases `hdiutil create` is deprecated and
  emits a warning; the script falls back to `diskutil image create from` if
  `hdiutil` fails.
  The official Qt 6.8.3 macOS binaries link the legacy `AGL` framework, which
  is absent from the macOS 26+ SDK; on those SDKs link against a stub `-F` path
  or use Qt 6.9+/6.10+ (CI's macOS 14 runner still ships the AGL stub). The
  locally built Qt 6.8.3 macOS app was linked with a stub and runs with the 3D
  workbench.
- **Linux DEB/RPM** depend on the distribution's Qt 6.8+ runtime; build them on
  the oldest supported distribution. The AppImage is the portable artifact.
- **Flatpak** is an optional, untested manifest; it may need runtime/Quick 3D
  adjustments for the chosen `org.kde.Platform` version.
- **WebAssembly multi-threading** is not enabled by default; the single-threaded
  build is used in CI for maximum browser compatibility. If you switch to the
  multi-threaded kit, keep the COOP/COEP headers from `serve.py` (or configure
  them on your production server) and test `SharedArrayBuffer` support.
