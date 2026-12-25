/* 这是旧版 32 位 x86 引导扇区的链接脚本。本实验的 RISC-V 内核使用 kernel.ld。 */
OUTPUT_FORMAT("elf32-i386")
OUTPUT_ARCH(i386)

SECTIONS {
    /* 点号表示当前排放位置。传统启动固件把引导扇区放到地址 0x7C00。 */
    . = 0x7C00;

    /* 入口汇编必须排在最前，其他代码和数据接在它后面。 */
    .startup : {
        *bootasm.o(.text)
    }

    .text : { *(.text) }
    .data : { *(.data .rodata) }
    
    /* 引导阶段不使用这些异常处理辅助段，链接时将它们丢弃。 */
    /DISCARD/ : { *(.eh_*) }
}
