#include <riscv.h>
#include <stdio.h>
#include <ulib.h>
#include <unistd.h>

// 这里把一次需要处理器完成的工作称为作业。一个子进程执行一个作业。
struct job {
    char name;
    unsigned ticks, weight;  // 目标运行节拍数、调度权重
    uint64_t submitted;      // 创建前的硬件计时器读数
    int pid, status;         // 子进程号和它返回的测量结果
};

// 故意让长作业 A 先到。先来先服务时，短作业 B、D 也得跟在长作业后面等，这叫护航效应。
// A 和 C 需要相同的处理器时间，但权重分别为 1 和 4，便于观察按权重调度的差别。
static struct job batch[] = {
    {.name = 'A', .ticks = 24, .weight = 1},
    {.name = 'B', .ticks = 3,  .weight = 1},
    {.name = 'C', .ticks = 24, .weight = 4},
    {.name = 'D', .ticks = 2,  .weight = 1},
    {.name = 'E', .ticks = 8,  .weight = 2},
};

// 目标是实际使用处理器多少毫秒。如果直接看经过时间，作业可能光排队就“完成”了。
// getcpu_msec 从孩子第一次运行开始计时，切走时暂停。每次测量之间执行一批空操作 nop，
// 避免时间几乎全花在反复发起系统调用上。
static unsigned work_until(unsigned target_ms)
{
    unsigned cpu;
    while ((cpu = getcpu_msec()) < target_ms) {
        for (unsigned i = 0; i < 4096; i++)
            asm volatile("nop");
    }
    return cpu;
}

// 计算从提交起经过的时间，包含等待。使用内核计时所用的硬件计数器，先做减法再转成毫秒，
// 这样从 0.9 毫秒走到 1.1 毫秒就不会被误算为整整 1 毫秒。
static unsigned elapsed_ms(uint64_t start)
{
    return (rdtime() - start) / TIME_COUNTS_PER_MSEC;
}

static unsigned response_ms(const struct job *job)
{
    // 子进程刚从 fork 返回、还没开始工作循环时采样。恢复寄存器、第一次写栈引起的写时复制
    // 已经算进它的用时，减去这部分才能估算首次响应前等了多久。
    unsigned startup = getcpu_msec();
    return elapsed_ms(job->submitted) - startup;
}

// uCore 的 waitpid 可以取回完整的有符号整数，用最高位表示正负，负值留给内核错误。
// 剩余 31 位从高到低分别保存响应时间 11 位、周转时间 11 位、处理器时间 9 位。
// 前两项各可表示 0 到 2047 毫秒，最后一项可表示 0 到 511 毫秒。整批目标用时 610 毫秒，
// 最长作业需 240 毫秒。先检查范围，避免调试器长暂停导致高位被截掉却看似合理。
enum { CPU_BITS = 9, WALL_BITS = 11 };

static int finish(const struct job *job, unsigned response)
{
    unsigned cpu = work_until(job->ticks * TICK_MSEC);
    // 周转时间指从提交到完成的全部时间。每次左移都是给右侧即将放入的字段腾出空间。
    unsigned turn = elapsed_ms(job->submitted);
    assert(response <= turn && turn < (1U << WALL_BITS) && cpu < (1U << CPU_BITS));
    return (((response << WALL_BITS) | turn) << CPU_BITS) | cpu;
}

static int start(struct job *job)
{
    // 创建前记录提交时刻。父进程在系统调用返回前就可能被抢占，若回来后才计时就晚了。
    // 创建时子进程继承了这份数据，父子两边读到相同的起点。
    job->submitted = rdtime();
    int pid = fork_job(job->ticks, job->weight);
    assert(pid >= 0);
    if (pid > 0)
        job->pid = pid;
    return pid;
}

// 只有子进程收到零返回值。它测量自己的首次响应和运行时长，再把打包的结果作为退出码。
static void submit(struct job *job)
{
    if (start(job) == 0)
        exit(finish(job, response_ms(job)));
}

// 父进程按进程号收集结果。先检查等待操作成功，再确认孩子没有以负错误码退出。
static void collect(struct job *job)
{
    assert(waitpid(job->pid, &job->status) == 0);
    assert(job->status >= 0);
}

// 每个场景由一个单独的子进程执行。主进程只等它结束并回收它，之后才开始下一个场景。
static bool start_case(struct job *runner)
{
    if (start(runner) == 0)
        return true;
    collect(runner);
    assert(runner->status == 0);
    return false;
}

static void report(const char *scenario, const struct job *job, uint64_t origin)
{
    // 按 finish 打包时的相反顺序，先用低位全为 1 的掩码取出处理器时间，再右移拆出其余两项。
    unsigned cpu = job->status & ((1U << CPU_BITS) - 1);
    unsigned wall = (unsigned)job->status >> CPU_BITS;
    unsigned turn = wall & ((1U << WALL_BITS) - 1);
    unsigned response = wall >> WALL_BITS;
    unsigned submit_ms = (job->submitted - origin) / TIME_COUNTS_PER_MSEC;
    // 这些作业在测量中不主动阻塞，因此“周转时间减实际用时”可估算等待，包含创建开销。
    // 两个读数分别舍去不足一毫秒的部分，出现 1 毫秒差值不一定代表发生过抢占。
    cprintf("%s %c %d %u %u %u %u %u %u %d\n", scenario, job->name, job->pid,
            job->weight, job->ticks * TICK_MSEC, submit_ms,
            response, turn, cpu, (int)turn - (int)cpu);
}

static void report_clocks(const char *scenario, uint64_t origin, unsigned tick_start)
{
    // 每次实际处理中断后才重新设置定时器。rdtime 一直在走，若中断延迟，
    // 用已处理的节拍数乘每拍毫秒数就会比实际经过时间少。
    unsigned wall = elapsed_ms(origin);
    unsigned tick_ms = gettime_msec() - tick_start;
    cprintf("clock %s: rdtime_ms=%u tick_ms=%u\n", scenario, wall, tick_ms);
}

static void run_batch(void)
{
    // 给提交作业的进程设最短的预计时长和最高的权重，尽量让它在最短剩余时间或固定优先级策略下
    // 先把所有作业提交完。逐个创建进程和复制页表仍会耗时，甚至跨过一次中断，因此记录真实到达时间。
    struct job launcher = {.ticks = 1, .weight = 6};
    if (!start_case(&launcher))
        return;
    unsigned count = sizeof(batch) / sizeof(batch[0]);
    unsigned tick_start = gettime_msec();
    // 先提交所有作业，再逐个等待。如果提交一个就等一个，就看不到它们竞争处理器的过程。
    for (unsigned i = 0; i < count; i++)
        submit(&batch[i]);
    for (unsigned i = 0; i < count; i++)
        collect(&batch[i]);
    // 控制台每输出一个字符就要调用一次内核。等测量结束才打印，避免串口输出拖慢其他作业。
    report_clocks("batch", batch[0].submitted, tick_start);
    for (unsigned i = 0; i < count; i++)
        report("batch", &batch[i], batch[0].submitted);
    exit(0);
}

static void run_late(void)
{
    struct job long_job = {.name = 'L', .ticks = 24, .weight = 1};
    struct job urgent = {.name = 'S', .ticks = 2, .weight = 5};
    unsigned tick_start = gettime_msec();
    if (!start_case(&long_job))
        return;

    // 长作业 L 自己运行约 20 毫秒后创建短作业 S，时刻落在默认 50 毫秒时间片内部。
    // 如果另设提交进程，它可能在非抢占策略下被 L 挡住。若 L 创建 S 后立刻等待，
    // 又会主动交出处理器，看不出策略是否抢占。因此 L 先完成并测量自己，再等 S。
    unsigned response = response_ms(&long_job);
    long_job.pid = getpid();
    work_until(20);
    submit(&urgent);
    long_job.status = finish(&long_job, response);
    collect(&urgent);
    report_clocks("late", long_job.submitted, tick_start);
    report("late", &long_job, long_job.submitted);
    report("late", &urgent, long_job.submitted);
    exit(0);
}

int main(void)
{
    cprintf("schedmix: ms, tick %u ms, wait = turnaround - cpu (estimate)\n", TICK_MSEC);
    cprintf("case job pid weight target submit response turnaround cpu wait\n");
    run_batch();
    run_late();
    cprintf("schedmix pass.\n");
    return 0;
}
