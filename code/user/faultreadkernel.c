#include <stdio.h>
#include <ulib.h>

int
main(void) {
    // 0xfac00000 超过本实验的用户地址上界 0x80000000，故意从用户态读取以测试隔离。
    // 这个旧用例使用的数值并非当前 RV64 内核实际的高位入口地址。
    cprintf("I read %08x from 0xfac00000!\n", *(unsigned *)0xfac00000);
    panic("FAIL: T.T\n");
}

