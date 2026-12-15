// SPDX-License-Identifier: MIT
//
// Minimal GD32VF103 register map for the simulator's Longan Nano model.
//
// Only the peripherals used by this demo are described: RCU (APB2 clock
// enable), GPIOA/GPIOB, USART0 and the RISC-V machine-mode cycle counter.
#pragma once

#include <stdint.h>

#define REG32(address) (*(volatile uint32_t *)(address))

// ---------------------------------------------------------------------------
// Memory map (simulator model: 128 KiB flash, 32 KiB SRAM, boot at flash base)
// ---------------------------------------------------------------------------
#define FLASH_BASE 0x08000000u
#define FLASH_SIZE (128u * 1024u)
#define SRAM_BASE 0x20000000u
#define SRAM_SIZE (32u * 1024u)
#define STACK_TOP (SRAM_BASE + SRAM_SIZE) // 0x20008000

// ---------------------------------------------------------------------------
// RCU: reset and clock unit
// ---------------------------------------------------------------------------
#define RCU_BASE 0x40021000u
#define RCU_APB2EN REG32(RCU_BASE + 0x18u)
#define RCU_APB2EN_PAEN (1u << 2)
#define RCU_APB2EN_PBEN (1u << 3)
#define RCU_APB2EN_PCEN (1u << 4)
#define RCU_APB2EN_USART0EN (1u << 14)

// ---------------------------------------------------------------------------
// GPIO: 16 pins per port, 4 configuration bits per pin in CTL0/CTL1
// ---------------------------------------------------------------------------
#define GPIOA_BASE 0x40010800u
#define GPIOB_BASE 0x40010C00u
#define GPIOC_BASE 0x40011000u

#define GPIO_CTL0 0x00u // pins 0..7
#define GPIO_CTL1 0x04u // pins 8..15
#define GPIO_ISTAT 0x08u
#define GPIO_OCTL 0x0Cu
#define GPIO_BOP 0x10u // write 1 bits to set OCTL bits
#define GPIO_BC 0x14u  // write 1 bits to clear OCTL bits

#define GPIOA_CTL0 REG32(GPIOA_BASE + GPIO_CTL0)
#define GPIOA_CTL1 REG32(GPIOA_BASE + GPIO_CTL1)
#define GPIOA_ISTAT REG32(GPIOA_BASE + GPIO_ISTAT)
#define GPIOA_OCTL REG32(GPIOA_BASE + GPIO_OCTL)
#define GPIOA_BOP REG32(GPIOA_BASE + GPIO_BOP)
#define GPIOA_BC REG32(GPIOA_BASE + GPIO_BC)

#define GPIOB_CTL0 REG32(GPIOB_BASE + GPIO_CTL0)
#define GPIOB_CTL1 REG32(GPIOB_BASE + GPIO_CTL1)
#define GPIOB_ISTAT REG32(GPIOB_BASE + GPIO_ISTAT)
#define GPIOB_OCTL REG32(GPIOB_BASE + GPIO_OCTL)
#define GPIOB_BOP REG32(GPIOB_BASE + GPIO_BOP)
#define GPIOB_BC REG32(GPIOB_BASE + GPIO_BC)

// Pin configuration nibble: bits [1:0] = MODE, bits [3:2] = CTL.
#define GPIO_MODE_INPUT 0x0u
#define GPIO_MODE_OUT_10MHZ 0x1u
#define GPIO_MODE_OUT_2MHZ 0x2u
#define GPIO_MODE_OUT_50MHZ 0x3u
#define GPIO_CTL_PUSH_PULL 0x0u
#define GPIO_CTL_OPEN_DRAIN 0x1u
#define GPIO_CTL_ANALOG 0x0u
#define GPIO_CTL_FLOATING 0x1u
#define GPIO_CTL_PULL 0x2u

// Push-pull output at 50 MHz: MODE = 11, CTL = 00.
#define GPIO_NIBBLE_OUT_PP_50MHZ ((GPIO_MODE_OUT_50MHZ) | (GPIO_CTL_PUSH_PULL << 2))
// Input with pull-up/pull-down: MODE = 00, CTL = 10; OCTL selects pull-up (1).
#define GPIO_NIBBLE_IN_PULL ((GPIO_MODE_INPUT) | (GPIO_CTL_PULL << 2))

// ---------------------------------------------------------------------------
// USART0: 8N1, polled transmit and receive, no interrupts
// ---------------------------------------------------------------------------
#define USART0_BASE 0x40013800u
#define USART0_STAT REG32(USART0_BASE + 0x00u)
#define USART0_DATA REG32(USART0_BASE + 0x04u)
#define USART0_BAUD REG32(USART0_BASE + 0x08u)
#define USART0_CTL0 REG32(USART0_BASE + 0x0Cu)
#define USART0_CTL1 REG32(USART0_BASE + 0x10u)

#define USART_STAT_TBE (1u << 7)
#define USART_STAT_TC (1u << 6)
#define USART_STAT_RBNE (1u << 5)

#define USART_CTL0_UE (1u << 13)
#define USART_CTL0_TE (1u << 3)
#define USART_CTL0_RE (1u << 2)

// ---------------------------------------------------------------------------
// Board wiring for this demo (Longan Nano style header pins)
// ---------------------------------------------------------------------------
#define BOARD_LED_BIT 5u      // PA5: LED anode -> resistor -> GND, active high
#define BOARD_BUTTON_BIT 0u   // PA0: button to GND, internal pull-up, pressed = 0
#define BOARD_BUZZER_BIT 8u   // PB8: active buzzer + -> GND, active high
