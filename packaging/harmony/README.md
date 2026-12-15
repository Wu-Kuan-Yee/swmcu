# HarmonyOS NEXT packaging

This directory is a complete HarmonyOS project template for swmcu, wired into
Qt through the `QT_HARMONYOS_PACKAGE_SOURCE_DIR` target property (Qt 6.12+,
technology preview).

Qt's `harmonydeployqt` tool copies the package template wholesale and requires
`entry/src/main/module.json5` to be present, so this directory contains the
whole Qt HarmonyOS application shell (ETS ability sources, `hvigor` project
files, resources and icons), not just an overlay.

## Status

- **Technology preview / best effort / untested in this repository.** Qt for
  HarmonyOS is a Qt 6.12+ technology preview and does not exist in Qt 6.8 LTS.
  No Qt for HarmonyOS kit is installed in the primary development environment,
  so no HAP was built here.
- The shell files are derived from Qt's template (see `NOTICE.md`); swmcu
  customizations are listed below.

## Files and layout

| Path | Purpose |
| --- | --- |
| `AppScope/app.json5` | Application-level manifest: bundle `org.swmcu.swmcu`, version `1.0.0` / code `1000000`, app icon and label. |
| `AppScope/resources/base/media/app_icon.png` | App icon placeholder (1024x1024, generated chip motif). |
| `AppScope/resources/base/element/string.json` | `app_name` = `swmcu`. |
| `AppScope/resources/base/profile/configuration.json` | System font scale configuration. |
| `build-profile.json5` | Product/SDK configuration; keeps `signingConfigs: []` and the SDK-version sentinels used by `harmonydeployqt`. |
| `hvigorfile.ts`, `hvigor/hvigor-config.json5`, `oh-package.json5` | hvigor/ohpm project configuration. |
| `entry/build-profile.json5` | Entry module build profile (`apiType: stageMode`, release obfuscation, `default` target). |
| `entry/oh-package.json5`, `entry/hvigorfile.ts`, `entry/obfuscation-rules.txt` | Entry module package/build config. |
| `entry/src/main/module.json5` | Module manifest (entry module, `QAbility`, `deviceTypes`, permissions and orientation placeholders). |
| `entry/src/main/ets/**` | Ability shell (`QAbility`, `QAbilityStage`, window/native-node pages, `QtAppConstants.ets`). |
| `entry/src/main/qt/**` | Type declarations for `libqohos.so` (Qt platform plugin). |
| `entry/src/main/resources/base/**` | Strings, colours (`start_window_background` = `#0F172A`), layered icon (`background.png`/`foreground.png`), start icon and page list. |
| `NOTICE.md` | BSD-3-Clause attribution for the Qt template files. |

`entry/src/main/resources/rawfile/qml` is created by `harmonydeployqt` at deploy
time; it is intentionally not committed.

## swmcu customizations vs. the Qt template

- Bundle name `org.swmcu.swmcu`; vendor in `AppScope/app.json5` is `swmcu` and
  the ohpm author is `The swmcu Authors`; labels and strings are `swmcu`,
  version `1.0.0` / code `1000000`.
- `compatibleSdkVersion` set to `"6.1.1(24)"` (HarmonyOS 6.1.1 / API 24, which
  matches the Qt 6.12 documented minimum of HarmonyOS 6.1.0 / API 23 and the
  local DevEco Studio SDK). Qt's upstream template ships `"26.0.0"` for a newer
  SDK; set `QT_HARMONYOS_COMPATIBLE_SDK_VERSION` on the CMake target (or edit
  `build-profile.json5`) if your SDK is different. Leaving target/compile SDK
  versions unset lets `harmonydeployqt` derive `targetSdkVersion` from
  `$DEVECO_SDK_HOME/default/sdk-pkg.json`.
- App icon and start-window artwork replaced with swmcu placeholder chip icons
  (1024x1024); replace the PNGs with the final project artwork if desired, or
  set `QT_HARMONYOS_APP_ICON` to a PNG path and `harmonydeployqt` copies it into
  both media directories and rewrites the manifests.
- `QtAppConstants.ets`: `APP_LIBRARY_NAME = 'libswmcu.so'`, `LOG_TAG = 'swmcu'`
  (the deploy tool overwrites `APP_LIBRARY_NAME` with the built binary name).
- `entry/build-profile.json5`: the unused `ohosTest` target, test-only
  dependencies (`@ohos/hypium`, `@ohos/hamock`) and the template's sample
  `entry/src/main/cpp` NAPI module were removed, so the project has no test or
  sample native dependencies and no network-fetched packages.
- Start-window background colour changed to `#0F172A` to match the launch
  screen.

## Requirements

- A **Qt for HarmonyOS** kit (Qt 6.12+ technology preview) with
  `bin/qt-cmake`, the HarmonyOS platform plugin (`libqohos.so`) and the Qt
  modules used by swmcu.
- A matching host Qt installation (`QT_HOST_PATH`), because `harmonydeployqt`
  is a host tool.
- OpenHarmony/HarmonyOS SDK command-line tools and `hvigor`:
  - `OHOS_SDK_ROOT` pointing at the SDK root (for example the `default`
    directory of a DevEco Studio SDK or the `sdk/default` directory of the
    command-line tools), or `DEVECO_SDK_HOME` pointing at the SDK home;
  - `hvigorw` from DevEco Studio or the command-line tools, either on `PATH`,
    at a standard location relative to the SDK, or set explicitly with
    `QT_HARMONYOS_HVIGOR`.
- Optional: DevEco Studio for installing, running and debugging the HAP.
- Signing material for installing on a device: `.cer`, `.p7b`, `.p12`, key alias
  and passwords, passed through `QT_HARMONYOS_SIGNING_*` environment variables
  (see `docs/PACKAGING.md`).

## CMake wiring

```cmake
if(OHOS)
    set_target_properties(swmcu PROPERTIES
        QT_HARMONYOS_PACKAGE_SOURCE_DIR "${CMAKE_SOURCE_DIR}/packaging/harmony"
        QT_HARMONYOS_APP_BUNDLE_NAME    "org.swmcu.swmcu"
        QT_HARMONYOS_APP_NAME           "swmcu"
        QT_HARMONYOS_APP_LABEL          "swmcu"
        QT_HARMONYOS_APP_VENDOR         "The swmcu Authors"
        QT_HARMONYOS_APP_VERSION_NAME   "${PROJECT_VERSION}"
        QT_HARMONYOS_APP_VERSION_CODE   1000000
        QT_HARMONYOS_MODULE_DESCRIPTION "swmcu MCU and electronics simulator with a 3D workbench")
    if(EXISTS "${CMAKE_SOURCE_DIR}/resources/icons/swmcu-512.png")
        set_property(TARGET swmcu APPEND PROPERTY
            QT_HARMONYOS_APP_ICON "${CMAKE_SOURCE_DIR}/resources/icons/swmcu-512.png")
    endif()
endif()
```

`qt_add_executable()` creates the `swmcu_make_hap` target automatically on
Qt 6.12+ for HarmonyOS. Build it with:

```bash
cmake --build build-harmony --target swmcu_make_hap
```

`scripts/package-harmony.sh` configures the Qt HarmonyOS kit, builds the
`swmcu` target and runs `harmonydeployqt` directly so it can pass `--release`
and choose the output directory; the generated project lands in
`<build-dir>/harmonyos-build-swmcu`.

## Usage

```bash
export QT_HARMONY_PATH=/path/to/Qt/6.12.1/harmonyos_arm64
export QT_HOST_PATH=/path/to/Qt/6.12.1/macos          # or sibling host kit
export OHOS_SDK_ROOT=/path/to/deveco/sdk/default      # or DEVECO_SDK_HOME
export QT_HARMONYOS_HVIGOR=/path/to/hvigorw
scripts/package-harmony.sh                            # debug HAP
scripts/package-harmony.sh --release                  # release HAP (sign with QT_HARMONYOS_SIGNING_*)
```

Artifacts (`dist/`):

| Build | Artifact |
| --- | --- |
| Debug | `swmcu-<version>-harmony-debug-<signed|unsigned>.hap` |
| Release | `swmcu-<version>-harmony-release-<signed|unsigned>.hap` |

The signed/unsigned suffix reflects whether signing input was supplied;
`harmonydeployqt` leaves the HAP unsigned when no signing variables are set.

Install on a device or emulator with DevEco Studio, or with `hdc install` on a
connected device. For debugging, open `<build-dir>/harmonyos-build-swmcu` in
DevEco Studio.

## Signing

`harmonydeployqt` handles signing from environment variables (all-or-nothing):

- encrypted passwords (signed by hvigor, as written by DevEco Studio):
  `QT_HARMONYOS_SIGNING_CERT_PATH`, `QT_HARMONYOS_SIGNING_PROFILE`,
  `QT_HARMONYOS_SIGNING_STORE_FILE`, `QT_HARMONYOS_SIGNING_KEY_ALIAS`,
  `QT_HARMONYOS_SIGNING_KEY_PASSWORD`, `QT_HARMONYOS_SIGNING_STORE_PASSWORD`;
- plain passwords (signed with `hap-sign-tool` from the SDK; needs Java):
  the same four file/alias variables plus
  `QT_HARMONYOS_SIGNING_PLAIN_KEY_PASSWORD` and
  `QT_HARMONYOS_SIGNING_PLAIN_STORE_PASSWORD`.

Never commit signing material to the repository. See `docs/PACKAGING.md` for
details and CI notes.

## Verification status

- Locally validated: all JSON5 files parse after removing comments/trailing
  commas; `entry/src/main/module.json5` is present as required by
  `harmonydeployqt`; the installed `harmonydeployqt` (Qt 6.12.1 on the
  development host) recognises the template layout and its options; the local
  DevEco Studio `hvigorw` reports version information.
- Not validated: a full HAP build (no Qt for HarmonyOS kit is installed here)
  and installation on a HarmonyOS device/emulator.
