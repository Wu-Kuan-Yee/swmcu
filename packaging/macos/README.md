# macOS packaging

This directory contains the macOS bundle metadata used by `scripts/package-macos.sh`.

## Files

| File | Purpose |
| --- | --- |
| `Info.plist.in` | Bundle metadata template wired through the CMake target property `MACOSX_BUNDLE_INFO_PLIST`. |
| `swmcu.entitlements` | Minimal Hardened Runtime entitlements plist (empty dictionary). Only pass it to `codesign` if a future dependency requires additional entitlements. |
| `README.md` | This file. |

The icon is `resources/icons/swmcu.icns` (already present in the repository).
The packaging script copies it into `swmcu.app/Contents/Resources/swmcu.icns`
when the CMake build has not already placed it there; the CMake wiring below
adds it to the bundle through `target_sources`.

## CMake wiring

```cmake
if(APPLE AND NOT IOS)
    set_target_properties(swmcu PROPERTIES
        MACOSX_BUNDLE_INFO_PLIST     "${CMAKE_SOURCE_DIR}/packaging/macos/Info.plist.in"
        MACOSX_BUNDLE_GUI_IDENTIFIER "org.swmcu.swmcu"
        MACOSX_BUNDLE_ICON_FILE      "swmcu.icns")
    if(EXISTS "${CMAKE_SOURCE_DIR}/resources/icons/swmcu.icns")
        set_source_files_properties("${CMAKE_SOURCE_DIR}/resources/icons/swmcu.icns"
            PROPERTIES MACOSX_PACKAGE_LOCATION "Resources")
        target_sources(swmcu PRIVATE "${CMAKE_SOURCE_DIR}/resources/icons/swmcu.icns")
    endif()
endif()
```

`Info.plist.in` uses `${MACOSX_BUNDLE_EXECUTABLE_NAME}` and `${PROJECT_VERSION}`,
which CMake fills in automatically. The bundle name, identifier
(`org.swmcu.swmcu`), icon file name and copyright are literal values kept in
sync with the rest of the packaging tree. If the target is built without this
template, `scripts/package-macos.sh` detects the missing metadata and renders
the template as a fallback.

`LSMinimumSystemVersion` is `12.0`, matching Qt 6.8's minimum supported macOS
version. Raise it if a newer Qt kit or application feature requires a newer
deployment target.

## Building the artifact

```bash
# Qt for macOS kit path; can also be QT_ROOT_DIR or discovered from qtpaths6 on PATH
export QT_MACOS_PATH=/path/to/Qt/6.8.3/macos
scripts/package-macos.sh
```

The default output is `dist/swmcu-<version>-macos-<arch>.dmg`. Options:

```bash
scripts/package-macos.sh --format zip      # CI-friendly zip fallback
scripts/package-macos.sh --format both     # DMG and zip
scripts/package-macos.sh --skip-build --app build/swmcu.app
scripts/package-macos.sh --reconfigure
```

## Signing and notarization

- Default: `macdeployqt` ad-hoc signs the bundle. It runs on the local machine
  (Gatekeeper will still warn on other Macs).
- Developer ID: set `CODESIGN_IDENTITY="Developer ID Application: ... (TEAMID)"`
  and, for notarization, `SWMCU_NOTARY_PROFILE=<notarytool keychain profile>`
  (plus `SWMCU_HARDENED_RUNTIME=1` and `SWMCU_CODESIGN_TIMESTAMP=1`, which the
  script enables automatically when a notary profile is set).
- Store credentials in the login keychain with
  `xcrun notarytool store-credentials`, never in the repository.
- `--no-sign` produces an unsigned bundle; use it only for local inspection.
- Mac App Store distributions need `SWMCU_APPSTORE_COMPLIANT=1` so
  `macdeployqt` skips private-API plugins; App Store submission is not automated
  by this script.

The script creates the DMG with `hdiutil`, adds an `/Applications` symlink, and
notarizes and staples the DMG when `SWMCU_NOTARY_PROFILE` is set.

## Verification status

- Locally validated: `Info.plist.in` and `swmcu.entitlements` pass `plutil -lint`
  and `xmllint`; the Info.plist template was configured and built with a Qt 6.8
  CMake project (Ninja) and produced the expected `CFBundleIdentifier`,
  `CFBundleExecutable`, version and `LSApplicationCategoryType` values. A
  locally built `swmcu.app` was packaged through `scripts/package-macos.sh
  --format both` on a copy: the icon was copied, `macdeployqt` ran, `codesign
  --verify --deep --strict` passed and the zip artifact was created (53 MB after
  deploying Qt 6.12.1 frameworks). DMG creation failed in the sandboxed
  validation environment because disk image creation is blocked there; it uses
  the standard `hdiutil create -srcfolder` flow with a `diskutil image create
  from` fallback and should be exercised on a normal macOS session or CI runner.
- A second full build with the official Qt 6.8.3 macOS kit + Quick 3D produced a
  deployed, ad-hoc signed `swmcu-1.0.0-macos-arm64.zip` (61 MB): the script
  explicitly re-signs the outer bundle after `macdeployqt` so strict
  verification passes, and the app was extracted from the zip and launched
  successfully. Qt 6.8.3's prebuilt `QtGui` links the legacy `AGL` framework,
  which is missing from the macOS 26+ SDK; that local build was linked against
  an empty stub framework (swmcu uses no AGL symbols). On older macOS SDKs
  (including the macOS 14 CI runner) the framework is present.
- Not validated in this environment: Developer ID signing, notarization and
  stapling (they require an Apple Developer identity and notarytool profile).
  Note that Homebrew's split Qt prefixes cause `macdeployqt` to report
  unresolved-rpath warnings for unrelated QML modules; prefer the official Qt
  online-installer kit for release packaging, and remove/unset optional SQL
  plugins if you want to avoid harmless missing-dylib warnings during
  deployment.
