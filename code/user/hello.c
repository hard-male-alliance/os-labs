#include <stdio.h>
#include <ulib.h>

// 最小的用户程序测试。能打印问候语和进程号，说明用户程序入口、字符输出和查询进程号的调用都已运行。
int
main(void) {
    cprintf("Hello world!!.\n");
    cprintf("I am process %d.\n", getpid());
    cprintf("hello pass.\n");
    return 0;
}

