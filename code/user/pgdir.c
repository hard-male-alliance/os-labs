#include <stdio.h>
#include <ulib.h>

int
main(void) {
    // 用户程序只能请求内核代为查看页表。结合进程号看输出，可确认正在查看谁的地址空间。
    cprintf("I am %d, print pgdir.\n", getpid());
    print_pgdir();
    cprintf("pgdir pass.\n");
    return 0;
}

