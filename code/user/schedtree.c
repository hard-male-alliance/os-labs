#include <error.h>
#include <stdio.h>
#include <ulib.h>

// 创建七组进程，每组再创建八个孩子，形成一棵进程树。它们最初继承同样的八页，随后各写不同页。
// 写时复制（COW）应让每个进程只看到自己的修改。无论调度顺序怎样，父进程也只能回收每个孩子一次。
enum { FAMILIES = 7, LEAVES = 8, PAGE_BYTES = 4096 };
// 数组按页对齐，每一行正好占一页。改动一行的第一个整数就能单独测试这一页是否正确分离。
static volatile int slots[LEAVES][PAGE_BYTES / sizeof(int)] __attribute__((aligned(PAGE_BYTES)));

static void check_pages(int expected)
{
    for (unsigned int i = 0; i < LEAVES; i++)
        assert(slots[i][0] == expected);
}

static void leaf(unsigned int family, unsigned int index)
{
    // 先确认从父进程继承了整组数据，只改自己负责的一页，再多次让出处理器，让其他孩子也有机会写。
    check_pages(100 + family);
    slots[index][0] = 1000 + family;
    for (int i = 0; i < 3; i++)
        yield();

    // 分别运行约 7、11、15、19 毫秒，覆盖短于和长于一次时钟节拍的情况。
    // 结束条件用实际运行时间判断，排队期间时间再长也不能抵消工作量。
    unsigned int start = getcpu_msec(), goal = 7 + 4 * (index % 4);
    while (getcpu_msec() - start < goal)
        for (int i = 0; i < 4096; i++)
            asm volatile("nop");
    // 自己写过的页应保留新值，邻页仍是父进程原值。退出码同时编码组号和孩子编号，方便核对。
    assert(slots[index][0] == (int)(1000 + family));
    assert(slots[(index + 1) % LEAVES][0] == (int)(100 + family));
    exit(65536 + family * 100 + index);
}

static void worker(unsigned int family)
{
    int pids[LEAVES];
    // 每组都应先看到最初的 5，再改成自己的组标记。后面创建的孩子继承这个组标记。
    check_pages(5);
    for (unsigned int i = 0; i < LEAVES; i++)
        slots[i][0] = 100 + family;
    for (unsigned int i = 0; i < LEAVES; i++)
    {
        // 刻意混用不同的预计时长和权重，其中零分别表示时长未知、使用默认权重 1。
        pids[i] = fork_job(i % 4, (i + family) % 5);
        assert(pids[i] >= 0);
        if (pids[i] == 0)
            leaf(family, i);
    }

    // 运行中改变自身权重，再按与创建相反的顺序等待。waitpid 要把退出码写回可能仍共享的用户页，
    // 内核代为写入时也必须遵守写时复制规则。第二次等待同一孩子应报告找不到这个子进程。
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
    // 这里有三代进程。最内层的孩子请求终止自己的父进程，验证正在等待的父进程也能响应退出请求。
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
    // 孙进程可能比它的父进程活得更久。初始进程 init 必须接管并回收它，
    // 之后才能核对最终的就绪队列和内存用量。这里的祖父进程只回收自己的直接孩子。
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
    // 逆序回收各组，每次都确认最外层的八页仍保持初值 5。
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
