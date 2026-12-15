// SPDX-License-Identifier: MIT
//
// RP2040 Pico demo firmware for the swmcu simulator (direct-boot model).
//
// Hardware used (see README.md for the wiring):
//   GP15 - LED, active high through a resistor to GND
//   GP14 - push button to GND, internal pull-up (pressed reads 0)
//   GP13 - active buzzer, active high to GND
//   GP26 - potentiometer wiper, ADC0 (0..4095 = 0..3.3 V)
//   UART0 - serial console (polled TX/RX, no interrupts)
//   SysTick - 1 ms time base at 133 MHz (polled, no interrupts)
//
// Behaviour:
//   * Prints a boot banner and a status line about once per second.
//   * Blinks GP15 continuously; the blink period follows the potentiometer
//     between roughly 120 ms and 1200 ms.
//   * While GP14 is held down the LED stays on and GP13 (buzzer) is driven
//     high; press and release are announced on the serial port.
//
// The firmware boots directly from flash at 0x10000000. There is no bootrom
// stage: the vector table and reset handler are placed at the start of flash.

#include <stdint.h>

/* ------------------------------------------------------------------------- */
/* Memory-mapped peripheral register blocks                                  */
/* ------------------------------------------------------------------------- */

typedef struct {
    volatile uint32_t CTRL;  /* 0x00: ENABLE=bit0, CLKSOURCE=bit2, COUNTFLAG=bit16 (read clears) */
    volatile uint32_t LOAD;  /* 0x04: reload value */
    volatile uint32_t VAL;   /* 0x08: current value */
    volatile uint32_t CALIB; /* 0x0C */
} SysTickRegs;

typedef struct {
    volatile uint32_t CPUID;        /* 0x00 */
    volatile uint32_t GPIO_IN;      /* 0x04: sampled input values */
    volatile uint32_t RESERVED0[2]; /* 0x08 */
    volatile uint32_t GPIO_OUT;     /* 0x10: output values */
    volatile uint32_t GPIO_OUT_SET; /* 0x14: atomic set */
    volatile uint32_t GPIO_OUT_CLR; /* 0x18: atomic clear */
    volatile uint32_t GPIO_OUT_XOR; /* 0x1C: atomic toggle */
    volatile uint32_t GPIO_OE;      /* 0x20: output enable */
    volatile uint32_t GPIO_OE_SET;  /* 0x24: atomic output enable set */
    volatile uint32_t GPIO_OE_CLR;  /* 0x28: atomic output enable clear */
    volatile uint32_t GPIO_OE_XOR;  /* 0x2C: atomic output enable toggle */
} SioRegs;

/* One GPIO control block inside IO_BANK0; GPIOx_CTRL is at 0x04 + 8*x. */
typedef struct {
    volatile uint32_t STATUS; /* 0x00 */
    volatile uint32_t CTRL;   /* 0x04: FUNCSEL = bits 4:0 */
    volatile uint32_t RESERVED[2];
} IoBank0GpioRegs;

typedef struct {
    volatile uint32_t VOLTAGE_SELECT; /* 0x00 */
    volatile uint32_t PAD[30];        /* 0x04 + 4*x: GPIOx pad control */
} PadsBank0Regs;

typedef struct {
    volatile uint32_t DR;           /* 0x00: data register */
    volatile uint32_t RSR;          /* 0x04: receive status */
    volatile uint32_t RESERVED0[4]; /* 0x08..0x14 */
    volatile uint32_t FR;           /* 0x18: TXFF=bit5, RXFE=bit4, BUSY=bit3 */
    volatile uint32_t RESERVED1;    /* 0x1C */
    volatile uint32_t ILPR;         /* 0x20 */
    volatile uint32_t IBRD;         /* 0x24: integer baud divisor */
    volatile uint32_t FBRD;         /* 0x28: fractional baud divisor */
    volatile uint32_t LCR_H;        /* 0x2C: line control */
    volatile uint32_t CR;           /* 0x30: UARTEN=bit0, TXE=bit8, RXE=bit9 */
} UartRegs;

typedef struct {
    volatile uint32_t CS;     /* 0x00: EN=bit0, START_ONCE=bit3, READY=bit8, AINSEL=bits14:12 */
    volatile uint32_t RESULT; /* 0x04: 12-bit conversion result */
} AdcRegs;

#define SYSTICK ((SysTickRegs *)0xE000E010u)
#define SIO     ((SioRegs *)0xD0000000u)
#define IO_BANK0_GPIO(pin) ((IoBank0GpioRegs *)(0x40014000u + 8u * (pin)))
#define PADS_BANK0 ((PadsBank0Regs *)0x4001C000u)
#define UART0   ((UartRegs *)0x40034000u)
#define ADC     ((AdcRegs *)0x4004C000u)

/* SysTick control bits. */
#define SYST_CTRL_ENABLE    (1u << 0)
#define SYST_CTRL_CLKSOURCE (1u << 2)
#define SYST_CTRL_COUNTFLAG (1u << 16)

/* SIO function select value that connects a GPIO to the SIO block. */
#define GPIO_FUNCSEL_SIO 5u

/* PADS_BANK0 pad bits. */
#define PAD_PUE (1u << 3) /* pull-up enable */
#define PAD_PDE (1u << 2) /* pull-down enable */
#define PAD_IE  (1u << 6) /* input enable */
#define PAD_OD  (1u << 7) /* open drain */

/* UART0 bits. */
#define UART_FR_RXFE (1u << 4)
#define UART_FR_TXFF (1u << 5)
#define UART_CR_UARTEN (1u << 0)
#define UART_CR_TXE    (1u << 8)
#define UART_CR_RXE    (1u << 9)

/* ADC bits. */
#define ADC_CS_EN         (1u << 0)
#define ADC_CS_START_ONCE (1u << 3)
#define ADC_CS_READY      (1u << 8)

/* Demo pins. */
#define LED_PIN    15u /* GP15 */
#define BUTTON_PIN 14u /* GP14 */
#define BUZZER_PIN 13u /* GP13 */
#define POT_CHANNEL 0u /* GP26 = ADC0 */

/* Timing: SysTick runs at 133 MHz, so 133000 ticks is 1 ms. */
#define SYSTICK_RELOAD_1MS 132999u

#define ADC_SAMPLE_PERIOD_MS 50u
#define STATUS_PERIOD_MS     1000u
#define BUTTON_DEBOUNCE_MS   3u

/* ------------------------------------------------------------------------- */
/* Small polling drivers                                                      */
/* ------------------------------------------------------------------------- */

static void uart_init(void)
{
    /* 133 MHz / (16 * 115200) = 72.156 -> IBRD 72, FBRD round(0.156 * 64) = 10. */
    UART0->IBRD = 72u;
    UART0->FBRD = 10u;
    UART0->LCR_H = 0x70u; /* 8-bit words, FIFOs enabled */
    UART0->CR = UART_CR_UARTEN | UART_CR_TXE | UART_CR_RXE; /* 0x301 */
}

static void uart_putc(char c)
{
    while ((UART0->FR & UART_FR_TXFF) != 0u) {
    }
    UART0->DR = (uint32_t)(uint8_t)c;
}

static void uart_puts(const char *text)
{
    while (*text != '\0') {
        uart_putc(*text);
        ++text;
    }
}

/* Prints an unsigned decimal integer without relying on division routines. */
static void uart_put_u32(uint32_t value)
{
    static const uint32_t kPowers[6] = { 100000u, 10000u, 1000u, 100u, 10u, 1u };
    uint32_t started = 0u;
    for (uint32_t index = 0u; index < 6u; ++index) {
        uint32_t digit = 0u;
        while (value >= kPowers[index]) {
            value -= kPowers[index];
            ++digit;
        }
        if (digit != 0u || started != 0u || index == 5u) {
            started = 1u;
            uart_putc((char)('0' + (int)digit));
        }
    }
}

/* Prints a value in millivolts as "X.YZ". */
static void uart_put_voltage_mv(uint32_t millivolts)
{
    uint32_t whole = 0u;
    while (millivolts >= 1000u) {
        millivolts -= 1000u;
        ++whole;
    }
    uart_putc((char)('0' + (int)whole));
    uart_putc('.');
    uint32_t tenths = 0u;
    while (millivolts >= 100u) {
        millivolts -= 100u;
        ++tenths;
    }
    uint32_t hundredths = 0u;
    while (millivolts >= 10u) {
        millivolts -= 10u;
        ++hundredths;
    }
    uart_putc((char)('0' + (int)tenths));
    uart_putc((char)('0' + (int)hundredths));
}

static void systick_init(void)
{
    SYSTICK->LOAD = SYSTICK_RELOAD_1MS;
    SYSTICK->VAL = 0u;
    SYSTICK->CTRL = SYST_CTRL_ENABLE | SYST_CTRL_CLKSOURCE;
}

/* Waits for the next 1 ms SysTick wrap. Reading CTRL clears COUNTFLAG. */
static void systick_wait_ms(void)
{
    while ((SYSTICK->CTRL & SYST_CTRL_COUNTFLAG) == 0u) {
    }
}

static void gpio_init(void)
{
    /* Route GP13 (buzzer), GP14 (button) and GP15 (LED) to the SIO block. */
    IO_BANK0_GPIO(BUZZER_PIN)->CTRL = GPIO_FUNCSEL_SIO;
    IO_BANK0_GPIO(BUTTON_PIN)->CTRL = GPIO_FUNCSEL_SIO;
    IO_BANK0_GPIO(LED_PIN)->CTRL = GPIO_FUNCSEL_SIO;

    /* Outputs: push-pull, no pulls, input buffer disabled. */
    PADS_BANK0->PAD[BUZZER_PIN] = 0u;
    PADS_BANK0->PAD[LED_PIN] = 0u;

    /* Button: pull-up enabled, input buffer enabled, no pull-down, no open drain. */
    PADS_BANK0->PAD[BUTTON_PIN] = PAD_PUE | PAD_IE;

    /* Enable the output drivers and start with LED and buzzer low. */
    SIO->GPIO_OUT_CLR = (1u << LED_PIN) | (1u << BUZZER_PIN);
    SIO->GPIO_OE_SET = (1u << LED_PIN) | (1u << BUZZER_PIN);
}

/* Single ADC conversion: channel 0..2 maps to GP26..GP28. */
static uint32_t adc_read(uint32_t channel)
{
    ADC->CS = ADC_CS_EN | ADC_CS_START_ONCE | ((channel & 7u) << 12);
    while ((ADC->CS & ADC_CS_READY) == 0u) {
    }
    return ADC->RESULT & 0xFFFu;
}

/* ------------------------------------------------------------------------- */
/* Demo state and helpers                                                     */
/* ------------------------------------------------------------------------- */

static uint32_t g_led_on;
static uint32_t g_buzzer_on;
static uint32_t g_button_down;

static void led_set(uint32_t on)
{
    if (on == g_led_on) {
        return;
    }
    g_led_on = on;
    if (on != 0u) {
        SIO->GPIO_OUT_SET = (1u << LED_PIN);
    } else {
        SIO->GPIO_OUT_CLR = (1u << LED_PIN);
    }
}

static void buzzer_set(uint32_t on)
{
    if (on == g_buzzer_on) {
        return;
    }
    g_buzzer_on = on;
    if (on != 0u) {
        SIO->GPIO_OUT_SET = (1u << BUZZER_PIN);
    } else {
        SIO->GPIO_OUT_CLR = (1u << BUZZER_PIN);
    }
}

static void button_service(void)
{
    static uint32_t counter;
    const uint32_t raw = ((SIO->GPIO_IN & (1u << BUTTON_PIN)) == 0u) ? 1u : 0u;
    if (raw == g_button_down) {
        counter = 0u;
        return;
    }
    ++counter;
    if (counter < BUTTON_DEBOUNCE_MS) {
        return;
    }
    counter = 0u;
    g_button_down = raw;
    if (g_button_down != 0u) {
        uart_puts("[BTN] pressed: LED held ON, buzzer ON\r\n");
    } else {
        uart_puts("[BTN] released: resume blink, buzzer OFF\r\n");
    }
}

static void report_status(uint32_t adc, uint32_t period_ms)
{
    /* Millivolts from the 12-bit reading, using 4096 as the scale so that no
       division routine is needed: 0..4095 -> 0..3299 mV. */
    const uint32_t millivolts = (adc * 3300u) >> 12;
    uart_puts("status: btn=");
    uart_puts((g_button_down != 0u) ? "DOWN" : "up  ");
    uart_puts(" led=");
    uart_puts((g_led_on != 0u) ? "ON " : "OFF");
    uart_puts(" adc=");
    uart_put_u32(adc);
    uart_puts(" pot=");
    uart_put_voltage_mv(millivolts);
    uart_puts("V blink=");
    uart_put_u32(period_ms);
    uart_puts("ms\r\n");
}

int main(void)
{
    uart_init();
    gpio_init();
    systick_init();

    uart_puts("\r\nRP2040 Pico ready @ 133 MHz\r\n");
    uart_puts("GP15 LED | GP14 button | GP13 buzzer | GP26 pot (ADC0)\r\n");
    uart_puts("> ");

    led_set(1u);

    uint32_t now_ms = 0u;
    uint32_t last_toggle_ms = 0u;
    uint32_t adc = adc_read(POT_CHANNEL);
    uint32_t adc_timer = 0u;
    uint32_t report_timer = 0u;

    for (;;) {
        systick_wait_ms();
        ++now_ms;

        /* Echo a received character, if any, so the console is interactive. */
        if ((UART0->FR & UART_FR_RXFE) == 0u) {
            const char c = (char)(UART0->DR & 0xFFu);
            if (c == '\r' || c == '\n') {
                uart_puts("\r\n> ");
            } else {
                uart_putc(c);
            }
        }

        button_service();

        ++adc_timer;
        if (adc_timer >= ADC_SAMPLE_PERIOD_MS) {
            adc_timer = 0u;
            adc = adc_read(POT_CHANNEL);
        }

        /* Potentiometer scales the full blink period from 120 ms to ~1200 ms:
           period = 120 + (adc * 1080) >> 12. */
        const uint32_t period = 120u + ((adc * 1080u) >> 12);
        const uint32_t half_period = period >> 1;

        if (g_button_down != 0u) {
            /* Hold the LED on and sound the buzzer while the button is down. */
            led_set(1u);
            buzzer_set(1u);
            last_toggle_ms = now_ms;
        } else {
            buzzer_set(0u);
            if ((now_ms - last_toggle_ms) >= half_period) {
                last_toggle_ms = now_ms;
                led_set((g_led_on != 0u) ? 0u : 1u);
            }
        }

        ++report_timer;
        if (report_timer >= STATUS_PERIOD_MS) {
            report_timer = 0u;
            report_status(adc, period);
        }
    }
}
