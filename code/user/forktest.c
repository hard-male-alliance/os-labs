#include <ulib.h>
#include <stdio.h>

const int max_child = 32;

int
main(void) {
    int n, pid;
    // 只有父进程继续循环。子进程打印一次就退出，否则每个孩子也继续创建孩子，进程数会迅速增加。
    for (n = 0; n < max_child; n ++) {
        // fork 只调用一次，却让两个进程都从这里继续。孩子读到 0，父亲读到孩子的进程号。
        // 小于 0 表示创建失败，下面的 assert 会在这种情况下报告错误。
        if ((pid = fork()) == 0) {
            cprintf("I am child %d\n", n);
            exit(0);
        }
        assert(pid > 0);
    }

    if (n > max_child) {
        panic("fork claimed to work %d times!\n", n);
    }

    // 每次 wait 回收一个孩子。过早失败表示数量不够，全部回收后再成功一次则表示数量异常。
    for (; n > 0; n --) {
        if (wait() != 0) {
            panic("wait stopped early\n");
        }
    }

    // 已经回收了 32 个孩子，再等一次应返回错误。若仍然成功，就说明有多出来的孩子。
    if (wait() == 0) {
        panic("wait got too many\n");
    }

    cprintf("forktest pass.\n");
    return 0;
}

