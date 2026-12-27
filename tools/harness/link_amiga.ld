SECTIONS
{
  . = 0x01000000;
  .text : { *(.text) }
  .data : { *(.data) }
  .bsspublic (NOLOAD) : { *(.bsspublic) *(.bss) }
  . = 0x00088000;
  .datachip : { *(.datachip) }
  .bsschip (NOLOAD) : { *(.bsschip) }
}
