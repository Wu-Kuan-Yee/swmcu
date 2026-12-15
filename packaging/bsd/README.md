# BSD and illumos/Solaris packaging notes

swmcu is a Qt 6 / QML / C++20 application with no Linux-specific code paths at
the application level. It builds on FreeBSD, OpenBSD, NetBSD and
illumos/Solaris-derived systems when a Qt 6.8+ desktop stack (Core, Gui, Qml,
Quick, QuickControls2, ShaderTools and optionally Quick3D) is available from the
system packages or pkgsrc. There are no official binary artifacts for these
platforms; build from source with the system Qt.

## Common build recipe

```sh
cmake -S . -B build -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_PREFIX_PATH=/usr/local \
  -DSWMCU_ENABLE_3D=ON \
  -DSWMCU_BUILD_TESTS=ON
cmake --build build --parallel
ctest --test-dir build --output-on-failure
./build/swmcu
```

Notes and portability guidance:

- Use the system Qt packages instead of `qt-cmake` from a Linux kit. On most
  BSDs the Qt 6 CMake config files live under `/usr/local/lib/cmake/Qt6` (or
  `/usr/pkg/lib/cmake/Qt6` on NetBSD, `/usr/local/lib/qt6/cmake` on OpenBSD
  depending on the package layout). Pass `-DCMAKE_PREFIX_PATH` accordingly.
- `SWMCU_ENABLE_3D=ON` requires Quick3D and ShaderTools. If the port/pkg does not
  provide Quick3D, configure with `-DSWMCU_ENABLE_3D=OFF`; the rest of the app
  builds and runs unchanged.
- Prefer the Ninja generator; Makefiles also work. `ccache` is supported through
  the usual `CMAKE_CXX_COMPILER_LAUNCHER=ccache`.
- C++20 support is required: use the system Clang (FreeBSD/OpenBSD/NetBSD) or
  GCC 11+ (illumos). Qt 6.8 itself is built with C++17, but the swmcu target
  uses C++20 language features.
- No Linux-only interfaces (systemd, `/proc`, eventfd, udev, XDG portals) are
  required by the application. Firmware import uses Qt's standard file dialogs.
- OpenGL: install Mesa or the vendor GL stack (FreeBSD `graphics/mesa-libs`,
  OpenBSD `graphics/mesa`, NetBSD `graphics/MesaLib`, illumos `mesa`). On
  Wayland-less BSD desktops, Qt uses the X11 platform plugin; set
  `QT_QPA_PLATFORM=xcb` when no Wayland compositor is running. On FreeBSD 14+
  with Wayland (`graphics/wayland`), the `wayland` platform plugin works as on
  Linux.
- Fonts: install at least DejaVu or Noto fonts (`x11-fonts/dejavu`,
  `fonts/noto`); Qt Quick Controls renders text with the system font stack.
- Icons/desktop integration: reuse `packaging/linux/swmcu.desktop` and
  `packaging/linux/org.swmcu.swmcu.metainfo.xml`, and install the icon under
  `${LOCALBASE}/share/icons/hicolor/512x512/apps/org.swmcu.swmcu.png`
  (`/usr/local` on FreeBSD/OpenBSD, `/usr/pkg` on NetBSD).

## FreeBSD

Packages (names verified for the ports tree at the time of writing; confirm with
`pkg search qt6` on your release):

```sh
pkg install qt6-base qt6-declarative qt6-quick3d cmake ninja pkgconf mesa-libs
# Optional for tests / tooling:
pkg install qt6-tools
```

Build:

```sh
cmake -S . -B build -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_PREFIX_PATH=/usr/local \
  -DSWMCU_ENABLE_3D=ON -DSWMCU_BUILD_TESTS=ON
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

A port skeleton is provided in `packaging/bsd/freebsd/Makefile`; it is a
starting point and must be checked against the current ports tree (Qt component
names and `USES` macros change between ports revisions).

## OpenBSD

```sh
pkg_add qt6-qtbase qt6-qtdeclarative qt6-qtquick3d cmake ninja meson
```

OpenBSD's Qt 6 is packaged under `x11/qt6/`; set
`-DCMAKE_PREFIX_PATH=/usr/local/lib/qt6/cmake` (or the path reported by
`pkg_info -L qt6-qtbase | grep Qt6Config.cmake`) if CMake cannot find Qt. If
`qt6-qtquick3d` is not available on your release, configure with
`-DSWMCU_ENABLE_3D=OFF`.

## NetBSD (pkgsrc)

```sh
pkg_add cmake ninja qt6-qtbase qt6-qtdeclarative qt6-qtquick3d
# or build from pkgsrc: cd pkgsrc/x11/qt6-qtbase && make install
```

Use `-DCMAKE_PREFIX_PATH=/usr/pkg` when configuring.

## Solaris / illumos (OpenIndiana, OmniOS, SmartOS)

Qt 6 and CMake are available from the distribution repositories or pkgsrc:

```sh
# OpenIndiana (example; package names vary by release):
pkg install developer/build/cmake developer/build/ninja library/qt6
```

Use GCC 11+ or Clang from the distribution. Build with the same CMake recipe and
`-DCMAKE_PREFIX_PATH=/usr` (or the Qt prefix reported by `pkg-config` /
`qtpaths6`). Notes:

- Ensure `libGL`/Mesa and a C++20-capable compiler are installed.
- On systems without Wayland, Qt uses the X11 plugin; set
  `QT_QPA_PLATFORM=xcb`.
- Solaris `/bin/sh` is not bash; the packaging scripts in `scripts/` target
  POSIX-like bash environments on Linux/macOS/BSD and are not needed for a
  source build on Solaris.

## Packaging metadata for BSDs

There is no CPack/AppImage support for BSD in this tree. If you package swmcu for
a BSD port, reuse the Linux desktop/metainfo files and install:

```text
${PREFIX}/bin/swmcu
${PREFIX}/share/applications/org.swmcu.swmcu.desktop
${PREFIX}/share/metainfo/org.swmcu.swmcu.metainfo.xml
${PREFIX}/share/icons/hicolor/512x512/apps/org.swmcu.swmcu.png
${PREFIX}/share/doc/swmcu/LICENSE
```

## Verification status

- Not validated in this environment: no BSD/illumos host was available. The
  package names above come from the FreeBSD ports tree (`devel/qt6-base`,
  `x11-toolkits/qt6-declarative`, `x11-toolkits/qt6-quick3d`) and general
  OpenBSD/pkgsrc/Solaris package naming; verify them on the target system.
- CI includes an optional, non-blocking FreeBSD job using `vmactions/freebsd-vm`
  to smoke-test the build and tests; see `.github/workflows/ci.yml`.
