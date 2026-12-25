#include <mmu.h>
#include <memlayout.h>

    .section .text,"ax",%progbits
    .globl kern_entry
kern_entry:
    # 固件 OpenSBI 把启动硬件线程的编号放在 a0，把设备树（描述机器硬件的数据）的物理地址放在 a1。
    # 此时尚未开启地址转换。lla 按当前指令地址加相对距离来定位数据，即使链接器给符号分配了
    # 高位虚拟地址，这里得到的仍是实际内存地址。先保存这两个值，稍后 C 代码才会用到。
    lla     t0, boot_hartid
    sd      a0, 0(t0)
    lla     t0, boot_dtb
    sd      a1, 0(t0)

    # satp 指定页表位置。每页 4096 字节，物理地址右移 12 位得到物理页号。
    # 最高四位写入模式 8，选择三级页表 Sv39。本实验所有进程的地址空间编号都用零。
    lla     t0, boot_page_table_sv39
    srli    t0, t0, PGSHIFT
    li      t1, 8 << 60
    or      t0, t0, t1
    csrw    satp, t0
    # 刷新本地的地址转换缓存，让接下来的访问使用刚设置的页表。
    sfence.vma

    # 开启分页不会自动改变程序计数器（PC）。暂时让低地址映射到数值相同的物理地址，
    # 这样还能继续取指。再拼出高位虚拟地址，跳到同一份代码的高地址入口。
    lui     t0, %hi(.Lhigher_half)
    addi    t0, t0, %lo(.Lhigher_half)
    jr      t0
.Lhigher_half:
    # 现在相对寻址得到的是内核虚拟地址。清掉根页表第 2 项，撤销临时的低地址映射，
    # 避免以后创建进程时把它也复制过去。
    lla     t0, boot_page_table_sv39
    sd      zero, 2 * 8(t0)
    sfence.vma
    # 栈向低地址增长，所以把栈指针设到预留区的高端。kern_init 不会返回，直接跳过去。
    lla     sp, bootstacktop
    tail    kern_init

.section .data
    # 按 2 的 PGSHIFT 次方字节对齐，让启动栈从整页边界开始。
    .align PGSHIFT
    .global bootstack
bootstack:
    .space KSTACKSIZE
    .global bootstacktop
bootstacktop:

    # Sv39 根页表有 512 项，每个直接映射内存的根表项覆盖 1 GiB。下面两项都指向物理地址
    # 0x80000000。标志 0xcf 表示有效、可读写执行、已访问且已写入，用户态访问位保持为零。
    .align PGSHIFT
    .global boot_page_table_sv39
boot_page_table_sv39:
    .zero 8 * 2
    .quad (0x80000 << 10) | 0xcf  # 第 2 项，临时让虚拟地址与物理地址相同
    .zero 8 * 508
    .quad (0x80000 << 10) | 0xcf  # 第 511 项，从 0xffffffffc0000000 开始映射内核

    # 两个 8 字节的存储位置，供开头的 sd 指令保存固件传来的启动参数。
    .global boot_hartid
boot_hartid:
    .quad 0
    .global boot_dtb
boot_dtb:
    .quad 0
