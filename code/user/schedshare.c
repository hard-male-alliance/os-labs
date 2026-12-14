#include <riscv.h>
#include <stdio.h>
#include <ulib.h>
#include <unistd.h>

// Keep priority.c as the course workload. Here we separate two sources of
// noise: install each weight before first dispatch, and ask the kernel how
// long a child actually ran instead of counting iterations of a busy loop.
enum { WORKERS = 5, WINDOW_MS = 15000 };

static void consume(uint64_t deadline, unsigned int yield_ms)
{
    unsigned int next_yield = yield_ms;
    while (rdtime() < deadline)
    {
        // Check a common deadline even on a late first dispatch. The loop
        // never counts off-CPU time as work and has no console traffic.
        for (unsigned int i = 0; i < 1024; i++)
            asm volatile("nop");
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
    uint64_t start = rdtime();
    uint64_t deadline = start + (uint64_t)length * TIME_COUNTS_PER_MSEC;
    for (unsigned int i = 0; i < count; i++)
    {
        submitted[i] = (rdtime() - start) / TIME_COUNTS_PER_MSEC;
        pids[i] = fork_job(0, yield_ms ? 1 : i + 1);
        assert(pids[i] >= 0);
        if (pids[i] == 0)
            consume(deadline, i == 0 ? yield_ms : 0);
    }

    // Closing a child's window in waitpid would charge it for its siblings.
    // The full 32-bit uCore exit status carries the child's own final sample.
    for (unsigned int i = 0; i < count; i++)
    {
        assert(waitpid(pids[i], &cpu[i]) == 0);
        assert(cpu[i] >= 0);
    }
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
    // In the second window the first task explicitly gives up the CPU
    // every 2 ms of service. Same weights, very different turn lengths.
    window("weights 1:2:3:4:5", WINDOW_MS, WORKERS, 0);
    window("equal weights, yield vs busy", 2000, 2, 2);
    cprintf("schedshare pass.\n");
    return 0;
}
