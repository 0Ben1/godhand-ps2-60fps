ENTRY(gh60_header)

MEMORY
{
    CAVE (rwx) : ORIGIN = 0x01FF3000, LENGTH = 0x4400
}

SECTIONS
{
    . = 0x01FF3000;

    .gh60_hdr : ALIGN(16) {
        KEEP(*(.gh60_hdr))
    } > CAVE

    .text : ALIGN(16) {
        KEEP(*(.text.gh60_tramp))
        *(.text .text.*)
    } > CAVE

    .rodata : ALIGN(16) {
        *(.rodata .rodata.*)
    } > CAVE

    .data : ALIGN(16) {
        *(.data .data.*)
        *(.sdata .sdata.*)
    } > CAVE

    .bss : ALIGN(16) {
        __gh60_bss_start = .;
        *(.bss .bss.*)
        *(.sbss .sbss.*)
        *(COMMON)
        . = ALIGN(16);
        __gh60_bss_end = .;
    } > CAVE

    /DISCARD/ : {
        *(.comment)
        *(.reginfo)
        *(.MIPS.abiflags)
        *(.gnu.attributes)
        *(.eh_frame*)
        *(.note*)
        *(.pdr)
        *(.mdebug*)
    }
}
