/* ring3/glapp.c, linked where it lies in an app's memory. */
OUTPUT_FORMAT("binary")
SECTIONS
{
    . = GLAPP_AT;
    .all : { *(.table) *(.text .text.*) *(.rodata .rodata.*) *(.data.rel.ro .data.rel.ro.*) }
    .none : { *(.data .data.*) *(.bss .bss.*) *(COMMON) *(.got .got.*) }
    ASSERT(SIZEOF(.none) == 0, "ring3/glapp.c may not have variables: it is read-only in the app")
    /DISCARD/ : { *(.note*) *(.comment) *(.eh_frame*) }
}
