# iOS and iPadOS packaging

This directory contains the iOS/iPadOS bundle metadata, launch screen, icon
asset catalog and export options template used by `scripts/package-ios.sh`.

## Files

| File | Purpose |
| --- | --- |
| `Info.plist.in` | Custom Info.plist (orientations, document types for `.swmcu`/`.hex`/`.bin`, Files app access, launch screen name). Wired via `MACOSX_BUNDLE_INFO_PLIST`. |
| `LaunchScreen.storyboard` | Launch screen (dark background, `swmcu` wordmark). Wired via `QT_IOS_LAUNCH_SCREEN`. |
| `Assets.xcassets/Contents.json` | Asset catalog root. |
| `Assets.xcassets/AppIcon.appiconset/Contents.json` | Single-size AppIcon set (Xcode 14+). References `AppIcon-1024.png`. |
| `Assets.xcassets/AppIcon.appiconset/AppIcon-1024.png` | 1024x1024 opaque app icon (generated from `resources/icons/swmcu-1024.png`). |
| `ExportOptions.plist.in` | Template for `xcodebuild -exportArchive`; substituted by `scripts/package-ios.sh`. |
| `README.md` | This file. |

## Icon set

Xcode 14 and newer generate all required icon sizes from one 1024x1024 image,
so the asset catalog contains a single file:

```text
packaging/ios/Assets.xcassets/AppIcon.appiconset/AppIcon-1024.png   1024x1024, opaque RGB, no alpha
```

The committed `AppIcon-1024.png` is derived from `resources/icons/swmcu-1024.png`
(the source icon is already opaque RGB). If you update the project icon, refresh
this file with the new 1024x1024 opaque image. If the file is missing,
`scripts/package-ios.sh` can regenerate it at package time from
`resources/icons/swmcu-1024.png` (preferred) or by upscaling
`resources/icons/swmcu-512.png`; the upscaled variant is acceptable for
development builds but not ideal for App Store submission.

## CMake wiring

```cmake
if(IOS)
    set_target_properties(swmcu PROPERTIES
        MACOSX_BUNDLE_INFO_PLIST     "${CMAKE_SOURCE_DIR}/packaging/ios/Info.plist.in"
        QT_IOS_LAUNCH_SCREEN         "${CMAKE_SOURCE_DIR}/packaging/ios/LaunchScreen.storyboard"
        MACOSX_BUNDLE_GUI_IDENTIFIER "org.swmcu.swmcu"
        XCODE_ATTRIBUTE_ASSETCATALOG_COMPILER_APPICON_NAME "AppIcon")
    if(EXISTS "${CMAKE_SOURCE_DIR}/packaging/ios/Assets.xcassets")
        target_sources(swmcu PRIVATE "${CMAKE_SOURCE_DIR}/packaging/ios/Assets.xcassets")
        set_source_files_properties("${CMAKE_SOURCE_DIR}/packaging/ios/Assets.xcassets"
            PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
    endif()
endif()
```

Notes:

- `QT_IOS_LAUNCH_SCREEN` is a Qt 6.8 target property (also accepted as a
  directory-scope variable) and requires an absolute path. The storyboard file
  is named `LaunchScreen.storyboard`, matching `UILaunchStoryboardName` in
  `Info.plist.in`.
- Adding `Assets.xcassets` with `target_sources` and
  `MACOSX_PACKAGE_LOCATION Resources` plus
  `XCODE_ATTRIBUTE_ASSETCATALOG_COMPILER_APPICON_NAME` is the approach
  documented in Qt's iOS platform notes; Xcode then compiles the catalog and
  merges `CFBundleIcons`/`CFBundleIconName` into the processed Info.plist.
- `Info.plist.in` uses `${MACOSX_BUNDLE_EXECUTABLE_NAME}` and
  `${PROJECT_VERSION}`, which CMake fills in; the bundle identifier
  (`org.swmcu.swmcu`) and display name are literal values.
- If the target is built without the asset catalog wiring,
  `scripts/package-ios.sh` compiles `packaging/ios/Assets.xcassets` with
  `xcrun actool` after the build and merges the partial Info.plist. For signed
  device archives the export step re-signs the app; the CMake wiring is still
  the recommended path.

## Info.plist highlights

- `UISupportedInterfaceOrientations`: portrait, landscape left/right (iPhone).
- `UISupportedInterfaceOrientations~ipad`: all four orientations.
- `UIFileSharingEnabled` + `LSSupportsOpeningDocumentsInPlace`: exposes the
  app's Documents folder in the Files app and allows opening firmware in place.
- `CFBundleDocumentTypes`: `.swmcu` (Owner), `.hex` and `.bin` (Alternate
  handler), backed by `UTExportedTypeDeclarations` (`org.swmcu.firmware`,
  `org.swmcu.firmware-bin`) and `UTImportedTypeDeclarations`
  (`org.swmcu.intelhex`).
- `ITSAppUsesNonExemptEncryption` is `false`; update it if the app starts using
  non-exempt encryption.
- `LSMinimumSystemVersion` is intentionally not set for iOS; the deployment
  target comes from the Qt kit/toolchain (Qt 6.8 defaults to iOS 16.0).

## Usage

```bash
export QT_IOS_PATH=/path/to/Qt/6.8.3/ios
# Optional; script falls back to the sibling macos kit:
export QT_HOST_PATH=/path/to/Qt/6.8.3/macos

# Simulator build (ad-hoc signed, runnable in Xcode Simulator):
scripts/package-ios.sh --simulator
scripts/package-ios.sh --simulator --ninja
# On Apple Silicon with Qt 6.8's x86_64 simulator libraries:
SWMCU_IOS_SIM_ARCH=x86_64 scripts/package-ios.sh --simulator --ninja

# Device build without signing (inspectable .app in a zip + unsigned IPA):
scripts/package-ios.sh
scripts/package-ios.sh --ninja --unsigned

# Signed device build (needs Xcode signing setup for org.swmcu.swmcu):
export TEAM_ID=ABCDE12345
scripts/package-ios.sh
scripts/package-ios.sh --export-method app-store-connect
scripts/package-ios.sh --export-method ad-hoc
```

Environment variables: `QT_IOS_PATH`, `QT_HOST_PATH`, `TEAM_ID`,
`CODESIGN_IDENTITY`, `SWMCU_IOS_SIGNING_STYLE` (`Automatic`/`Manual`),
`SWMCU_IOS_PROVISIONING_PROFILE`, `SWMCU_IOS_EXPORT_METHOD`, `SWMCU_VERSION`,
`SWMCU_BUILD_DIR`, `SWMCU_DIST_DIR`, `SWMCU_ENABLE_3D`,
`SWMCU_IOS_DEPLOYMENT_TARGET` (default `16.0`), `SWMCU_IOS_GENERATOR`
(`Xcode` or `Ninja`), `SWMCU_IOS_SIM_ARCH` (`arm64`/`x86_64`).

Artifacts (`dist/`):

| Mode | Artifact |
| --- | --- |
| Signed device | `swmcu-<version>-ios-arm64.ipa` |
| Unsigned device | `swmcu-<version>-ios-arm64-unsigned.ipa` and `.zip` |
| Simulator | `swmcu-<version>-ios-simulator-<arch>.zip` |

`--ninja` (or `SWMCU_IOS_GENERATOR=Ninja`) builds simulator and unsigned device
bundles with CMake/Ninja instead of generating an Xcode project. The script
compiles the asset catalog with `actool`, injects the platform metadata keys
iOS expects (`MinimumOSVersion`, `UIDeviceFamily`, `CFBundleSupportedPlatforms`,
`DTPlatformName`, `DTSDKName`), copies the launch storyboard, and ad-hoc signs
simulator bundles. Signed archives and App Store exports still use the Xcode
generator and `xcodebuild archive`/`-exportArchive`.

Qt 6.8's iOS simulator libraries are `x86_64`; on Apple Silicon, Xcode 26+
requires the universal iOS platform runtime
(`xcodebuild -downloadPlatform iOS -architectureVariant universal`) so the
Simulator can run x86_64 apps under Rosetta.

`--archive PATH` exports an existing `.xcarchive` instead of building;
`--keep-xcarchive` copies the archive into `dist/`.

## Signing and App Store notes

- Real device installs and App Store uploads require an Apple Developer Program
  membership, a development/distribution certificate, an App ID for
  `org.swmcu.swmcu` and a provisioning profile.
- Automatic signing: sign in to the Apple account in Xcode on the build machine
  (or use an App Store Connect API key with `xcodebuild -authenticationKeyPath`
  etc. in CI) and set `TEAM_ID`; the script passes `-allowProvisioningUpdates`.
- Manual signing: set `SWMCU_IOS_SIGNING_STYLE=Manual`,
  `SWMCU_IOS_PROVISIONING_PROFILE` (profile name/UUID) and optionally
  `CODESIGN_IDENTITY`.
- Export methods: `development` (default), `ad-hoc`, `app-store-connect`
  (Xcode 15+; older Xcode uses `app-store`) and `release-testing`. The export
  options template uses `destination=export`; upload to App Store Connect is
  left to Xcode Organizer, Transporter or `xcrun altool`/`notarytool` workflows
  configured with project credentials.
- Store signing credentials in the macOS keychain or CI secret storage; never
  commit certificates, profiles or API keys.
- App Store icons must not contain alpha/transparency. The single 1024 source
  icon should be opaque.

## Simulator and architecture notes

- Qt 6.8's iOS simulator libraries are `x86_64`, so on Apple Silicon Macs the
  Simulator runs them through Rosetta. Xcode 26 and later require manually
  installing the universal iOS platform component:
  `xcodebuild -downloadPlatform iOS -architectureVariant universal`.
- Device builds are `arm64`; universal device+simulator builds are not
  produced by the script (it configures one SDK at a time).
- The Xcode generator is the default and is required for signed archives and
  App Store exports. `--ninja` / `SWMCU_IOS_GENERATOR=Ninja` builds simulator
  and unsigned device bundles with CMake/Ninja without an Xcode project, which
  also works in headless environments where Xcode's DerivedData is unavailable.

## Verification status

- Locally validated: `Info.plist.in`, `LaunchScreen.storyboard` and
  `ExportOptions.plist.in` pass `plutil -lint` and `xmllint`; the storyboard
  compiles with `xcrun ibtool`; the full app was built for arm64 iOS devices
  with Qt 6.8.3 + Quick 3D using `--ninja --unsigned`; `xcrun actool` compiled
  `Assets.xcassets`; platform metadata was injected; the launch storyboard was
  copied; and both `swmcu-1.0.0-ios-arm64-unsigned.zip` and `.ipa` were created
  with the expected bundle ID, version, icons and document types. An x86_64
  simulator build via `--simulator --ninja` was also packaged and ad-hoc signed.
- Not validated in this environment: signed `xcodebuild archive` /
  `-exportArchive` (needs an Apple Developer team, provisioning profile and
  Xcode project generation); installing on hardware; and simulator launch
  (Qt 6.8 simulator libraries are x86_64, while the default Xcode 26+ simulator
  runtime here is arm64-only; install the universal platform component with
  `xcodebuild -downloadPlatform iOS -architectureVariant universal` or use an
  Apple Silicon-compatible Qt build).
