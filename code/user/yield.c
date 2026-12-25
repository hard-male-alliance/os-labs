#include <ulib.h>
#include <stdio.h>

int
main(void) {
    int i;
    cprintf("Hello, I am process %d.\n", getpid());
    // 每次主动让出后再打印一条消息，观察进程能否从原位置继续。只有自己就绪时也可能马上又选中自己。
    for (i = 0; i < 5; i ++) {
        yield();
        cprintf("Back in process %d, iteration %d.\n", getpid(), i);
    }
    cprintf("All done in process %d.\n", getpid());
    cprintf("yield pass.\n");
    return 0;
}

