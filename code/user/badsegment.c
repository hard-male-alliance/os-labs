#include <stdio.h>
#include <ulib.h>

// 旧版 x86 用例曾尝试把内核任务状态段（TSS）的选择子装入数据段寄存器 DS，检验权限检查。
// 本实验的 RISC-V 没有这套分段寄存器。

int
main(void) {
    // 原先的 x86 汇编操作未启用。这里直接报告失败，不能据此判断 RISC-V 页表权限是否正确。
    panic("FAIL: T.T\n");
}

