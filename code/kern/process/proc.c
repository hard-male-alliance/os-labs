#include <proc.h>
#include <kmalloc.h>
#include <string.h>
#include <sync.h>
#include <pmm.h>
#include <error.h>
#include <sched.h>
#include <elf.h>
#include <vmm.h>
#include <trap.h>
#include <stdio.h>
#include <stdlib.h>
#include <assert.h>
#include <unistd.h>
#include <kmonitor.h>
#include <sbi.h>

/*
 * 看一个进程时，先分清它可能同时参加的三种关系。
 * 进程总表和按进程号（PID）查找的哈希表，从创建成功到父进程回收一直保留记录。
 * 父子和兄弟链表，决定谁能等待并读取退出状态。
 * 就绪队列，只收已经可以运行、正在等待处理器的进程。
 *
 * 调试时若队列里找不到某进程，先看 state 和 rq。正在运行的进程也是 PROC_RUNNABLE，
 * 但 rq 为空。睡眠和已退出的进程同样不排队。没人可运行时由空闲进程占位。
 */
list_entry_t proc_list;

#define HASH_SHIFT 10
#define HASH_LIST_SIZE (1 << HASH_SHIFT)
#define pid_hashfn(x) (hash32(x, HASH_SHIFT))

static list_entry_t hash_list[HASH_LIST_SIZE];

// 空闲进程，普通队列为空时运行
struct proc_struct *idleproc = NULL;
// 初始进程，负责启动用户程序并接管失去父进程的孩子
struct proc_struct *initproc = NULL;
// 当前使用处理器的进程
struct proc_struct *current = NULL;

static int nr_process = 0;

void kernel_thread_entry(void);
void forkrets(struct trapframe *tf) __attribute__((noreturn));
void switch_to(struct context *from, struct context *to);

//lab5 function2 2413077 2410824 2413174  分配进程控制块
//lab6 function1-1 2413077 2410824 2413174 更新 alloc_proc 的调度字段
static struct proc_struct *alloc_proc(void)
{
    struct proc_struct *proc = kmalloc(sizeof(*proc));
    if (proc != NULL)
    {
        // 先整体清零。-1 暂代尚未分配的进程号，地址空间准备好之前沿用内核根页表。
        memset(proc, 0, sizeof(*proc));
        proc->state = PROC_UNINIT;
        proc->pid = -1;
        proc->pgdir = boot_pgdir_pa;

        // 链表节点和斜堆节点直接嵌入进程控制块，和它一起分配、回收。
        // 未使用的循环链表节点指向自己，空闲堆节点的父、左、右指针都为空。
        // 堆中只有一个节点时这三个指针也为空，所以用 rq 判断是否在排队。
        // 这里只有初始化，等 wakeup_proc 唤醒进程才第一次入队。
        proc->rq = NULL;
        list_init(&proc->run_link);
        skew_heap_init(&proc->lab6_run_pool);
        // 时间片为零表示等待策略首次分配。步长累计值从零起算，初始权重取 1，避免用零做除数。
        proc->time_slice = 0;
        proc->lab6_stride = 0;
        proc->lab6_priority = 1;
    }
    return proc;
}

// 设置进程名。先把缓冲区清零，再限长复制，即使名字太长，末尾也留有结束符。
char *
set_proc_name(struct proc_struct *proc, const char *name)
{
    memset(proc->name, 0, sizeof(proc->name));
    return memcpy(proc->name, name, strnlen(name, PROC_NAME_LEN));
}

// 取出进程名。返回的静态缓冲区由多次调用共用，下一次调用会覆盖上一次结果。
char *
get_proc_name(struct proc_struct *proc)
{
    static char name[PROC_NAME_LEN + 1];
    memset(name, 0, sizeof(name));
    return memcpy(name, proc->name, PROC_NAME_LEN);
}

// 把新加入的孩子放到链表最前面。optr 指向原来的首节点，原首节点的 yptr 再指回新节点。
static void link_child(struct proc_struct *parent, struct proc_struct *child)
{
    child->parent = parent;
    child->yptr = NULL;
    child->optr = parent->cptr;
    if (child->optr != NULL)
        child->optr->yptr = child;
    parent->cptr = child;
}

// 新进程加入总表和父进程的孩子链表，同时更新进程总数。
static void set_links(struct proc_struct *proc)
{
    list_add_before(&proc_list, &proc->list_link);
    link_child(current, proc);
    nr_process++;
}

// 回收时从总表摘下进程，并让相邻兄弟重新连起来。若删的是孩子链表的首节点，还要改父进程的 cptr。
static void
remove_links(struct proc_struct *proc)
{
    list_del(&(proc->list_link));
    if (proc->optr != NULL)
    {
        proc->optr->yptr = proc->yptr;
    }
    if (proc->yptr != NULL)
    {
        proc->yptr->optr = proc->optr;
    }
    else
    {
        proc->parent->cptr = proc->optr;
    }
    nr_process--;
}

// 分配未被占用的正整数作为进程号。last_pid 和 next_safe 是静态变量，调用结束后仍保留。
// 上次扫描已确认两者之间的号码空闲，只有到达边界或绕回 1 时才需要重新扫描。
static int
get_pid(void)
{
    static_assert(MAX_PID > MAX_PROCESS);
    struct proc_struct *proc;
    list_entry_t *list = &proc_list, *le;
    static int next_safe = MAX_PID, last_pid = MAX_PID;
    // 例如已用号码为 1、4、7，刚分配了 2，已知下个边界是 4，就能直接发放 3。
    // 再往后到达 4，需要重新检查，因为 4 可能还在使用，也可能已经被回收。
    if (++last_pid >= MAX_PID)
    {
        last_pid = 1;
        goto inside;
    }
    if (last_pid >= next_safe)
    {
    inside:
        next_safe = MAX_PID;
    repeat:
        le = list;
        while ((le = list_next(le)) != list)
        {
            proc = le2proc(le, list_link);
            // 遇到已用号码就试下一个。若越过已知安全范围，要从头复查，避免与前面看过的进程重号。
            if (proc->pid == last_pid)
            {
                if (++last_pid >= next_safe)
                {
                    if (last_pid >= MAX_PID)
                    {
                        last_pid = 1;
                    }
                    next_safe = MAX_PID;
                    goto repeat;
                }
            }
            else if (proc->pid > last_pid && next_safe > proc->pid)
            {
                next_safe = proc->pid;
            }
        }
    }
    return last_pid;
}

// 新进程的第一次切换直接到这里，之前没有暂停在 trap 的返回路径上。
// 若它排队等第一次运行时已收到终止请求，必须在这里检查。否则交给汇编恢复陷阱帧。
static void forkret(void)
{
    if (current->flags & PF_EXITING)
        do_exit(-E_KILLED);
    forkrets(current->tf);
}

// 按进程号算出桶号，把进程挂到对应链表里。一个桶可以放多个进程。
static void
hash_proc(struct proc_struct *proc)
{
    list_add(hash_list + pid_hashfn(proc->pid), &(proc->hash_link));
}

// 回收进程时移除它在哈希表中的链接。
static void
unhash_proc(struct proc_struct *proc)
{
    list_del(&(proc->hash_link));
}

// 查找进程时先定位桶，再逐个对比进程号，避免把落在同一桶的不同进程认错。
struct proc_struct *
find_proc(int pid)
{
    if (0 < pid && pid < MAX_PID)
    {
        list_entry_t *list = hash_list + pid_hashfn(pid), *le = list;
        while ((le = list_next(le)) != list)
        {
            struct proc_struct *proc = le2proc(le, hash_link);
            if (proc->pid == pid)
            {
                return proc;
            }
        }
    }
    return NULL;
}

// 申请 KSTACKPAGE 个连续物理页作为内核栈，保存进程进入内核后的函数调用现场。
static int
setup_kstack(struct proc_struct *proc)
{
    struct Page *page = alloc_pages(KSTACKPAGE);
    if (page != NULL)
    {
        proc->kstack = (uintptr_t)page2kva(page);
        return 0;
    }
    return -E_NO_MEM;
}

// 由栈底的内核虚拟地址找到对应物理页，归还整段栈空间。
static void
put_kstack(struct proc_struct *proc)
{
    free_pages(kva2page((void *)(proc->kstack)), KSTACKPAGE);
}

// 用一页存放根页表，复制启动页表中的内核映射，让新地址空间也能访问内核代码和栈。
static int
setup_pgdir(struct mm_struct *mm)
{
    struct Page *page;
    if ((page = alloc_page()) == NULL)
    {
        return -E_NO_MEM;
    }
    pde_t *pgdir = page2kva(page);
    memcpy(pgdir, boot_pgdir_va, PGSIZE);

    mm->pgdir = pgdir;
    return 0;
}

// 归还根页表本身。下级页表和用户数据页由 exit_mmap 先处理。
static void
put_pgdir(struct mm_struct *mm)
{
    free_page(kva2page(mm->pgdir));
}

// 先建地址空间描述，再分配根页表。第二步失败时要把第一步申请的内存也归还。
static struct mm_struct *new_mm(void)
{
    struct mm_struct *mm = mm_create();
    if (mm != NULL && setup_pgdir(mm) != 0)
    {
        mm_destroy(mm);
        return NULL;
    }
    return mm;
}

// 依次释放用户映射和下级页表、根页表、管理结构，后一步依赖前一步已经完成。
static void destroy_mm(struct mm_struct *mm)
{
    exit_mmap(mm);
    put_pgdir(mm);
    mm_destroy(mm);
}

static void use_mm(struct mm_struct *mm)
{
    // 替换程序和退出进程都可能释放旧地址空间的最后一个引用。必须先让处理器改用新页表，
    // 再销毁旧表。各个根页表都映射了同一份内核栈，因此切换时仍能继续执行当前函数。
    struct mm_struct *old = current->mm;
    current->mm = mm;
    current->pgdir = mm != NULL ? PADDR(mm->pgdir) : boot_pgdir_pa;
    lsatp(current->pgdir);
    flush_tlb();
    if (old != NULL && mm_count_dec(old) == 0)
        destroy_mm(old);
}

//lab5 function3 2413077 2410824 2413174  为子进程准备地址空间
static int copy_mm(uint32_t clone_flags, struct proc_struct *proc)
{
    struct mm_struct *src = current->mm, *mm = src;
    // 内核线程可能没有用户地址空间。指定 CLONE_VM 时共享原地址空间，否则复制映射。
    if (src == NULL)
        return 0;
    if (!(clone_flags & CLONE_VM))
    {
        mm = new_mm();
        if (mm == NULL)
            return -E_NO_MEM;
        // 复制期间锁住源地址空间。失败时销毁尚未交给子进程的新空间。
        lock_mm(src);
        int ret = dup_mmap(mm, src);
        unlock_mm(src);
        if (ret != 0)
        {
            destroy_mm(mm);
            return ret;
        }
    }
    // 无论共享还是新建，都要记录这个使用者，最后一个使用者离开时才释放。
    mm_count_inc(mm);
    proc->mm = mm;
    proc->pgdir = PADDR(mm->pgdir);
    return 0;
}

static void copy_thread(struct proc_struct *proc, uintptr_t stack, struct trapframe *tf)
{
    // 有两个返回位置。context.ra 让 switch_to 首先进入内核的 forkret，
    // 陷阱帧的 epc 再告诉返回指令 sret 要去执行哪条指令。用户调用 fork 时，
    // 父进程的 epc 已越过系统调用指令 ecall，子进程将返回值寄存器 a0 改为零。
    proc->tf = (struct trapframe *)(proc->kstack + KSTACKSIZE) - 1;
    *proc->tf = *tf;
    proc->tf->gpr.a0 = 0;
    // 内核线程把栈顶一帧留给以后加载用户程序，普通子进程则直接使用传入的用户栈指针。
    proc->tf->gpr.sp = trap_in_kernel(tf) ? (uintptr_t)proc->tf : stack;
    proc->context.ra = (uintptr_t)forkret;
    proc->context.sp = (uintptr_t)proc->tf;
}

//lab5 function3 2413077 2410824 2413174  创建子进程，默认用时未知，权重为 1
int do_fork(uint32_t clone_flags, uintptr_t stack, struct trapframe *tf)
{
    return do_fork_job(clone_flags, stack, tf, 0, 1);
}

int do_fork_job(uint32_t clone_flags, uintptr_t stack, struct trapframe *tf,
                uint32_t estimate_ticks, uint32_t weight)
{
    // 先检查进程个数上限，再依次申请控制块、内核栈、地址空间并准备首次运行的寄存器。
    if (nr_process >= MAX_PROCESS)
        return -E_NO_FREE_PROC;
    struct proc_struct *proc = alloc_proc();
    if (proc == NULL)
        return -E_NO_MEM;

    int ret = setup_kstack(proc);
    if (ret != 0)
        goto free_proc;
    ret = copy_mm(clone_flags, proc);
    if (ret != 0)
        goto free_stack;
    copy_thread(proc, stack, tf);

    // 预计时长只供排序参考，超出后仍能运行。必须在第一次调度之前填好它和权重，
    // 若等子进程自己设置，调度器就无法在第一轮辨认短作业。
    proc->burst_estimate = estimate_ticks;
    proc->lab6_priority = weight ? weight : 1;

    // 单硬件线程上关中断，把登记和唤醒连在一起完成。孩子入队前必须已经准备好，
    // 能按号码找到，也能被父进程等待。返回给父进程的是孩子的进程号。
    bool intr_flag;
    local_intr_save(intr_flag);
    ret = proc->pid = get_pid();
    hash_proc(proc);
    set_links(proc);
    wakeup_proc(proc);
    local_intr_restore(intr_flag);
    return ret;

// 失败时按申请的相反顺序释放。若连栈都没申请成功，就直接跳到 free_proc。
free_stack:
    put_kstack(proc);
free_proc:
    kfree(proc);
    return ret;
}

//lab5 function2 2413077 2410824 2413174  用创建进程的步骤启动一个内核线程
int kernel_thread(int (*fn)(void *), void *arg, uint32_t clone_flags)
{
    // 构造一份像中断时保存的现场。s0 放函数地址，s1 放参数，入口汇编负责调用。
    // 设置 SPP 使 sret 回到内核态，SPIE 让返回后可以响应中断。
    struct trapframe tf = {0};
    tf.gpr.s0 = (uintptr_t)fn;
    tf.gpr.s1 = (uintptr_t)arg;
    tf.status = (read_csr(sstatus) | SSTATUS_SPP | SSTATUS_SPIE) & ~SSTATUS_SIE;
    tf.epc = (uintptr_t)kernel_thread_entry;
    return do_fork(clone_flags | CLONE_VM, 0, &tf);
}

// 父进程可能在等其他事件，只有明确在等孩子时才唤醒。
static void wake_waiting_parent(struct proc_struct *parent)
{
    if (parent->wait_state == WT_CHILD)
        wakeup_proc(parent);
}

//lab5 function4 2413077 2410824 2413174  进程退出，留下退出状态等待回收
int do_exit(int error_code)
{
    if (current == idleproc || current == initproc)
        panic("cannot exit idle or init");

    bool intr_flag;
    local_intr_save(intr_flag);
    if (current->mm != NULL)
        use_mm(NULL);
    // 先标为僵尸进程，确保调度器不会把它放回就绪队列。此时还不能释放自己的内核栈，
    // 因为接下来 schedule 和 switch_to 仍用这块栈。等父进程回收时再释放。
    current->exit_code = error_code;
    current->state = PROC_ZOMBIE;
    wake_waiting_parent(current->parent);

    // 把孩子逐个交给初始进程。若某个孩子也已退出，要提醒新的父进程来回收。
    while (current->cptr != NULL)
    {
        struct proc_struct *child = current->cptr;
        current->cptr = child->optr;
        link_child(initproc, child);
        if (child->state == PROC_ZOMBIE)
            wake_waiting_parent(initproc);
    }
    schedule();
    panic("scheduled a zombie");
}

int do_yield(void)
{
    // 主动让出和时间片耗尽都在返回用户态前检查调度请求。
    // 主动让出只要求重新选一次，轮转等策略会保留未用完的拍数。
    current->need_resched = true;
    return 0;
}

// 终止请求先标记目标。如果目标正处于允许打断的等待，唤醒它，让它有机会自己完成退出。
int do_kill(int pid)
{
    bool intr_flag;
    local_intr_save(intr_flag);
    struct proc_struct *proc = find_proc(pid);
    int ret = -E_INVAL;
    // initproc 还要接管失去父进程的孩子，所以这里保护它。找不到目标时也返回参数错误。
    if (proc != NULL && proc != initproc)
    {
        ret = -E_KILLED;
        if (!(proc->flags & PF_EXITING) && proc->state != PROC_ZOMBIE)
        {
            proc->flags |= PF_EXITING;
            if (proc->wait_state & WT_INTERRUPTED)
                wakeup_proc(proc);
            ret = 0;
        }
    }
    local_intr_restore(intr_flag);
    return ret;
}

// pid 为零表示任意孩子。没找到僵尸时还需区分“孩子还在运行”和“根本没有符合条件的孩子”。
static struct proc_struct *wait_target(int pid, bool *has_child)
{
    for (struct proc_struct *child = current->cptr; child != NULL; child = child->optr)
    {
        if (pid != 0 && pid != child->pid)
            continue;
        *has_child = true;
        if (child->state == PROC_ZOMBIE)
            return child;
    }
    return NULL;
}

//lab5 function2 2413077 2410824 2413174  等待并回收子进程
int do_wait(int pid, int *code_store)
{
    // 父进程想接收退出状态时，先确认给出的地址允许写入一个完整的整数。
    if (code_store != NULL &&
        !user_mem_check(current->mm, (uintptr_t)code_store, sizeof(*code_store), true))
        return -E_INVAL;

    bool intr_flag;
    local_intr_save(intr_flag);
    struct proc_struct *child;
    for (;;)
    {
        bool has_child = false;
        child = wait_target(pid, &has_child);
        if (child != NULL)
            break;
        if (!has_child)
        {
            local_intr_restore(intr_flag);
            return -E_BAD_PROC;
        }
        // 从检查孩子到把自己设为睡眠必须连续完成。否则孩子可能在中间退出，
        // 唤醒了尚未睡下的父进程，父进程随后睡下就错过了通知。
        // 别的孩子退出也会唤醒父进程，醒来要回到循环重新找，不能直接断定指定的孩子已退出。
        current->state = PROC_SLEEPING;
        current->wait_state = WT_CHILD;
        schedule();
        if (current->flags & PF_EXITING)
            do_exit(-E_KILLED);
    }

    // 写回退出码可能触发写时复制（COW），即写共享页之前先复制一份，这一步仍可能缺内存。
    // 只有写回成功才把孩子从各张表中移除，失败时保留记录供下次重试。
    if (code_store != NULL &&
        !copy_to_user(current->mm, code_store, &child->exit_code, sizeof(*code_store)))
    {
        local_intr_restore(intr_flag);
        return -E_FAULT;
    }
    unhash_proc(child);
    remove_links(child);
    local_intr_restore(intr_flag);
    put_kstack(child);
    kfree(child);
    return 0;
}

// 把可执行文件中的一个段装入内存。先检查文件范围和目标地址，避免越界读取或写入。
static int load_segment(struct mm_struct *mm, const unsigned char *binary,
                        size_t size, const struct proghdr *ph)
{
    uintptr_t start = ph->p_va, end = start + ph->p_memsz;
    if (ph->p_filesz > ph->p_memsz || ph->p_offset > size ||
        ph->p_filesz > size - ph->p_offset || !USER_ACCESS(start, end) ||
        end > USTACKTOP - USTACKSIZE)
        return -E_INVAL_ELF;

    unsigned flags = 0, perm = PTE_U;
    // 同时记录软件管理的区域权限和处理器检查的页表权限。RISC-V 的可写页也必须可读。
    if (ph->p_flags & ELF_PF_W)
    {
        flags |= VM_WRITE | VM_READ;
        perm |= PTE_W | PTE_R;
    }
    if (ph->p_flags & ELF_PF_R)
    {
        flags |= VM_READ;
        perm |= PTE_R;
    }
    if (ph->p_flags & ELF_PF_X)
    {
        flags |= VM_EXEC;
        perm |= PTE_X;
    }
    if (flags == 0)
        return -E_INVAL_ELF;

    // 先在地址空间中登记这个段的范围。下面的循环才会逐页申请存储空间并填入程序内容。
    int ret = mm_map(mm, start, ph->p_memsz, flags, NULL);
    if (ret != 0)
        return ret;

    // 每页先清零，再只复制本页与文件数据重叠的区间 [lo, hi)，即包含 lo、不包含 hi。
    // 首尾页可能只覆盖一部分，文件中没有数据的部分保持零，例如未初始化的全局变量。
    uintptr_t file_end = start + ph->p_filesz;
    for (uintptr_t va = ROUNDDOWN(start, PGSIZE); va < end; va += PGSIZE)
    {
        struct Page *page = pgdir_alloc_page(mm->pgdir, va, perm);
        if (page == NULL)
            return -E_NO_MEM;
        unsigned char *dst = page2kva(page);
        memset(dst, 0, PGSIZE);
        uintptr_t lo = va > start ? va : start;
        uintptr_t hi = va + PGSIZE < file_end ? va + PGSIZE : file_end;
        if (lo < hi)
            memcpy(dst + (lo - va), binary + ph->p_offset + (lo - start), hi - lo);
    }
    return 0;
}

static int load_stack(struct mm_struct *mm)
{
    // 用户栈向低地址增长。最低一页故意留空作为保护页，不登记到任何虚拟内存区域（VMA）。
    // 这样越过栈边界时，处理器访问和内核代为复制都会被拒绝。
    uintptr_t start = USTACKTOP - USTACKSIZE + PGSIZE;
    int ret = mm_map(mm, start, USTACKTOP - start, VM_READ | VM_WRITE | VM_STACK, NULL);
    if (ret != 0)
        return ret;
    for (uintptr_t va = start; va < USTACKTOP; va += PGSIZE)
    {
        struct Page *page = pgdir_alloc_page(mm->pgdir, va, PTE_U | PTE_R | PTE_W);
        if (page == NULL)
            return -E_NO_MEM;
        memset(page2kva(page), 0, PGSIZE);
    }
    return 0;
}

static int load_segments(struct mm_struct *mm, const unsigned char *binary,
                         size_t size, const struct elfhdr *elf)
{
    bool executable_entry = false;
    // 遍历 ELF（可执行文件格式）的程序头，只装入标为可加载且非空的段。
    for (size_t i = 0; i < elf->e_phnum; i++)
    {
        struct proghdr ph;
        memcpy(&ph, binary + elf->e_phoff + i * sizeof(ph), sizeof(ph));
        if (ph.p_type != ELF_PT_LOAD || (ph.p_memsz == 0 && ph.p_filesz == 0))
            continue;
        int ret = load_segment(mm, binary, size, &ph);
        if (ret != 0)
            return ret;
        // 入口地址必须落在某个可执行段中，否则一启动就会取指失败。
        if ((ph.p_flags & ELF_PF_X) && ph.p_va <= elf->e_entry &&
            elf->e_entry - ph.p_va < ph.p_memsz)
            executable_entry = true;
    }

    if (!executable_entry)
        return -E_INVAL_ELF;
    return load_stack(mm);
}

//lab5 function2 2413077 2410824 2413174  校验并加载新程序
static int load_icode(const unsigned char *binary, size_t size)
{
    struct elfhdr elf;
    if (size < sizeof(elf))
        return -E_INVAL_ELF;
    memcpy(&elf, binary, sizeof(elf));
    // 核对文件标识、64 位小端格式、可执行类型和 RISC-V 机器编号 243。
    // 先检查偏移再用剩余长度除以每项大小，避免直接相乘溢出。
    if (elf.e_magic != ELF_MAGIC || elf.e_elf[0] != 2 || elf.e_elf[1] != 1 ||
        elf.e_type != 2 || elf.e_machine != 243 || elf.e_phentsize != sizeof(struct proghdr) ||
        elf.e_phoff > size || elf.e_phnum > (size - elf.e_phoff) / sizeof(struct proghdr))
        return -E_INVAL_ELF;

    // 先在独立的新地址空间完成加载，失败只清理新空间，原程序仍可继续运行。
    struct mm_struct *mm = new_mm();
    if (mm == NULL)
        return -E_NO_MEM;
    int ret = load_segments(mm, binary, size, &elf);
    if (ret != 0)
    {
        destroy_mm(mm);
        return ret;
    }

    // 全部成功才切换页表。fence.i 让后续取指能看到刚复制的程序。
    // 重新填写返回现场，栈指针从用户栈顶起步，执行位置改为程序入口，SPP 为零表示返回用户态。
    mm_count_inc(mm);
    use_mm(mm);
    asm volatile(".option push\n.option arch, +zifencei\nfence.i\n.option pop" ::: "memory");
    struct trapframe *tf = current->tf;
    memset(tf, 0, sizeof(*tf));
    tf->gpr.sp = USTACKTOP;
    tf->epc = elf.e_entry;
    tf->status = SSTATUS_SPIE | SSTATUS_SUM;
    return 0;
}

// exec 替换当前进程运行的程序，进程号不变。换掉旧地址空间前先把名字保存到内核栈上。
int do_execve(const char *name, size_t len, unsigned char *binary, size_t size)
{
    char local_name[PROC_NAME_LEN + 1] = {0};
    if (len > PROC_NAME_LEN)
        len = PROC_NAME_LEN;
    if ((len != 0 && !copy_from_user(current->mm, local_name, name, len, false)) ||
        !user_mem_check(current->mm, (uintptr_t)binary, size, false))
        return -E_INVAL;

    int ret = load_icode(binary, size);
    if (ret == 0)
        set_proc_name(current, local_name);
    return ret;
}

// 内核线程主动启动用户程序时没有现成的用户陷阱帧，因此用栈顶预留区构造一份。
static int kernel_execve(const char *name, unsigned char *binary, size_t size)
{
    bool intr_flag;
    local_intr_save(intr_flag);
    current->tf = (struct trapframe *)(current->kstack + KSTACKSIZE) - 1;
    int ret = do_execve(name, strlen(name), binary, size);
    if (ret == 0)
        forkrets(current->tf);
    local_intr_restore(intr_flag);
    return ret;
}

// 构建时未指定测试程序就启动 priority。链接器为嵌入的用户程序提供起始地址和长度符号。
#ifndef TEST
#define TEST priority
#define TESTSTART _binary_obj___user_priority_out_start
#define TESTSIZE _binary_obj___user_priority_out_size
#endif

// 两层宏让 TEST 先展开成程序名，再用井号转成字符串。
#define PROGRAM_NAME(x) #x
#define PROGRAM(x) PROGRAM_NAME(x)

// 若加载成功，处理器将直接进入用户程序。只有失败才会执行后面的错误打印。
static int user_main(void *arg)
{
    extern unsigned char TESTSTART[], TESTSIZE[];
    const char *name = PROGRAM(TEST);
    cprintf("kernel_execve: pid = %d, name = \"%s\".\n", current->pid, name);
    int ret = kernel_execve(name, TESTSTART, (size_t)TESTSIZE);
    cprintf("kernel_execve failed: %e\n", ret);
    return ret;
}

//lab5 function2 2413077 2410824 2413174  初始进程负责启动测试并收尾
static int init_main(void *arg)
{
    // 先记下空闲物理页数和内核分配的字节数。页数可以发现地址空间和栈的泄漏，
    // 若分配小对象的同一页还有别人使用，漏掉一个进程控制块就要靠字节数才能发现。
    size_t free_pages = nr_free_pages(), allocated = kallocated();
    int pid = kernel_thread(user_main, NULL, 0);
    if (pid < 0)
        panic("cannot start user program: %e", pid);
    int status;
    assert(do_wait(pid, &status) == 0);
    cprintf("user program exited with status %d\n", status);
    // 继续回收被托管的孩子，直到只剩初始进程和空闲进程，再核对调度统计与内存。
    while (do_wait(0, NULL) == 0)
        ;
    assert(current->cptr == NULL && nr_process == 2);
    cprintf("all user-mode processes have quit.\n");
    sched_report();
    assert(nr_free_pages() == free_pages && kallocated() == allocated);
    cprintf("init check memory pass.\n");
#ifdef DEBUG_GRADE
    // 课程评分脚本会等调试器 GDB 在 readline 处停下，因此评分模式下进入内核监视器。
    kmonitor(NULL);
#endif
    sbi_shutdown();
    for (;;)
        asm volatile("wfi");
}

void proc_init(void)
{
    list_init(&proc_list);
    for (size_t i = 0; i < HASH_LIST_SIZE; i++)
        list_init(&hash_list[i]);

    // 启动时已经在用启动栈，把这段执行现场登记为空闲进程，进程号固定为 0。
    idleproc = alloc_proc();
    if (idleproc == NULL)
        panic("cannot allocate idleproc");
    idleproc->pid = 0;
    idleproc->state = PROC_RUNNABLE;
    idleproc->kstack = (uintptr_t)bootstack;
    idleproc->need_resched = true;
    set_proc_name(idleproc, "idle");
    nr_process++;
    current = idleproc;

    // 创建第一个真正入队的内核线程。稍后空闲循环调用 schedule 才会切换过去。
    int pid = kernel_thread(init_main, NULL, 0);
    if (pid < 0)
        panic("cannot create initproc: %e", pid);
    initproc = find_proc(pid);
    set_proc_name(initproc, "init");
}

//LAB4 function3 2413077 2410824 2413174  将处理器交给调度器选中的进程
void
proc_run(struct proc_struct *proc)
{
    struct proc_struct *prev = current;
    if (prev == proc)
        return;

    bool intr_flag;
    local_intr_save(intr_flag);
    current = proc;
    // satp 寄存器指定根页表。这里所有进程共用地址空间编号（ASID）零，换页表后要清空
    // 本地地址转换缓存（TLB），避免沿用上一个进程的映射。若共用根页表就省去这两步。
    if (prev->pgdir != proc->pgdir)
    {
        lsatp(proc->pgdir);
        flush_tlb();
    }
    // A 把处理器交给 B 后，只有下次再轮到 A，A 才从这次调用返回。
    // 中断状态保存在各自的内核栈中，恢复的也是各自原来的状态。
    switch_to(&prev->context, &proc->context);
    local_intr_restore(intr_flag);
}

void lab6_set_priority(uint32_t priority)
{
    // 让策略先按旧权重结算已用时间。直接覆盖字段可能让已经过去的时间也被按新权重计算。
    sched_set_priority(priority);
    cprintf("set priority to %u\n", current->lab6_priority);
}

// 空闲进程反复检查调度请求，有工作就交出处理器。
void
cpu_idle(void)
{
    while (1)
    {
        if (current->need_resched)
            schedule();
    }
}
