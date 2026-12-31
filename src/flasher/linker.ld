/* The flashing program: sent to the start of the RAM and run there. startup/ramrun.c takes up to 64 KB. */
ENTRY(Reset_Handler)
MEMORY { RAM (rwx) : ORIGIN = 0x20000000, LENGTH = 95K }
_estack = ORIGIN(RAM) + LENGTH(RAM);
SECTIONS
{
  .text : { KEEP(*(.vectors)) *(.text .text.*) *(.rodata .rodata.*) *(.data .data.*) . = ALIGN(4); _end = .; } > RAM
  .bss (NOLOAD) : { _sbss = .; *(.bss .bss.*) *(COMMON) . = ALIGN(4); _ebss = .; } > RAM
  /DISCARD/ : { *(.init .fini .init_array* .fini_array* .ctors .dtors .eh_frame* .ARM.exidx*) }
}
ASSERT(_end <= 0x20010000, "over 64 KB")
ASSERT(_ebss + 4096 <= _estack, "no room for the stack")
