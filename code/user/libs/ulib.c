#include <defs.h>
#include <syscall.h>
#include <stdio.h>
#include <ulib.h>
#include <string.h>

// 正常退出后不会回到用户程序。如果系统调用竟然返回，就报告错误并停在这里。
void
exit(int error_code) {
    sys_exit(error_code);
    cprintf("BUG: exit failed.\n");
    while (1);
}

// 同一次创建调用在父进程中返回孩子的进程号，在孩子中返回零。返回负数表示创建失败。
int
fork(void) {
    return sys_fork();
}

// 除了创建子进程，还可以传入预计需要的节拍数和调度权重。
int
fork_job(uint32_t estimate_ticks, uint32_t weight) {
    return sys_fork_job(estimate_ticks, weight);
}

// 进程号零表示等待任意孩子，空指针表示不取退出状态。
int
wait(void) {
    return sys_wait(0, NULL);
}

// 等待指定孩子，若 store 非空则接收它的退出状态。成功后这个孩子已被回收。
int
waitpid(int pid, int *store) {
    return sys_wait(pid, store);
}

// 用新程序替换当前程序的代码和数据。用户库先算好名字的长度，内核便可以按长度检查。
int
exec(const char *name, const unsigned char *binary, size_t size) {
    return sys_exec(name, strlen(name), binary, size);
}

// 主动让其他就绪进程有机会运行，恢复后从调用点继续。
void
yield(void) {
    sys_yield();
}

// 请求终止目标进程。若还要确认孩子已退出，可调用 waitpid。
int
kill(int pid) {
    return sys_kill(pid);
}

// 查询当前进程的唯一编号。
int
getpid(void) {
    return sys_getpid();
}

// 请求内核打印当前根页表地址和用户区域的映射信息。
void
print_pgdir(void) {
    sys_pgdir();
}

// 系统启动后已处理的时钟节拍换算成毫秒，包括进程排队或睡眠的时间。
unsigned int
gettime_msec(void) {
    return (unsigned int)sys_gettime();
}

// 当前进程真正占用处理器的毫秒数，排队时这个读数不增加。
unsigned int
getcpu_msec(void) {
    return (unsigned int)sys_getcpu();
}

// 设置相对权重。不同策略的解释不同，例如轮转忽略它，抽签把它当票数。
void
lab6_setpriority(uint32_t priority)
{
    sys_lab6_set_priority(priority);
}
