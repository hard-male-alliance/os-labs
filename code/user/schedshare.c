#include <riscv.h>
#include <stdio.h>
#include <ulib.h>
#include <unistd.h>

// 观察同一段时间里各进程分到多少处理器时间。与课程用例 priority.c 相比，这里在第一次调度前
// 就装好权重，并直接读取内核累计的运行时间，减少启动时机和空转循环速度造成的偏差。
enum { WORKERS = 5, WINDOW_MS = 15000 };

static void consume(uint64_t deadline, unsigned int yield_ms)
{
    unsigned int next_yield = yield_ms;
    while (rdtime() < deadline)
    {
        // 所有孩子共用同一截止时刻，即使第一次运行很晚也不会顺延。循环中不打印，
        // 只用实际运行毫秒数判断何时主动让出，等待期间不计入工作量。
        for (unsigned int i = 0; i < 1024; i++)
            asm volatile("nop");
        // yield_ms 为零就持续工作。否则每实际运行满一段指定时长，就主动请求调度一次。
        if (yield_ms && getcpu_msec() >= next_yield)
        {
            next_yield += yield_ms;
            yield();
        }
    }
    exit(getcpu_msec());
}

static void window(const char *name, unsigned int length, unsigned int count, unsigned int yield_ms)
{
    int pids[WORKERS], cpu[WORKERS];
    unsigned int submitted[WORKERS];
    // 把毫秒换成硬件计数单位，只计算一次截止时刻，所有子进程都从父进程继承该值。
    uint64_t start = rdtime();
    uint64_t deadline = start + (uint64_t)length * TIME_COUNTS_PER_MSEC;
    for (unsigned int i = 0; i < count; i++)
    {
        submitted[i] = (rdtime() - start) / TIME_COUNTS_PER_MSEC;
        // 第一组实验给每人不同权重。第二组权重都为 1，只让下标为零的孩子周期性让出处理器。
        pids[i] = fork_job(0, yield_ms ? 1 : i + 1);
        assert(pids[i] >= 0);
        if (pids[i] == 0)
            consume(deadline, i == 0 ? yield_ms : 0);
    }

    // 子进程结束时自行采样，把结果放进 32 位退出码。若等父进程执行 waitpid 才测量，
    // 就可能把等待兄弟进程完成的时间也误算进去。
    for (unsigned int i = 0; i < count; i++)
    {
        assert(waitpid(pids[i], &cpu[i]) == 0);
        assert(cpu[i] >= 0);
    }
    // 同时打印每人的提交时刻和实际用时，便于判断晚到是否影响了份额。
    cprintf("%s: window_ms=%u submitted_ms=", name, length);
    for (unsigned int i = 0; i < count; i++)
        cprintf(" %u", submitted[i]);
    cprintf(" cpu_ms=");
    for (unsigned int i = 0; i < count; i++)
        cprintf(" %d", cpu[i]);
    cprintf("\n");
}

int main(void)
{
    // 第一组连续运行 15 秒，比较权重 1 到 5 的五人。第二组中两人权重相同，
    // 一人每实际运行 2 毫秒就主动让出，另一人继续运行，用来区分“轮数公平”和“时间公平”。
    window("weights 1:2:3:4:5", WINDOW_MS, WORKERS, 0);
    window("equal weights, yield vs busy", 2000, 2, 2);
    cprintf("schedshare pass.\n");
    return 0;
}
