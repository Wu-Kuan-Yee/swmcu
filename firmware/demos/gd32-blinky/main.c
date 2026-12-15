// SPDX-License-Identifier: MIT
//
// GD32VF103 "Longan Nano" style blinky demo for the swmcu RISC-V simulator.
//
// Behaviour
//   * Prints "GD32VF103 ready @ 108 MHz" on USART0 at boot.
//   * Blinks the LED on PA5 (active high) at 2 Hz (250 ms on, 250 ms off).
//   * Polls the button on PA0 (internal pull-up, pressed = low) with a 20 ms
//     debounce. While pressed: LED is held on, the active buzzer on PB8 sounds
//     and "button pressed" / "button released" lines are printed.
//   * Prints a status heartbeat every 400 ms.
//   * Echoes characters received on USART0; '?' prints an immediate status
//     line.
//
// All timing comes from the RISC-V mcycle CSR (108 MHz core clock, so one
// millisecond is 108000 cycles). The code is freestanding: no libc, no
// interrupts, no division instructions, and no RV32M instructions.

#include "gd32vf103.h"

#include <stdbool.h>

#define CORE_CLOCK_HZ 108000000u
#define CYCLES_PER_MS (CORE_CLOCK_HZ / 1000u)
#define UART_BAUD 115200u
#define UART_BAUD_DIVISOR (CORE_CLOCK_HZ / UART_BAUD) // 937 (0x3A9)

#define BLINK_HALF_PERIOD_MS 250u
#define HEARTBEAT_PERIOD_MS 400u
#define BUTTON_DEBOUNCE_MS 20u

// Application state kept in SRAM. The non-zero initializer lives in .data
// (copied from flash by crt0) and the zero-initialized counter lives in .bss
// (cleared by crt0), so the startup code is exercised on every run.
static volatile uint32_t s_heartbeat_count = 0u;
static volatile uint32_t s_next_heartbeat_ms = HEARTBEAT_PERIOD_MS;

// ---------------------------------------------------------------------------
// Small freestanding helpers
// ---------------------------------------------------------------------------

// mcycle is a 64-bit counter, but a 32-bit delta is wrap-safe as long as one
// delay step is shorter than 2^32 cycles (~39.8 s at 108 MHz). Each main-loop
// iteration checks a 1 ms delta, so the low word is sufficient and tearing
// between mcycle/mcycleh reads is not an issue.
static uint32_t read_mcycle(void)
{
    uint32_t value;
    __asm__ volatile("csrr %0, mcycle" : "=r"(value));
    return value;
}

static void set_led(bool on)
{
    if (on) {
        GPIOA_BOP = (1u << BOARD_LED_BIT);
    } else {
        GPIOA_BC = (1u << BOARD_LED_BIT);
    }
}

static void set_buzzer(bool on)
{
    if (on) {
        GPIOB_BOP = (1u << BOARD_BUZZER_BIT);
    } else {
        GPIOB_BC = (1u << BOARD_BUZZER_BIT);
    }
}

static bool led_is_on(void)
{
    return (GPIOA_OCTL & (1u << BOARD_LED_BIT)) != 0u;
}

// ---------------------------------------------------------------------------
// USART0 (polled, 8N1)
// ---------------------------------------------------------------------------

static void uart_init(void)
{
    USART0_BAUD = UART_BAUD_DIVISOR;
    USART0_CTL1 = 0u; // 8 data bits, no parity, 1 stop bit
    USART0_CTL0 = USART_CTL0_UE | USART_CTL0_TE | USART_CTL0_RE;
}

static void uart_putc(char c)
{
    while ((USART0_STAT & USART_STAT_TBE) == 0u) {
        // Wait for the transmit buffer to drain.
    }
    USART0_DATA = (uint32_t)(uint8_t)c;
}

// Writes a string, expanding '\n' to CRLF for serial terminals.
static void uart_puts(const char *text)
{
    while (*text != '\0') {
        const char c = *text++;
        if (c == '\n') {
            uart_putc('\r');
        }
        uart_putc(c);
    }
}

// Decimal output without hardware division or libgcc helpers: subtract each
// power of ten repeatedly (at most nine times per digit).
static void uart_put_u32_dec(uint32_t value)
{
    static const uint32_t divisors[10] = { 1000000000u, 100000000u, 10000000u, 1000000u,
                                           100000u,     10000u,     1000u,     100u,
                                           10u,         1u };
    bool started = false;
    for (int i = 0; i < 10; ++i) {
        const uint32_t divisor = divisors[i];
        char digit = '0';
        while (value >= divisor) {
            value -= divisor;
            ++digit;
        }
        if (digit != '0' || started || i == 9) {
            uart_putc(digit);
            started = true;
        }
    }
}

// Right-aligned six-digit decimal used by the "[   400 ms]" timestamp field;
// values of one million milliseconds and above use plain decimal output.
static void uart_put_u32_dec_width6(uint32_t value)
{
    static const uint32_t divisors[6] = { 100000u, 10000u, 1000u, 100u, 10u, 1u };
    bool started = false;
    for (int i = 0; i < 6; ++i) {
        const uint32_t divisor = divisors[i];
        char digit = '0';
        while (value >= divisor) {
            value -= divisor;
            ++digit;
        }
        if (digit != '0') {
            started = true;
        }
        uart_putc(started ? digit : ' ');
    }
}

static void print_time_label(uint32_t uptime_ms)
{
    uart_putc('[');
    if (uptime_ms >= 1000000u) {
        uart_put_u32_dec(uptime_ms);
    } else {
        uart_put_u32_dec_width6(uptime_ms);
    }
    uart_puts(" ms] ");
}

static const char *on_off(bool on)
{
    return on ? "ON" : "OFF";
}

static const char *pressed_released(bool pressed)
{
    return pressed ? "pressed" : "released";
}

static void print_heartbeat(uint32_t uptime_ms, uint32_t count, bool led_on, bool button_pressed,
                            bool buzzer_on)
{
    print_time_label(uptime_ms);
    uart_puts("heartbeat ");
    uart_put_u32_dec(count);
    uart_puts(": led=");
    uart_puts(on_off(led_on));
    uart_puts(" button=");
    uart_puts(pressed_released(button_pressed));
    uart_puts(" buzzer=");
    uart_puts(on_off(buzzer_on));
    uart_puts("\n");
}

static void print_status_line(uint32_t uptime_ms, bool led_on, bool button_pressed, bool buzzer_on,
                              uint32_t heartbeat_count)
{
    print_time_label(uptime_ms);
    uart_puts("status: led=");
    uart_puts(on_off(led_on));
    uart_puts(" button=");
    uart_puts(pressed_released(button_pressed));
    uart_puts(" buzzer=");
    uart_puts(on_off(buzzer_on));
    uart_puts(" heartbeats=");
    uart_put_u32_dec(heartbeat_count);
    uart_puts("\n");
}

// ---------------------------------------------------------------------------
// Board setup
// ---------------------------------------------------------------------------

static void board_init(void)
{
    // Enable the peripheral clocks. The simulator does not gate clocks; the
    // writes are kept so the image matches what real GD32VF103 silicon needs.
    RCU_APB2EN |= RCU_APB2EN_PAEN | RCU_APB2EN_PBEN | RCU_APB2EN_USART0EN;

    // PA5: push-pull output, 50 MHz (nibble at bits 20..23 of CTL0).
    GPIOA_CTL0 = (GPIOA_CTL0 & ~(0xFu << 20)) | (GPIO_NIBBLE_OUT_PP_50MHZ << 20);
    // PB8: push-pull output, 50 MHz (nibble at bits 0..3 of CTL1).
    GPIOB_CTL1 = (GPIOB_CTL1 & ~0xFu) | GPIO_NIBBLE_OUT_PP_50MHZ;
    // PA0: input with pull-up (nibble 0x8 in CTL0; OCTL bit 0 selects pull-up).
    GPIOA_CTL0 = (GPIOA_CTL0 & ~0xFu) | GPIO_NIBBLE_IN_PULL;
    GPIOA_OCTL |= (1u << BOARD_BUTTON_BIT);

    // Start with both actuators off.
    GPIOA_BC = (1u << BOARD_LED_BIT);
    GPIOB_BC = (1u << BOARD_BUZZER_BIT);
}

// ---------------------------------------------------------------------------
// Demo
// ---------------------------------------------------------------------------

int main(void)
{
    board_init();
    uart_init();

    uart_puts("GD32VF103 ready @ 108 MHz\n");
    uart_puts("blinky demo: LED=PA5 (active high), button=PA0 (pull-up, pressed=0), buzzer=PB8\n");
    uart_puts("USART0 115200 8N1; hold the button to force the LED on and sound the buzzer\n");

    uint32_t last_tick = read_mcycle();
    uint32_t uptime_ms = 0;
    uint32_t led_timer_ms = 0;
    bool led_blink_on = false;
    bool buzzer_on = false;

    // Debounce state: button_raw follows the pin, button_stable is the
    // debounced level. A raw change restarts the 20 ms stability window.
    bool button_raw = false;
    bool button_stable = false;
    uint32_t button_change_ms = 0;

    for (;;) {
        // Run one 1 ms tick; unsigned subtraction handles mcycle wrap-around.
        const uint32_t now = read_mcycle();
        if ((uint32_t)(now - last_tick) < CYCLES_PER_MS) {
            continue;
        }
        last_tick += CYCLES_PER_MS;
        ++uptime_ms;

        // Poll the UART receiver without blocking: echo characters and answer
        // '?' with an immediate status line.
        if ((USART0_STAT & USART_STAT_RBNE) != 0u) {
            const char rx = (char)(USART0_DATA & 0xFFu);
            uart_putc(rx);
            if (rx == '?') {
                print_status_line(uptime_ms, led_is_on(), button_stable, buzzer_on, s_heartbeat_count);
            }
        }

        // Button: PA0 is pulled up, so a press reads as logic low.
        const bool raw_pressed = (GPIOA_ISTAT & (1u << BOARD_BUTTON_BIT)) == 0u;
        if (raw_pressed != button_raw) {
            button_raw = raw_pressed;
            button_change_ms = uptime_ms;
        }
        if ((uptime_ms - button_change_ms) >= BUTTON_DEBOUNCE_MS && button_stable != button_raw) {
            button_stable = button_raw;
            if (button_stable) {
                // Press: hold the LED on and start the buzzer, suspending blink.
                led_blink_on = true;
                led_timer_ms = 0;
                set_led(true);
                set_buzzer(true);
                buzzer_on = true;
                print_time_label(uptime_ms);
                uart_puts("button pressed: LED held ON, buzzer ON\n");
            } else {
                // Release: silence the buzzer and restart blinking from off.
                set_buzzer(false);
                buzzer_on = false;
                led_blink_on = false;
                led_timer_ms = 0;
                set_led(false);
                print_time_label(uptime_ms);
                uart_puts("button released: LED blinking, buzzer OFF\n");
            }
        }

        // LED blink timer, suspended while the button is held.
        if (!button_stable) {
            ++led_timer_ms;
            if (led_timer_ms >= BLINK_HALF_PERIOD_MS) {
                led_timer_ms = 0;
                led_blink_on = !led_blink_on;
                set_led(led_blink_on);
            }
        }

        // Periodic status heartbeat.
        if (uptime_ms >= s_next_heartbeat_ms) {
            s_next_heartbeat_ms += HEARTBEAT_PERIOD_MS;
            ++s_heartbeat_count;
            print_heartbeat(uptime_ms, s_heartbeat_count, led_blink_on, button_stable, buzzer_on);
        }
    }
}

// ---------------------------------------------------------------------------
// Minimal freestanding memory helpers
//
// The build uses -ffreestanding -fno-builtin and never calls libc, but GCC is
// allowed to emit calls to memcpy/memset for aggregate copies. Providing these
// definitions keeps the image self-contained.
// ---------------------------------------------------------------------------

void *memcpy(void *dest, const void *src, unsigned long count)
{
    unsigned char *d = (unsigned char *)dest;
    const unsigned char *s = (const unsigned char *)src;
    while (count-- > 0u) {
        *d++ = *s++;
    }
    return dest;
}

void *memset(void *dest, int value, unsigned long count)
{
    unsigned char *d = (unsigned char *)dest;
    while (count-- > 0u) {
        *d++ = (unsigned char)value;
    }
    return dest;
}
