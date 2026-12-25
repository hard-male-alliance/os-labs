#ifndef __KERN_PROCESS_PROC_H__
#define __KERN_PROCESS_PROC_H__

#include <defs.h>
#include <list.h>
#include <trap.h>
#include <memlayout.h>
#include <skew_heap.h>

// 进程是一个程序正在运行的实例。下面四个状态描述它从创建到被回收的过程。
enum proc_state
{
    PROC_UNINIT = 0,  // 刚分配好记录，尚未准备就绪
    PROC_SLEEPING,    // 在等某个事件，例如子进程退出
    PROC_RUNNABLE,    // 可以运行，可能在排队，也可能正在使用处理器
    PROC_ZOMBIE,      // 已退出但还没被父进程回收，称为僵尸进程
};

// 上下文记录内核函数暂停时必须保存的寄存器。字段顺序要与 switch.S 的读写偏移一致。
// ra 保存返回地址，sp 指向栈顶，s0 到 s11 由被调用的函数负责保留。
struct context
{
    uintptr_t ra;
    uintptr_t sp;
    uintptr_t s0;
    uintptr_t s1;
    uintptr_t s2;
    uintptr_t s3;
    uintptr_t s4;
    uintptr_t s5;
    uintptr_t s6;
    uintptr_t s7;
    uintptr_t s8;
    uintptr_t s9;
    uintptr_t s10;
    uintptr_t s11;
};

// 进程名最多保留 15 字节。允许的号码多于进程数量上限，分配新号码时才有空位可选。
#define PROC_NAME_LEN 15
#define MAX_PROCESS 4096
#define MAX_PID (MAX_PROCESS * 2)

extern list_entry_t proc_list;

// 进程控制块（PCB）是内核为每个进程保存的一份记录。下文的“父”和“子”表示谁创建了谁。
struct proc_struct
{
    enum proc_state state;                   // 当前处于上面的哪一种状态
    int pid;                                 // 进程号（PID），用来指明某个进程
    int runs;                                // 被选中运行的次数，连续选中同一进程也计数
    uintptr_t kstack;                        // 内核栈底部地址，栈用来保存函数调用现场
    volatile bool need_resched;              // 是否需要重新调度，时钟中断也会修改它
    struct proc_struct *parent;              // 父进程的控制块
    struct mm_struct *mm;                    // 虚拟地址空间的管理信息，纯内核线程可为空
    struct context context;                  // 再次运行时从这里恢复内核现场
    struct trapframe *tf;                    // 陷阱帧，记录发生中断、异常或系统调用时的现场
    uintptr_t pgdir;                         // 根页表的物理地址，用来查找虚拟地址对应的物理页
    uint32_t flags;                          // 标志位，例如收到退出请求
    char name[PROC_NAME_LEN + 1];            // 进程名，多留一字节放字符串结束符
    list_entry_t list_link;                  // 在进程总表中的链接
    list_entry_t hash_link;                  // 在按进程号查找的哈希表中的链接
    int exit_code;                           // 退出状态，供父进程读取
    uint32_t wait_state;                     // 睡眠时正在等什么
    struct proc_struct *cptr, *yptr, *optr;  // 孩子链表的首节点、较新和较旧的相邻兄弟

    // 实验六重点。正在运行和排队等待都叫 PROC_RUNNABLE。调度完成后，只有排队者的 rq 非空。
    // 同一个进程可以同时出现在多张表里，run_link 专供就绪队列使用，不能拿 list_link 代替。
    struct run_queue *rq;             // 所属就绪队列，离队时清空
    list_entry_t run_link;            // 链表类调度策略使用的节点
    int time_slice;                   // 时间片剩余的时钟节拍数，单位并非毫秒
    skew_heap_entry_t lab6_run_pool;  // 步长和公平调度使用的斜堆节点
    union
    {
        uint32_t lab6_stride;         // 步长调度的累计值，每次选中才加一个步长
        uint32_t vruntime_remainder;  // 公平调度保留的除法余数，下一次继续计算
    };
    uint32_t lab6_priority;  // 相对权重，按比例调度时数值越大，预期份额越大

    uint64_t runtime;         // 实际使用处理器的时长，单位与 rdtime 读数一致
    uint32_t burst_estimate;  // 预计需要的节拍数，零表示未知
    // 一次启动只选一种调度策略，所以不同策略的数据可用 union（联合体）共用内存。
    // 进程睡眠时这些记录还在，唤醒后不必重新分配或按进程号查询。
    union
    {
        struct
        {
            uint64_t vruntime, accounted_runtime;  // 公平调度的虚拟时间、已折算过的实际用时
        };
        uint64_t ready_since;  // 最高响应比调度中，进程开始排队时的节拍编号
        struct
        {
            uint32_t level, boost_epoch;  // 反馈队列的层号、最近一次全体提升的轮次
            uint64_t level_end;           // 本层额度用尽时的累计运行时间
        };
    };
};

#define PF_EXITING 0x00000001  // 已收到退出请求

// 等子进程退出时允许被终止请求唤醒，两个标志用按位或组合在一起。
#define WT_CHILD (0x00000001 | WT_INTERRUPTED)
#define WT_INTERRUPTED 0x80000000  // 最高位为 1 表示这次等待可以被打断

// 已知结构体中某个节点的地址，减去它在结构体内的偏移，就找回了整个控制块。
#define le2proc(le, member) \
    to_struct((le), struct proc_struct, member)

// 分别指向空闲进程、初始进程和正在运行的进程。它们是指针，指向的对象有可能相同。
extern struct proc_struct *idleproc, *initproc, *current;

void proc_init(void);
void proc_run(struct proc_struct *proc);
int kernel_thread(int (*fn)(void *), void *arg, uint32_t clone_flags);

char *set_proc_name(struct proc_struct *proc, const char *name);
char *get_proc_name(struct proc_struct *proc);
void cpu_idle(void) __attribute__((noreturn));

// 实验六通过调度策略修改权重。轮转调度不看权重，步长调度用它决定每次增加多少。
void lab6_set_priority(uint32_t priority);

struct proc_struct *find_proc(int pid);
int do_fork(uint32_t clone_flags, uintptr_t stack, struct trapframe *tf);
int do_fork_job(uint32_t clone_flags, uintptr_t stack, struct trapframe *tf,
                uint32_t estimate_ticks, uint32_t weight);
int do_exit(int error_code);
int do_yield(void);
int do_execve(const char *name, size_t len, unsigned char *binary, size_t size);
int do_wait(int pid, int *code_store);
int do_kill(int pid);
#endif  /* 头文件保护结束，宏名为 __KERN_PROCESS_PROC_H__ */
