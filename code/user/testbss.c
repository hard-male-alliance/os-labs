#include <stdio.h>
#include <ulib.h>

// 未初始化的全局数组放在 BSS 区，占 1024 × 1024 个 4 字节整数，共 4 MiB。
#define ARRAYSIZE (1024*1024)

uint32_t bigarray[ARRAYSIZE];

int
main(void) {
    cprintf("Making sure bss works right...\n");
    int i;
    // 先检查加载器是否把所有元素清零，再逐项写入下标并读回，确认不同位置的数据不会互相覆盖。
    for (i = 0; i < ARRAYSIZE; i ++) {
        if (bigarray[i] != 0) {
            panic("bigarray[%d] isn't cleared!\n", i);
        }
    }
    for (i = 0; i < ARRAYSIZE; i ++) {
        bigarray[i] = i;
    }
    for (i = 0; i < ARRAYSIZE; i ++) {
        if (bigarray[i] != i) {
            panic("bigarray[%d] didn't hold its value!\n", i);
        }
    }

    cprintf("Yes, good.  Now doing a wild write off the end...\n");
    cprintf("testbss may pass.\n");

    // 故意尝试在数组末尾再往后一页写入，以观察越界访问。C 语言不保证越界写的结果，
    // 是否触发缺页还取决于实际生成的指令和目标地址有没有映射。
    bigarray[ARRAYSIZE + 1024] = 0;
    // 若内核检测到这次非法写入并终止进程，下面这条 panic 就不会执行。
    panic("FAIL: T.T\n");
}

