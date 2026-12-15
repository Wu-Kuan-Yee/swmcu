# swmcu

**A cross-platform MCU and electronics simulator for the desktop, pocket and browser.**  
Design a circuit on a 3D workbench, wire and solder virtual components, flash real compiled firmware, and watch LEDs blink, buzzers sound and serial output stream in real time.

swmcu is built with **Qt 6, QML and C++20**. It runs on Windows, macOS, Linux, the BSD family, Solaris/illumos, Android, iOS/iPadOS, HarmonyOS NEXT, WebAssembly and embedded Qt targets from a single code base, and adapts to screens from a phone to a wide desktop.

[简体中文说明](README.zh-CN.md)

![swmcu workbench](docs/screenshots/workbench-dark.png)

## Highlights

- **3D virtual workbench** — orbit, pan and zoom around a lit electronics desk; pick components and pins in 3D, drag parts across the mat, and watch wires follow their pins. A 2D top-down fallback is built in for platforms or GPUs without Qt Quick 3D.
- **Four real MCU boards, three instruction-set families** — ARM Cortex-M3 (STM32F103 Blue Pill), ARM Cortex-M0+ (RP2040 Pico), AVR ATmega328P (Arduino Uno R3) and RISC-V RV32I (GD32VF103 Longan Nano). Each demo runs actual compiled firmware on the simulated core; nothing is faked at the UI layer.
- **Firmware hub** — import Intel HEX, raw BIN, ELF32 and UF2 images, validate them against the target's flash map, flash with progress, and run immediately. Built-in starter labs pair each board with tested bare-metal firmware and matching wiring.
- **Circuit assembly** — add parts and modules from the hardware library, rotate and duplicate them, run wires between any two pins, fasten joints with the Solder tool, and remove parts or wires with the Erase tool. Full undo/redo for edits.
- **Live devices and instruments** — LEDs, RGB LEDs, 7-segment displays, active buzzers, push buttons, potentiometers, photoresistors, temperature modules, DC motors and servos respond to the simulated electrical state. A serial console, logic/analog trace plot, pin monitor and CPU register view make firmware behaviour visible.
- **Polyglot interface** — 32 languages with automatic system-language detection and runtime switching (including right-to-left-ready layout primitives), Auto/Dark/Light themes, five accent colors, adjustable 3D quality and accessibility options.
- **Every input method** — mouse, trackpad, touch, stylus, keyboard shortcuts and on-screen controls. Pinch-to-zoom, two-finger pan, hover tooltips and keyboard camera navigation work together.
- **Responsive by design** — a three-column studio layout on wide screens, slide-over panels on tablets and a bottom-sheet + bottom-navigation layout on phones. The same QML runs on every target.
- **Cross-platform engineering** — CMake presets, CI for Linux/macOS/Windows, packaging pipelines for desktop, Android, iOS/iPadOS, HarmonyOS NEXT and WebAssembly, architecture-agnostic C++20 with no target-specific intrinsics, and docs for x86_64, Arm64, LoongArch64, RISC-V 64, BSD and Solaris-class systems.

| Firmware hub | Signal monitor |
| --- | --- |
| ![Firmware hub](docs/screenshots/firmware.png) | ![Signal monitor](docs/screenshots/monitor.png) |

| Hardware library | Settings (mobile layout) |
| --- | --- |
| ![Hardware library](docs/screenshots/library.png) | ![Settings on mobile](docs/screenshots/settings-mobile.png) |

More screens in [`docs/screenshots/`](docs/screenshots): light theme workbench, Arduino Uno starter lab, Chinese interface, mobile workbench, 2D fallback, help page and the 2D canvas.

| Light theme | Arduino Uno lab |
| --- | --- |
| ![Light theme workbench](docs/screenshots/workbench-light.png) | ![Arduino Uno lab](docs/screenshots/workbench-uno.png) |

| Chinese interface | Mobile workbench |
| --- | --- |
| ![Chinese workbench](docs/screenshots/workbench-zh.png) | ![Mobile workbench](docs/screenshots/workbench-mobile.png) |

| 2D fallback workbench | Help and shortcuts |
| --- | --- |
| ![2D fallback](docs/screenshots/workbench-2d.png) | ![Help page](docs/screenshots/help.png) |

## Quick start

### Requirements

- **Qt 6.8 or newer** with `Core`, `Gui`, `Qml`, `Quick`, `QuickControls2` and `QuickDialogs2`. For the 3D workbench also install `Quick3D` and `Quick3DHelpers` (the `qtquick3d` and `qtshadertools` modules in the Qt installer).
- **CMake 3.21+**, **Ninja**, and a C++20 compiler (Apple Clang 15+, GCC 11+, Clang 15+ or MSVC 2022).
- Firmware demo rebuilds additionally need `arm-none-eabi-gcc` (STM32/Pico) or `riscv64-elf-gcc` (GD32); the AVR demo uses the bundled Python assembler. The prebuilt `.hex` images are committed, so building firmware is optional.

### Build and run

```bash
# Option A: CMake preset (set QT_ROOT to your Qt 6.8+ prefix if CMake cannot find Qt)
QT_ROOT=/path/to/Qt/6.8.3/gcc_64 cmake --preset desktop
cmake --build --preset desktop
ctest --preset desktop
./build/desktop/swmcu            # or open build/desktop/swmcu.app on macOS

# Option B: plain CMake
cmake -S . -B build -G Ninja -DCMAKE_PREFIX_PATH=/path/to/Qt/6.8.3/gcc_64
cmake --build build
ctest --test-dir build --output-on-failure
```

Additional options:

| Option | Default | Effect |
| --- | --- | --- |
| `SWMCU_ENABLE_3D` | `ON` | Build the Qt Quick 3D workbench. Set to `OFF` to build the 2D fallback only (smaller dependency set, useful for WebAssembly/embedded targets). |
| `SWMCU_BUILD_TESTS` | `ON` | Build the CTest suite. |

More detail — prerequisites per OS, platform notes, troubleshooting and cross-architecture builds — is in [docs/BUILDING.md](docs/BUILDING.md) and [docs/PLATFORMS.md](docs/PLATFORMS.md).

## Using swmcu

The starter project (STM32 Blinky Lab) loads and runs immediately: an LED blinks, a buzzer is wired to PB8, a push button is connected to PA0 and a potentiometer feeds ADC channel 1.

1. **Workbench** — drag empty space to orbit, right-drag or Shift+drag to pan, scroll or pinch to zoom. The tool palette on the left switches between **Select**, **Wire**, **Solder** and **Erase**. Select a part or wire to open the Inspector; drag a part to move it; hold a push button with the pointer to press it. Toggle **Snap** in the status strip to align parts to a 0.25 cm grid.
2. **Wire and solder** — choose **Wire**, click a pin on the MCU board and then a pin on a component (or vice versa). Wires are live immediately. Choose **Solder** and click a wire or pin to add or remove a shiny solder bead; **Solder all** lives in the overflow menu.
3. **Flash firmware** — open **Firmware**, drop a `.hex`, `.bin`, `.elf` or `.uf2` file onto the import card (or browse). The image is parsed and checked against the current board's flash layout; press **Flash & run** to erase, write, verify and reset. Built-in labs are one click away.
4. **Observe** — open **Monitor** for the serial console (with optional simulated timestamps and a send line), auto-probed digital/analog traces, live pin levels, telemetry and CPU registers. On the workbench, the status strip shows simulated time, cycles, speed, real-time factor and short-circuit warnings.
5. **Customize** — open **Settings** for Auto/Dark/Light theme, accent color, language, grid/snap, 3D quality, Turbo mode, auto-run, timestamps and reduced motion. The top-bar sun/moon button toggles dark/light directly.

The Inspector exposes editable properties (LED color, resistor value, 7-segment color, potentiometer knob, light level, temperature), a press-and-hold button control, live values and — for the MCU board — firmware usage and the full pin monitor.

### Keyboard shortcuts

| Keys | Action |
| --- | --- |
| `←` `→` `↑` `↓` | Orbit the camera |
| `+` / `-` | Zoom in / out |
| `0` | Reset view |
| `1` `2` `3` `4` | Perspective / top / front / back views |
| `F` | Focus selection |
| `V` `W` `S` `E` | Select / wire / solder / erase tool |
| `R` | Rotate selected part 90° |
| `Delete` / `Backspace` | Delete selected part or wire |
| `Ctrl+D` | Duplicate selected part |
| `Esc` | Close drawer, cancel wiring, or clear selection |
| `F5` | Run / pause simulation |
| `Ctrl+R` | Reset MCU |
| `Ctrl+N` / `Ctrl+O` / `Ctrl+S` / `Ctrl+Shift+S` | New / open / save / save as project |
| `Ctrl+Z` / `Ctrl+Y` (or `Ctrl+Shift+Z`) | Undo / redo |
| `Ctrl+1`–`Ctrl+4` | Workbench / firmware / monitor / library |
| `Ctrl+,` / `F1` | Settings / help |

On macOS, use `Cmd` in place of `Ctrl` for the standard New/Open/Save/Undo/Redo/Preferences shortcuts. The in-app **Help** page has the same reference with touch and stylus gestures.

### Project files

Projects are portable UTF-8 JSON files with the `.swmcu` extension. They store the board, component positions, properties, wires (including solder and color), project name and a reference to the active firmware (a built-in id or embedded base64 image). Use the project chip in the top bar to rename, start a blank board, open/save, or load a starter lab. Unsaved changes are protected by a confirmation dialog, and the current project name and dirty state appear in the window title.

Starter projects live in [`examples/`](examples); the JSON schema is documented in [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md).

## Simulated hardware

| Board | MCU | Core | Clock | Flash | SRAM | Default lab |
| --- | --- | --- | --- | --- | --- | --- |
| STM32F103 Blue Pill | STM32F103C8T6 | ARM Cortex-M3 (Thumb-1 + Thumb-2) | 72 MHz | 64 KB | 20 KB | STM32 Blinky Lab |
| Arduino Uno R3 | ATmega328P | AVR 8-bit | 16 MHz | 32 KB | 2 KB | Arduino Counter Lab |
| GD32VF103 Longan Nano | GD32VF103C8T6 | RISC-V RV32IM + Zicsr | 108 MHz | 128 KB | 32 KB | GD32 Blinky Lab |
| Raspberry Pi Pico | RP2040 | ARM Cortex-M0+ | 133 MHz | 2 MB | 264 KB | Pico Blinky Lab |

The simulation covers memory-mapped GPIO, SysTick / `mcycle` timing, polled UART (wired to the serial console), ADC (STM32, AVR and RP2040), and the board power rails. The Pico uses a documented direct-boot model (no boot ROM); the CPU cores are interpreters with deterministic cycle accounting and clean fault reporting. Demo firmware is real bare-metal code: Cortex-M and RISC-V images are built with GCC, and the Arduino image is assembled with the bundled Python AVR assembler. See [docs/FIRMWARE.md](docs/FIRMWARE.md) for register models, build instructions and limitations.

### Parts and modules

**Output:** LED (5 colors), RGB LED, active buzzer, DC motor, servo.  
**Input:** push button, potentiometer, photoresistor module, temperature module.  
**Passive:** axial resistor (six standard values).  
**Display:** common-cathode 7-segment display with decimal point.

Parts are logical/behavioural models, not SPICE-level analog devices: resistors act as conductive links and current-limiting roles, LEDs and displays evaluate forward bias, buttons join their pins while pressed, sensors output a voltage on SIG, and the servo follows a 50 Hz PWM pulse. This is enough to build and debug embedded logic quickly and predictably; it is not an electrical sign-off tool.

### Firmware formats

- **Intel HEX** — absolute addresses, extended linear address records, start-address records, checksum verification.
- **Raw BIN** — loads at the target board's flash base (or an explicit load address through the API).
- **ELF32** (little-endian) — loadable flash segments and entry point; RAM-only segments are ignored.
- **UF2** — 512-byte blocks, target addresses, family IDs, and block magic validation; perfect for RP2040 workflows.

Images that fall outside the target's flash range, have bad checksums, or fail structural validation are rejected with a clear message before flashing. See [docs/FIRMWARE.md](docs/FIRMWARE.md) for the format matrix and the built-in demo details.

## Localization

swmcu ships with complete catalogs for 32 languages: English, Беларуская, Català, Čeština, Dansk, Deutsch, Ελληνικά, Esperanto, Español, Suomi, Français, Magyar, Bahasa Indonesia, Italiano, 日本語, ქართული, 한국어, Nederlands, Norsk, Polski, Português, Português (Brasil), Română, Русский, Српски, Svenska, ไทย, Türkçe, Українська, Tiếng Việt, 简体中文 and 繁體中文.

The interface follows the system language on first launch, and every visible string can be changed at runtime from the language picker in the top bar or Settings. Translations are embedded JSON catalogs loaded through a custom `QTranslator`, so there is no dependency on external `.qm` files or `lrelease` at build time. The catalog contains 470+ keys, validated for key parity, placeholder integrity and non-empty values by the test suite. See [docs/I18N.md](docs/I18N.md) to add or improve a language.

## Cross-platform packaging

The repository includes packaging metadata, scripts and CI workflows for every target:

| Target | Output | Tooling and entry point |
| --- | --- | --- |
| macOS | `.app`, `.dmg` / `.zip` | `scripts/package-macos.sh` (macdeployqt, signing, notarization, DMG) |
| Windows | `.zip`, NSIS `.exe` | `scripts/package-windows.ps1`, `packaging/windows/swmcu.nsi` |
| Linux | `.tar.gz`, `.AppImage`, `.deb`, `.rpm`, Flatpak manifest | `scripts/package-linux.sh`, packaging files in `packaging/linux/` |
| FreeBSD / BSD / illumos | native packages / ports notes | `packaging/bsd/` |
| Android | `.apk` (debug), `.aab` / signed `.apk` | `scripts/package-android.sh`, `packaging/android/` |
| iOS / iPadOS | simulator app, unsigned or signed `.ipa` | `scripts/package-ios.sh`, `packaging/ios/` |
| HarmonyOS NEXT | `.hap` | `scripts/package-harmony.sh`, `packaging/harmony/` |
| WebAssembly | static bundle + local server | `scripts/package-web.sh`, `packaging/web/` |

GitHub Actions workflows in [`.github/workflows/`](.github/workflows) build desktop targets, Android and WebAssembly, with gated iOS and HarmonyOS jobs. Every script supports environment-variable configuration and documents signing inputs. The exact verified status of each pipeline, prerequisites, and the few things that require a target SDK or signing credentials are listed in [docs/PACKAGING.md](docs/PACKAGING.md).

The 3D workbench is the default everywhere Qt Quick 3D is available. On targets without 3D, configure with `-DSWMCU_ENABLE_3D=OFF`; swmcu automatically loads the 2D workbench with the same tools, wiring and live device behaviour.

For architecture portability, the code has no target-specific intrinsics and uses Qt's platform abstractions. Build guidance for x86_64, Arm64, LoongArch64 and RISC-V 64 — plus BSD and Solaris-class hosts — is in [docs/PLATFORMS.md](docs/PLATFORMS.md).

## Architecture and repository layout

```
src/
  sim/        CPU cores (ARM Thumb, AVR, RISC-V), bus, firmware parsers, machine,
              peripherals, netlist solver, device models, traces
  model/      Board and part catalog (pinouts, properties, 3D metadata)
  app/        Controllers: project/editor, simulation worker, firmware hub,
              settings/theme/i18n, library, backend wiring
  scene/      WireGeometry: procedural 3D jumper-tube mesh for Qt Quick 3D
qml/
  Main.qml    Window, navigation, global shortcuts, dialogs, toasts
  components/ Design system: icons, buttons, cards, inputs, glyphs, waveform,
              serial terminal, board summary & pin monitor
  panels/     Parts library and inspector panels
  pages/      Workbench, Firmware, Monitor, Library, Settings, Help
  workbench/  3D scene, boards, parts, wires and interaction
  workbench2d/ 2D fallback scene with the same controller contract
firmware/     Demo firmware sources, build scripts and committed Intel HEX
examples/     Starter `.swmcu` projects and manifest
i18n/         Language list and 32 translation catalogs
resources/    Fonts, icons, PCB and desk textures, licenses
tests/        CPU, firmware parser, integration, catalog/i18n tests
packaging/    Desktop/mobile/web/BSD packaging sources
scripts/      Packaging entry points
docs/         Building, packaging, platforms, architecture, firmware, i18n
tools/        AVR assembler used to build the Uno demo firmware
```

The simulation runs on a dedicated worker thread and publishes 30 Hz snapshots to QML, so the UI stays responsive while the core executes as fast as the host allows. See [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) for the threading model, electrical solver, project format and extension points.

## Testing and validation

```bash
ctest --test-dir build --output-on-failure
```

The CTest suite covers:

- **CPU cores** — hundreds of instruction, flag, fault and cycle checks for ARM Thumb-1/Thumb-2, AVR and RISC-V, including real firmware runs for STM32, Pico, GD32 and Arduino.
- **Firmware formats** — Intel HEX, BIN, ELF32 and UF2 parsing, checksums, range checks and malformed inputs.
- **End-to-end integration** — every starter lab is loaded into the real `Machine` with its firmware and exercised: boot banners, LED blinking, button press, buzzer, potentiometer/ADC voltage, traces and clean fault handling.
- **Hardware catalog and localization** — pin mappings (including the AVR AREF regression), part properties, starter/manifest keys, and full 32-language key/placeholder parity.

Local validation for this release includes native macOS release builds, all unit/integration tests passing, interactive checks of the workbench, firmware import/flash, monitor and settings pages, dark/light and desktop/mobile layouts, and the 2D fallback build. With Qt 6.8.3 kits added locally, real packaging outputs were also built: a **debug Android APK** (arm64-v8a with Quick3D, 35 MB, `aapt2` badging and `apksigner` verified), an **iOS arm64 device app** with 3D, packaged as an **unsigned `.ipa`** and `.zip` (22 MB; signing/provisioning are required before device installation), an **iOS simulator x86_64 build**, and the macOS `.app` plus deployment package. Release-signed Android packages, signed iOS IPAs, HarmonyOS `.hap` and WebAssembly bundles require the respective signing credentials/kits; see [docs/PACKAGING.md](docs/PACKAGING.md) for the complete verified/unverified matrix.

## Known limitations

- The cores are deterministic interpreters, not cycle-accurate silicon models. Interrupt delivery is not implemented; the demo firmware polls all peripherals. ARM exception entry, AVR interrupts/timers, RP2040 boot ROM and dual-core operation, and RISC-V C/A/F extensions are out of scope for this release. See [docs/FIRMWARE.md](docs/FIRMWARE.md) for the exact instruction and peripheral coverage.
- The circuit solver is behavioural (strong/weak drive, resistors, buttons, diodes, analog sensor outputs). It does not model current, impedance, wire resistance or thermal effects, and it does not replace a SPICE simulator for analog design.
- Only the four bundled boards are present in the catalog; custom boards can be added in `src/model/catalog.cpp` without touching the UI.
- Mobile outputs: a debug Android APK and an unsigned iOS arm64 device `.ipa`/`.zip` are built locally by the packaging scripts (not committed to Git; outputs go to `dist/`). Store-ready signed APK/AAB, signed IPA, HarmonyOS `.hap` and WebAssembly bundles still require the corresponding Qt kits, SDKs, signing credentials and CI runners; `scripts/package-*.sh` and the workflows produce them in those environments. The Qt 6.8 iOS simulator build is x86_64 and therefore needs the universal iOS platform runtime (Rosetta) on Apple Silicon; physical-device and App Store testing were not possible without an Apple signing team/profile.
- The 3D workbench requires OpenGL ES 3 / Metal / D3D11 / WebGL2-class graphics. Use `SWMCU_ENABLE_3D=OFF` for the 2D fallback on constrained targets.

## Contributing

Contributions are welcome: new boards and parts, additional cores and peripherals, translations, packaging improvements and documentation fixes. Start with [CONTRIBUTING.md](CONTRIBUTING.md) and [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md). All commits use clear English messages; keep changes focused and run `ctest` before opening a pull request.

## License and credits

swmcu is released under the [MIT License](LICENSE).

- **Fonts:** [Space Grotesk](https://github.com/floriankarsten/space-grotesk) and [JetBrains Mono](https://www.jetbrains.com/lp/mono/) under the SIL Open Font License 1.1; [Material Symbols Rounded](https://fonts.google.com/icons) under the Apache License 2.0. License texts are in [`resources/fonts/`](resources/fonts).
- **Icons:** a subset of Material Symbols Rounded, mapped in `qml/components/IconMap.js`.
- **Board artwork:** PCB and desk textures are generated for this project and are part of the MIT-licensed source.
- **Demo firmware:** bare-metal code in [`firmware/demos/`](firmware/demos) is MIT-licensed and written specifically for this simulator; register maps follow the public documentation of the respective MCU families.
- Thanks to the Qt, QML and open-source hardware communities whose tools and documentation made this project practical.

---

*swmcu is an independent project and is not affiliated with STMicroelectronics, Microchip, Arduino, GigaDevice, Raspberry Pi or the Qt Company. Product names are used only to identify compatible hardware.*
