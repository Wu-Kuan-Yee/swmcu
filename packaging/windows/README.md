# Windows packaging

This directory contains the NSIS installer script and implementation notes for
the Windows artifacts.

## Files

| File | Purpose |
| --- | --- |
| `swmcu.nsi` | NSIS installer script (per-user install, Start Menu and desktop shortcuts, uninstaller). |
| `README.md` | This file, including windeployqt and CMake/CPack notes. |

## Artifacts produced by `scripts/package-windows.ps1`

| Artifact | Description |
| --- | --- |
| `dist/swmcu-<version>-windows-<arch>.zip` | Portable folder: `swmcu.exe`, Qt DLLs, plugins, QML modules and `LICENSE`. |
| `dist/swmcu-<version>-windows-<arch>-setup.exe` | NSIS installer, created when `makensis` is available (or skipped with a warning). |

`<arch>` is `x86_64` for an x64 Qt kit and `arm64` for an arm64 Qt kit. The
script derives it from `PROCESSOR_ARCHITECTURE`; override with `SWMCU_ARCH`.

## Requirements

- Windows 10/11 x64 or arm64.
- Qt 6.8+ for Windows (MSVC 2022 or MinGW kit) with `windeployqt.exe` in
  `<Qt prefix>\bin`; includes Quick, Quick Controls 2, Quick3D (for the default
  `SWMCU_ENABLE_3D=ON`) and ShaderTools.
- CMake 3.21+ and a configured C++20 compiler (Visual Studio 2022 or MinGW-w64).
- Optional: NSIS 3.x (`makensis` on `PATH`, for example `choco install nsis`) to
  build the installer. Without it the script still produces the zip archive.

## Usage

```powershell
# From a "x64 Native Tools Command Prompt for VS 2022" or a shell where
# cmake and the MSVC environment are available:
$env:QT_WINDOWS_PATH = "C:\Qt\6.8.3\msvc2022_64"
.\scripts\package-windows.ps1
```

Options: `-BuildDir`, `-DistDir`, `-Version`, `-Arch`, `-SkipBuild`,
`-Reconfigure`, `-NoZip`, `-NoInstaller`, `-RequireInstaller`, `-BuildConfig`,
`-QtPath`.

Environment variables: `QT_WINDOWS_PATH` (or `QT_ROOT_DIR`), `SWMCU_VERSION`,
`SWMCU_BUILD_DIR`, `SWMCU_DIST_DIR`, `SWMCU_ARCH`, `SWMCU_ENABLE_3D`,
`SWMCU_MAKENSIS`, `SWMCU_MAKE_INSTALLER`.

The script:

1. Configures and builds `swmcu.exe` (Ninja or Visual Studio generator; the
   script fits whichever generator the CMake cache already uses).
2. Creates `dist/stage/swmcu-<version>-windows-<arch>/`, copies `swmcu.exe` and
   runs `windeployqt --release --qmldir <repo>/qml --dir <stage>`, adding
   `--compiler-runtime` for MSVC and MinGW kits.
3. Copies `LICENSE` into the staging folder and zips it.
4. Runs `makensis` with `swmcu.nsi` and the staging directory as `STAGE_DIR`
   when NSIS is installed.

## Installer behavior

- Per-user install into `%LOCALAPPDATA%\Programs\swmcu` (no UAC elevation); publisher metadata is `swmcu`.
- Creates Start Menu and desktop shortcuts and registers an uninstall entry
  under `HKCU\Software\Microsoft\Windows\CurrentVersion\Uninstall\swmcu`.
- Silent install/uninstall: `swmcu-<version>-windows-<arch>-setup.exe /S` and
  `uninstall.exe /S`.
- The uninstaller removes the install directory; user firmware files stored in
  Documents are not touched.
- File associations are intentionally not registered. Add a `WriteRegStr` block
  for `.swmcu`/`.hex` in `swmcu.nsi` if the project wants Explorer integration.

## CMake / CPack notes

The script is self-contained and does not require CPack. If the project later
moves installer generation into CMake, the equivalent CPack setup is:

```cmake
# Deploy Qt runtime into the install tree first, for example with the
# windeployqt output staged by this script or with Qt's
# qt_generate_deploy_app_script() support.
include(CPack)
set(CPACK_GENERATOR "ZIP;NSIS")
set(CPACK_PACKAGE_NAME "swmcu")
set(CPACK_PACKAGE_VENDOR "swmcu")
set(CPACK_PACKAGE_VERSION "${PROJECT_VERSION}")
set(CPACK_PACKAGE_INSTALL_DIRECTORY "swmcu")
set(CPACK_NSIS_INSTALL_ROOT "$LOCALAPPDATA\\Programs")
set(CPACK_NSIS_EXECUTABLES_DIRECTORY ".")
set(CPACK_NSIS_MUI_ICON "${CMAKE_SOURCE_DIR}/resources/icons/swmcu.ico")
set(CPACK_NSIS_MUI_UNIICON "${CMAKE_SOURCE_DIR}/resources/icons/swmcu.ico")
set(CPACK_NSIS_CREATE_ICONS_EXTRA "CreateShortCut '$SMPROGRAMS\\swmcu.lnk' '$INSTDIR\\swmcu.exe'")
set(CPACK_NSIS_DELETE_ICONS_EXTRA "Delete '$SMPROGRAMS\\swmcu.lnk'")
```

Notes:

- CPack's NSIS generator needs `makensis` on `PATH` at packaging time; CPack's
  ZIP generator uses CMake's built-in archive support.
- Keep `CPACK_NSIS_INSTALL_ROOT` and the install prefix consistent with the
  script if you want the installer and zip to share a layout.
- Qt's `qt_generate_deploy_app_script()` can generate a deploy script for
  `cmake --install`; if used, install the deployed runtime into the same prefix
  that CPack packages so the installer is self-contained.

## Signing

- The script does not sign binaries or the installer.
- To sign, use `signtool sign /fd SHA256 /tr <timestamp-url> /td SHA256 ...` on
  `swmcu.exe`, DLLs and the final installer after packaging, or configure
  signing in the release pipeline with secrets.
- Authenticode signing and SmartScreen reputation require a code-signing
  certificate; unsigned local builds trigger SmartScreen warnings.

## Verification status

- NSIS script and PowerShell script were reviewed for syntax, but no Windows
  build or installer was produced in this environment (no MSVC/MinGW kit,
  `windeployqt`, or `makensis` available locally).
- `scripts/package-windows.ps1` is parsed with the PowerShell parser as part of
  `packaging/validate.py`; see `docs/PACKAGING.md` for the validation matrix.
