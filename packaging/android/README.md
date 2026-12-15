# Android packaging

This directory is a custom Android package source for swmcu. It is overlaid on
top of Qt's Android package template through the `QT_ANDROID_PACKAGE_SOURCE_DIR`
target property (Qt 6.8+).

## Files

| File | Purpose |
| --- | --- |
| `AndroidManifest.xml` | Manifest based on Qt 6.8's template, using `@string/app_name`, an adaptive launcher icon and no broad storage permissions. |
| `res/values/strings.xml` | App name; androiddeployqt fills `app_name` from the Qt target name. |
| `res/values/colors.xml` | Launcher background and start-window background colours. |
| `res/xml/qtprovider_paths.xml` | FileProvider paths (mirrors Qt's template). |
| `res/mipmap-anydpi-v26/ic_launcher.xml` | Adaptive icon (background + vector foreground + monochrome layer). |
| `res/drawable/ic_launcher_foreground.xml` | Vector chip motif (placeholder artwork until project icons are wired in). |
| `res/drawable/ic_launcher_monochrome.xml` | Monochrome layer for Android 13+ themed icons. |
| `README.md` | This file. |

## How the override works

`androiddeployqt` copies Qt's Android package template into the build
directory, then copies the contents of `QT_ANDROID_PACKAGE_SOURCE_DIR` on top,
overwriting existing files. Files that are not present here stay as shipped by
the Qt kit:

- `build.gradle` (Gradle plugin, AndroidX dependencies, `namespace
  androidPackageName`, `compileSdkVersion`, `ndkVersion`, ABI filters);
- `res/values/libs.xml` (populated by androiddeployqt);
- Java sources under Qt's `src/android/java`.

Qt 6.8's Android template no longer ships a `NormalTheme` style, so the
overlay manifest deliberately sets no `android:theme`; referencing
`@style/NormalTheme` fails resource linking with current Android SDKs.

`androiddeployqt` generates `gradle.properties`, `local.properties`,
`gradlew`, `AndroidManifest.xml` additions (version, permissions, features,
package name) in the build directory. Do not commit generated copies of those
files here.

### Placeholders and package name

The manifest keeps `package="org.qtproject.example"` because androiddeployqt
replaces that exact literal with the package configured by
`QT_ANDROID_PACKAGE_NAME`. Other placeholders:

- `-- %%INSERT_VERSION_CODE%% --` / `-- %%INSERT_VERSION_NAME%% --` from
  `QT_ANDROID_VERSION_CODE` / `QT_ANDROID_VERSION_NAME`;
- `-- %%INSERT_APP_LIB_NAME%% --` (the target name, `swmcu`);
- `<!-- %%INSERT_PERMISSIONS -->` and `<!-- %%INSERT_FEATURES -->` for
  permissions/features required by linked Qt modules;
- `@string/app_name` is populated from the Qt target name because
  androiddeployqt updates `res/values/strings.xml` when the label references
  `@string/app_name`.

### CMake wiring

```cmake
if(ANDROID)
    set_target_properties(swmcu PROPERTIES
        QT_ANDROID_PACKAGE_SOURCE_DIR "${CMAKE_SOURCE_DIR}/packaging/android"
        QT_ANDROID_PACKAGE_NAME       "org.swmcu.swmcu"
        QT_ANDROID_VERSION_NAME       "${PROJECT_VERSION}"
        QT_ANDROID_VERSION_CODE       1000000)
endif()
```

### Icons

The launcher icon is a self-contained vector adaptive icon, so no bitmap assets
are required to build. `resources/icons/swmcu-android-{mdpi,hdpi,xhdpi,xxhdpi,xxxhdpi}.png`
(48-192 px) are the project's pre-rendered legacy launcher icons; they are not
needed for the adaptive icon path because Qt 6.8 supports Android 9 / API 28+,
where `mipmap-anydpi-v26` always applies. To use bitmap artwork inside the
adaptive icon, place 108 dp foreground layers (for example a 432x432
transparent-padded PNG at `res/drawable-xxxhdpi/ic_launcher_foreground.png`)
and point the `<foreground>` element at `@drawable/ic_launcher_foreground`;
resource resolution then prefers the bitmap over the vector drawable of the same
name. Alternatively use the pre-rendered PNGs as legacy mipmaps
(`res/mipmap-<density>/ic_launcher.png`) and remove the `mipmap-anydpi-v26`
resource if you do not want the adaptive icon.

## Permissions and firmware import

No `uses-permission` entries are declared. Firmware import uses Qt's file dialog,
which on Android maps to the Storage Access Framework (`ACTION_OPEN_DOCUMENT`
with `CATEGORY_OPENABLE`); the user picks individual files and the app receives
read access to those URIs without broad storage permissions.

- Selected files are returned as `content://` URIs; Qt 6.8's Android content
  file engine lets `QFile`/`QFileInfo` read them directly.
- Copy a selected firmware image into app storage if it must be reopened later
  or accessed through POSIX APIs; the temporary URI permission is persisted by
  Qt where the provider allows it.
- No `READ_EXTERNAL_STORAGE`/`WRITE_EXTERNAL_STORAGE`/`MANAGE_EXTERNAL_STORAGE`
  permission is needed, which also avoids Play Store declaration requirements.

## Gradle, SDK and NDK notes

Qt 6.8 for Android supports Android 9 (API 28) through Android 15/16 depending
on the patch release, NDK r26b/r27c (use the same NDK version as the Qt kit),
JDK 17, and Gradle 8.x with Android Gradle Plugin 8.x. The Qt 6.8.0 template
builds with AGP 8.6.0 and `androidx.core:core:1.16.0` (later 6.8.x patches may
bump these). Do not edit those versions unless the Qt kit requires it.

- `ANDROID_SDK_ROOT`, `ANDROID_NDK_ROOT` and `JAVA_HOME` are passed to
  `qt-cmake`; `scripts/package-android.sh` validates them and picks the newest
  installed NDK when `ANDROID_NDK_ROOT` is unset.
- Multi-ABI builds: set `QT_ANDROID_BUILD_ALL_ABIS=ON` (Qt Online Installer
  sibling kits under the same Qt version) or `QT_ANDROID_ABIS="arm64-v8a;x86_64"`
  with `QT_PATH_ANDROID_ABI_<abi>` overrides. A single ABI kit builds one ABI.
- First Gradle runs download the Gradle distribution and AndroidX dependencies
  from the network; CI should cache the Gradle home and `~/.gradle` caches.
- `local.properties` and `gradle.properties` in the build directory are
  generated; never commit them.

## Signing

- Debug APKs are signed with the debug keystore generated automatically by
  Gradle; no configuration is required.
- Release APKs/AABs use Qt's signing support:

  ```sh
  export QT_ANDROID_KEYSTORE_PATH=/secure/path/release.keystore
  export QT_ANDROID_KEYSTORE_ALIAS=swmcu
  export QT_ANDROID_KEYSTORE_STORE_PASS=...
  export QT_ANDROID_KEYSTORE_KEY_PASS=...
  scripts/package-android.sh --release
  scripts/package-android.sh --aab
  ```

  `scripts/package-android.sh` passes `QT_ANDROID_SIGN_APK=ON` or
  `QT_ANDROID_SIGN_AAB=ON` to CMake when a release build has a complete keystore
  configuration. Store secrets in CI secret storage and pass them as environment
  variables; never commit keystores or passwords.
- For Play Store upload, build an `.aab` (`--aab`) and enroll in Play App
  Signing if desired.

## Verification status

- Locally validated: XML well-formedness of the manifest and resources; Android
  resource compilation/linking of `res/` with the Android SDK `aapt2` build tool
  (see `docs/PACKAGING.md` for the exact matrix).
- Built locally: a debug arm64-v8a APK with Qt 6.8.3 for Android, Quick 3D,
  SDK platform 36, build-tools 36.0.0, NDK 27.0.12077973 and JDK 21. `aapt2
  dump badging` and `apksigner verify` passed; the obsolete `NormalTheme`
  reference was removed from the manifest after resource linking failed on the
  Qt 6.8.3 template. The APK was not launched on an emulator/device (no AVD
  system image was installed).
- Requires target SDK/CI: running on a device/emulator, release APKs and AABs
  need an emulator/device plus a release keystore; CI includes an Android debug
  APK job and an optional release job gated on secrets.
