# uno-counter — Arduino Uno (ATmega328P) demo firmware

`uno-counter` is the built-in Arduino Uno demo for swmcu. It runs on the
simulated ATmega328P at 16 MHz and drives the components of
`examples/uno-counter.swmcu`: an LED on D9, the onboard LED on D13, a push
button on D2, an active buzzer on D8, a potentiometer on A0 and the USART0
serial port.

No AVR compiler is required to build it: the firmware is written in AVR
assembly (`main.S`) and assembled by the self-contained Python assembler
`tools/avr_asm.py` into the tracked Intel HEX file `firmware.hex`.

## Behavior

On reset the firmware:

1. Sets SP to `RAMEND` (`0x08FF`), clears its SRAM state block, configures the
   GPIO directions and pull-up and initializes USART0 and ADC0.
2. Prints the boot banner over USART0:
   `Arduino Uno ready @ 16 MHz\r\n`
3. Takes an initial ADC0 sample to select the blink period.
4. Loops forever, once per calibrated 10 ms tick:
   - polls the button with a 20 ms software debounce;
   - echoes any bytes received on USART0 RX;
   - samples ADC0 and re-maps the blink period;
   - drives the LEDs and the buzzer;
   - busy-waits 10 ms;
   - advances the blink timer and toggles the LEDs at the half period;
   - prints a status line every 25 ticks (~250 ms).

### LED blinking and ADC mapping

Both the external LED on D9 (`PB1`) and the onboard LED on D13 (`PB5`) blink
together, high = on. The 10-bit ADC0 reading (0..1023, 0..3.3 V) is mapped to a
half period in 10 ms ticks and a full blink period in milliseconds:

```
half_ticks = 6 + ((adc * 55) >> 10)        ; 6 .. 60 ticks
period_ms  = half_ticks * 20               ; 120 .. 1200 ms
```

| ADC0 | Voltage | Half period | Blink period |
|-----:|--------:|------------:|-------------:|
|    0 |   0.0 V |        60 ms |       120 ms |
|  256 |   0.8 V |       190 ms |       380 ms |
|  512 |   1.7 V |       330 ms |       660 ms |
| 1023 |   3.3 V |       600 ms |      1200 ms |

The voltage printed in the status line is rounded to tenths of a volt:
`tenths = (high_byte(adc * 33) + 2) >> 2`.

### Button, LEDs and buzzer

The button on D2 (`PD2`) uses the internal pull-up (`DDRD` bit 2 = 0,
`PORTD` bit 2 = 1), so it reads 0 when pressed. A new state is accepted after
two consecutive 10 ms samples (20 ms debounce).

- Press event: the press counter is incremented and
  `Button pressed, count=<n>\r\n` is printed. While the button is held, the
  buzzer on D8 (`PB0`) sounds and both LEDs are forced on; blinking pauses and
  the blink phase restarts when the button is released.
- Release event: `Button released\r\n` is printed, the buzzer turns off and
  blinking resumes.
- A short press is detected in 10–30 ms; the main loop never blocks for more
  than one 10 ms tick, so the button and serial port stay responsive even with
  the slowest 1200 ms blink period.

### Serial output

USART0 is configured as 8N1 with TXEN and RXEN (`UCSR0B = 0x18`,
`UCSR0C = 0x06`); the simulator does not model baud timing. The transmitter is
polled through `UDRE` (`UCSR0A` bit 5) and the receiver through `RXC`
(`UCSR0A` bit 7). Example session:

```
Arduino Uno ready @ 16 MHz
ADC0=512 (1.7 V), period=660 ms
ADC0=512 (1.7 V), period=660 ms
ADC0=512 (1.7 V), period=660 ms
Button pressed, count=1
Button released
ADC0=512 (1.7 V), period=660 ms
XYZ!
ADC0=512 (1.7 V), period=660 ms
```

Received bytes are echoed back unchanged (the receive queue is drained in one
call so a multi-byte message is echoed contiguously).

## Wiring

The firmware expects the circuit in `examples/uno-counter.swmcu`:

| Arduino pin | AVR pin | Connected to | Active level |
|-------------|---------|--------------|--------------|
| D9  | PB1 | LED through a 330 ohm resistor to GND | high = LED on |
| D13 | PB5 | Onboard LED | high = LED on |
| D8  | PB0 | Active buzzer to GND | high = buzzer on |
| D2  | PD2 | Push button to GND, internal pull-up enabled | low = pressed |
| A0  | PC0 / ADC0 | Potentiometer wiper (VCC = 3V3, GND = GND) | 0..3.3 V |

`DDRB` is set to `0x23` (PB0, PB1 and PB5 outputs); `DDRD` bit 2 is cleared and
`PORTD` bit 2 is set for the pull-up; `DDRC` and `PORTC` are cleared so PC0 is a
high-impedance analog input.

## Register model

Data-space addresses used by the firmware (ATmega328P):

| Register | Data address | Access | Notes |
|----------|-------------:|--------|-------|
| `PINB` / `DDRB` / `PORTB` | 0x23 / 0x24 / 0x25 | `IN`/`OUT`/`SBI`/`CBI` | I/O addresses 0x03/0x04/0x05 |
| `PINC` / `DDRC` / `PORTC` | 0x26 / 0x27 / 0x28 | `IN`/`OUT` | I/O addresses 0x06/0x07/0x08 |
| `PIND` / `DDRD` / `PORTD` | 0x29 / 0x2A / 0x2B | `IN`/`OUT` | I/O addresses 0x09/0x0A/0x0B |
| `ADCL` / `ADCH` | 0x78 / 0x79 | `LDS` | 10-bit result, low then high |
| `ADCSRA` | 0x7A | `LDS`/`STS` | ADEN = bit 7, ADSC = bit 6, ADIF = bit 4 |
| `ADMUX` | 0x7C | `LDS`/`STS` | 0 selects ADC0 |
| `UCSR0A` | 0xC0 | `LDS` | UDRE = bit 5, RXC = bit 7 |
| `UCSR0B` / `UCSR0C` | 0xC1 / 0xC2 | `STS` | TXEN = bit 3, RXEN = bit 4; 0x06 = 8N1 |
| `UBRR0L` / `UBRR0H` | 0xC4 / 0xC5 | `STS` | written as 0 (no baud timing) |
| `UDR0` | 0xC6 | `LDS`/`STS` | transmit on write, received byte on read |

USART0 and ADC registers live in extended I/O (data >= 0x60) and are accessed
with `LDS`/`STS`. GPIO registers are in the standard I/O range and are accessed
with `IN`/`OUT`, `SBI`/`CBI` and `SBIC`/`SBIS`; the simulator maps I/O address
`A` to data address `0x20 + A`.

ADC conversion sequence used by the firmware: write `ADMUX = 0`, write
`ADCSRA = ADEN | ADSC | ADPS2` (`0xC4`), poll `ADCSRA` bit 4 (`ADIF`), then read
`ADCL` followed by `ADCH` and mask `ADCH` with `0x03`. Reading `ADCL` clears
`ADIF`; the simulator clears `ADSC` when the conversion completes (the hardware
model in the application completes on the `ADCSRA` write, which the polling
loop accepts equally well).

## Timing

The core runs at 16 MHz with interrupts disabled. `delay_10ms` is a calibrated
busy-wait:

```
delay_10ms:         ; 160,519 cycles including the 3-cycle RCALL and 4-cycle RET
    ldi r18, 209
outer:
    ldi r19, 255
inner:
    dec r19
    brne inner      ; 255 iterations: 254*3 + 2 = 764 cycles
    dec r18
    brne outer
    ret
```

`209` outer iterations plus the `rcall` (3 cycles) and `ret` (4 cycles) consume
160,519 cycles, i.e. 10.03 ms at 16 MHz. The polling, ADC and status-printing code
adds roughly 100–150 cycles per iteration (about 0.1 %), so the observed half
periods in simulation are 60.3 ms / 331.9 ms / 603.5 ms for the 60 / 330 / 600 ms
targets. No interrupts or timers are used, so the timing is fully deterministic.

## Files

| File | Purpose |
|------|---------|
| `main.S` | AVR assembly source (fully commented) |
| `build.sh` | Assembles `main.S` into `firmware.hex` (deterministic) |
| `firmware.hex` | Tracked Intel HEX image loaded by the application |
| `validate_demo.cpp` | End-to-end harness: Intel HEX loader + mock GPIO/USART0/ADC bus |
| `validate.sh` | Builds and runs `validate_demo` in a temporary directory |
| `README.md` | This document |

## Build

```sh
./firmware/demos/uno-counter/build.sh
```

The assembler prints the image size and CRC-32, for example:

```
assembled .../main.S: 787 bytes (393 words), crc32=0xA4100E76, hex_lines=51
```

Re-running `build.sh` produces a byte-for-byte identical `firmware.hex`.
`tools/avr_asm.py` uses only the Python standard library and supports the
classic AVR instruction set used by the demo plus the common ATmega328P I/O
register names. Labels are byte addresses in flash, so `lo8(label)`/`hi8(label)`
can be passed directly to `LPM`/`ELPM` string readers.

## Validation

```sh
./firmware/demos/uno-counter/validate.sh
```

`validate.sh` compiles `validate_demo.cpp` together with
`src/sim/cpu_avr.cpp` and Qt6::Core in a temporary directory (using `pkg-config`
when available, otherwise CMake) and runs the tracked `firmware.hex` on the
simulation core through a mock bus implementing GPIO, USART0 and ADC0. It
checks:

- reset state, boot banner and periodic status lines;
- ADC scaling at 0, 256, 512 and 1023 (voltage text and blink period text);
- measured D9/D13 half periods (~60 ms, ~332 ms, ~603 ms) and lockstep blinking;
- button press/release messages and counter increments, buzzer and LED levels,
  press/release latency (about 13–15 ms), and no blinking while held;
- USART0 RX echo;
- no CPU faults and no data accesses outside the ATmega328P data space.

The harness takes about 3.5 seconds to simulate 5.3 seconds (85 million cycles)
and prints 44 `PASS`/`FAIL` checks plus a summary of observations.

## Notes and limitations

- The demo does not use interrupts, timers, PWM or the watchdog; `SLEEP` is not
  used either. The buzzer is a steady tone while the button is held.
- USART0 baud timing and the real ADC sample-and-hold timing are not modelled;
  the serial output is instantaneous and the ADC value is the potentiometer
  wiper voltage scaled to 0..1023.
- The blink period is approximate by construction: one tick is 10.03 ms, plus
  a small amount of loop overhead (visible above).
- `firmware.hex` covers only the 787 bytes of code and strings; the rest of the
  32 KiB flash is erased (`0xFF`) and would fault as an illegal opcode, which is
  the intended clean-failure behavior for runaway code.
- The validation harness reports the CRC-32 of the raw image bytes (matching
  `zlib.crc32`). The application's `FirmwareImage::crc32()` additionally folds
  in the start address, so its displayed CRC differs by convention.
