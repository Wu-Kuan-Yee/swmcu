# Architecture

swmcu is a single Qt 6 application that combines a deterministic MCU simulation
engine, a hardware/circuit model, a controller layer, and a responsive QML
front end (3D or 2D workbench). This document explains how the pieces fit
together and where to extend them.

## Design principles

1. **The simulation is real.** Firmware images are parsed, loaded into virtual
   flash and executed instruction by instruction by a CPU core interpreter.
   Peripherals are memory-mapped register blocks backed by the same bus the core
   uses. The UI only observes snapshots and sends commands.
2. **The engine never touches QML.** `src/sim/` and `src/model/` are Qt Core/Gui
   only and can be tested without a GUI or event loop. QML types and controllers
   live in `src/app/`, `qml/` and `src/scene/`.
3. **One source of truth per concern.** `ProjectController` owns the editable
   circuit and undo history; `FirmwareController` owns firmware bytes and flash
   progress; `SimulationController` owns the worker thread and telemetry;
   `ThemeController` and `AppController` own preferences and localization.
   `AppBackend` wires them together.
4. **The UI thread never blocks.** The simulator runs in a `std::thread`; the
   UI exchanges data through a mutex-protected command queue and a latest-value
   snapshot. The UI polls snapshots at ~30 Hz.
5. **3D and 2D share one contract.** `WorkbenchPage` loads either
   `qml/workbench/WorkbenchView.qml` or `qml/workbench2d/WorkbenchView.qml` and
   talks to both through the same `Editor`, `Sim` and `Theme` objects and the
   same camera functions.

## Layer map

```
┌──────────────────────────────────────────────────────────────────────────┐
│ QML: Main.qml, components/, panels/, pages/, workbench{2d}/              │
│      binds to Editor, Sim, Firmware, Library, Theme, App, Startup        │
└───────────────▲───────────────────────────────────────────────▲──────────┘
                │ properties / Q_INVOKABLE                     │ 30 Hz poll
┌───────────────┴───────────────────────────────┐   ┌───────────┴──────────┐
│ Controllers (src/app/)                        │   │ SimulationController │
│ ProjectController · FirmwareController        │   │  worker thread       │
│ LibraryController · ThemeController           │   │  ┌────────────────┐  │
│ AppController · AppBackend                    │   │  │ Machine        │  │
└───────────────┬───────────────────────────────┘   │  │ CPU + bus      │  │
                │ project JSON / firmware bytes     │  │ peripherals    │  │
                └───────────────────────────────────►│  │ netlist/devices│  │
                                                     │  └────────────────┘  │
                                                     └──────────────────────┘
┌──────────────────────────────────────────────┐
│ Model + simulation core (src/model, src/sim) │
│ Catalog · CPU cores · firmware parsers ·     │
│ Machine · electrical solver · traces         │
└──────────────────────────────────────────────┘
```

## Simulation core

### Bus and CPU cores

`src/sim/bus.h` defines the memory interface used by all cores:

- `read8/16/32`, `write8/16/32` with a monotonic cycle counter, so peripherals
  can compute elapsed time lazily without a per-cycle tick callback;
- `readProgram16/8` for AVR's separate flash address space;
- `isExecutable(address)` so cores can fault cleanly on unmapped fetch instead
  of executing zeros;
- `bootAddress()` for reset vector tables.

`src/sim/cpu.h` defines `CpuCore`: `reset`, `run(maxCycles)`, `pc`, `cycles`,
`halted`, `faulted`, `faultMessage`, `debugState`. Three implementations exist:

| File | Class | Architecture | Coverage |
| --- | --- | --- | --- |
| `cpu_arm.*` | `ArmCpu` | Cortex-M3 / Cortex-M0+ | Thumb-1 plus practical Thumb-2: MOVW/MOVT, 32-bit loads/stores and branches, IT blocks, bitfields, long multiply/divide, barriers, WFI; faults on unsupported encodings |
| `cpu_avr.*` | `AvrCpu` | ATmega328P | Full classic AVR instruction set used by compilers, flags, pointers, stack, skip instructions, LPM/ELPM, MUL family |
| `cpu_riscv.*` | `RiscvCpu` | RV32IM + Zicsr | RV32I base, RV32M multiply/divide, mcycle/mcycleh, basic traps, WFI |

Cores are deterministic: cycles are approximate but stable, faults never throw,
and budget checks happen at instruction boundaries. See each header for the
exact cycle and fault contract.

### Machine

`src/sim/machine.h` is the complete board: CPU core, flash, SRAM, MCU
peripherals, circuit netlist, devices and probes. It implements `Bus` itself.

**Memory maps** (see [FIRMWARE.md](FIRMWARE.md) for register details):

| Board | Flash | SRAM | Peripherals |
| --- | --- | --- | --- |
| STM32F103 Blue Pill | `0x08000000`, 64 KiB | `0x20000000`, 20 KiB | GPIOA/B/C `0x40010800/0C00/11000`, USART1 `0x40013800`, ADC1 `0x40012400`, SysTick `0xE000E010` |
| GD32VF103 Longan Nano | `0x08000000`, 128 KiB | `0x20000000`, 32 KiB | GPIOA/B/C `0x40010800/0C00/11000`, USART0 `0x40013800`, SysTick (unused; `mcycle` used) |
| RP2040 Pico (direct boot) | `0x10000000`, 2 MiB | `0x20000000`, 264 KiB | SIO `0xD0000000`, IO_BANK0 `0x40014000`, PADS_BANK0 `0x4001C000`, UART0 `0x40034000`, ADC `0x4004C000`, SysTick |
| ATmega328P Uno | flash 32 KiB (word-addressed PC) | SRAM `0x0100`, 2 KiB | data-space I/O: PORTB/C/D, USART0 `0xC0–0xC6`, ADC `0x78–0x7C` |

Peripherals implemented behaviourally:

- **GPIO** — direction, push-pull/open-drain output, input pull-up/down, atomic
  set/clear registers (BSRR/BRR, BOP/BC, SIO SET/CLR/XOR, PIN-toggle on AVR),
  input readback reflecting the solved net level.
- **USART / UART** — polled TX to the serial console, RX from the console's
  send line, ready flags; no baud timing or interrupts.
- **SysTick** — ENABLE, LOAD, VAL, COUNTFLAG; 1 ms delays are built by polling
  COUNTFLAG.
- **ADC** — STM32 ADC1 (`SQR3`, `CR2.ADON|SWSTART`, `SR.EOC`, `DR`), RP2040
  ADC (`CS.EN|START_ONCE|AINSEL`, `READY`, `RESULT`), AVR ADC (`ADMUX`,
  `ADCSRA`, `ADCL/ADCH`); conversions sample the analog voltage of the mapped
  pin's solved net.
- **RP2040 pads / IO_BANK0** — FUNCSEL must be 5 (SIO) for GPIO output; pad
  pull-up/pull-down bits feed the electrical solver; open-drain is honoured.

**Firmware loading.** `src/sim/firmware.*` parses Intel HEX, raw BIN, ELF32 and
UF2 into address-labelled segments, validates them against the board flash
layout and reports translated error keys. `Machine::loadFirmware` erases flash
to `0xFF`, writes segments, then resets the machine.

**Faults.** A core fault is recorded with a descriptive message. The worker
stops running, publishes `state = "fault"`, and the UI shows a banner with the
message plus Reset and Firmware actions. No exception escapes the interpreter.

### Circuit model and electrical solver

The project JSON is decoded into components and wires:

- Every catalog pin of every component gets a node; wires union nodes into wire
  nets (union-find).
- Buttons contribute a strong conductive edge while pressed; resistors
  contribute a medium (current-limiting) edge; LEDs and segment displays are
  modelled as diodes for state evaluation rather than as conductive edges.
- The solver computes, for each net, a strength for high and low potentials
  (`3` = strong: power rail or MCU output; `2` = medium: through a resistor or
  button; `1` = weak: internal pull-up/down) using max–min propagation.
  - A direct strong high and strong low on the same net is a **short circuit**
    (reported in the status strip and telemetry).
  - A medium path loses to a strong direct drive, so a resistor to ground does
    not read as a short.
- Analog sources (potentiometer, photoresistor, temperature module) place a
  voltage on their `SIG` net. ADC reads prefer an analog source when no strong
  digital driver is present; otherwise they read 0 V or 3.3 V.
- Device states are derived from the solved nets: LED/RGB/7-segment forward
  bias, active buzzer, motor polarity/speed, servo pulse width (from GPIO edge
  timing), button state, and sensor values. The resulting `deviceStates` map is
  keyed by component id and published in snapshots.
- Board pin levels and voltages are published as `pinStates` and drive the pin
  monitor. Servo pulse widths use edge timestamps captured in `solveNets` on
  every GPIO output transition.
- The solver runs at every GPIO/config write, at button changes, after circuit
  updates and at the end of each simulation slice. At 72–133 MHz this is
  negligible compared with instruction execution.

**Traces.** After each circuit rebuild the machine auto-discovers probes: for
each LED/RGB/button/buzzer/motor/servo/7-segment/analog module it walks
resistor edges from the interesting pin and picks the connected MCU header pin.
Up to eight probes are kept; `sampleTraces()` shifts a 160-sample ring buffer
per probe (~5 seconds at the snapshot rate). The waveform UI renders digital
step traces and 0–3.3 V analog traces.

**Default demos.** Each starter `.swmcu` wires its board pins to the matching
firmware pins (for example STM32: PA5 → 330 Ω → LED → GND; PA0 → button → GND;
PB8 → buzzer → GND; 3V3/PA1/GND1 → potentiometer). All five parts are standard
catalog components, so the user can rewire or extend the circuit live.

## Worker thread and snapshots

`SimulationController` owns a `std::thread` and a `Machine` that is touched only
by that thread. The UI thread communicates via:

- **Commands** — `Configure`, `UpdateCircuit`, `LoadFirmware`, `Reset`, `Start`,
  `Pause`, `SetButton`, `SerialInput`, `SetTurbo`, `SetAutoRun`, `ClearSerial`.
  They are queued under a mutex and drained by the worker between slices.
- **Snapshots** — the latest immutable `Snapshot` (state, fault, telemetry,
  device/pin states, traces, serial delta, reset epoch) is written under the
  mutex and polled by `QTimer` at 33 ms.

Real-time pacing runs 1 ms simulated slices and sleeps to the wall-clock
deadline; Turbo mode uses 4 ms slices with no sleep to run as fast as the host
allows. The status strip/Monitor show the measured simulated clock and the
real-time factor. A reset or firmware load increments `resetEpoch`; the UI uses
it to clear serial output and traces at the right moment.

Serial bytes are accumulated into line entries with simulated timestamps (or
sent as TX lines from the console input). The console supports toggling
timestamps, copying and clearing.

## Controllers and QML

`AppBackend` connects:

- `ProjectController::projectLoaded` → adopt firmware reference in
  `FirmwareController`, then `SimulationController::loadProject`;
- `ProjectController::circuitChanged` → `SimulationController::updateCircuit`
  (live edits, including pot/light/temperature property changes);
- `ProjectController::buttonPressedChanged` → `SimulationController::setButtonPressed`;
- `FirmwareController::flashCompleted` → set the project firmware reference and
  load/run the image; built-in firmware for another board loads its starter lab;
- preference changes → worker turbo/auto-run/serial timestamp settings;
- errors → `AppController::notify` toasts.

QML context properties: `App`, `Theme`, `Library`, `Editor` (ProjectController),
`Firmware`, `Sim`, and `Startup` (initial page/size/example for CLI and
screenshots).

### ProjectController

- Owns `ComponentModel` and `WireModel` (`QAbstractListModel`) with roles for
  position, rotation, selection, props, and wire geometry/metadata.
- Keeps components/wires as the editable state; emits fine-grained data changes
  during drag and rebuilds wire endpoints from catalog pin positions on every
  move (matching the 3D/2D rotation convention).
- Undo/redo stores JSON circuit snapshots (max 80). Live slider edits coalesce
  into one undo entry via `beginLiveEdit`/`endLiveEdit`.
- Tools: `select`, `wire`, `solder`, `erase`; selection state; wire preview
  state (`wireStartKey`); pressed-button map; firmware reference; dirty flag.
- Exposes `componentsInfo()`, `pinsInfo()` and `wiresInfo()` for the 2D
  canvas/fallback and tests.
- Project serialization: `.swmcu` JSON, schema version 1. Built-in firmware is
  referenced as `{"builtin":"<id>"}`; imported/embedded firmware stores name,
  format, base64 data, load address and entry point. Starter labs live in
  `examples/` and are embedded in the executable.

### FirmwareController

- Loads built-in demo manifest and images from resources (`:/firmware/...`).
- Imports files by URL (file dialog or drag-and-drop), validates against the
  current board's flash layout, tracks metadata (format, size, CRC32, entry,
  load address), and keeps imported bytes for the session.
- Resolves a project's firmware reference on project load; adopts embedded
  images; updates the active item.
- Runs the flash progress state machine (`erasing → writing → verifying → done`)
  and emits `flashCompleted` (image, reference, board id) or a translated error.
- `items`/`activeItem` drive the Firmware Hub. Built-in images for another board
  offer "Open demo", which loads the matching starter project.

### Theme, App and localization

- `ThemeController` persists theme mode (auto/dark/light) and accent in
  `QSettings`, follows `QStyleHints::colorScheme()` in auto mode, and rebuilds a
  `QVariantMap` of semantic color tokens (`bg`, `canvas`, `surface`, `surfaceAlt`,
  `surfaceElevated`, `surfaceHover`, `border`, `borderStrong`, `text`,
  `textSecondary`, `textMuted`, `accent`, `accentHover`, `accentSoft`, `onAccent`,
  `danger`, `success`, `warning`, `info`, `shadow`, `overlay`, `scrim`, `desk`,
  `deskEdge`, `grid`, `wire`, `selection`, `glass`, `glow`).
- `AppController` persists language, 3D quality, grid/snap, Turbo, auto-run,
  serial timestamps and reduced motion; exposes app/Qt/platform info; provides
  toast, clipboard and URL helpers.
- Localization uses a custom `QTranslator` backed by flat JSON catalogs embedded
  in the executable. `qsTr("key")` in QML and `i18n::translateKey("key")` in C++
  both resolve through it; QML `LanguageChange`/`retranslate()` updates all
  bindings live. See [I18N.md](I18N.md).

## Workbench rendering

### 3D (`qml/workbench/`)

- `WorkbenchView.qml` hosts a `View3D` with a lit desk, boards, parts, wires,
  selection/hover overlays and the orbit/pan/zoom camera. It exposes
  `resetView()`, `setView(name)`, `zoomBy(factor)`, `orbitBy(yaw,pitch)` and
  `focusSelection()` to `WorkbenchPage`, which owns the surrounding toolbars,
  hints and navigation.
- Pickable objects carry `objectName`s (`comp:<id>`, `pin:<comp>:<pin>`,
  `wire:<id>`) resolved through `View3D.pick`. Interaction is tool-aware:
  select/drag/button-hold, wire, solder and erase; camera gestures work on empty
  space and with right/middle buttons, two-finger pan/pinch and wheel.
- `Board3D.qml` renders the textured PCB slab, MCU chip, headers, USB connector,
  passives and onboard LED; pin targets sit at catalog pin positions and wire
  endpoints land on them. `Part3D.qml` loads one body per part type
  (`parts/*Body.qml`) driven by model properties and live `Sim.deviceStates`.
- `WireGeometry` (`src/scene/wiregeometry.*`, registered as `Swmcu.Scene 1.0`)
  generates a smooth tube mesh along a Bezier arc in world space; `Wire3D.qml`
  binds start/end/radius/arch/seed, color, selection glow and solder beads.
  Soldered wires get metallic beads at both ends; selected wires are brighter.
- Camera presets: perspective, top, front, back, left, right. `--screenshot`
  captures the real window for visual regression checks.

### 2D fallback (`qml/workbench2d/WorkbenchView.qml`)

Used when `SWMCU_ENABLE_3D=OFF` (or on targets where 3D is undesirable). It
draws a top-down workbench on a `Canvas` using the same `componentsInfo`,
`pinsInfo` and `wiresInfo` data, with the same tool semantics: hit-testing
prioritizes pins for wire/solder, wires for select/solder/erase, then parts;
drag moves parts; empty drag pans; wheel zooms; keyboard arrows pan; all camera
functions exist. LED/button/buzzer/pot/7-segment/motor/servo and module states
are rendered live. It is deliberately dependency-free (no Qt Quick 3D) so it can
ship on low-end GPUs, software backends and WebAssembly with 3D disabled.

## Testing strategy

| Test | What it covers |
| --- | --- |
| `test_arm_cpu` | Thumb-1/Thumb-2 instructions, flags, faults, cycles, STM32 and Pico firmware on a mock bus |
| `test_avr_cpu` | ATmega328P instruction set, flags, data map, stack, cycles, faults |
| `test_riscv_cpu` (+ `test_riscv_firmware`) | RV32IM/Zicsr, faults, CSR behaviour, GD32 demo firmware |
| `test_firmware` | HEX/BIN/ELF32/UF2 parsing, checksums, ranges, malformed inputs, CRC32 |
| `test_integration` | All four starter labs on the real `Machine`: boot banner, LED blink, button/buzzer, pot/ADC live update, traces, flash metadata, clean fault on illegal opcode |
| `test_catalog_i18n` | Board pin mappings (incl. AREF regression), parts/properties, manifest/catalog keys, 32-language catalog parity and placeholder checks |

Tests run from the repository root (CTest sets `WORKING_DIRECTORY`). The test
executables link the `swmcu_sim` static library; GUI/packaging validation is
described in [PACKAGING.md](PACKAGING.md).

## Extending swmcu

- **New part:** add a `PartDef` in `src/model/catalog.cpp` (pins with local 3D
  positions, property schema), add a `PartKind` and device state evaluation in
  `machine.cpp`, add a `parts/*Body.qml` 3D body and a branch in `Part3D.qml`,
  add a `PartGlyph.qml` drawing case, and add `part.<id>.*` strings to
  `i18n/*.json` (starting with English). The library and inspector pick it up
  automatically.
- **New board:** add a `BoardDef` (memory map, clock, pin definitions, PCB
  texture and default project), implement its bus/profile in `Machine`, add a
  demo firmware and starter project, and extend the integration tests.
- **New peripheral:** add state and read/write handling in `Machine`'s
  peripheral dispatch, expose any needed pin mapping in the solver, and
  document its registers in [FIRMWARE.md](FIRMWARE.md).
- **New language:** create `i18n/<code>.json` with the same keys as `en.json`,
  add the language to `i18n/languages.json`, and run `ctest`; see
  [I18N.md](I18N.md).
- **New core:** implement `CpuCore` over `Bus`, add it to `createCore()` in
  `machine.cpp`, and add a standalone test harness.

## Project JSON

```json
{
  "schema": 1,
  "name": "STM32 Blinky Lab",
  "board": "stm32f103-bluepill",
  "firmware": { "builtin": "stm32-blinky" },
  "components": [
    { "id": "mcu", "partId": "stm32f103-bluepill", "board": true,
      "x": -3.2, "z": -0.4, "rotation": 0 },
    { "id": "res", "partId": "resistor", "x": 3.1, "z": -0.5, "rotation": 0,
      "props": { "resistance": "330" } }
  ],
  "wires": [
    { "id": "w1", "fromComponent": "mcu", "fromPin": "PA5",
      "toComponent": "res", "toPin": "A", "color": "#ef4444",
      "soldered": true }
  ]
}
```

- Coordinates are centimetres on the desk plane; `rotation` is yaw in degrees
  around the Y axis. Pin positions are derived from the catalog (never stored
  in the project), so pin geometry stays consistent across app versions.
- An imported firmware reference replaces `builtin` with
  `{ "name", "format", "data" (base64), "loadAddress", "entry", "hasEntry" }`.
- Older/newer optional fields are ignored; unknown parts/wires are skipped
  gracefully on load.

## Performance notes

- CPU cores are switch-based interpreters with direct byte-array flash/SRAM
  access and fast paths for aligned 32-bit instruction fetches.
- Device solving runs on GPIO changes and once per slice; circuits are small so
  this is sub-microsecond. Trace sampling happens at snapshot rate.
- The UI updates telemetry at 30 Hz independently of 3D render rate (60 fps vsync).
- Turbo mode removes real-time pacing; measured simulated throughput is shown in
  the Monitor page. Real-time mode paces 1 ms slices and reports the real-time
  factor achieved.
- 3D quality controls antialiasing, shadows and glow; the 2D fallback avoids
  Qt Quick 3D entirely for constrained targets.
