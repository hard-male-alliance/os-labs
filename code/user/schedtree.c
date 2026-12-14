#include <error.h>
#include <stdio.h>
#include <ulib.h>

// Each family inherits the same eight pages. Different leaves then write
// different pages. A scheduling change must never affect address-space
// isolation, nor let a parent collect one exit status twice.
enum { FAMILIES = 7, LEAVES = 8, PAGE_BYTES = 4096 };
static volatile int slots[LEAVES][PAGE_BYTES / sizeof(int)] __attribute__((aligned(PAGE_BYTES)));

static void check_pages(int expected)
{
    for (unsigned int i = 0; i < LEAVES; i++)
        assert(slots[i][0] == expected);
}

static void leaf(unsigned int family, unsigned int index)
{
    check_pages(100 + family);
    slots[index][0] = 1000 + family;
    for (int i = 0; i < 3; i++)
        yield();

    // Alternate CPU bursts shorter and longer than a tick. The completion
    // test is in CPU milliseconds, so waiting never pays for a burst.
    unsigned int start = getcpu_msec(), goal = 7 + 4 * (index % 4);
    while (getcpu_msec() - start < goal)
        for (int i = 0; i < 4096; i++)
            asm volatile("nop");
    assert(slots[index][0] == (int)(1000 + family));
    assert(slots[(index + 1) % LEAVES][0] == (int)(100 + family));
    exit(65536 + family * 100 + index);
}

static void worker(unsigned int family)
{
    int pids[LEAVES];
    check_pages(5);
    for (unsigned int i = 0; i < LEAVES; i++)
        slots[i][0] = 100 + family;
    for (unsigned int i = 0; i < LEAVES; i++)
    {
        pids[i] = fork_job(i % 4, (i + family) % 5);
        assert(pids[i] >= 0);
        if (pids[i] == 0)
            leaf(family, i);
    }

    // Reprice a running task, then block on children in reverse creation
    // order. waitpid itself must split a COW page before writing the status.
    lab6_setpriority(2 + family);
    for (unsigned int i = LEAVES; i-- > 0;)
    {
        assert(waitpid(pids[i], (int *)&slots[i][0]) == 0);
        assert(slots[i][0] == (int)(65536 + family * 100 + i));
        assert(waitpid(pids[i], NULL) == -E_BAD_PROC);
    }
    assert(wait() == -E_BAD_PROC);
    exit(5000 + family);
}

static void adoption(void)
{
    int leader = fork_job(1, 4);
    assert(leader >= 0);
    if (leader == 0)
    {
        int parent = getpid();
        int child = fork_job(0, 1);
        assert(child >= 0);
        if (child == 0)
        {
            assert(kill(parent) == 0);
            yield();
            exit(0);
        }
        waitpid(child, NULL);
        panic("killed leader resumed");
    }
    // The grandchild can outlive the leader. init must adopt and reap it
    // before comparing the final ready queue and memory with their baselines.
    int status;
    assert(waitpid(leader, &status) == 0 && status == -E_KILLED);
}

int main(void)
{
    int pids[FAMILIES];
    for (unsigned int i = 0; i < LEAVES; i++)
        slots[i][0] = 5;
    for (unsigned int i = 0; i < FAMILIES; i++)
    {
        pids[i] = fork_job(0, 1 + i % 4);
        assert(pids[i] >= 0);
        if (pids[i] == 0)
            worker(i);
    }
    for (unsigned int i = FAMILIES; i-- > 0;)
    {
        int status;
        assert(waitpid(pids[i], &status) == 0 && status == (int)(5000 + i));
        check_pages(5);
    }
    assert(wait() == -E_BAD_PROC);
    for (int i = 0; i < 5; i++)
        adoption();
    cprintf("schedtree pass: 7 x 8 COW leaves and 5 kill/adopt rounds.\n");
    return 0;
}
