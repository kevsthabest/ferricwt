SECTIONS {
  . = 0x00010000;
  .flat : {
    *(.ddb)
    *(.text*)
    *(.rdata*)
    *(.rodata*)
    *(.data*)
    . = ALIGN(16);
    __bss_begin = .;
    *(.bss*)
    *(COMMON)
    . = ALIGN(16);
    __bss_end = .;
  }
  /DISCARD/ : {
    *(.eh_frame*)
    *(.comment*)
    *(.note*)
  }
}
