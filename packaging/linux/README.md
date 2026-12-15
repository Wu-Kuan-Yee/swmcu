# Linux packaging

This directory contains the Linux desktop integration files, AppStream metadata,
CPack configuration and the optional Flatpak manifest.

## Files

| File | Purpose |
| --- | --- |
| `swmcu.desktop` | Desktop entry (installed as `org.swmcu.swmcu.desktop` so the desktop ID matches the app ID). |
| `org.swmcu.swmcu.metainfo.xml` | AppStream metadata installed under `/usr/share/metainfo/`. |
| `CPackConfig.cmake` | Standalone CPack configuration for DEB and RPM, packaging a staged FHS tree (`/usr/...`). |
| `package-description.txt` | Long package description used by DEB/RPM metadata. |
| `flatpak/org.swmcu.swmcu.yml` | Optional Flatpak manifest for local builds; untested. |
| `README.md` | This file. |

## Artifacts produced by `scripts/package-linux.sh`

| Artifact | Notes |
| --- | --- |
| `dist/swmcu-<version>-linux-<arch>.tar.gz` | Staged `/usr` tree (`bin/swmcu`, desktop entry, metainfo, icons, license, README). Requires a compatible Qt 6.8+ runtime on the target system. |
| `dist/swmcu-<version>-linux-<arch>.AppImage` | Self-contained bundle built with `linuxdeploy` + `linuxdeploy-plugin-qt` (deployed automatically). Skipped with a warning when the tools or app icon are unavailable. |
| `dist/swmcu-<version>-linux-<arch>.deb` | Built by CPack; installs into `/usr`, depends on the distribution's Qt 6.8+ runtime (shared-library dependencies generated with `dpkg-shlibdeps`). |
| `dist/swmcu-<version>-linux-<arch>.rpm` | Built by CPack; installs into `/usr`, depends on the distribution's Qt 6.8+ runtime (RPM automatic dependency generation). |

`<arch>` follows `uname -m` with `aarch64` normalized to `arm64`; override with
`SWMCU_ARCH`.

## Requirements

- Linux host with CMake 3.21+, a C++20 compiler, and Qt 6.8+ for Linux (Core,
  Gui, Qml, Quick, QuickControls2; Quick3D + ShaderTools for the default
  `SWMCU_ENABLE_3D=ON`). Ninja is recommended.
- Optional: `linuxdeploy` and `linuxdeploy-plugin-qt` for the AppImage.
- Optional: `cpack` with `dpkg-deb`/`dpkg-shlibdeps` (Debian/Ubuntu:
  `dpkg-dev`) for `.deb`, or `rpmbuild` (Fedora/RHEL: `rpm-build`) for `.rpm`.
- Flatpak: `flatpak-builder` and the `org.kde.Platform//6.8` runtime.

## Usage

```bash
export QT_LINUX_PATH=/path/to/Qt/6.8.3/gcc_64
scripts/package-linux.sh
```

Useful variants:

```bash
scripts/package-linux.sh --formats tar.gz           # only the tar.gz
scripts/package-linux.sh --formats tar.gz,deb       # strict: fails if dpkg tools are missing
scripts/package-linux.sh --formats appimage         # requires linuxdeploy + linuxdeploy-plugin-qt
scripts/package-linux.sh --skip-build --build-dir build
SWMCU_KEEP_STAGE=1 scripts/package-linux.sh         # keep the staged FHS tree for inspection
```

The script fails early if a format is requested explicitly via `--formats` and
its tools are missing; with the default format list, unavailable tools produce a
warning and the remaining formats are still built.

### CPack configuration

`CPackConfig.cmake` reads its inputs from environment variables because CPack's
`-D` option is evaluated after the config file is loaded:

```bash
SWMCU_STAGE_DIR=/path/to/stage SWMCU_VERSION=1.0.0 \
  cpack --config packaging/linux/CPackConfig.cmake -G DEB -B dist/cpack-deb
```

`-G TGZ` works on any host and is a quick way to inspect the staged layout; the
script's own tar.gz is produced separately so it can include a README and a
clean top-level directory.

### Why the AppImage is separate from the DEB/RPM

The DEB/RPM packages intentionally rely on the distribution's Qt 6 runtime;
Qt 6.8 is not available on older distributions (for example Ubuntu 22.04 ships
Qt 6.2), so those packages are meant to be built on a distribution that provides
a compatible Qt 6.8+ runtime. The AppImage and Flatpak bundle Qt themselves and
are the portable options. Build the DEB/RPM on the oldest distribution you
intend to support.

### Desktop entry and icon installation layout

The CMake install rules install `packaging/linux/swmcu.desktop` and
`resources/icons/swmcu-256.png` (as `swmcu.png`). After `cmake --install`,
`scripts/package-linux.sh` normalizes these to reverse-DNS ids so the launcher,
AppStream metadata and AppImage/Flatpak bundle agree:

- removes the duplicate `usr/share/applications/swmcu.desktop` and
  `usr/share/icons/hicolor/256x256/apps/swmcu.png`;
- installs `usr/share/applications/org.swmcu.swmcu.desktop` from
  `packaging/linux/swmcu.desktop`;
- installs `org.swmcu.swmcu.png` for every available size in
  `resources/icons/swmcu-{16,32,48,64,128,256,512}.png` into
  `usr/share/icons/hicolor/<size>x<size>/apps/`;
- installs `resources/icons/swmcu.svg` as a scalable icon and generates PNG
  sizes with `rsvg-convert` when the SVG source is present.

The desktop entry uses `Icon=org.swmcu.swmcu`, matching the installed icon
names and the reverse-DNS app ID. If you change the CMake install rules to
install `swmcu.desktop` with `RENAME org.swmcu.swmcu.desktop` and
`resources/icons/swmcu-512.png` as `org.swmcu.swmcu.png`, the normalization step
simply becomes a no-op.

## Flatpak

`flatpak/org.swmcu.swmcu.yml` is an optional, untested manifest that builds the
project with the KDE Qt 6.8 runtime. See the comments at the top of the manifest
for the `flatpak-builder` commands. Key caveats:

- The manifest uses a local `type: dir` source for development; a Flathub
  submission needs a git/archive source and a verified `org.swmcu.swmcu` app ID.
- If Quick3D is not available in the chosen runtime, set
  `-DSWMCU_ENABLE_3D=OFF` in `config-opts`.
- Firmware import uses the desktop portal file dialog; no broad filesystem
  permission is granted in `finish-args`.

## Verification status

- Locally validated: `CPackConfig.cmake` generated a TGZ package with the
  expected `swmcu-<version>-linux-<arch>/usr/...` staging layout using the CPack
  installed in the development environment; desktop entry and AppStream XML pass
  `xmllint`; shell syntax is checked with `bash -n`.
- Not validated in this environment: a full Linux build and the actual
  `.deb`/`.rpm`/`.AppImage`/Flatpak builds (they require a Linux host with the
  respective Qt kit and tools). Treat those artifacts as CI-validated only.
