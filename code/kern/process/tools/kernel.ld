/* 内核链接脚本规定各目标文件的代码和数据如何排到同一份可执行文件里。 */
/* 用 info ld 可查 GNU 链接器的脚本语法。 */

/* 目标平台为 RISC-V，执行入口 kern_entry 定义在 kern/init/entry.S。 */
OUTPUT_ARCH(riscv)
ENTRY(kern_entry)

BASE_ADDRESS = 0xFFFFFFFFC0200000;

SECTIONS
{
    /* 点号表示当前排放位置。这里指定内核链接时的虚拟地址，启动时实际装入物理地址 0x80200000。 */
    . = BASE_ADDRESS;

    /* 星号匹配各输入文件，括号列出要合并的代码段名称。 */
    .text : {
        *(.text.kern_entry .text .stub .text.* .gnu.linkonce.t.*)
    }

    PROVIDE(etext = .);  /* 用 etext 记录代码段之后的位置 */

    /* 只读数据，例如程序中的字符串常量。 */
    .rodata : {
        *(.rodata .rodata.* .gnu.linkonce.r.*)
    }

    /* 把可写数据的起点向上对齐到 0x1000 字节，也就是一个 4 KiB 页边界。 */
    . = ALIGN(0x1000);

    /* 合并已有初值的普通数据和小数据，随后用 edata 标出结束位置。 */
    .data : {
        *(.data)
        *(.data.*)
    }

    .sdata : {
        *(.sdata)
        *(.sdata.*)
    }

    PROVIDE(edata = .);

    /* 未显式初始化的全局变量等放在这里。kern_init 会清零从 edata 到 end 的范围。 */
    .bss : {
        *(.bss)
        *(.bss.*)
        *(.sbss*)
    }

    PROVIDE(end = .);

    /* 本内核不需要这些辅助段，链接时直接丢弃。 */
    /DISCARD/ : {
        *(.eh_frame .note.GNU-stack)
    }
}
