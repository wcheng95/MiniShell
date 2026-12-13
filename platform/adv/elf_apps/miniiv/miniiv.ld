/* The section loader packs .rodata immediately after .data. Pad .data so
 * pointer tables retain alignment after loading. tests/minicw_elf_inspect.py also
 * checks the remaining packed section boundaries. */
SECTIONS
{
  .data : { *(.data .data.*) . = ALIGN(4); }
}
INSERT AFTER .data.rel.ro;

/* String data must not misalign the following packed .bss section. */
SECTIONS
{
  .rodata : { *(.rodata .rodata.*) . = ALIGN(4); }
}
INSERT BEFORE .eh_frame;
