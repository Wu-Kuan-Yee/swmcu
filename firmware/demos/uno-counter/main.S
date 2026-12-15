; SPDX-License-Identifier: MIT
;
; uno-counter -- Arduino Uno (ATmega328P, 16 MHz) demo firmware for swmcu.
;
; Behavior
; --------
;   * Prints the boot banner "Arduino Uno ready @ 16 MHz" over USART0.
;   * Blinks the external LED on D9 (PB1) and the onboard LED on D13 (PB5).
;   * Polls the push button on D2 (PD2, internal pull-up, pressed = low) with a
;     20 ms software debounce.  While the button is held, both LEDs stay on,
;     the active buzzer on D8 (PB0) sounds, and a press/release message with a
;     press counter is printed.  The button is polled every ~10 ms so it stays
;     responsive even with the slowest blink period.
;   * Reads potentiometer A0 (PC0 / ADC0) once per main-loop iteration and maps
;     the 10-bit result to a blink period of 120..1200 ms:
;         half_ticks = 6 + ((adc * 55) >> 10)      (6..60 ticks of 10 ms)
;         period_ms  = half_ticks * 20             (120..1200 ms)
;   * Every 25 ticks (~250 ms) prints a status line:
;         ADC0=<0..1023> (<0.0..3.3> V), period=<120..1200> ms
;   * Echoes bytes received on USART0 RX back to the transmitter.
;
; Wiring (matches examples/uno-counter.swmcu)
; -------------------------------------------
;   D9  (PB1) -- 330 ohm -- LED -- GND      (high = LED on)
;   D13 (PB5) onboard LED                   (high = LED on)
;   D8  (PB0) -- active buzzer -- GND       (high = buzzer on)
;   D2  (PD2) -- push button -- GND         (internal pull-up; pressed = 0)
;   A0  (PC0 / ADC0) -- potentiometer wiper (VCC = 3V3, GND = GND)
;
; Register model used by the simulator
; ------------------------------------
;   Data-space addresses:
;     PINB  0x23   DDRB  0x24   PORTB 0x25
;     PINC  0x26   DDRC  0x27   PORTC 0x28
;     PIND  0x29   DDRD  0x2A   PORTD 0x2B
;     ADCL  0x78   ADCH  0x79   ADCSRA 0x7A   ADMUX 0x7C
;     UCSR0A 0xC0  UCSR0B 0xC1  UCSR0C 0xC2   UBRR0L 0xC4  UBRR0H 0xC5  UDR0 0xC6
;   USART0 lives in extended I/O (data >= 0xC0) and is accessed with LDS/STS.
;   GPIO pins are accessed with IN/OUT and SBI/CBI (I/O addresses 0x00-0x1F).
;   ADC conversion: write ADMUX = 0, write ADCSRA = ADEN | ADSC | ADPS2 (0xC4),
;   poll ADCSRA bit 4 (ADIF), then read ADCL followed by ADCH.  Reading ADCL
;   clears ADIF and the simulator clears ADSC when the conversion completes.
;
; Timing
; ------
;   The firmware does not enable interrupts.  Each main-loop iteration ends
;   with delay_10ms, a calibrated busy-wait of 160,519 cycles (10.03 ms at
;   16 MHz, including the call and return).  One loop iteration therefore
;   advances the software tick counter by one 10 ms tick; the small overhead
;   of the polling and printing code lengthens the real period by well under
;   1 %, which is invisible for a status LED.
;
; Build with ../../../tools/avr_asm.py (see build.sh); no AVR toolchain needed.

; ---------------------------------------------------------------------------
; Constants
; ---------------------------------------------------------------------------

.equ RAMEND,          0x08FF

; SRAM state variables (0x0100-0x010A; 0x010B is padding cleared at boot).
.equ VAR_BASE,        0x0100
.equ VAR_ELAPSED,     0x0100     ; 2 bytes: 10 ms ticks into current half period
.equ VAR_BTN_STATE,   0x0102     ; 1 byte: 0 = released, 1 = pressed (debounced)
.equ VAR_BTN_DEB,     0x0103     ; 1 byte: debounce sample counter
.equ VAR_BTN_COUNT,   0x0104     ; 2 bytes: number of accepted presses
.equ VAR_ADC,         0x0106     ; 2 bytes: last ADC0 reading (0..1023)
.equ VAR_HALF,        0x0108     ; 1 byte: half period in 10 ms ticks (6..60)
.equ VAR_PRINT_TICK,  0x0109     ; 1 byte: ticks until the next status line
.equ VAR_LED_ON,      0x010A     ; 1 byte: 0 = LEDs off, 1 = LEDs on
.equ VAR_CLEAR_BYTES, 12         ; clear 0x0100..0x010B

.equ HALF_MIN,        6          ; 6 ticks  =  60 ms half -> 120 ms period
.equ PRINT_TICKS,     25         ; 25 ticks = 250 ms status interval
.equ DEBOUNCE_TICKS,  2          ; 2 consecutive samples = 20 ms debounce

; GPIO bit assignments.
.equ BUZZER_BIT,      0          ; D8  = PB0
.equ LED_D9_BIT,      1          ; D9  = PB1
.equ LED_D13_BIT,     5          ; D13 = PB5
.equ BTN_BIT,         2          ; D2  = PD2

; ---------------------------------------------------------------------------
; Reset vector and initialization
; ---------------------------------------------------------------------------

reset:
    ; Explicit stack pointer setup (the core resets SP to RAMEND too).
    ldi r16, lo8(RAMEND)
    out SPL, r16
    ldi r16, hi8(RAMEND)
    out SPH, r16

    ; Clear the SRAM state block.
    ldi r30, lo8(VAR_BASE)
    ldi r31, hi8(VAR_BASE)
    ldi r17, VAR_CLEAR_BYTES
    ldi r16, 0
init_clear:
    st Z+, r16
    dec r17
    brne init_clear
    ldi r16, 1
    sts VAR_LED_ON, r16          ; start with both LEDs lit

    ; GPIO directions: PB0 (buzzer), PB1 (D9 LED) and PB5 (D13 LED) outputs.
    ldi r16, 0x23
    out DDRB, r16
    ldi r16, 0x00
    out PORTB, r16               ; all outputs low: LEDs and buzzer off

    ; Button D2: input with internal pull-up (DDRD bit2 = 0, PORTD bit2 = 1).
    ldi r16, 0x04
    out PORTD, r16
    in r16, DDRD
    andi r16, 0xFB
    out DDRD, r16

    ; PC0 (A0 / ADC0) is a plain input without pull-up.
    ldi r16, 0x00
    out DDRC, r16
    out PORTC, r16

    ; USART0: 8 data bits, no parity, 1 stop bit, transmitter and receiver on.
    ldi r16, 0x00
    sts UBRR0H, r16
    sts UBRR0L, r16
    ldi r16, 0x06
    sts UCSR0C, r16
    ldi r16, 0x18                ; RXEN (bit 4) | TXEN (bit 3)
    sts UCSR0B, r16

    ; ADC: channel 0, enable, start a conversion, prescaler 16 (ADPS2).
    ldi r16, 0x00
    sts ADMUX, r16
    ldi r16, 0xC4                ; ADEN (bit 7) | ADSC (bit 6) | ADPS2 (bit 2)
    sts ADCSRA, r16

    ; Boot banner.
    ldi r30, lo8(banner)
    ldi r31, hi8(banner)
    rcall print_str

    ; Take the first ADC sample so the first blink period is already mapped.
    rcall read_adc
    rcall update_period
    ldi r16, PRINT_TICKS
    sts VAR_PRINT_TICK, r16
    rcall apply_outputs

; ---------------------------------------------------------------------------
; Main loop: one iteration advances the software clock by one 10 ms tick.
; ---------------------------------------------------------------------------

main_loop:
    rcall poll_button            ; debounced button edge detection + messages
    rcall poll_uart_rx           ; echo any received byte
    rcall read_adc               ; sample ADC0 into VAR_ADC
    rcall update_period          ; map VAR_ADC to VAR_HALF
    rcall apply_outputs          ; drive LEDs / buzzer from the current state
    rcall delay_10ms             ; calibrated 10 ms busy-wait
    rcall advance_time           ; tick counter and LED blink phase
    rcall maybe_print            ; periodic status line every 250 ms
    rjmp main_loop

; ---------------------------------------------------------------------------
; Button polling with a two-sample (20 ms) debounce.
; ---------------------------------------------------------------------------

poll_button:
    in r16, PIND
    andi r16, (1 << BTN_BIT)
    ldi r17, 1                   ; raw pressed = 1 when PD2 is low
    tst r16
    breq pb_raw_ready
    ldi r17, 0                   ; PD2 high: released (pull-up)
pb_raw_ready:
    lds r18, VAR_BTN_STATE
    cp r17, r18
    breq pb_same                 ; raw matches debounced state: reset counter

    lds r19, VAR_BTN_DEB
    inc r19
    sts VAR_BTN_DEB, r19
    cpi r19, DEBOUNCE_TICKS
    brlo pb_done                 ; not stable yet

    ; Accept the new debounced state.
    sts VAR_BTN_STATE, r17
    ldi r19, 0
    sts VAR_BTN_DEB, r19
    tst r17
    breq pb_released

    ; Press event: increment the counter and report it.
    lds r24, VAR_BTN_COUNT
    lds r25, VAR_BTN_COUNT + 1
    adiw r24, 1
    sts VAR_BTN_COUNT, r24
    sts VAR_BTN_COUNT + 1, r25
    rcall print_pressed
    rjmp pb_done

pb_released:
    rcall print_released
    rjmp pb_done

pb_same:
    ldi r19, 0
    sts VAR_BTN_DEB, r19
pb_done:
    ret

; ---------------------------------------------------------------------------
; UART receive: echo every queued byte (drains the receive queue in one call
; so a multi-byte message is echoed contiguously).
; ---------------------------------------------------------------------------

poll_uart_rx:
    lds r16, UCSR0A
    sbrs r16, 7                  ; RXC set?
    ret
    lds r16, UDR0                ; reading UDR0 consumes the byte
    rcall putc
    rjmp poll_uart_rx

; ---------------------------------------------------------------------------
; ADC0 sampling: start a conversion, wait for ADIF, read ADCL then ADCH.
; ---------------------------------------------------------------------------

read_adc:
    ldi r16, 0xC4                ; ADEN | ADSC | ADPS2
    sts ADCSRA, r16
ra_wait:
    lds r16, ADCSRA
    sbrs r16, 4                  ; ADIF set?
    rjmp ra_wait
    lds r24, ADCL                ; reading ADCL clears ADIF
    lds r25, ADCH
    andi r25, 0x03               ; 10-bit result: ADCH holds only bits 9..8
    sts VAR_ADC, r24
    sts VAR_ADC + 1, r25
    ret

; ---------------------------------------------------------------------------
; Map the 10-bit ADC value to a half period in 10 ms ticks: 6..60 ticks.
;     half = 6 + ((adc * 55) >> 10)
; ---------------------------------------------------------------------------

update_period:
    lds r24, VAR_ADC
    lds r25, VAR_ADC + 1
    ldi r16, 55
    mul r24, r16                 ; r1:r0 = low(adc) * 55
    mov r18, r1
    mul r25, r16                 ; high(adc) is 0..3, so r0 = high(adc) * 55
    add r18, r0                  ; high byte of adc * 55
    lsr r18
    lsr r18                      ; (adc * 55) >> 10, range 0..54
    ldi r16, HALF_MIN
    add r18, r16                 ; range 6..60
    sts VAR_HALF, r18
    ret

; ---------------------------------------------------------------------------
; Drive PORTB from the blink phase and the button state.
;   released, LED off : 0x00
;   released, LED on  : 0x22 (PB1 + PB5)
;   pressed           : 0x23 (LEDs on + PB0 buzzer), blink phase restarted
; ---------------------------------------------------------------------------

apply_outputs:
    lds r16, VAR_BTN_STATE
    tst r16
    brne ao_pressed
    lds r16, VAR_LED_ON
    tst r16
    brne ao_led_on
    ldi r16, 0x00
    rjmp ao_write
ao_led_on:
    ldi r16, 0x22
    rjmp ao_write
ao_pressed:
    ldi r16, 0x23
    out PORTB, r16
    ldi r16, 1
    sts VAR_LED_ON, r16
    ldi r16, 0
    sts VAR_ELAPSED, r16
    sts VAR_ELAPSED + 1, r16
    ret
ao_write:
    out PORTB, r16
    ret

; ---------------------------------------------------------------------------
; Advance the software clock: toggle the LEDs once per half period.
; The blink timer is paused while the button is held.
; ---------------------------------------------------------------------------

advance_time:
    lds r16, VAR_BTN_STATE
    tst r16
    brne at_done
    lds r24, VAR_ELAPSED
    lds r25, VAR_ELAPSED + 1
    adiw r24, 1
    sts VAR_ELAPSED, r24
    sts VAR_ELAPSED + 1, r25
    lds r18, VAR_HALF
    ldi r19, 0
    cp r24, r18
    cpc r25, r19
    brlo at_done                 ; elapsed < half period: keep current phase
    ldi r16, 0
    sts VAR_ELAPSED, r16
    sts VAR_ELAPSED + 1, r16
    lds r16, VAR_LED_ON
    ldi r17, 1
    eor r16, r17
    sts VAR_LED_ON, r16
    rcall apply_outputs
at_done:
    ret

; ---------------------------------------------------------------------------
; Periodic status line.
; ---------------------------------------------------------------------------

maybe_print:
    lds r16, VAR_PRINT_TICK
    dec r16
    sts VAR_PRINT_TICK, r16
    brne mp_done
    ldi r16, PRINT_TICKS
    sts VAR_PRINT_TICK, r16
    rcall print_status
mp_done:
    ret

; ---------------------------------------------------------------------------
; Calibrated 10 ms delay at 16 MHz (AVRe cycle counts, no interrupts):
;   1 ldi + 208*(1 + (255*3 - 1) + 1 + 2) + (1 + (255*3 - 1) + 1 + 1) + 4 ret
;   = 160,516 cycles in the body, 160,519 including the 3-cycle rcall.
; ---------------------------------------------------------------------------

delay_10ms:
    ldi r18, 209
d10_outer:
    ldi r19, 255
d10_inner:
    dec r19
    brne d10_inner
    dec r18
    brne d10_outer
    ret

; ---------------------------------------------------------------------------
; UART output helpers
; ---------------------------------------------------------------------------

; putc: transmit the byte in r16; waits for UDRE (UCSR0A bit 5). Clobbers r17.
putc:
    lds r17, UCSR0A
    sbrs r17, 5
    rjmp putc
    sts UDR0, r16
    ret

; print_str: Z (r31:r30) points to a NUL-terminated string in flash (byte
; address); advances Z past the terminator.  Clobbers r16, r17.
print_str:
    lpm r16, Z+
    tst r16
    breq print_str_done
    rcall putc
    rjmp print_str
print_str_done:
    ret

; print_u16: print r25:r24 as unsigned decimal without leading zeros.
; Clobbers r16-r22.
print_u16:
    ldi r21, 0                   ; "digit started" flag
    ldi r18, lo8(10000)
    ldi r19, hi8(10000)
    ldi r22, 0
    rcall emit_digit
    ldi r18, lo8(1000)
    ldi r19, hi8(1000)
    ldi r22, 0
    rcall emit_digit
    ldi r18, 100
    ldi r19, 0
    ldi r22, 0
    rcall emit_digit
    ldi r18, 10
    ldi r19, 0
    ldi r22, 0
    rcall emit_digit
    ldi r18, 1
    ldi r19, 0
    ldi r22, 1                   ; units digit is always printed
    rcall emit_digit
    ret

; emit_digit: subtract divisor r19:r18 from r25:r24, print the quotient digit
; if a previous digit was printed or r22 marks it as the last digit.
emit_digit:
    ldi r20, 0
ed_loop:
    cp r24, r18
    cpc r25, r19
    brlo ed_done
    sub r24, r18
    sbc r25, r19
    inc r20
    rjmp ed_loop
ed_done:
    tst r20
    brne ed_print
    tst r21
    brne ed_print
    tst r22
    breq ed_ret
ed_print:
    ldi r21, 1
    ldi r16, '0'
    add r16, r20
    rcall putc
ed_ret:
    ret

; compute_tenths: r24 = round(adc * 3.3 / 1023 * 10), range 0..33.
;   tenths = (high_byte(adc * 33) + 2) >> 2
compute_tenths:
    lds r24, VAR_ADC
    lds r25, VAR_ADC + 1
    ldi r16, 33
    mul r24, r16                 ; r1:r0 = low(adc) * 33
    mov r18, r1
    mul r25, r16                 ; r0 = high(adc) * 33
    add r18, r0
    ldi r16, 2
    add r18, r16                 ; round to nearest tenth
    lsr r18
    lsr r18
    mov r24, r18
    ret

; print_status: "ADC0=<adc> (<volts>.<tenths> V), period=<ms> ms\r\n"
print_status:
    ldi r30, lo8(s_adc)
    ldi r31, hi8(s_adc)
    rcall print_str
    lds r24, VAR_ADC
    lds r25, VAR_ADC + 1
    rcall print_u16

    ldi r30, lo8(s_vopen)
    ldi r31, hi8(s_vopen)
    rcall print_str
    rcall compute_tenths         ; r24 = tenths (0..33)
    ldi r19, 0                   ; whole volts
ps_div10:
    cpi r24, 10
    brlo ps_div_done
    subi r24, 10
    inc r19
    rjmp ps_div10
ps_div_done:
    ldi r16, '0'
    add r16, r19
    rcall putc
    ldi r16, '.'
    rcall putc
    ldi r16, '0'
    add r16, r24
    rcall putc

    ldi r30, lo8(s_vclose)
    ldi r31, hi8(s_vclose)
    rcall print_str

    ; period_ms = half_ticks * 20 (120..1200)
    lds r18, VAR_HALF
    ldi r16, 20
    mul r18, r16
    mov r24, r0
    mov r25, r1
    rcall print_u16

    ldi r30, lo8(s_ms)
    ldi r31, hi8(s_ms)
    rcall print_str
    ret

; print_pressed: "Button pressed, count=<n>\r\n"
print_pressed:
    ldi r30, lo8(s_pressed)
    ldi r31, hi8(s_pressed)
    rcall print_str
    lds r24, VAR_BTN_COUNT
    lds r25, VAR_BTN_COUNT + 1
    rcall print_u16
    ldi r30, lo8(s_crlf)
    ldi r31, hi8(s_crlf)
    rcall print_str
    ret

; print_released: "Button released\r\n"
print_released:
    ldi r30, lo8(s_released)
    ldi r31, hi8(s_released)
    rcall print_str
    ret

; ---------------------------------------------------------------------------
; Strings in flash (labels are byte addresses; print_str uses LPM with Z+).
; ---------------------------------------------------------------------------

banner:     .asciz "Arduino Uno ready @ 16 MHz\r\n"
s_crlf:     .asciz "\r\n"
s_pressed:  .asciz "Button pressed, count="
s_released: .asciz "Button released\r\n"
s_adc:      .asciz "ADC0="
s_vopen:    .asciz " ("
s_vclose:   .asciz " V), period="
s_ms:       .asciz " ms\r\n"
