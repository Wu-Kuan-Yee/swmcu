# Changelog

All notable changes to swmcu are documented in this file. The project follows
[Semantic Versioning](https://semver.org/) beginning with its public 1.0 release.

## [Unreleased]

### Fixed

- **Workbench interaction after zooming**: orbiting, panning, part selection,
  dragging and hover tooltips now keep working after a mouse-wheel or trackpad
  zoom. Qt can report pointer events that follow a scroll gesture with the
  TouchPad device; the workbench pointer handlers previously omitted
  `PointerDevice.TouchPad`, so they stopped matching after zooming.

## [1.0.0] — 2026-12-16

The first complete release of swmcu: a cross-platform MCU and electronics
simulator with a 3D workbench, real firmware execution, responsive layout,
32-language interface and packaging pipelines for desktop, mobile and web.

### Simulation

- **ARM Cortex-M core** (`ArmCpu`): Thumb-1 and practical Thumb-2 interpreter
  with deterministic cycle accounting, clean fault reporting and register debug
  state. Runs STM32F103 (Cortex-M3) and RP2040 (Cortex-M0+) firmware.
- **AVR core** (`AvrCpu`): ATmega328P interpreter with full flag semantics,
  data-space mapping, stack/call model, LPM/ELPM, multiply family and cycle
  accounting.
- **RISC-V core** (`RiscvCpu`): RV32IM + Zicsr interpreter with `mcycle`
  timing, traps and fault reporting; runs GD32VF103 firmware.
- **`Machine` board model**: memory maps for STM32F103 Blue Pill, RP2040 Pico
  (direct boot), GD32VF103 Longan Nano and Arduino Uno R3; GPIO, polled
  USART/UART, SysTick, RP2040 SIO/IO_BANK0/PADS_BANK0/ADC, STM32 ADC1, AVR ADC
  and data-space I/O.
- **Circuit solver**: union-find nets with strong/medium/weak drive
  propagation, resistors, buttons, short-circuit detection, analog sensor
  sources and live device evaluation.
- **Devices**: LED (five colors), RGB LED, active buzzer, push button,
  potentiometer, photoresistor module, temperature module, axial resistor,
  common-cathode 7-segment display, DC motor and servo.
- **Instruments**: auto-probed logic/analog traces, pin levels/voltages,
  telemetry (simulated time, cycles, speed, real-time factor, flash usage,
  short-circuit state), CPU registers and a serial console with TX/RX,
  timestamps, copy and clear.
- **Worker-thread execution** with 30 Hz snapshots, real-time pacing and Turbo
  mode.

### Firmware

- **Firmware parsers** for Intel HEX, raw BIN, ELF32 and UF2 with CRC32,
  flash-range validation, entry-point handling and translated errors.
- **Firmware Hub**: import via file dialog or drag-and-drop, validation against
  the active board, flash progress (erase/write/verify), built-in labs, imported
  firmware list and embedded project firmware references.
- **Bundled bare-metal demos** with sources, build scripts and committed Intel
  HEX images:
  - STM32 Blinky (`stm32-blinky`) — Cortex-M3, 72 MHz, LED/button/buzzer/ADC/UART.
  - Pico Blinky (`pico-blinky`) — Cortex-M0+, 133 MHz, SIO/UART/ADC/SysTick.
  - GD32 Blinky (`gd32-blinky`) — RV32I, 108 MHz, GPIO/USART0/mcycle.
  - Arduino Counter (`uno-counter`) — ATmega328P assembly, 16 MHz, GPIO/ADC0/USART0.
- **AVR assembler tooling** (`tools/avr_asm.py`): dependency-free two-pass
  assembler used to build the Uno demo deterministically.

### Workbench

- **3D workbench** (Qt Quick 3D): textured PCB boards, 3D part bodies, gold pin
  targets, procedural jumper-wire tubes (`WireGeometry`), solder beads, LEDs,
  glows, selection/hover highlights and a lit desk environment.
- **Interaction**: select, drag with snap-to-grid, rotate, duplicate, delete,
  wire, solder/desolder, erase, press-and-hold buttons, pan/orbit/zoom via mouse,
  trackpad, touch, stylus, keyboard and camera presets.
- **2D fallback workbench**: top-down canvas scene sharing the same tools and
  live device state, loaded automatically when built with
  `-DSWMCU_ENABLE_3D=OFF`.
- **Hardware library**: four boards and eleven parts/modules with pinouts,
  editable properties and illustrated glyphs.
- **Inspector**: part properties, live state, press-and-hold control, MCU pin
  monitor, board summary and wire/component actions.
- **Onboarding**: quick tips, pin tooltips, status strip, tool hints and an
  in-app Help page with mouse/touch/stylus/keyboard reference.

### Application and interface

- **Responsive layouts** for desktop, tablet and phone widths: three-column
  studio, slide-over drawers and bottom navigation.
- **Appearance**: Auto/Dark/Light theme following the system, five accent
  colors, 3D quality levels, grid/snap, reduced motion, Turbo mode, auto-run
  and serial timestamp preferences persisted in `QSettings`.
- **Localization**: complete catalogs for 32 languages with automatic system
  language detection and live switching; JSON catalogs with no `lrelease` step.
- **Project management**: `.swmcu` JSON projects, starter labs, blank projects,
  rename, save/save-as/open, unsaved-change guard, undo/redo, dirty indicator
  and window title integration.
- **Toasts, dialogs, tooltips** and a design system of shared QML components
  (icons, buttons, cards, inputs, toggles, segmented controls, sliders,
  waveform view, serial terminal, language picker).
- **Command-line options** for screenshots, initial page/size/theme/language/
  example, used for automated visual review.

### Platform and packaging

- **CMake** project with presets, Qt 6.8+ requirement, optional 3D, tests,
  install rules and CPack metadata.
- **Packaging sources and scripts** for macOS, Windows, Linux, BSD/illumos,
  Android, iOS/iPadOS, HarmonyOS NEXT and WebAssembly; app icons, manifests,
  entitlements, launch screen, desktop entry, AppStream metadata, Flatpak
  manifest, NSIS script and web shell/server.
- **Built and verified packaging outputs** on the development host with Qt
  6.8.3: a debug Android arm64-v8a APK with Quick3D (manifest badging and
  `apksigner` verified), an iOS arm64 device app with 3D packaged as unsigned
  `.ipa`/`.zip`, an iOS simulator x86_64 build, and a macOS deployment package.
  The Android manifest no longer references Qt's removed `NormalTheme`; the iOS
  script gained a Ninja build path, platform metadata injection and unsigned
  IPA output.
- **GitHub Actions** workflows for desktop builds/tests, Android, WebAssembly,
  release packaging and gated iOS/HarmonyOS jobs.
- **Documentation**: README, building guide, packaging guide, platform matrix,
  architecture, firmware/register guide, i18n guide and contribution guide.

### Tests

- `test_arm_cpu`, `test_avr_cpu`, `test_riscv_cpu` + `test_riscv_firmware`.
- `test_firmware` (formats, checksums, ranges, malformed input, CRC32).
- `test_integration` (all four starter labs on the real `Machine`, button/
  buzzer/ADC/traces/boot banner and fault handling).
- `test_catalog_i18n` (pin mappings incl. AREF regression, parts, manifests,
  32-language key/placeholder parity).

### Known limitations

- Deterministic instruction interpreters rather than cycle-accurate silicon;
  no interrupt/exception delivery, no RP2040 boot ROM/dual core, no RISC-V
  C/A/F extensions.
- Behavioural electrical model, not SPICE.
- Firmware runs from flash with polled peripherals; RTOS-level timing and DMA
  are not modelled.
- Store-ready APK/IPA/HAP/WebAssembly bundles require the corresponding Qt kit,
  SDK and signing credentials; debug Android APK and unsigned iOS device
  `.ipa`/`.zip` were built locally, while signed store packages, HarmonyOS
  `.hap` and WebAssembly remain CI/target-SDK outputs (see `docs/PACKAGING.md`).
