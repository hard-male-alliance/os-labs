/* 用户程序的链接脚本。每个用户程序单独链接，内核加载程序时再按段建立映射。 */
/* 语法可查 GNU 链接器手册 info ld。 */

OUTPUT_ARCH(riscv)
/* 入口是 user/libs/initcode.S 中的 _start，它会调用 umain，再进入用户编写的 main。 */
ENTRY(_start)

SECTIONS {
    /* 点号表示当前排放位置。用户程序从虚拟地址 0x800020 开始安排代码。 */
    . = 0x800020;

    .text : {
        *(.text .stub .text.* .gnu.linkonce.t.*)
    }

    PROVIDE(etext = .);  /* etext 标记代码段之后的位置 */

    /* 将字符串常量等只读数据集中放在一起。 */
    .rodata : {
        *(.rodata .rodata.* .gnu.linkonce.r.*)
    }

    /* 把可写数据安排到下一个页边界，便于内核按页设置不同的访问权限。 */
    . = ALIGN(0x1000);

    .data : {
        *(.data)
    }

    PROVIDE(edata = .);

    /* 未初始化的数据区由加载器补零。edata 和 end 分别标记已初始化数据结束和整个区域结束的位置。 */
    .bss : {
        *(.bss)
    }

    PROVIDE(end = .);

    /* 不需要的辅助段在链接时丢弃。 */
    /DISCARD/ : {
        *(.eh_frame .note.GNU-stack .comment)
    }
}
