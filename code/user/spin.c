#include <stdio.h>
#include <ulib.h>

int
main(void) {
    int pid, ret;
    cprintf("I am the parent. Forking the child...\n");
    // 孩子进入无限循环，不会主动让出。只有调度策略允许抢占时，父进程才有机会再次运行并终止它。
    if ((pid = fork()) == 0) {
        cprintf("I am the child. spinning ...\n");
        while (1);
    }
    cprintf("I am the parent. Running the child...\n");

    // 父进程主动让出几次，给孩子进入循环的机会。
    yield();
    yield();
    yield();

    cprintf("I am the parent.  Killing the child...\n");

    // 先发终止请求，再等待内核真正回收孩子。请求成功与回收完成是两个不同的时刻。
    assert((ret = kill(pid)) == 0);
    cprintf("kill returns %d\n", ret);

    assert((ret = waitpid(pid, NULL)) == 0);
    cprintf("wait returns %d\n", ret);

    cprintf("spin may pass.\n");
    return 0;
}

