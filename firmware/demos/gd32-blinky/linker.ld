/* SPDX-License-Identifier: MIT */
/*
 * Linker script for the GD32VF103 Longan Nano demo.
 *
 * Memory map used by the simulator's GD32VF103 model:
 *   flash : 0x08000000, 128 KiB (code, rodata, vector table, .data image)
 *   SRAM  : 0x20000000,  32 KiB (.data, .bss, stack)
 *
 * The vector table and startup code sit at 0x08000000 so the RISC-V reset
 * vector (the simulator starts executing at the flash base) lands on the
 * first jump instruction.
 */
OUTPUT_ARCH("riscv")
ENTRY(_start)

MEMORY
{
    FLASH (rx)  : ORIGIN = 0x08000000, LENGTH = 128K
    SRAM  (rwx) : ORIGIN = 0x20000000, LENGTH = 32K
}

SECTIONS
{
    .text :
    {
        KEEP(*(.vectors))
        *(.text.start)
        *(.text .text.*)
        *(.rodata .rodata.*)
        *(.srodata .srodata.*)
        . = ALIGN(4);
    } > FLASH

    .data :
    {
        _sdata = .;
        *(.data .data.*)
        *(.sdata .sdata.*)
        . = ALIGN(4);
        _edata = .;
    } > SRAM AT > FLASH

    _sidata = LOADADDR(.data);

    .bss (NOLOAD) :
    {
        _sbss = .;
        *(.bss .bss.*)
        *(.sbss .sbss.*)
        *(COMMON)
        . = ALIGN(4);
        _ebss = .;
    } > SRAM

    /* Stack starts at the top of SRAM (0x20008000) and grows down. */
    _estack = ORIGIN(SRAM) + LENGTH(SRAM);

    /DISCARD/ :
    {
        *(.comment)
        *(.note .note.*)
        *(.eh_frame .eh_frame.*)
    }
}
