SECTIONS
{
  . = 0x00088000;
  .text : { *(.text) }
  .data : { *(.data) }
  .datachip : { *(.datachip) }
  .bsspublic (NOLOAD) : { *(.bsspublic) *(.bss) }
  .bsschip (NOLOAD) : { *(.bsschip) }
}
