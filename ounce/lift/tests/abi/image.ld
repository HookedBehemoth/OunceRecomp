/* The guest program of tests/abi.rs, laid out as a module of the console's: code, constants, data */
SECTIONS {
    . = 0x80001000;
    .text : { *(.text .text.*) }
    . = ALIGN(0x1000);
    .rodata : { *(.rodata .rodata.*) }
    .rela.dyn : { *(.rela .rela.*) }
    .dynsym : { *(.dynsym) } .dynstr : { *(.dynstr) } .hash : { *(.hash) } .gnu.hash : { *(.gnu.hash) }
    . = ALIGN(0x1000);
    .data : { *(.data.rel.ro .data.rel.ro.*) *(.data .data.*) *(.got .got.*) }
    .dynamic : { *(.dynamic) }
    .bss : { *(.bss .bss.*) *(COMMON) }
    /DISCARD/ : { *(.eh_frame .eh_frame_hdr .comment .note .note.* .ARM.* .gnu.attributes .interp) }
}
