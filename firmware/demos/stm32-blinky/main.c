// SPDX-License-Identifier: MIT
//
// STM32F103C8T6 ("Blue Pill") demo firmware for the swmcu simulator.
//
// Hardware used (see README.md for the wiring):
//   PA5  - LED, active high through a resistor to GND
//   PA0  - push button to GND, internal pull-up (pressed reads 0)
//   PB8  - active buzzer, active high to GND
//   PA1  - potentiometer wiper, ADC1 channel 1 (0..4095 = 0..3.3 V)
//   PC13 - optional onboard LED, active low
//   USART1 - serial console (polled TX/RX, no interrupts)
//   SysTick - 1 ms time base (polled, no interrupts)
//
// Behaviour:
//   * Prints a boot banner and a status line about once per second.
//   * Blinks PA5 continuously; the blink period follows the potentiometer
//     between roughly 120 ms and 1200 ms.
//   * While PA0 is held down the LED stays on and PB8 (buzzer) is driven high;
//     press and release are announced on the serial port. The loop keeps
//     polling the button every millisecond, so the reaction is immediate.
//
// RCC and clock configuration is assumed to be done: the simulator model
// ignores clock enables and runs SysTick from the 72 MHz core clock.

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
    volatile uint32_t SR;  /* 0x00: TXE=bit7, TC=bit6, RXNE=bit5 */
    volatile uint32_t DR;  /* 0x04: data register */
    volatile uint32_t BRR; /* 0x08: baud rate */
    volatile uint32_t CR1; /* 0x0C: UE=bit13, TE=bit3, RE=bit2 */
} UsartRegs;

typedef struct {
    volatile uint32_t CRL;  /* 0x00: pins 0..7, one nibble each */
    volatile uint32_t CRH;  /* 0x04: pins 8..15, one nibble each */
    volatile uint32_t IDR;  /* 0x08: input data */
    volatile uint32_t ODR;  /* 0x0C: output data */
    volatile uint32_t BSRR; /* 0x10: low half sets, high half resets */
    volatile uint32_t BRR;  /* 0x14: resets */
} GpioRegs;

typedef struct {
    volatile uint32_t SR;    /* 0x00: EOC=bit1 */
    volatile uint32_t CR1;   /* 0x04 */
    volatile uint32_t CR2;   /* 0x08: ADON=bit0, SWSTART=bit22 */
    volatile uint32_t SMPR1; /* 0x0C */
    volatile uint32_t SMPR2; /* 0x10 */
    volatile uint32_t JOFR1; /* 0x14 */
    volatile uint32_t JOFR2; /* 0x18 */
    volatile uint32_t JOFR3; /* 0x1C */
    volatile uint32_t JOFR4; /* 0x20 */
    volatile uint32_t HTR;   /* 0x24 */
    volatile uint32_t LTR;   /* 0x28 */
    volatile uint32_t SQR1;  /* 0x2C */
    volatile uint32_t SQR2;  /* 0x30 */
    volatile uint32_t SQR3;  /* 0x34: SQ1 = bits 4:0 */
    volatile uint32_t JSQR;  /* 0x38 */
    volatile uint32_t JDR1;  /* 0x3C */
    volatile uint32_t JDR2;  /* 0x40 */
    volatile uint32_t JDR3;  /* 0x44 */
    volatile uint32_t JDR4;  /* 0x48 */
    volatile uint32_t DR;    /* 0x4C: 12-bit conversion result */
} AdcRegs;

#define SYSTICK ((SysTickRegs *)0xE000E010u)
#define USART1  ((UsartRegs *)0x40013800u)
#define GPIOA   ((GpioRegs *)0x40010800u)
#define GPIOB   ((GpioRegs *)0x40010C00u)
#define GPIOC   ((GpioRegs *)0x40011000u)
#define ADC1    ((AdcRegs *)0x40012400u)

/* SysTick control bits. */
#define SYST_CTRL_ENABLE    (1u << 0)
#define SYST_CTRL_CLKSOURCE (1u << 2)
#define SYST_CTRL_COUNTFLAG (1u << 16)

/* USART status and control bits. */
#define USART_SR_RXNE (1u << 5)
#define USART_SR_TXE  (1u << 7)
#define USART_CR1_RE  (1u << 2)
#define USART_CR1_TE  (1u << 3)
#define USART_CR1_UE  (1u << 13)

/* GPIO configuration nibbles: 0x3 = output push-pull 50 MHz,
   0x8 = input with pull-up/pull-down (direction selected by ODR),
   0x0 = analog input. */
#define GPIO_CFG_OUTPUT_PP_50MHZ 0x3u
#define GPIO_CFG_INPUT_PULL      0x8u
#define GPIO_CFG_ANALOG          0x0u

/* ADC bits. */
#define ADC_CR2_ADON    (1u << 0)
#define ADC_CR2_SWSTART (1u << 22)
#define ADC_SR_EOC      (1u << 1)

/* Demo pins. */
#define LED_PIN        5u  /* PA5 */
#define BUTTON_PIN     0u  /* PA0 */
#define POT_CHANNEL    1u  /* PA1 = ADC1 channel 1 */
#define BUZZER_PIN     8u  /* PB8 */
#define STATUS_LED_PIN 13u /* PC13, active low */

/* Timing: SysTick runs at 72 MHz, so 72000 ticks is 1 ms. */
#define SYSTICK_RELOAD_1MS 71999u

#define ADC_SAMPLE_PERIOD_MS 50u
#define STATUS_PERIOD_MS     1000u
#define BUTTON_DEBOUNCE_MS   3u

/* ------------------------------------------------------------------------- */
/* Small polling drivers                                                      */
/* ------------------------------------------------------------------------- */

static void uart_init(void)
{
    /* 72 MHz / (16 * 115200) = 39.0625 -> mantissa 39, fraction 1. */
    USART1->BRR = (39u << 4) | 1u;
    USART1->CR1 = USART_CR1_UE | USART_CR1_TE | USART_CR1_RE;
}

static void uart_putc(char c)
{
    while ((USART1->SR & USART_SR_TXE) == 0u) {
    }
    USART1->DR = (uint32_t)(uint8_t)c;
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
    /* PA5: output push-pull 50 MHz (CRL nibble 5). */
    GPIOA->CRL = (GPIOA->CRL & ~(0xFu << (LED_PIN * 4u)))
        | (GPIO_CFG_OUTPUT_PP_50MHZ << (LED_PIN * 4u));
    /* PA0: input with pull-up (CRL nibble 0 = 0x8, ODR bit 0 = 1). */
    GPIOA->CRL = (GPIOA->CRL & ~(0xFu << (BUTTON_PIN * 4u)))
        | (GPIO_CFG_INPUT_PULL << (BUTTON_PIN * 4u));
    GPIOA->ODR |= (1u << BUTTON_PIN);
    /* PA1: analog input (CRL nibble 1 = 0x0). */
    GPIOA->CRL = (GPIOA->CRL & ~(0xFu << (POT_CHANNEL * 4u)))
        | (GPIO_CFG_ANALOG << (POT_CHANNEL * 4u));

    /* PB8: output push-pull 50 MHz (CRH nibble 0). */
    GPIOB->CRH = (GPIOB->CRH & ~(0xFu << ((BUZZER_PIN - 8u) * 4u)))
        | (GPIO_CFG_OUTPUT_PP_50MHZ << ((BUZZER_PIN - 8u) * 4u));

    /* PC13: output push-pull 50 MHz (CRH nibble 5), active low. */
    GPIOC->CRH = (GPIOC->CRH & ~(0xFu << ((STATUS_LED_PIN - 8u) * 4u)))
        | (GPIO_CFG_OUTPUT_PP_50MHZ << ((STATUS_LED_PIN - 8u) * 4u));

    /* Start with both LEDs and the buzzer off. */
    GPIOA->BRR = (1u << LED_PIN);
    GPIOB->BRR = (1u << BUZZER_PIN);
    GPIOC->BSRR = (1u << STATUS_LED_PIN);
}

/* Single ADC conversion: channel 0..7 maps to PA0..PA7. */
static uint32_t adc_read(uint32_t channel)
{
    ADC1->SQR3 = channel & 0x1Fu;
    ADC1->CR2 = ADC_CR2_ADON | ADC_CR2_SWSTART;
    while ((ADC1->SR & ADC_SR_EOC) == 0u) {
    }
    return ADC1->DR & 0xFFFu;
}

/* ------------------------------------------------------------------------- */
/* Demo state and helpers                                                     */
/* ------------------------------------------------------------------------- */

static uint32_t g_led_on;
static uint32_t g_buzzer_on;
static uint32_t g_button_down;
static uint32_t g_status_led_on;

static void led_set(uint32_t on)
{
    if (on == g_led_on) {
        return;
    }
    g_led_on = on;
    if (on != 0u) {
        GPIOA->BSRR = (1u << LED_PIN);
    } else {
        GPIOA->BRR = (1u << LED_PIN);
    }
}

static void buzzer_set(uint32_t on)
{
    if (on == g_buzzer_on) {
        return;
    }
    g_buzzer_on = on;
    if (on != 0u) {
        GPIOB->BSRR = (1u << BUZZER_PIN);
    } else {
        GPIOB->BRR = (1u << BUZZER_PIN);
    }
}

static void button_service(void)
{
    static uint32_t counter;
    const uint32_t raw = ((GPIOA->IDR & (1u << BUTTON_PIN)) == 0u) ? 1u : 0u;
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

static void status_led_toggle(void)
{
    g_status_led_on = (g_status_led_on != 0u) ? 0u : 1u;
    if (g_status_led_on != 0u) {
        GPIOC->BRR = (1u << STATUS_LED_PIN); /* active low: drive low = on */
    } else {
        GPIOC->BSRR = (1u << STATUS_LED_PIN);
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

    uart_puts("\r\nSTM32F103 ready @ 72 MHz\r\n");
    uart_puts("PA5 LED | PA0 button | PB8 buzzer | PA1 pot (ADC1 ch1)\r\n");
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
        if ((USART1->SR & USART_SR_RXNE) != 0u) {
            const char c = (char)(USART1->DR & 0xFFu);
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
            status_led_toggle();
            report_status(adc, period);
        }
    }
}
