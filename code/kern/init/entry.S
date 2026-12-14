#include <mmu.h>
#include <memlayout.h>

    .section .text,"ax",%progbits
    .globl kern_entry
kern_entry:
    # OpenSBI passes a0 = hart ID and a1 = physical DTB address. Before
    # translation, a PC-relative address (lla) resolves to physical RAM
    # even though the linker placed every symbol in the higher half.
    lla     t0, boot_hartid
    sd      a0, 0(t0)
    lla     t0, boot_dtb
    sd      a1, 0(t0)

    # satp takes a physical page NUMBER, not a byte address. MODE=8
    # selects Sv39; ASID stays zero for all tasks on this single hart.
    lla     t0, boot_page_table_sv39
    srli    t0, t0, PGSHIFT
    li      t1, 8 << 60
    or      t0, t0, t1
    csrw    satp, t0
    sfence.vma

    # Enabling translation does not move the PC. Fetch through the
    # identity alias until an *absolute* jump reaches the upper alias.
    lui     t0, %hi(.Lhigher_half)
    addi    t0, t0, %lo(.Lhigher_half)
    jr      t0
.Lhigher_half:
    # Drop root slot 2 before new address spaces copy this page table.
    # PC-relative addresses now refer to kernel virtual addresses.
    lla     t0, boot_page_table_sv39
    sd      zero, 2 * 8(t0)
    sfence.vma
    lla     sp, bootstacktop
    tail    kern_init

.section .data
    # .align 2^12
    .align PGSHIFT
    .global bootstack
bootstack:
    .space KSTACKSIZE
    .global bootstacktop
bootstacktop:

    # Each Sv39 root leaf maps 1 GiB. Both aliases point to the same
    # RAM at 0x80000000; 0xcf sets V,R,W,X,A,D and leaves U clear.
    .align PGSHIFT
    .global boot_page_table_sv39
boot_page_table_sv39:
    .zero 8 * 2
    .quad (0x80000 << 10) | 0xcf   # slot 2: temporary identity map
    .zero 8 * 508
    .quad (0x80000 << 10) | 0xcf   # slot 511: 0xffffffffc0000000

    .global boot_hartid
boot_hartid:
    .quad 0
    .global boot_dtb
boot_dtb:
    .quad 0
