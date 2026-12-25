#include <stdio.h>
#include <ulib.h>

int
main(void) {
    // 故意尝试读取零地址，它不在合法用户区间内。正常的地址保护应阻止读取。
    // 直接解引用空指针在 C 中行为未定义，观察时还要考虑编译器实际生成的指令。
    cprintf("I read %8x from 0.\n", *(unsigned int *)0);
    panic("FAIL: T.T\n");
}

