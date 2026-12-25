#include <stdio.h>
#include <ulib.h>

int
main(void) {
    int pid, exit_code;
    // 孩子主动让出几次再带一个容易辨认的退出码结束，给父进程尝试不同等待参数的机会。
    if ((pid = fork()) == 0) {
        cprintf("fork ok.\n");
        int i;
        for (i = 0; i < 10; i ++) {
            yield();
        }
        exit(0xbeaf);
    }
    assert(pid > 0);
    // 先传不存在的进程号，再给出超出用户地址范围的写回地址。两次都应失败，且不能提前回收孩子。
    assert(waitpid(-1, NULL) != 0);
    assert(waitpid(pid, (void *)0xC0000000) != 0);
    // 改用栈上的合法地址后，仍应能读到原来的退出码。
    assert(waitpid(pid, &exit_code) == 0 && exit_code == 0xbeaf);
    cprintf("badarg pass.\n");
    return 0;
}

