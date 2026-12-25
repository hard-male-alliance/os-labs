#include <ulib.h>
#include <stdio.h>

// 连续请求调度，增加其他进程运行到预期位置的机会。每次让出都不保证一定换人。
void
do_yield(void) {
    yield();
    yield();
    yield();
    yield();
    yield();
    yield();
}

int parent, pid1, pid2;

// 第一个孩子故意一直空转，正常情况下父进程会阻塞在等待它退出的位置。
void
loop(void) {
    cprintf("child 1.\n");
    while (1);
}

// 第二个孩子先请求终止正在等待的父进程，再请求终止空转的兄弟进程，验证等待可以被打断。
void
work(void) {
    cprintf("child 2.\n");
    do_yield();
    if (kill(parent) == 0) {
        cprintf("kill parent ok.\n");
        do_yield();
        if (kill(pid1) == 0) {
            cprintf("kill child1 ok.\n");
            exit(0);
        }
    }
    exit(-1);
}

int
main(void) {
    // 在创建孩子前保存父进程号，第二个孩子还会继承第一个孩子的进程号。
    parent = getpid();
    if ((pid1 = fork()) == 0) {
        loop();
    }

    assert(pid1 > 0);

    if ((pid2 = fork()) == 0) {
        work();
    }
    // 父进程等第一个孩子。按测试预期，父进程会被终止，不能正常返回执行下一条 panic。
    if (pid2 > 0) {
        cprintf("wait child 1.\n");
        waitpid(pid1, NULL);
        panic("waitpid %d returns\n", pid1);
    }
    else {
        kill(pid1);
    }
    panic("FAIL: T.T\n");
}

