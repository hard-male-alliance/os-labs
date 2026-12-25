#include <stdio.h>

// 旧版 x86 辅助工具，在开发机上打印汇编源码。当前 RISC-V 使用 trapentry.S 中的统一入口。
int
main(void) {
    printf("# handler\n");
    printf(".text\n");
    printf(".globl __alltraps\n");

    int i;
    // 为每个中断编号生成一个入口标签。对未由硬件提供错误码的情形，先补一个零，
    // 再压入编号并跳到公共入口，使公共处理代码能按统一的栈布局取值。
    for (i = 0; i < 256; i ++) {
        printf(".globl vector%d\n", i);
        printf("vector%d:\n", i);
        if ((i < 8 || i > 14) && i != 17) {
            printf("  pushl $0\n");
        }
        printf("  pushl $%d\n", i);
        printf("  jmp __alltraps\n");
    }
    printf("\n");
    // 把入口地址按编号排成表，供旧平台按中断号找到对应的处理入口。
    printf("# vector table\n");
    printf(".data\n");
    printf(".globl __vectors\n");
    printf("__vectors:\n");
    for (i = 0; i < 256; i ++) {
        printf("  .long vector%d\n", i);
    }
    return 0;
}

