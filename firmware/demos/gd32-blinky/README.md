# GD32VF103 blinky demo

Bare-metal RV32I firmware for the GD32VF103C8T6 "Longan Nano" style board in
the swmcu simulator. It prints a boot banner on USART0, blinks LED PA5, polls
button PA0, drives an active buzzer on PB8 while the button is held, and emits
a status heartbeat every 400 ms. All timing comes from the RISC-V `mcycle`
counter; no libc, interrupts, timers or division instructions are used.

The image is built with a bare-metal RISC-V GCC (`-march=rv32i_zicsr -mabi=ilp32`),
linked at flash address `0x08000000`, and stored as Intel HEX in
[`firmware.hex`](firmware.hex).

## Files

| File | Purpose |
| --- | --- |
| `crt0.S` | 64-entry jump vector table at `0x08000000`, startup code (stack, `mtvec`, `.data` copy, `.bss` zeroing, `call main`, spin loop), default handler |
| `linker.ld` | Flash/SRAM layout, `.text`/`.rodata` at `0x08000000`, `.data` in SRAM with flash load image, `.bss`, `_estack = 0x20008000` |
| `gd32vf103.h` | Register map for RCU, GPIOA/GPIOB, USART0 and board pin assignments |
| `main.c` | Board setup, polled USART0, `mcycle` 1 ms scheduler, LED/button/buzzer state machine, tiny `memcpy`/`memset` |
| `build.sh` | Portable build script (toolchain from `PATH`, no host paths) |
| `firmware.hex` | Final Intel HEX image at `0x08000000` (tracked) |
| `build/` | Generated ELF, disassembly, map and binary (ignored by version control) |

## Wiring

The demo expects the default "Longan Nano" board pins:

| Function | Pin | Wiring |
| --- | --- | --- |
| LED | PA5 | PA5 -> LED anode, LED cathode -> 330 ohm resistor -> GND (active high) |
| Button | PA0 | PA0 -> button -> GND; internal pull-up on PA0 (pressed reads 0) |
| Buzzer | PB8 | PB8 -> active buzzer `+`, buzzer `-` -> GND (active high) |
| Serial | USART0 | 115200 baud, 8 data bits, no parity, 1 stop bit; RX and TX are polled |

On real GD32VF103 silicon USART0 uses PA9 (TX) and PA10 (RX); in the simulator
the USART0 register block is attached directly to the serial monitor, so no
wire is needed.

## Behaviour

* **Boot banner.** After reset the firmware initializes GPIO and USART0 and
  prints:

  ```
  GD32VF103 ready @ 108 MHz
  ```

  followed by two information lines describing the demo pins and serial
  settings.
* **Blinking.** In idle mode the LED toggles every 250 ms (2 Hz, 50 % duty).
* **Button.** PA0 is sampled once per millisecond and debounced for 20 ms.
  While the button is held:
  * the LED is forced on and the blink timer is suspended,
  * the buzzer is driven high,
  * a `button pressed: LED held ON, buzzer ON` line is printed.
  On release the buzzer is turned off, blinking restarts from the off phase,
  and a `button released: LED blinking, buzzer OFF` line is printed.
* **Heartbeat.** Every 400 ms the firmware prints a status line:

  ```
  [   400 ms] heartbeat 1: led=ON button=pressed buzzer=ON
  ```

* **Serial receive.** Characters received on USART0 are echoed back. Sending
  `?` prints an immediate status line:

  ```
  [  1700 ms] status: led=ON button=released buzzer=OFF heartbeats=4
  ```

Example output for a button press from 300 ms to 900 ms:

```
GD32VF103 ready @ 108 MHz
blinky demo: LED=PA5 (active high), button=PA0 (pull-up, pressed=0), buzzer=PB8
USART0 115200 8N1; hold the button to force the LED on and sound the buzzer
[   320 ms] button pressed: LED held ON, buzzer ON
[   400 ms] heartbeat 1: led=ON button=pressed buzzer=ON
[   800 ms] heartbeat 2: led=ON button=pressed buzzer=ON
[   920 ms] button released: LED blinking, buzzer OFF
[  1200 ms] heartbeat 3: led=ON button=released buzzer=OFF
[  1600 ms] heartbeat 4: led=OFF button=released buzzer=OFF
```

## Memory map and startup

The simulator's GD32VF103 model provides 128 KiB of flash at `0x08000000`,
32 KiB of SRAM at `0x20000000`, and an initial PC of `0x08000000`.

* `0x08000000`: vector table, 64 entries of 4-byte `jal` instructions. Entry 0
  jumps to `_start` (the reset entry executed by the simulator); entries 1-63
  jump to `default_handler`, a self-loop. Interrupts are not modeled or used,
  but the table and a valid `mtvec` keep the image sane on real hardware.
* `_start`: sets `sp = 0x20008000` (`_estack`), installs `mtvec =
  default_handler`, clears `mstatus.MIE`, copies `.data` from its flash load
  image at `_sidata` to SRAM, zeroes `.bss`, calls `main`, and spins if `main`
  returns.
* `.text` and `.rodata` are linked at `0x08000000`. `.data` has VMA
  `0x20000000` and LMA immediately after `.text`/`.rodata` in flash; `.bss`
  follows in SRAM. The demo keeps one initialized word in `.data` and one
  counter in `.bss` so the startup copy and zeroing loops are actually
  exercised.

## Peripheral model used

The simulator implements the following subset (see the top-level project
documentation for the full board model):

* **RCU** at `0x40021000`: `APB2EN` at `0x18`. The demo sets the GPIOA, GPIOB
  and USART0 enable bits; the simulator ignores clock gating.
* **GPIOA/GPIOB** at `0x40010800` / `0x40010C00`: `CTL0` (`0x00`, pins 0-7),
  `CTL1` (`0x04`, pins 8-15), `ISTAT` (`0x08`), `OCTL` (`0x0C`), `BOP`
  (`0x10`, write 1s to set `OCTL` bits), `BC` (`0x14`, write 1s to clear).
  Each pin uses a 4-bit nibble: `MODE[1:0]` (00 input, 01/10/11 output at
  10/2/50 MHz) and `CTL[3:2]` (output: 00 push-pull, 01 open-drain; input: 00
  analog, 01 floating, 10 pull-up/pull-down). With `MODE=00, CTL=10`, `OCTL`
  bit 1 selects pull-up, 0 pull-down.
  * PA5: nibble `0x3` at bits 20-23 of `CTL0` (push-pull output, 50 MHz).
  * PA0: nibble `0x8` at bits 0-3 of `CTL0` (input, pull-up/down) plus
    `OCTL` bit 0 set for pull-up.
  * PB8: nibble `0x3` at bits 0-3 of `CTL1` (push-pull output, 50 MHz).
  * LED and buzzer are switched with `BOP`/`BC`; the button is read from
    `ISTAT` bit 0 (low = pressed).
* **USART0** at `0x40013800`: `STAT` (`0x00`: TBE bit 7, TC bit 6, RBNE bit 5),
  `DATA` (`0x04`), `BAUD` (`0x08`), `CTL0` (`0x0C`: UE bit 13, TE bit 3, RE
  bit 2), `CTL1` (`0x10`). TX polls TBE then writes `DATA`; RX polls RBNE then
   reads `DATA`. The demo writes `BAUD = 937` (`108 MHz / 115200`, about 0.05 % error)
  and `CTL0 = UE | TE | RE`; the simulator ignores `BAUD`/`CTL1` and does not
  gate TX/RX on `CTL0`.
* **mcycle/mcycleh CSRs**: 64-bit core cycle counter. The demo reads `mcycle`
  (`csrr rd, mcycle`) and uses unsigned 32-bit deltas of 108000 cycles per
  millisecond (108 MHz core clock). Deltas are wrap-safe for any single step
  shorter than 2^32 cycles (about 39.8 s), so splitting `mcycle`/`mcycleh`
  reads is unnecessary.

The firmware uses `mcycle` for all delays: a 1 ms tick drives the debounce,
blink, heartbeat and button polling, so input response is independent of the
blink period.

## Building

Requirements: a bare-metal RISC-V GCC toolchain in `PATH` with the
`rv32i_zicsr`/`ilp32` multilib (for example `riscv64-elf-gcc` from the
standard RISC-V GNU toolchain). No host paths are embedded in the script.

```sh
cd firmware/demos/gd32-blinky
./build.sh
```

`build.sh` uses the prefix `riscv64-elf-` by default; override it with the
`CROSS_COMPILE` environment variable if the toolchain has a different prefix:

```sh
CROSS_COMPILE=riscv32-unknown-elf- ./build.sh
```

Compiler and linker flags:

```
-march=rv32i_zicsr -mabi=ilp32 -O2 -g -Wall -Wextra -Werror
-ffreestanding -fno-builtin -fno-common -fno-stack-protector
-fno-asynchronous-unwind-tables -fno-unwind-tables -msmall-data-limit=0 -mno-relax
-nostdlib -nostartfiles -T linker.ld -Wl,--no-relax -Wl,--build-id=none
```

The build is freestanding: `-nostdlib` is used without `-lgcc`, and the image
has no undefined symbols. The only C library functions provided are
`memcpy`/`memset` in `main.c`; decimal formatting is implemented with repeated
subtraction so no division helpers are needed. Linker relaxation and GP-relative
small-data addressing are disabled, so the generated code uses only RV32I
instructions and Zicsr CSR accesses.

Outputs:

* `firmware.hex`: Intel HEX image at `0x08000000`, LF line endings (copied to
  the demo directory and tracked).
* `build/firmware.elf`: ELF with symbols and debug info (ignored by version
  control).
* `build/firmware.dis`: disassembly with `-M no-aliases`, used for the
  instruction-set audit.
* `build/firmware.map`: linker map.

## Running in the simulator

1. Build or open the GD32VF103 Longan Nano project and load
   `firmware/demos/gd32-blinky/firmware.hex` as the firmware (the image starts
   at `0x08000000`, and the boot PC is the flash base).
2. Wire the LED, button and buzzer as described above.
3. Run. The serial monitor shows the boot banner and heartbeat lines. Pressing
   the button holds the LED on and sounds the buzzer; releasing restores the
   blink. Sending `?` from the serial monitor prints an immediate status line.

The firmware fits in 3788 bytes of flash (`0x08000000`-`0x08000ECB`), with
4 bytes of `.data` and 4 bytes of `.bss`. The stack starts at `0x20008000` and
the demo uses well under 1 KiB of SRAM.

## Validation

The image was validated against the `RiscvCpu` core in two ways:

1. **Standalone harness with a mock bus.** `tests/test_riscv_cpu.cpp` builds
   against Qt6::Core and `src/sim/cpu_riscv.cpp`. Its `--firmware` mode parses
   `firmware.hex`, models flash/SRAM, GPIOA/B, USART0, the RCU register and a
   button schedule (pressed from 300 ms to 900 ms), and runs the core for
   1700 ms of simulated time (183,600,001 cycles). It checks the boot banner,
   four heartbeat lines, the press/release messages with timestamps, LED and
   buzzer transitions (LED on at 250 ms, off at 920 ms, then on/off/on at
   1169/1419/1669 ms; buzzer on at 320 ms, off at 920 ms), the `?` status line
   and RX echo, the stack pointer and the PC. Result: 899 checks passed, no
   fault, no halt.
2. **Machine-layer run.** The same image was loaded through `parseFirmware`
   and run on the simulator's `Machine` with the `gd32vf103-longan` board and
   the wiring from `examples/gd32-blinky.swmcu` for 1700 ms, toggling the
   button from 300 ms to 900 ms. The serial output was byte-identical to the
   example above (529 bytes); the LED, buzzer and button device states matched
   at 100 ms, 600 ms, 1300 ms and 1500 ms, the `?` status line appeared on the
   serial input path, and no CPU fault was reported.

Instruction-set audit of the linked code region (`0x08000000`-`0x08000D03`):
only `addi`, `add`, `sub`, `and`, `or`, `xor`, `sltu`, `sltiu`, `xori`, `ori`,
`andi`, `lui`, `auipc`, `jal`, `jalr`, `beq`, `bne`, `bltu`, `bgeu`, `lw`, `lbu`,
`sw`, `sb`, `csrrs` (mcycle read), `csrrw` (mtvec) and `csrrci` (mstatus) appear.
There are no compressed (C), multiply/divide (M), atomic (A) or floating-point
instructions, and no `ecall`/`ebreak`. To reproduce the audit:

```sh
./build.sh
riscv64-elf-objdump -d -M no-aliases --start-address=0x08000000 \
    --stop-address=0x08000D04 build/firmware.elf
```

To reproduce the harness run, build the test executable from
`tests/test_riscv_cpu.cpp` and `src/sim/cpu_riscv.cpp` against `Qt6::Core` in a
directory outside the repository (the header comment in `tests/test_riscv_cpu.cpp`
describes the setup), then run from the checkout root:

```sh
path/to/test_riscv_cpu --firmware firmware/demos/gd32-blinky/firmware.hex
```

## Limitations and notes

* **Simulator memory map.** The demo targets the simulator's GD32VF103 model:
  128 KiB flash, 32 KiB SRAM, stack top `0x20008000`. A physical
  GD32VF103C8T6 has 64 KiB flash and 20 KiB SRAM; the image is far smaller than
  64 KiB, but for real silicon the `SRAM` length in `linker.ld` should be
  changed to `20K` (stack top `0x20005000`).
* **No clock-tree setup.** The simulator runs the core at 108 MHz and ignores
  the RCU. On real silicon the firmware would also need the PLL/clock
  configuration and flash wait-state setup; the `APB2EN` writes are included
  for that reason but do nothing in the simulator. The 115200 baud divisor
  assumes a 108 MHz APB2 clock.
* **No interrupts or trap handling.** Interrupts are neither modeled nor used.
  `mtvec` points at a self-loop `default_handler`; the vector table has 64
  entries but only the reset entry is exercised. On a real chip a trap would
  spin silently.
* **Timing granularity.** One 1 ms tick drives debounce, blinking, heartbeats
  and button polling; press/release timestamps are therefore quantized to
  1 ms and appear 20 ms after the electrical edge (plus up to one tick).
  `uptime_ms` is a 32-bit millisecond counter (wraps after about 49.7 days);
  `mcycle` is only read as a 32-bit delta, so a loop stall longer than about
  39.8 s would break the tick math.
* **Polled serial.** TX blocks while TBE is clear; the simulator always reports
  TBE set. RX is polled once per millisecond and one byte is read per tick
  (echoed immediately), so a real sender streaming faster than 1 byte/ms can
  overrun the single-byte receive path. There is no flow control or RX buffer.
* **No libc/newlib.** Only `memcpy`/`memset` are provided; formatting is
  hand-written. There is no `printf`, `malloc`, `exit` or syscall. `main()`
  never returns; if it did, `_start` would spin.
* **Register subset.** Only the registers needed by the demo are modeled; the
  simulator does not gate functions on `CTL0` or `APB2EN`, and the demo does
  not depend on the `CTL0` bits being stored. `BAUD` and `CTL1` are written
  for real-hardware completeness but ignored by the simulator.
* **Instruction set.** `rv32i_zicsr` only. The firmware avoids division
  entirely (no `__udivsi3`/`__divsi3`), so no libgcc is linked. Changing the
  compiler flags to enable the C extension (`rv32ic`) is not supported by the
  simulator core.
* **Active-high wiring.** LED and buzzer are assumed active high and the
  button active low with a pull-up, as listed under Wiring. Rewiring for
  active-low outputs or a high-side button requires changing `set_led`,
  `set_buzzer` and the button polarity check in `main.c`.
* **mcycle semantics.** The core returns the cycle count at the start of the
  CSR-reading instruction; the generated tick schedule is deterministic and
  matches the simulator's one-cycle-per-instruction (+1 for loads/stores and
  taken branches/jumps) model. Cycle counts differ from real GD32VF103
  hardware, so wall-clock timings on silicon may differ slightly.
