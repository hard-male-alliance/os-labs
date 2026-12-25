#include <stdio.h>
#include <ulib.h>

// 特意选一个负整数作退出码，检查等待接口能否完整传回有符号值。
int magic = -0x10384;

int
main(void) {
    int pid, code;
    cprintf("I am the parent. Forking the child...\n");
    // 子进程多次让出处理器，模拟父进程已经进入等待、孩子随后才退出的情况。
    if ((pid = fork()) == 0) {
        cprintf("I am the child.\n");
        yield();
        yield();
        yield();
        yield();
        yield();
        yield();
        yield();
        exit(magic);
    }
    else {
        cprintf("I am parent, fork a child pid %d\n",pid);
    }
    assert(pid > 0);
    cprintf("I am the parent, waiting now..\n");

    // 第一次等待应读到原值。孩子只能回收一次，所以再等它或等任意孩子都应失败。
    assert(waitpid(pid, &code) == 0 && code == magic);
    assert(waitpid(pid, &code) != 0 && wait() != 0);
    cprintf("waitpid %d ok.\n", pid);

    cprintf("exit pass.\n");
    return 0;
}

