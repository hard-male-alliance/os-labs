# Lab 6：进程调度 · 提示词与行为规格

## 原始委托和使用方式

本轮用户原话：

> 完成下一个 lab。报告和提示词用中文，这个要写丰富的解释性注释，讲解原理和备忘。

仓库检出的是已完成的 `lab5`，下一支 `origin/lab6` 的起点是 `faae7b5`。据此把“下一个 lab”落实为[进程调度实验](../docs/course/lab6/lab6_2_1_exercises.md)。代码、可复现实验和[报告](report.md)由同一次 Codex 协作完成。

下面先记录实际分派时影响实现的原话，再按课程的[四段式结构](../docs/course/lab0.5/3_prompt_structure.md)给出可直接复用的完整提示词。四段式内容整合了后续发现与修订，属于最终工作规格；逐字引文单列，以便区分最初要求与实验中形成的结论。

### 协作时的关键输入（原话摘录）

- **前序实验与时钟：**“请基于当前 lab6 骨架及已完成的 lab5 分支选择性复用 Lab 2–5（包括 COW 及 RV64 系统调用修正），保留 lab6 ABI、gettime/priority、前序断言、评分输出。”
- **公平调度：**“接口采用现有 5 个回调，导出 struct sched_class cfs_sched_class，名称 cfs_scheduler；复用当前 skew_heap 作为按 64 位 vruntime 的最小队列（解释为何能替代 Linux 红黑树），处理权重、时间片、实际运行记账、最小虚时、唤醒与份额，保留单 hart 范围。”
- **记账边界的补充：**“请在 enqueue、proc_tick 两处用 runtime - accounted_runtime 记入虚时，enqueue 先记再钳位至 min_vruntime；避免依赖全局 current、ticks。”随后增加了可选的 `reweight`，改权前按原权重结清。
- **混合工作负载：**“设计可复现、短长混合、包含清晰可辨的 convoy 效应和较晚到达短作业的负载；所有策略包括非抢占 FIFO/SJF、SRTF、优先级 RR、HRRN、MLFQ、Stride、RR、CFS 都能完成。”
- **测时修订：**“请按同源 rdtime 测量墙钟并保留 gettime_msec 的 timer 对照”。
- **独立验证：**“以学生完整操作和可运行性为目标，独立验证几个新颖且有价值的边界：复用构建树切换 SCHED/PROGRAM/QUANTUM、grade 或 debug 保持原镜像、一次真实复杂父子抢占/阻塞/回收或其他能发现具体问题的用户流程。”

## 可复用提示词

| 练习 | 对应提示词 | 要弄清楚的问题 |
|---|---|---|
| 前置任务 | [恢复前序实验](#foundation) | 调度器交出的进程能否完整地离开 CPU、再次执行并被回收？ |
| 功能模块一 | [分配 PCB](#pcb) · [时钟与框架](#framework) | 哪些时刻能入队？什么时候只请求切换？ |
| 功能模块二 | [RR](#rr) · [优先级与多核思考](#priority) | 队尾、余量、空队列分别由谁负责？ |
| 功能模块三 | [Stride](#stride) | 最小累计值如何分配份额，怎样跨越 32 位回绕？ |
| Challenge 1 | [其他策略](#classic) · [定量比较](#workload) | 怎样用可观测差异区分算法？ |
| Challenge 2 | [经典 CFS](#cfs) | 获得相同派发次数，实际执行时间会相同吗？ |
| 联合验证 | [回放、评分、调试与交付](#evidence) | 如何从原始样本复算结论并复现异常？ |

<a id="foundation"></a>

### 0. 恢复从内核启动到用户进程回收的前置路径

**[PROMPT]** 在 `lab6` 分支实际修改 `code/`。先比较 Lab 5 骨架、Lab 5 成品和 Lab 6 骨架，按本分支的缺口移植前序实验。保留 Lab 6 的进程结构、系统调用号、驱动接口及课程测试。把解释性注释放在持有资源、切换地址空间、首次进入用户态等容易误判的地方，写清调试时能观察到什么。

**[RELY]** 参考 `lab5` 的 `100102d`，以及[内存管理](../code/kern/mm/)、[陷阱入口](../code/kern/trap/trapentry.S)、[进程管理](../code/kern/process/proc.c)、[系统调用](../code/kern/syscall/syscall.c)和[用户库](../code/user/libs/)。平台为单硬件线程（hart）的 RV64，使用 Sv39 三级页表和 OpenSBI。课程应用二进制接口（Application Binary Interface，ABI）用 `a0` 传调用号和结果，`a1–a5` 传参数。

**[GUARANTEE]** 接通 `page_init / get_pte / page_insert / copy_range / resolve_cow / dup_mmap`、`SAVE_ALL / RESTORE_ALL / switch_to`、`syscall`、`proc_init / kernel_thread / proc_run / do_fork / do_execve / do_exit / do_wait / do_kill / do_yield`。保留普通 `fork`、`waitpid`、`exec` 等既有用户接口和 Lab 6 的 `gettime_msec`、`lab6_setpriority`。默认执行 `priority`，也能按程序名选择其他用户映像。

**[SPECIFICATION]**

1. **启动前置与后置：** 固件提供设备树地址。先建立内核高地址映射，切到高地址执行后拆下临时恒等映射。分配器只接管实际内存与内核映射覆盖范围的交集，保留内核自身及页描述符占用的内存。复核物理页、页表、内核堆和虚拟内存区域。
2. **用户入口：** 新任务拥有独立内核栈和可恢复的陷阱帧（trap frame）。用户陷阱切栈，内核嵌套陷阱沿用当前栈；`ecall` 返回越过该指令，修复的写时复制（Copy-on-Write，COW）故障重试原指令。切换页表与刷新地址翻译的顺序要能从代码读出。
3. **进程复制：** 子进程在进程标识符（PID）、进程树、地址空间与寄存器均就绪后才发布。子进程看到返回值 0，父进程得到 PID。普通复制保持私有写入语义，内核写回退出码也遵守 COW；失败时逆序归还已获取的资源。
4. **退出与等待：** 睡眠者离开候选集合，退出者保留可收取的状态。父进程完成写回后回收子进程内核栈和控制块；孤儿归 `init`。用户任务结束时核对进程数、就绪数、空闲页数与内核堆字节数。

<a id="pcb"></a>

### 1.1 更新进程控制块

**[PROMPT]** 在 `kern/process/proc.c` 的 `lab6 function1-1` 处更新 `alloc_proc`，保留原初始化及标记，填写小组学号。解释为什么单纯清零无法构造所有空数据结构。

**[RELY]** 以 [`struct proc_struct`](../code/kern/process/proc.h)、[双向循环链表](../code/libs/list.h)和[斜堆](../code/libs/skew_heap.h)的实际字段为准。`kmalloc` 返回的内存可能曾由其他对象使用。

**[GUARANTEE]**

```c
static struct proc_struct *alloc_proc(void);
```

**[SPECIFICATION]**

- **前置：** 内核堆已可用。**失败：** 返回空指针，进程表、父子链和运行队列维持原状。
- **后置：** 保留 `PROC_UNINIT`、临时 PID `-1`、默认内核页表、空父子关系等既有初值。`rq=NULL`，`run_link` 前后指针都指向自己，`lab6_run_pool` 的父、左、右指针均为空。`time_slice=0` 表示等待策略发放预算；`lab6_stride=0`、`lab6_priority=1` 表示起点和单位权重。
- **区分两个相似状态：** 空斜堆节点与单元素堆根都有三个空指针，所属队列应由 `rq` 表达。首次实际入队发生在 `wakeup_proc`。
- **验收：** 用首次分派、反复创建释放、刚创建即被终止三个场景检查。观察者能通过 `state`、`rq` 与 `current` 联合判断任务位置。

<a id="framework"></a>

### 1.2–1.3 更新时钟中断并实现通用调度流程

**[PROMPT]** 在 [`trap.c`](../code/kern/trap/trap.c) 的 `lab6 function1-2` 处恢复中断处理；在 [`sched.c`](../code/kern/schedule/sched.c) 接通调度类。请把“这一拍结束时发生了什么”和“何时真正切换栈”分开讲。报告中逐一回答调度类、运行队列、三处框架函数、初始化、流程图和切换机制六个问题。

**[RELY]** [`clock.h`](../code/kern/driver/clock.h) 和 [`unistd.h`](../code/libs/unistd.h) 给出定时单位；[`sched.h`](../code/kern/schedule/sched.h) 定义调度类和运行队列。`local_intr_save / local_intr_restore` 保存并恢复本 hart 的中断状态。`trap` 能判断被打断的现场来自用户态还是内核态。

**[GUARANTEE]**

```c
void interrupt_handler(struct trapframe *tf);
void sched_init(void);
void wakeup_proc(struct proc_struct *proc);
void sched_class_proc_tick(struct proc_struct *proc);
void schedule(void);
```

**[SPECIFICATION]**

1. **启动：** 先初始化调度类和空队列，再创建 `idle` 与 `init`，最后开启时钟与中断。第一次唤醒就必须能找到有效的队列。`SCHED=rr` 选择 `default_sched_class`，默认选择 `stride_sched_class`。
2. **时钟：** 对 `IRQ_S_TIMER` 先编程下一次绝对截止时间，再累计 `ticks`，`current` 有效时转交 `sched_class_proc_tick(current)`。其他中断沿用前序处理；空闲进程请求重选，普通进程交给策略决定。中断处理器只记录事件与请求。
3. **唤醒：** 在同一临界区把可唤醒任务设为 `PROC_RUNNABLE` 并清空等待原因。普通非当前任务获得一个队列位置；重复唤醒保持位置和计数；僵尸属于生命周期错误。恢复调用前的中断状态。
4. **调度：** 消费 `need_resched`，只回送仍可运行的普通任务。先选中，再立即摘除同一个节点；空队列回退到 `idleproc`。记一次派发，仅在对象变化时切换上下文。用户返回检查请求，内核阻塞和退出显式调用调度器。
5. **解释与验收：** 对照实际 Lab 5 的 `proc_list` 扫描与 Lab 6 的就绪集合；绘制两条入口汇合的流程图。用 GDB 证明 `time_slice=1→0`、`need_resched=0→1→0` 和一次真实的 `switch_to`，说明为什么同一任务重选可以只增加派发计数。

<a id="rr"></a>

### 2. 时间片轮转（Round Robin，RR）

**[PROMPT]** 在 [`default_sched.c`](../code/kern/schedule/default_sched.c) 的 `lab6 function2` 位置实现完整 RR 调度类。通过公用辅助函数表达循环链表、节点归属和预算规则；保留五个指定入口及课程识别名称 `RR_scheduler`。

**[RELY]** `run_list` 是带哨兵的双向循环链表，`run_link` 是其内嵌节点；`list_link` 属于全体进程表。可用 `list_init / list_add_before / list_del_init / list_next / list_empty / le2proc / assert`。外层提供互斥。时间片单位为时钟节拍（tick），默认最大值为 5。

**[GUARANTEE]**

```c
static void RR_init(struct run_queue *rq);
static void RR_enqueue(struct run_queue *rq, struct proc_struct *proc);
static void RR_dequeue(struct run_queue *rq, struct proc_struct *proc);
static struct proc_struct *RR_pick_next(struct run_queue *rq);
static void RR_proc_tick(struct run_queue *rq, struct proc_struct *proc);
struct sched_class default_sched_class;
```

**[SPECIFICATION]**

| 函数 | 前置条件 | 后置条件与分支 |
|---|---|---|
| `RR_init` | 获得一个待初始化队列 | 哨兵自环、数量为零、最大时间片有效，空队列选择返回 `NULL`。 |
| `RR_enqueue` | 普通候选进程已脱队，节点自环 | 稳定追加至尾部，所属队列与计数同步。`0 < 余量 ≤ 上限` 时保留，耗尽、负值或越上限时重发。重复挂接由断言定位。 |
| `RR_dequeue` | 指定节点归本队列所有 | 摘除指定节点、恢复自环、清空归属、数量减一。其他任务的相对先后保持不变。 |
| `RR_pick_next` | 队列结构一致 | 返回头节点所属 PCB 或 `NULL`；选择与摘除由调用方串接。 |
| `RR_proc_tick` | 普通进程执行中 | 余量正时逐拍消耗，耗尽时饱和在零并置重调度请求。已存在的请求一直保留到调度点。 |

**验收：** 从 A 余 2 拍、B 的余量超过上限开始，运行一拍后 A 主动让出、B 阻塞。A 再获 CPU 时应余 1 拍；随后观察同一进程重选、空队列和再次唤醒。用 `make grade SCHED=rr`、`make qemu SCHED=rr` 及 `make quantum` 对照证据，解释短时间片的响应收益与切换代价。

<a id="priority"></a>

### 2.1 拓展提示词：带优先级的 RR 与多核范围

**[PROMPT]** 先实现单核固定优先级轮转，再分析扩展到对称多处理（Symmetric Multiprocessing，SMP）时，哪些单核假设需要替换。区分“高等级先运行”和“权重大者长期份额更高”。

**[RELY]** 当前任务可以用 `lab6_setpriority` 修改自身权重；`fork_job` 可在首次发布前赋权。单核临界区只屏蔽本地中断。

**[GUARANTEE]** 当前实现交付 `prio_sched_class`，同级使用 RR；多核部分按课程拓展思考给出接口、并发约束和验收场景。

**[SPECIFICATION]** 等级高者优先，同级稳定排队，新到高等级任务或运行者降级时发出调度请求，保留同级余量。讨论低等级饥饿及老化。多核规格须指定每核当前任务和队列、队列锁顺序、跨核唤醒与处理器间中断、负载均衡、亲和性、迁移时的计费归属；以“一个任务同时至多在一个核上执行，且至多属于一个就绪队列”验收并发唤醒和迁移。

<a id="stride"></a>

### 3. 步幅调度（Stride Scheduling）

**[PROMPT]** 在 [`default_sched_stride.c`](../code/kern/schedule/default_sched_stride.c) 的 `lab6 function3` 处实现 Stride，导出 `stride_sched_class`，名称 `stride_scheduler`，默认以它启动。请把硬件整数的回绕、累加值和权重倒数分别说明，写出一个可以手算的例子。

**[RELY]** `proc->lab6_stride` 是 32 位累计值，`lab6_priority` 是 32 位用户权重。`rq->lab6_run_pool` 是斜堆（skew heap）根指针，PCB 同名字段是节点。堆合并以 `comp(a,b) == -1` 识别左侧胜出。框架保证成功选择后立即出队，且这两个操作之间没有其他队列访问。

**[GUARANTEE]**

```c
static int proc_stride_comp_f(void *a, void *b);
static void stride_init(struct run_queue *rq);
static void stride_enqueue(struct run_queue *rq, struct proc_struct *proc);
static void stride_dequeue(struct run_queue *rq, struct proc_struct *proc);
static struct proc_struct *stride_pick_next(struct run_queue *rq);
static void stride_proc_tick(struct run_queue *rq, struct proc_struct *proc);
static void stride_reweight(struct run_queue *rq, struct proc_struct *proc, uint32_t weight);
struct sched_class stride_sched_class;
```

**[SPECIFICATION]**

1. **比较与有效域：** 以最小累计值为先；先做无符号差，再在跨度严格小于半圈的条件下判定方向。比较器严格返回 `-1/0/1`，相等时用 PID 稳定破同分。举例验证 `0xfffffffe` 早于 `3`。由“每次只推进当前最小者”推导最大跨度，给出 `BIG_STRIDE` 的取值依据。
2. **初始化与成员资格：** 空堆根为空、数量为零。入队前确认归属为空，按 RR 的规则保留或补充预算；出队清空归属和堆节点链接。每次插入、删除都接收返回的新根。首次到达和跨多个回绕后唤醒的任务从最近胜者推进前的基准加入，原运行者重排时保留已付步长。
3. **选择与定价：** 空堆返回 `NULL`。选中最小者，为这次派发预记 `max(1, BIG_STRIDE / max(weight,1))`。只在本次选择加一次，下一步摘除该根。节拍只消耗时间片。改权时保留已经消耗节拍的原价，按新权重重算剩余节拍的价格。
4. **可证伪的验收：** 让五个持续就绪的进程按 1 至 5 赋权，用展开的 64 位累计值线性搜索，与 32 位堆的每次决定逐一核对。再用 `priority`、固定窗口的 `schedshare` 与主动让出对照，区分派发次数、忙循环次数和实际 CPU 时间。覆盖零权重、最大权重、回绕、阻塞后重新加入、内部节点删除与极深右链。

<a id="classic"></a>

### 4. Challenge 1：用同一框架实现不同目标的调度策略

**[PROMPT]** 在 `kern/schedule/` 下增加先进先出（First In, First Out，FIFO）、短作业优先（Shortest Job First，SJF）、最短剩余时间优先（Shortest Remaining Time First，SRTF）、最高响应比优先（Highest Response Ratio Next，HRRN）、优先级 RR、多级反馈队列（Multilevel Feedback Queue，MLFQ）和彩票调度（Lottery Scheduling）。只让策略决定谁先运行与何时提出重选。

**[RELY]** 复用 `sched_class`、队列成员操作、以 `rdtime` 计量的 `runtime` 和可选作业规模提示 `burst_estimate`。就绪者的运行时间在离开 CPU 后保持固定，等待时间会继续增长。

**[GUARANTEE]** 导出 `fifo_sched_class`、`sjf_sched_class`、`srtf_sched_class`、`hrrn_sched_class`、`prio_sched_class`、`mlfq_sched_class`、`lottery_sched_class`，均接入同一组五个回调。通过 `SCHED=` 选择，切换时保持进程和陷阱代码通用。

**[SPECIFICATION]**

- FIFO、SJF 与 HRRN 的执行者在阻塞、退出或主动让出时结束本轮。SJF 按估时稳定排序；HRRN 按 `1 + 等待/服务` 在选择时比较，用加宽的交叉乘积避免小数截断。
- SRTF 以估时扣除已用服务量；较短任务在一次系统调用期间到达时也能触发重选。未知估时与超出估时的任务进入轮转层，估时是提示。优先级 RR 采用上一节的单核规则。
- MLFQ 以 1、2、4 拍为三级预算，受全局上限约束。按实际累计服务量降级，短暂让出保留已用额度；每 32 个执行节拍提升一次，睡眠者在唤醒时追上本轮提升。
- 彩票以可运行任务的权重划分票区，队列局部随机状态从种子 0 开始，使用 64 位总票数并消除直接取模带来的分布偏差。报告区分单次样本和期望份额。

<a id="workload"></a>

### 4.1 可复算的用户态实验

**[PROMPT]** 设计可在真实 uCore 上运行的用户程序，比较响应、周转、等待、实际 CPU 份额与切换。每个数字应当能追溯到某次用户任务，而非由算法公式替代观测。

**[RELY]** 系统调用 `fork_job` 在子任务首次入队前赋值；`getcpu_msec` 按本任务在 CPU 上的区间累计。`rdtime` 可在 U 态读取，`gettime_msec` 继续返回已交付的时钟节拍换算值。`waitpid` 能收取整个有符号整数退出码。

**[GUARANTEE]**

```c
int fork_job(uint32_t estimate_ticks, uint32_t weight);
unsigned int getcpu_msec(void);
```

交付 [`schedmix`](../code/user/schedmix.c)、[`schedshare`](../code/user/schedshare.c)、[`schedtree`](../code/user/schedtree.c) 及 `make compare / quantum / shares / stress`。

**[SPECIFICATION]**

1. `schedmix`：短提交者按 240、30、240、20、80 毫秒的顺序提交五份工作。每个作业用自身 CPU 时间决定完成；在子进程首次返回和完成时采样，父进程最后统一输出。第二组由长作业自身在用满 20 毫秒后发布短作业，并继续计算，用来区分抢占与自愿等待。
2. `schedshare`：共用 15 秒来宾时钟截止点，记录各次提交时刻及五个权重的实际服务量；另设 2 秒等权对照，其中一方每获得约 2 毫秒 CPU 就主动让出。按时钟量化和提交间隔解释误差。
3. `schedtree`：7 个工作进程各复制 8 个叶进程，交错修改私有页、主动让出、改权和倒序等待，然后执行 5 轮终止与收养。核对退出码、重复等待、隔离性、最终空队列与内存复核。
4. 汇总时为每次启动核对策略、用户程序成功标记、退出码、就绪数和内存基线；把汇总表与生成这张表的测量段一起保存。明确时间单位、到达定义、计时起止点和切换计数范围。

<a id="cfs"></a>

### 5. Challenge 2：经典完全公平调度器

**[PROMPT]** 在 [`cfs.c`](../code/kern/schedule/cfs.c) 实现经典 CFS（Completely Fair Scheduler）的单核教学版本。按实际服务量而非选择次数结账，解释它与 Stride 的共同点、区别和 Linux 实现边界。

**[RELY]** 参考 [Linux 6.1 的公平调度代码](https://github.com/torvalds/linux/blob/v6.1/kernel/sched/fair.c) 与 [CFS 设计说明](https://docs.kernel.org/scheduler/sched-design-CFS.html)。运行者处于堆外，`runtime` 是其累计在核时间，`accounted_runtime` 是上次结算点；每次调度前内核能看到不足一拍的服务量。

**[GUARANTEE]** `cfs_sched_class` 复用 `rq_init`，提供 `cfs_enqueue / cfs_dequeue / cfs_pick_next / cfs_proc_tick / cfs_reweight`。队列按 64 位虚拟运行时间（virtual runtime）取最小值，维护单调推进的 `min_vruntime` 和等待者总权重。

**[SPECIFICATION]**

- **入队与离队：** 执行者只在堆外改键。新任务和唤醒者至少从当前虚时下界开始。入队加本任务权重，出队减本任务权重；预算要在胜者仍计入总权重时计算。
- **计费：** 只累计尚未结算的实际服务增量，按权重反比折算；保留整数除法的余数。改权时先用旧权重结账，再变更余数的分母。短暂让出、下一拍和再次入队对同一段时间合计只收一次费用。
- **重选：** 目标周期兼顾队列人数和最小可抢占粒度。有其他候选者时，预算耗尽或虚时领先过多才请求调度；独占者继续记账。
- **验收：** 比较常规权重、同比放大到最高权重、跨虚时回绕、拍内改权、睡眠唤醒及等权短让出。讲清复用斜堆的理由，以及与 Linux 红黑树、组调度和多核行为的差异。

<a id="evidence"></a>

### 6. 回放、评分、调试与交付

**[PROMPT]** 用真实内核回调、真实用户程序与课程评分器分别回答“策略选择正确吗”“进程能顺利运行和回收吗”“满足课程检查吗”。请保留可复查的控制台记录与终端截图，中文解释从现象、原因到修订的过程。

**[RELY]** 使用 [`tools/inject.py`](../code/tools/inject.py) 与 [`test_lab6.c`](../code/tools/test_lab6.c)，依据[报告要求](../docs/course/lab6/lab6_5_labs_requirement.md)提交。运行环境以本次构建工具版本和 OpenSBI 输出为准。

**[GUARANTEE]** 提供 `make replay`、`make grade SCHED=rr`、`make grade SCHED=stride`、可供 GDB 直接执行的 [`dispatch.gdb`](../code/tools/dispatch.gdb)，以及 `report/report.md`、`report/prompt.md`、`report/images/` 和 `report/evidence/`。

**[SPECIFICATION]**

- **构建：** 重用同一构建树来回切换程序、策略与时间片；并行请求多个镜像时按目标顺序启动。评分使用独立副本和调试端点，保持正式镜像与已暂停的调试会话。课程判定、分值与断言保持原样。
- **回放：** 使用独立 PCB 和运行队列驱动真实回调，保留正常调度的入队、选择、出队顺序。比较固定事件下的派发、切换与实际服务，结束时还原内存基线，然后继续启动 `hello`。
- **调试：** 在时钟入口、调度入口、三个队列操作、地址空间切换、内核寄存器切换及 `sret` 两侧取样。记录旧进程归属、下一进程归属、页表根和栈指针，区分切换寄存器与返回用户态两步。
- **交付：** 报告按模块逐项对应提示词、行为规格、代码及实测证据。复盘真实问题，把手算推导、受控回放、来宾实测与评分输出分别标注。对照操作系统原理，列出单 hart 实验能回答的问题以及需要多核、实时或更复杂负载的问题。
