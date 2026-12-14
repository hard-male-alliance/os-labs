#include <riscv.h>
#include <stdio.h>
#include <ulib.h>
#include <unistd.h>

struct job {
    char name;
    unsigned ticks, weight;
    uint64_t submitted;
    int pid, status;
};

// Put a long job at the head of the queue. B and D expose the FIFO convoy;
// A and C need equal CPU service but compete with weights 1 and 4.
static struct job batch[] = {
    {.name = 'A', .ticks = 24, .weight = 1},
    {.name = 'B', .ticks = 3,  .weight = 1},
    {.name = 'C', .ticks = 24, .weight = 4},
    {.name = 'D', .ticks = 2,  .weight = 1},
    {.name = 'E', .ticks = 8,  .weight = 2},
};

// Wall time would let a descheduled job "finish" while waiting. The CPU
// clock starts at the child's first dispatch and pauses on every switch.
// Batch the work between samples so this is not just an ecall benchmark.
static unsigned work_until(unsigned target_ms)
{
    unsigned cpu;
    while ((cpu = getcpu_msec()) < target_ms) {
        for (unsigned i = 0; i < 4096; i++)
            asm volatile("nop");
    }
    return cpu;
}

// Use the very same timebase as the kernel's CPU accountant. Subtract
// before rounding so a sub-ms change across a boundary stays sub-ms.
static unsigned elapsed_ms(uint64_t start)
{
    return (rdtime() - start) / TIME_COUNTS_PER_MSEC;
}

static unsigned response_ms(const struct job *job)
{
    // Sample on the child's first return from fork, before the work loop.
    // Context restoration and early stack COW faults are already charged
    // to this child. Subtract that service rather than counting it as wait.
    unsigned startup = getcpu_msec();
    return elapsed_ms(job->submitted) - startup;
}

// Unlike the POSIX exit byte, uCore's waitpid returns the full signed int.
// Reserve the sign bit for kernel errors. The 610 ms batch fits in 11 bits
// per wall interval (0..2047 ms); the longest job asks for 240 ms out of
// 0..511 ms of service. Check the limits before packing: a long pause in
// GDB should be visible, not turn into a plausible but wrapped measurement.
enum { CPU_BITS = 9, WALL_BITS = 11 };

static int finish(const struct job *job, unsigned response)
{
    unsigned cpu = work_until(job->ticks * TICK_MSEC);
    unsigned turn = elapsed_ms(job->submitted);
    assert(response <= turn && turn < (1U << WALL_BITS) && cpu < (1U << CPU_BITS));
    return (((response << WALL_BITS) | turn) << CPU_BITS) | cpu;
}

static int start(struct job *job)
{
    // Sample before fork: the parent can be preempted before the syscall
    // returns. Both sides see the same submission time through fork's snapshot.
    job->submitted = rdtime();
    int pid = fork_job(job->ticks, job->weight);
    assert(pid >= 0);
    if (pid > 0)
        job->pid = pid;
    return pid;
}

static void submit(struct job *job)
{
    if (start(job) == 0)
        exit(finish(job, response_ms(job)));
}

static void collect(struct job *job)
{
    assert(waitpid(job->pid, &job->status) == 0);
    assert(job->status >= 0);
}

// Only the runner executes the scenario. The main process's sole job is
// to wait for it; the next scenario starts after this one has been reaped.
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
    unsigned cpu = job->status & ((1U << CPU_BITS) - 1);
    unsigned wall = (unsigned)job->status >> CPU_BITS;
    unsigned turn = wall & ((1U << WALL_BITS) - 1);
    unsigned response = wall >> WALL_BITS;
    unsigned submit_ms = (job->submitted - origin) / TIME_COUNTS_PER_MSEC;
    // These jobs never block during measurement. Turnaround minus service
    // estimates waiting, including fork setup. The two differences use
    // independently rounded samples; a 1 ms gap need not be a preemption.
    cprintf("%s %c %d %u %u %u %u %u %u %d\n", scenario, job->name, job->pid,
            job->weight, job->ticks * TICK_MSEC, submit_ms,
            response, turn, cpu, (int)turn - (int)cpu);
}

static void report_clocks(const char *scenario, uint64_t origin, unsigned tick_start)
{
    // Each SBI timer is rearmed *after* interrupt delivery. Missed time in
    // between is visible to rdtime, but not in delivered ticks * TICK_MSEC.
    unsigned wall = elapsed_ms(origin);
    unsigned tick_ms = gettime_msec() - tick_start;
    cprintf("clock %s: rdtime_ms=%u tick_ms=%u\n", scenario, wall, tick_ms);
}

static void run_batch(void)
{
    // Give the launcher a one-tick estimate and the highest weight so SRTF
    // and strict priority favor completing the batch submission first.
    // Record actual arrivals anyway: fork and its page-table work take
    // measurable time, and even a short launch can cross a tick boundary.
    struct job launcher = {.ticks = 1, .weight = 6};
    if (!start_case(&launcher))
        return;
    unsigned count = sizeof(batch) / sizeof(batch[0]);
    unsigned tick_start = gettime_msec();
    for (unsigned i = 0; i < count; i++)
        submit(&batch[i]);
    for (unsigned i = 0; i < count; i++)
        collect(&batch[i]);
    // Console output costs one system call per character. Keep all UART
    // traffic outside the measured interval, even for the first finisher.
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

    // L itself releases S after 20 ms, inside a default 50 ms quantum.
    // An independent launcher could be stuck behind L under a non-preemptive
    // policy. Waiting now would hand S the CPU voluntarily and hide the very
    // effect being tested. L's own completion is sampled before its wait.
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
