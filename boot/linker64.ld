/* The 64-bit beta's layout: the same as boot/linker.ld -- loaded at 1 MB,
   physical == virtual -- in an ELF64 that GRUB's Multiboot loader accepts
   as long as every segment is below 4 GB (-mcmodel=small keeps it there). */
OUTPUT_FORMAT(elf64-x86-64)
ENTRY(_start)
SECTIONS {
    . = 1M;
    .text   ALIGN(4K) : { *(.multiboot) *(.text .text.*) }
    .rodata ALIGN(4K) : { *(.rodata .rodata.*) }
    .data   ALIGN(4K) : { *(.data .data.*) }
    .bss    ALIGN(4K) : { *(COMMON) *(.bss .bss.*) }
    _kernel_end = .;
    /DISCARD/ : { *(.eh_frame) *(.note.gnu.property) *(.comment) }
}
