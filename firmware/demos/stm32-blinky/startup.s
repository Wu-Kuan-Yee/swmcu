/* SPDX-License-Identifier: MIT */
/*
 * Minimal Cortex-M3 startup for the STM32F103C8T6 Blinky demo.
 *
 * The vector table starts at 0x08000000. Word 0 is the initial stack pointer
 * (top of the 20 KiB SRAM, 0x20005000) and word 1 is the reset handler with
 * the Thumb bit set. Reset_Handler copies .data from flash to SRAM, clears
 * .bss, calls main() and parks in an infinite loop if main() ever returns.
 *
 * Only Thumb-1 instructions and BL are used so the same startup also works on
 * Cortex-M0+ when ported to the RP2040 demo.
 */

    .syntax unified
    .thumb

    .section .isr_vector, "a", %progbits
    .global g_vectors
    .type g_vectors, %object
g_vectors:
    .word _estack                 /* 0: initial SP                  */
    .word Reset_Handler           /* 1: reset                       */
    .word Default_Handler         /* 2: NMI                         */
    .word Default_Handler         /* 3: HardFault                   */
    .word Default_Handler         /* 4: MemManage                   */
    .word Default_Handler         /* 5: BusFault                    */
    .word Default_Handler         /* 6: UsageFault                  */
    .word 0                       /* 7: reserved                    */
    .word 0                       /* 8: reserved                    */
    .word 0                       /* 9: reserved                    */
    .word 0                       /* 10: reserved                   */
    .word Default_Handler         /* 11: SVCall                     */
    .word Default_Handler         /* 12: DebugMonitor               */
    .word 0                       /* 13: reserved                   */
    .word Default_Handler         /* 14: PendSV                     */
    .word Default_Handler         /* 15: SysTick                    */
    .size g_vectors, . - g_vectors

    .section .text.Reset_Handler, "ax", %progbits
    .thumb_func
    .global Reset_Handler
    .type Reset_Handler, %function
Reset_Handler:
    /* The vector table already loaded SP; set it again so the reset path is
       self-contained even if the core started with a different stack. */
    ldr     r0, =_estack
    mov     sp, r0

    /* Copy initialised data from flash to SRAM. */
    ldr     r0, =_sdata
    ldr     r1, =_edata
    ldr     r2, =_sidata
1:
    cmp     r0, r1
    bhs     2f
    ldr     r3, [r2]
    str     r3, [r0]
    adds    r2, #4
    adds    r0, #4
    b       1b
2:
    /* Zero the .bss section. */
    ldr     r0, =_sbss
    ldr     r1, =_ebss
    movs    r2, #0
3:
    cmp     r0, r1
    bhs     4f
    str     r2, [r0]
    adds    r0, #4
    b       3b
4:
    bl      main
5:
    b       5b
    .size Reset_Handler, . - Reset_Handler

    .text
    .thumb_func
    .global Default_Handler
    .type Default_Handler, %function
Default_Handler:
    b       Default_Handler
    .size Default_Handler, . - Default_Handler

    .ltorg
