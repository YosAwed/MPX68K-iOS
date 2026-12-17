OUTPUT_FORMAT("elf32-m68k")
ENTRY(_start)
SECTIONS {
  . = 0x10000;
  .text : { crt0.o(.text) *(.text .text.*) }
  .rodata : { *(.rodata .rodata.*) }
  .data : { *(.data .data.*) }
  __image_end = .;
  .bss : { __bss_start = .; *(.bss .bss.* COMMON) __bss_end = .; }
}
