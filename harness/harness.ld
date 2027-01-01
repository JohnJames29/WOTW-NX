/* WOTW-NX harness: static AArch64 Linux user-mode executable (qemu-aarch64). */
OUTPUT_FORMAT("elf64-littleaarch64")
OUTPUT_ARCH(aarch64)
ENTRY(_start)
PHDRS
{
    text PT_LOAD FLAGS(5);
    data PT_LOAD FLAGS(6);
}
SECTIONS
{
    . = 0x5500000000;
    .text : {
        KEEP(*(.text._start))
        *(.text .text.* .gnu.linkonce.t.*)
        KEEP(*(.init)) KEEP(*(.fini))
    } :text
    .rodata : { *(.rodata .rodata.* .gnu.linkonce.r.*) } :text
    .eh_frame_hdr : { *(.eh_frame_hdr) } :text
    .eh_frame : { KEEP(*(.eh_frame)) } :text
    .gcc_except_table : { *(.gcc_except_table .gcc_except_table.*) } :text
    . = ALIGN(0x10000);
    .preinit_array : { PROVIDE_HIDDEN(__preinit_array_start = .); KEEP(*(.preinit_array)) PROVIDE_HIDDEN(__preinit_array_end = .); } :data
    .init_array : { PROVIDE_HIDDEN(__init_array_start = .); KEEP(*(SORT_BY_INIT_PRIORITY(.init_array.*))) KEEP(*(.init_array .ctors)) PROVIDE_HIDDEN(__init_array_end = .); } :data
    .fini_array : { PROVIDE_HIDDEN(__fini_array_start = .); KEEP(*(SORT_BY_INIT_PRIORITY(.fini_array.*))) KEEP(*(.fini_array .dtors)) PROVIDE_HIDDEN(__fini_array_end = .); } :data
    .data : { *(.data .data.* .gnu.linkonce.d.*) } :data
    .got : { *(.got .got.plt) } :data
    .tdata : { *(.tdata .tdata.*) } :data
    .tbss : { *(.tbss .tbss.*) } :data
    . = ALIGN(16);
    __bss_start__ = .;
    .bss (NOLOAD) : { *(.bss .bss.* .gnu.linkonce.b.*) *(COMMON) } :data
    . = ALIGN(16);
    __bss_end__ = .;
    __end__ = .;
    end = .;
    /DISCARD/ : { *(.note.GNU-stack) *(.comment) }
}
