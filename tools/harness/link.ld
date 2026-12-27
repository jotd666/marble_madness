SECTIONS
{
  . = 0x01000000;
  .text : { *(.text) }
  .data : { *(.data) }
  .bss : { *(.bss) *(COMMON) }
  _end = .;
}
