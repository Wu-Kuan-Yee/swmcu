# RP2040 Pico Blinky Demo

Demo firmware for the **RP2040 Pico** (`rp2040-pico`) in the swmcu simulator,
built for the Cortex-M0+ core. The image uses a direct-boot model: there is no
bootrom or second-stage bootloader, the vector table sits at the start of flash
(`0x10000000`), and the reset handler runs straight from `0x10000004`.

The firmware is bare-metal C built with `arm-none-eabi-gcc`, with no newlib, no
semihosting and no interrupts. It only uses the peripheral register model
implemented by the simulator.

## What it does

* Prints a boot banner and prompt on **UART0**:
  `RP2040 Pico ready @ 133 MHz`.
* Blinks the LED on **GP15** (active high). The full blink period follows the
  potentiometer on **GP26** (ADC0) from 120 ms to about 1200 ms.
* Reads the push button on **GP14** (pad pull-up, pressed reads 0). While the
  button is held down the LED is forced on and the active buzzer on **GP13** is
  driven high; press and release are reported on the serial port.
* Converts the potentiometer with **ADC0** every 50 ms and prints a status
  line about once per second with the raw sample, the voltage, the resulting
  blink period and the button/LED state.
* Echoes bytes received on UART0, so the serial console is interactive if the
  simulator's serial input is used. Nothing is echoed when no input is
  injected.

The main loop polls every 1 ms using SysTick, so a button press is debounced
and acted on within about 3 ms even during a long blink period.

Example serial output (with the potentiometer at mid-scale and then at 90%):

```text
RP2040 Pico ready @ 133 MHz
GP15 LED | GP14 button | GP13 buzzer | GP26 pot (ADC0)
> [BTN] pressed: LED held ON, buzzer ON
status: btn=DOWN led=ON  adc=2048 pot=1.65V blink=660ms
[BTN] released: resume blink, buzzer OFF
status: btn=up   led=OFF adc=2048 pot=1.65V blink=660ms
status: btn=up   led=OFF adc=3686 pot=2.96V blink=1091ms
```

All lines are plain ASCII terminated with CR/LF (`\r\n`).

## Wiring

The demo matches the `examples/pico-blinky.swmcu` project:

| MCU pin | Direction | External circuit | Function |
| --- | --- | --- | --- |
| GP15 | output, push-pull | 330 Ω resistor in series with LED to GND (LED anode to resistor, cathode to GND) | LED, high = on |
| GP14 | input, pull-up | push button to GND | pressed = 0 |
| GP13 | output, push-pull | active buzzer, `+` to GP13, `-` to GND | high = buzzer on |
| GP26 | analog input (ADC0) | potentiometer wiper; VCC = 3V3, GND = GND | ADC0 |
| GP0/GP1 | UART0 TX/RX | serial console | 115200 8N1, polled |

GPIO setup for the RP2040 is split across three blocks:

* `IO_BANK0` `GPIOx_CTRL` (`0x04 + 8*x`): `FUNCSEL = 5` routes GP13, GP14 and
  GP15 to the SIO block.
* `PADS_BANK0` pad registers (`0x04 + 4*x`): GP13 and GP15 are configured as
  push-pull outputs (no pulls, no open drain); GP14 enables the pull-up and
  input buffer (`PUE | IE = 0x48`), with pull-down and open drain cleared.
* `SIO` (`0xD0000000`): `GPIO_OE_SET` enables the output drivers for GP13 and
  GP15; `GPIO_OUT_SET` / `GPIO_OUT_CLR` drive them. `GPIO_IN` is read for the
  button.

## Behaviour and timing

* **Time base:** SysTick is configured for a 1 ms period at 133 MHz:
  `LOAD = 132999`, `VAL = 0`, `CTRL = 5` (ENABLE | CLKSOURCE, no interrupt).
  `CTRL` is polled for `COUNTFLAG` (bit 16).
* **Blink period:** `period_ms = 120 + (adc * 1080) >> 12`, which maps
  ADC 0..4095 to 120..1199 ms. The LED toggles every `period_ms / 2` ms, so
  the full on+off cycle is `period_ms`.
* **Button handling:** sampled every 1 ms and debounced for 3 consecutive
  samples. A press holds GP15 high and GP13 high and prints a message; a
  release turns the buzzer off, prints a message and resumes toggling.
* **Voltage display:** `millivolts = (adc * 3300) >> 12`, i.e. 4096 is used as
  the ADC full scale (0..4095 maps to 0..3299 mV). The value is printed as
  `X.YZ` V with two decimals.
* **ADC sampling:** GP26 is sampled every 50 ms. Each conversion writes
  `CS = (1 << 0) | (1 << 3) | (channel << 12)` (EN | START_ONCE | AINSEL),
  polls `CS` for READY (bit 8), and reads `RESULT` (12-bit).
* **Status report:** once per 1000 ms the firmware prints
  `status: btn=... led=... adc=... pot=...V blink=...ms`. The `btn`, `led` and
  `adc` fields are padded to a fixed width so lines stay aligned.

## Memory map and startup

* Flash: 2 MiB at `0x10000000`; SRAM: 264 KiB at `0x20000000`.
* The vector table starts at `0x10000000`:
  * word 0: initial stack pointer `0x20040000` (256 KiB, inside SRAM),
  * word 1: `Reset_Handler` with the Thumb bit set.
  * The remaining core exception vectors point at `Default_Handler`, which
    spins forever; the demo does not enable interrupts.
* `startup.s` copies `.data` from flash (`_sidata`) to SRAM (`_sdata`..`_edata`),
  clears `.bss` (`_sbss`..`_ebss`), calls `main()`, and parks in an infinite
  loop if `main()` ever returns. It only uses Thumb-1 instructions plus `BL`,
  which is the complete instruction set used by this Cortex-M0+ build.
* The linker script is `rp2040.ld`. The firmware has no `.data` content in this
  build; the startup copy loop is still included so the template is complete.

## Peripheral register model used

Only the registers listed below are touched. The simulator model does not
require clock, reset or pin-mux setup beyond the GPIO blocks described above.

* **SysTick** at `0xE000E010`: `CTRL` `0x00`, `LOAD` `0x04`, `VAL` `0x08`.
  Reading `CTRL` returns `COUNTFLAG` in bit 16 and clears it.
* **SIO** at `0xD0000000`: `GPIO_IN` `0x04`, `GPIO_OUT` `0x10`,
  `GPIO_OUT_SET` `0x14`, `GPIO_OUT_CLR` `0x18`, `GPIO_OUT_XOR` `0x1C`,
  `GPIO_OE` `0x20`, `GPIO_OE_SET` `0x24`, `GPIO_OE_CLR` `0x28`,
  `GPIO_OE_XOR` `0x2C`.
* **IO_BANK0** at `0x40014000`: `GPIOx_CTRL` at `0x04 + 8*x`; the firmware
  writes `5` (SIO).
* **PADS_BANK0** at `0x4001C000`: `GPIOx` pad at `0x04 + 4*x`; bits used are
  `PUE` bit 3, `PDE` bit 2, `IE` bit 6 and `OD` bit 7.
* **UART0** at `0x40034000`: `DR` `0x00`, `FR` `0x18` (TXFF bit 5, RXFE bit 4,
  BUSY bit 3), `IBRD` `0x24`, `FBRD` `0x28`, `LCR_H` `0x2C`, `CR` `0x30`.
  `CR` is written with `0x301` (UARTEN | TXE | RXE). TX polls `TXFF == 0` and
  writes `DR`. RX is polled once per millisecond (`RXFE == 0`) and echoed.
  `IBRD = 72`, `FBRD = 10` and `LCR_H = 0x70` are written for a 115200 8N1
  configuration at 133 MHz; the simulator's UART model does not need them.
* **ADC** at `0x4004C000`: `CS` `0x00` (EN bit 0, START_ONCE bit 3, READY
  bit 8, AINSEL bits 14:12), `RESULT` `0x04`. ADC channels are GP26 = 0,
  GP27 = 1, GP28 = 2; the demo uses channel 0.

No other peripherals, DMA, interrupts, PIO or timers are used.

## Build

Requirements: an `arm-none-eabi` GCC toolchain (`gcc`, `objcopy`, `size`) in
`PATH`. Set `CROSS_COMPILE` if your toolchain uses a different prefix.

```sh
./build.sh
```

The script compiles `startup.s` and `main.c` with
`-mcpu=cortex-m0plus -mthumb -Os -ffreestanding -fno-builtin -nostdlib`, links
with `rp2040.ld`, and writes:

* `build/firmware.elf` (ELF with debug symbols, ignored by git)
* `build/firmware.map` (linker map, ignored by git)
* `firmware.hex` (Intel HEX with absolute addresses starting at `0x10000000`,
  tracked in the repository)

The image occupies 1244 bytes of flash (`.text`; `.data` is empty) and uses
16 bytes of `.bss` for the small amount of mutable state (counters and cached
pin/ADC values).

## Limitations and notes

* **Direct boot only:** the image is not a UF2 and does not include a bootrom
  handshake or a second-stage bootloader. It assumes the simulator maps flash
  at `0x10000000` and starts the core from the vector table there, as the
  simulator's RP2040 model does.
* **Instruction set:** the firmware is compiled for Cortex-M0+ and contains
  only Thumb-1 instructions plus `BL` (no IT blocks, 32-bit loads/stores or
  Thumb-2 data processing). It avoids variable division, 64-bit arithmetic,
  floating point and large `switch` tables, so no libgcc helpers or
  Thumb-2-only encodings are needed.
* **Polling only:** there are no interrupt handlers. SysTick, UART0, button and
  ADC are all polled in the main loop. `WFI` is not used.
* **No newlib or semihosting:** the build is freestanding. Decimal output uses
  repeated subtraction instead of division routines, so no libgcc helper is
  needed and no `SVC`/`BKPT` instruction is emitted. The build targets
  Cortex-M0+ (Thumb-1 plus `BL`) and contains no Thumb-2-only instructions.
* **ADC approximation:** the display and blink scaling use `>> 12` (divide by
  4096) rather than dividing by 4095, which is simpler and avoids a division
  routine. At full scale this reads 3299 mV instead of 3300 mV. The
  potentiometer wiper voltage is converted as `adc = round(V / 3.3 * 4095)`.
* **Button bounce:** the 3 ms debounce is a simple counter; real switch bounce
  could require a longer window.
* **UART baud divisors:** `IBRD`/`FBRD`/`LCR_H` are written for completeness,
  but the simulator's UART0 model uses the register values only as stored
  state; serial output is a text stream.
* **RX echo:** echoing happens only when the simulator feeds bytes into the
  UART0 receive queue; otherwise `RXFE` stays set.

## Files

| File | Purpose |
| --- | --- |
| `main.c` | Demo application: drivers, state machine, serial output |
| `startup.s` | Vector table and reset handler |
| `rp2040.ld` | Linker script (flash `0x10000000` 2 MiB, SRAM `0x20000000` 264 KiB) |
| `build.sh` | Portable build script (toolchain from `PATH`) |
| `firmware.hex` | Prebuilt Intel HEX image for the simulator |
| `README.md` | This document |
