# Firmware and MCU models

This guide describes the MCU models in swmcu, the register maps firmware can
use, the supported firmware formats, the bundled demo firmware, and how to
build or add your own firmware.

The simulator models enough of each MCU to run real bare-metal programs:
booting from flash, executing instructions, memory-mapped GPIO, polled serial
output/input, SysTick or cycle-counter timing, and ADC reads. It does not model
clocks, interrupts, DMA, flash programming registers, or analog electrical
characteristics. See [Limitations](#limitations) at the end.

## Firmware image formats

Firmware is imported in the Firmware Hub (file picker or drag-and-drop) or
resolved from a project file. `src/sim/firmware.cpp` validates every image
against the current board's flash base and size before it can be flashed.

| Format | Extensions | Behaviour |
| --- | --- | --- |
| **Intel HEX** | `.hex`, `.ihex` | Record types 00 (data), 01 (EOF), 02 (extended segment), 03 (start segment), 04 (extended linear), 05 (start linear). Checksums verified; contiguous segments merged. Addresses are absolute and must fit the target flash. |
| **Raw binary** | `.bin`, `.raw` | Loaded at the target board's flash base (or an explicit load address passed to `parseFirmware`). The whole file must fit flash. |
| **ELF32** | `.elf` | Little-endian ELF32; all `PT_LOAD` segments that fall inside flash are loaded. RAM-only segments are ignored. Entry point is recorded; reset still uses the board vector table/boot address. |
| **UF2** | `.uf2` | 512-byte blocks with start/end magic, target address, payload size and flags; blocks marked "not main flash" are skipped. Ideal for RP2040 tooling. Target addresses must fit the board flash. |

Unknown extensions are sniffed: ELF magic, UF2 block magic, a leading `:` (HEX),
otherwise raw binary. Invalid images produce a translated error key plus a
technical detail (for example `firmware.error.out_of_range`, line number or
block number). The Firmware Hub shows size, CRC32, load address, entry point and
target board for every image.

Bundled firmware manifest: [`firmware/manifest.json`](../firmware/manifest.json).
Built-in demos are validated at startup and can be re-flashed at any time.

## Flashing flow

`FirmwareController::flashSelected` runs a short, visible sequence —
`erasing → writing → verifying → done` — then emits the parsed image and
reference. `AppBackend` updates the project firmware reference and asks
`SimulationController` to load and run the image, which resets the CPU and
peripherals. If a built-in image targets a different board than the current
project, choosing **Flash & run** (or **Open demo**) loads that board's starter
lab, wiring included. If the image is invalid for the current board, flashing
is refused before the progress animation starts.

## Board models

### STM32F103C8T6 — Blue Pill (ARM Cortex-M3, 72 MHz)

- Flash `0x08000000` (64 KiB), SRAM `0x20000000` (20 KiB).
- Reset vector at `0x08000000`: word 0 = initial SP, word 1 = reset handler | 1.
- SysTick `0xE000E010`: `CTRL` (bit 0 ENABLE, bit 2 CLKSOURCE, bit 16 COUNTFLAG
  read-only), `LOAD`, `VAL`, `CALIB`. Reading `CTRL` sets COUNTFLAG when the
  counter has wrapped and clears it. Delay 1 ms: `LOAD = 71999`, `VAL = 0`,
  `CTRL = 5`, then poll `CTRL & 0x10000`.
- GPIOA `0x40010800`, GPIOB `0x40010C00`, GPIOC `0x40011000`: `CRL` (pins 0–7),
  `CRH` (pins 8–15), `IDR`, `ODR`, `BSRR` (low 16 set, high 16 reset), `BRR`
  (reset). 4 bits per pin: MODE[1:0] (`00` input, `01`/`10`/`11` output),
  CNF[3:2] (input: `00` analog, `01` floating, `10` pull-up/down; output: `00`
  push-pull, `01` open-drain, AF modes left floating for GPIO). Pull direction
  follows the ODR bit (1 = pull-up). Output push-pull 50 MHz = nibble `0x3`.
- USART1 `0x40013800`: `SR` (TXE bit 7, TC bit 6, RXNE bit 5), `DR` (write
  transmits; read receives when RXNE), `BRR`, `CR1`. TXE/TC are always ready;
  RXNE reflects bytes sent from the serial console. USART registers are wired
  straight to the console, so no external pins are needed.
- ADC1 `0x40012400`: `SR` (EOC bit 1), `CR2` (ADON bit 0, SWSTART bit 22),
  `SQR3` (SQ1 bits 4:0), `DR` (12-bit, cleared EOC on read). Writing
  `ADON | SWSTART` converts the selected channel immediately: channels 0–7 map
  to PA0–PA7. `0`–`4095` corresponds to `0`–`3.3 V`; reading `DR` clears EOC.
- RCC writes are ignored; peripherals are always clocked. No AF setup is needed
  for USART1.

Demo pins: PA5 LED (active high via 330 Ω), PA0 button to GND (internal
pull-up, pressed = 0), PB8 active buzzer (active high), PA1 potentiometer wiper
(ADC1 channel 1, VCC to 3V3, GND to GND), optional PC13 onboard LED.

### GD32VF103C8T6 — Longan Nano (RISC-V RV32I, 108 MHz)

- Flash `0x08000000` (128 KiB), SRAM `0x20000000` (32 KiB); boot PC is
  `0x08000000` and the demo places its jump vector table there.
- RCU writes are ignored.
- GPIOA `0x40010800`, GPIOB `0x40010C00`, GPIOC `0x40011000`: `CTL0` (pins 0–7),
  `CTL1` (pins 8–15), `ISTAT`, `OCTL`, `BOP` (set), `BC` (clear). 4 bits/pin:
  MODE[1:0] = `00` input, `01`/`10`/`11` output; CTL[3:2] = `00` push-pull,
  `01` open-drain, `10` pull-up/down for inputs. Input pull-up is selected by
  the `OCTL` bit (1 = pull-up, 0 = pull-down). Push-pull 50 MHz = nibble `0x3`.
- USART0 `0x40013800`: `STAT` (TBE bit 7, TC bit 6, RBNE bit 5), `DATA` (write
  TX; read RX), `BAUD`, `CTL0`, `CTL1`. Like STM32, USART0 is attached to the
  console directly.
- No ADC model on this board; `mcycle`/`mcycleh` CSRs provide timing
  (read them with `csrr`; writes are ignored). The demo reads a 64-bit cycle
  count and converts deltas at 108 MHz.

Demo pins: PA5 LED (via 330 Ω to GND), PA0 button (pull-up, pressed = 0), PB8
active buzzer. Serial: USART0.

### RP2040 — Raspberry Pi Pico (ARM Cortex-M0+, 133 MHz, direct boot)

- Flash `0x10000000` (2 MiB), SRAM `0x20000000` (264 KiB). swmcu uses a
  **direct-boot model**: the vector table lives at `0x10000000` and the core
  resets from it. The real RP2040 boot ROM is not simulated; UF2 images with
  target addresses at `0x10000000` work directly.
- SIO `0xD0000000`: `GPIO_IN` `0x04`, `GPIO_OUT` `0x10`, `OUT_SET` `0x14`,
  `OUT_CLR` `0x18`, `OUT_XOR` `0x1C`, `GPIO_OE` `0x20`, `OE_SET` `0x24`,
  `OE_CLR` `0x28`, `OE_XOR` `0x2C`. GPIO 0–29.
- IO_BANK0 `0x40014000`: `GPIOx_CTRL` at `0x04 + 8*x`; FUNCSEL bits 4:0 must be
  `5` (SIO) for GPIO output to drive the pad.
- PADS_BANK0 `0x4001C000`: `PAD[x]` at `0x04 + 4*x`. PUE bit 3 enables a
  pull-up, PDE bit 2 a pull-down, OD bit 7 an open-drain pad. Inputs read the
  physical pad level; the demo sets PUE for the button.
- UART0 `0x40034000`: `DR` `0x00` (write TX, read RX), `FR` `0x18` (TXFF bit 5
  = always 0, RXFE bit 4, BUSY bit 3), `IBRD`, `FBRD`, `LCR_H`, `CR` `0x30`.
  Write `CR = 0x301` (UARTEN | TXE | RXE), poll `FR & 0x20 == 0`, then write
  `DR`.
- ADC `0x4004C000`: `CS` `0x00` (EN bit 0, START_ONCE bit 3, READY bit 8,
  AINSEL bits 12–14), `RESULT` `0x04`. Write `CS = EN | START_ONCE | (channel
  << 12)`, poll READY, read 12-bit `RESULT`. ADC0/1/2 map to GP26/27/28.
- SysTick is the standard ARM block at `0xE000E010` (133 MHz: `LOAD = 132999`
  for 1 ms).

Demo pins: GP15 LED (via 330 Ω), GP14 button to GND (pad pull-up), GP13 active
buzzer, GP26 potentiometer (ADC0), UART0 for serial.

### ATmega328P — Arduino Uno R3 (AVR, 16 MHz)

- Flash 32 KiB, word-addressed PC (byte address = PC × 2). SRAM 2 KiB at data
  `0x0100–0x08FF`; R0–R31 at `0x00–0x1F`, standard I/O `0x20–0x5F`, extended
  I/O `0x60–0xFF`. Stack starts at `0x08FF`.
- Ports: `PINB 0x23`, `DDRB 0x24`, `PORTB 0x25`; `PINC 0x26`, `DDRC 0x27`,
  `PORTC 0x28`; `PIND 0x29`, `DDRD 0x2A`, `PORTD 0x2B` (data addresses).
  Setting a DDR bit makes the pin an output; with DDR = 0, a PORT bit enables
  the internal pull-up. Writing 1 to a PIN register toggles PORT.
- USART0: `UCSR0A 0xC0` (UDRE bit 5, RXC bit 7), `UCSR0B 0xC1`, `UCSR0C 0xC2`,
  `UBRR0L 0xC4`, `UBRR0H 0xC5`, `UDR0 0xC6`. Configure `UCSR0B = 0x18`
  (TXEN | RXEN), `UCSR0C = 0x06`; poll UDRE before writing `UDR0`; poll RXC
  before reading `UDR0`.
- ADC: `ADCL 0x78`, `ADCH 0x79`, `ADCSRA 0x7A` (ADEN bit 7, ADSC bit 6, ADIF
  bit 4), `ADMUX 0x7C`. Write `ADMUX = channel`, then `ADCSRA = ADEN | ADSC |
  prescaler`; the conversion completes immediately, sets ADIF and clears ADSC.
  Read `ADCL` then `ADCH` for a right-adjusted 10-bit value (`0–1023` =
  `0–3.3 V`); reading `ADCL` clears ADIF. Channels 0–5 are A0–A5 (PC0–PC5).
- No interrupt controller, timers or watchdog model; the demo delays with a
  calibrated assembly loop and polls everything.

Demo pins: D9 = PB1 (LED via 330 Ω), D13 = PB5 (onboard LED), D2 = PD2
(button to GND, internal pull-up), D8 = PB0 (active buzzer), A0 = PC0
(potentiometer wiper, 3V3/GND wired). USART0 for serial.

## Bundled demos

| Firmware id | Board | Source | Toolchain | Image size |
| --- | --- | --- | --- | --- |
| `stm32-blinky` | STM32F103 Blue Pill | `firmware/demos/stm32-blinky/` (`main.c`, `startup.s`, `stm32f103c8.ld`) | `arm-none-eabi-gcc` | 1296 bytes |
| `pico-blinky` | RP2040 Pico | `firmware/demos/pico-blinky/` (`main.c`, `startup.s`, `rp2040.ld`) | `arm-none-eabi-gcc` | 1244 bytes |
| `gd32-blinky` | GD32VF103 Longan Nano | `firmware/demos/gd32-blinky/` (`main.c`, `crt0.S`, `linker.ld`) | `riscv64-elf-gcc` | 3788 bytes |
| `uno-counter` | Arduino Uno R3 | `firmware/demos/uno-counter/` (`main.S`, `tools/avr_asm.py`) | bundled Python assembler | 787 bytes |

Each directory contains a README with the exact wiring, behaviour, memory
layout, register usage, build command and known limitations, plus a `build.sh`
that puts the toolchain on `PATH` (override with `CROSS_COMPILE`). The committed
`firmware.hex` images are the source of truth for the built-in labs; rebuilding
with the documented toolchain reproduces them.

Common behaviour across the demos:

- print a boot banner and periodic status lines over UART;
- blink the LED at a rate that follows the potentiometer (1200 ms down to
  ~120 ms full-scale);
- while the button is held, force the LED on, sound the buzzer and print a
  press event; print a release event and resume blinking on release;
- poll the button frequently and debounce it in firmware (the STM32/Pico/GD32
  demos debounce 20 ms, Uno 15 ms);
- echo bytes sent from the serial console, and answer `?` with a status line in
  the STM32, Pico, GD32 and Uno demos (where implemented).

The serial console's send line (and the `Sim` `sendSerial` API) feeds the UART
RX path, so interactive echo can be tested without hardware.

## Building firmware

```bash
# STM32 and Pico (arm-none-eabi-gcc + objcopy on PATH)
./firmware/demos/stm32-blinky/build.sh
./firmware/demos/pico-blinky/build.sh

# GD32 (riscv64-elf-gcc on PATH)
./firmware/demos/gd32-blinky/build.sh

# Arduino Uno (Python 3 only; uses tools/avr_asm.py)
./firmware/demos/uno-counter/build.sh
```

Build products other than the committed `firmware.hex` go to each demo's
`build/` directory, which is ignored by Git. The scripts are relocatable and do
not contain host-specific paths; `CROSS_COMPILE` can point at a toolchain prefix
in another location.

The Uno demo is written in AVR assembly and assembled by
[`tools/avr_asm.py`](../tools/avr_asm.py), a self-contained two-pass assembler
with label expressions, `.org/.byte/.word/.ascii/.asciz/.zero/.align`, ATmega328P
I/O register resolution, and deterministic Intel HEX output. This avoids a hard
dependency on `avr-gcc` for building the demo while the AVR core itself is
tested against compiler-style code in `tests/test_avr_cpu.cpp`.

## Writing your own firmware

1. Target one of the four boards and respect its memory map above.
2. Build a raw binary, Intel HEX, ELF32 or UF2 image. The image must include the
   board's vector table or entry sequence at the flash base expected by the
   reset model:
   - STM32: vector table at `0x08000000` with initial SP and reset handler.
   - Pico: vector table at `0x10000000` (SP = `0x20040000` in the demo).
   - GD32: entry/vector table at `0x08000000`, stack in SRAM.
   - AVR: code starts at word 0.
3. Open **Firmware** → **Browse firmware…** (or drop the file) and press
   **Flash & run**. The image is validated against the current board's flash
   range. To target another board, load that board's starter lab or start a
   blank project for the board first.
4. Use the Monitor page to inspect UART output, auto-probed traces, pin levels
   and registers; use the Inspector to drive the button, potentiometer, light
   or temperature inputs.

### Requirements for firmware compatibility

- **ARM:** Thumb-1 and the documented Thumb-2 subset. GCC with
  `-mcpu=cortex-m3 -mthumb` or `-mcpu=cortex-m0plus -mthumb` works for normal
  code; unsupported instructions (table branches `TBB/TBH`, exclusive accesses,
  coprocessor ops, `SVC`/`BKPT`/`UDF`) fault with a clear message. No FPU.
- **AVR:** the ATmega328P instruction set used by `avr-gcc`; sleep halts and
  advances time; `SPM`/`DES` are unsupported.
- **RISC-V:** RV32I + RV32M + Zicsr (`mcycle`, `mcycleh`, `mstatus`, `mtvec`,
  `mepc`, `mcause`, `mtval`, `misa`, `mhartid`). Compressed (C), atomic (A) and
  floating-point (F/D) extensions are not implemented; ECALL/EBREAK fault.
- **No interrupts:** timers, USART RX and GPIO interrupts are not delivered.
  Poll status registers instead (all demos do).
- **No dynamic linking/libc runtime:** image loading is bare-metal; provide your
  own startup and avoid syscalls. Static data/BSS initialization is your
  startup's job.

## Limitations

- **Timing is approximate.** Cores count cycles deterministically (1 cycle for
  most instructions, extra for 32-bit Thumb-2, taken branches and memory
  accesses) but are not pipelined or cycle-accurate at the bus level. Real-time
  pacing is best-effort and the measured factor is shown in the UI; Turbo mode
  removes pacing.
- **Peripherals are behavioural.** Clock trees, prescalers, baud rates, setup
  times, DMA, flash controllers and power modes are not modelled. UART transfers
  are instantaneous; ADC conversions complete immediately; SysTick wraps are
  computed from elapsed cycles.
- **Interrupts/Exceptions** are out of scope for this release. ARM vector entry
  is not performed by hardware; RISC-V traps fault the core rather than vectoring.
- **Pico boot ROM and dual-core** are not modelled; direct boot from
  `0x10000000` is used, and only core 0 executes.
- **The electrical model is not SPICE.** Resistors, LEDs, buttons and sensors
  are logic-level behavioural models. See [ARCHITECTURE.md](ARCHITECTURE.md).
- **Onboard LEDs** are visual only where they share a header pin (PC13 on the
  Blue Pill, D13 on the Uno). Pico's onboard GP25 LED is not exposed in the
  header model; use an external LED on GP15 as the demo does.
- **Servo timing** is derived from GPIO edge timestamps quantised by simulation
  slices (~0.3°–45° steps depending on slice timing); treat the servo as a
  visual indicator rather than a calibrated actuator.
