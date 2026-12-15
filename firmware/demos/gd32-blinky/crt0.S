/* SPDX-License-Identifier: MIT */
/*
 * Startup code for the GD32VF103 blinky demo.
 *
 * The simulator boots at 0x08000000, which is the first entry of the jump
 * vector table. Entry 0 jumps to _start; the remaining entries point at a
 * safe default handler (interrupts are not modeled by the simulator, but
 * installing a valid mtvec keeps the image sane on real silicon).
 *
 * _start sets the stack top, masks interrupts, copies .data from flash to
 * SRAM, zeroes .bss, calls main() and spins if main() ever returns.
 */
    .option norvc
    .option norelax

    .section .vectors, "ax"
    .align 2
    .global _vectors
    .global _start
    .global default_handler

_vectors:
    j _start
    .rept 63
    j default_handler
    .endr

    .section .text.start, "ax"
    .align 2
_start:
    /* Stack grows down from the top of the 32 KiB SRAM model. */
    la sp, _estack

    /* Install the default trap vector and disable machine interrupts. */
    la t0, default_handler
    csrw mtvec, t0
    csrci mstatus, 8

    /* Copy .data from its load address in flash to SRAM. */
    la t0, _sidata
    la t1, _sdata
    la t2, _edata
1:
    bgeu t1, t2, 2f
    lw t3, 0(t0)
    sw t3, 0(t1)
    addi t0, t0, 4
    addi t1, t1, 4
    j 1b

    /* Zero .bss. */
2:
    la t0, _sbss
    la t1, _ebss
3:
    bgeu t0, t1, 4f
    sw zero, 0(t0)
    addi t0, t0, 4
    j 3b

    /* Enter C code. main() never returns in this demo. */
4:
    call main
5:
    j 5b

    .section .text, "ax"
    .align 2
default_handler:
    j default_handler
