# Lab 6：进程调度——获选次数相同，CPU 时间就相同吗？

| 项目 | 本次实验 |
|---|---|
| 小组成员 | 2413077 龙李宽、2410824 王艺霖、2413174 郭嘉睿 |
| 完成日期 | 2026-12-14 |
| 提交位置 | `lab6` 分支；课程骨架 `faae7b5`，内核及测量工具版本 `532fc9f` |
| 课程验收 | 时间片轮转（Round Robin，RR）与步幅调度（Stride Scheduling）分别启动评分，均为 **60/60** |
| 扩展 | 共 10 种可启动策略，含经典完全公平调度器（Completely Fair Scheduler，CFS）；四组 QEMU 来宾实测、内核回放、GDB 抢占跟踪 |
| 协作与分工 | 小组以一次整体委托交付代码与报告。使用 Codex Desktop（OpenAI 编程代理）；按前序内核、调度策略、用户负载及独立验证分工，再统一实测、分析和撰写。成员信息沿用小组上次提交，协作记录按实际任务归档。 |
| 课程材料 | [练习清单](../docs/course/lab6/lab6_2_1_exercises.md) · [报告要求](../docs/course/lab6/lab6_5_labs_requirement.md) · [中文提示词与规格](prompt.md) |

**最值得记住的实验结果：两个进程权重相同，一个每用约 2 ms 就主动让出，另一个一直计算。** 在同一个 2 秒窗口中，RR 和 Stride 给两者的 CPU 时间都是 **80 / 1917 ms**，CFS 给出 **996 / 1000 ms**。[原始记录](evidence/shares-serial.log)

这个差异贯穿整份报告。RR 决定排队顺序，课程版 Stride 给每次派发定价，经典 CFS 给已经执行的时间定价。只要每轮用满相同时间片，派发次数就能代表 CPU 时间；让进程提前交还 CPU，两者就分开了。

[运行方法](#run) · [调度框架与流程图](#core) · [GDB 现场](#gdb) · [RR](#round-robin) · [Stride 与证明](#stride) · [十种策略实测](#compare) · [CFS](#cfs) · [评分与回放](#grade) · [复习备忘](#memo)

<a id="run"></a>

## 一、实验目的、环境与复现

### 1.1 从问题到实现

Lab 5 已经能保存进程 A 的内核执行现场，再恢复进程 B。Lab 6 要回答的是：**有多个进程可以运行时，谁来决定下一个？选择依据来自哪里？**

我们按以下依赖顺序完成实验：

1. **先让交接可行。** 移植物理页管理、Sv39 页表、陷阱入口、用户映像装载、写时复制（Copy-on-Write，COW）、父子关系和退出回收。一旦调度顺序变化，这些路径仍须保持地址空间和资源所有权正确。
2. **再让交接可控。** 初始化进程控制块（Process Control Block，PCB）的调度字段；时钟把节拍（tick）交给调度类，调度框架统一管理状态和交接。
3. **先验证顺序，再验证份额。** RR 按时间片（time quantum）轮转，只需要一个队尾和一个队首，最容易验证“何时入队”。Stride 改用最小优先队列（min-priority queue），检验同一框架能否承载另一种选择规则。
4. **最后改变负载，而不只改变算法。** 整批短长作业、晚到的短作业、不同权重的长任务、频繁让出和有亲缘关系的进程树，分别暴露平均周转、抢占能力、份额、计费与回收上的差异。

### 1.2 环境与命令

主环境为 Debian 13.8 容器，GNU Make 4.4.1，`riscv64-unknown-elf-gcc` 14.2.0，GNU ld 2.44，QEMU 10.0.13 `virt`，OpenSBI 1.6，GDB 16.3。来宾为 RV64、一个硬件线程（hart）、128 MiB 内存，时基 10 MHz。也用 `riscv64-linux-gnu-gcc` 14.2.0 从干净副本完成了默认启动、60/60 评分和内核回放。[构建与 ELF 头](evidence/build.log) · [第二套工具链](evidence/gnu-toolchain.log)

有上述工具时在仓库根目录直接执行以下命令。使用 Docker 时，先在根目录运行：

```sh
docker build -t os-labs:lab6 docker
docker run --rm -it --name ucore-lab6 -u "$(id -u):$(id -g)" \
  -v "$PWD:/workspace" -w /workspace os-labs:lab6
```

| 命令 | 观察点 |
|---|---|
| `make doctor PYTHON=python3`、`make -j8` | 工具位置、内核 ELF 和 `code/bin/ucore.img` |
| `make qemu SCHED=rr`、`make qemu` | 分别用 RR 和默认 Stride 启动课程 `priority`；正常运行在回收完成后通过 SBI 关机 |
| `make grade SCHED=rr`、`make grade SCHED=stride` | 两份独立评分；也可写成 `make -C code grade` |
| `make run-nox-spin SCHED=rr` | 让计算中的子进程被时钟抢占，父进程再终止并等待它 |
| `make replay` | 在启动阶段向真实策略注入精确的服务量和事件，再启动 `hello` |
| `make -j8 compare`、`make -j8 quantum` | 十种策略跑相同混合负载；单独改变 RR 时间片 |
| `make -j8 shares`、`make -j8 stress` | 固定窗口的权重与主动让出对照；十种策略跑同一进程树 |
| `make qemu SCHED=cfs PROGRAM=schedmix` | 单独复查一个策略和一个程序；`QUANTUM=` 可改最大时间片 |

最后四个分组测量目标 `compare / quantum / shares / stress` 自动保存 `code/obj/<目标>-serial.log`，加 `RAW=1` 可把测量段直接打印出来。普通启动、调试、课程评分采用 QEMU 默认计时。分组测量默认采用 `-icount shift=3,align=off,sleep=off`：每条来宾指令推进 8 ns 虚拟时间，便于对照相同镜像的事件顺序。这里的毫秒是**来宾时间**，反映给定负载下的调度行为；真机流水线、缓存和宿主运行耗时属于另外的测量对象。[QEMU 指令计数机制](https://www.qemu.org/docs/master/devel/tcg-icount.html) · [参数定义](https://www.qemu.org/docs/master/system/invocation.html)

<a id="core"></a>

## 二、功能模块一：调度框架为什么这样接

[前序实验提示词](prompt.md#foundation) · [PCB 提示词](prompt.md#pcb) · [时钟和框架提示词](prompt.md#framework)

### 2.1 先区分三种“进程在这里”

读 [`proc.c`](../code/kern/process/proc.c) 时，最容易混淆的是“能用进程标识符（Process ID，PID）找到”“是某人的孩子”和“现在能分到 CPU”。它们对应不同的成员关系：

| 数据结构 | 从何时到何时有效 | 回答的问题 |
|---|---|---|
| `proc_list`、PID 散列表 | 成功发布至父进程回收 | 系统里有哪些普通进程？给定 PID 对应谁？ |
| `parent / cptr / yptr / optr` | 建立亲缘关系后，退出可触发收养，等待完成时摘除 | 谁能取走这个退出码？ |
| `run_link` 或 `lab6_run_pool`，配合 `proc->rq` | 可运行且正在等 CPU 的期间 | 此刻谁有资格参与下一次选择？ |

`PROC_RUNNABLE` 同时表示“正在 CPU 上执行”和“已经准备好、正在排队”。在一次调度事务前后，普通进程的稳定状态如下：

| 场景 | `state` | `proc->rq` | `current == proc` |
|---|---|---|---|
| 刚分配 | `PROC_UNINIT` | 空 | 否 |
| 排队等 CPU | `PROC_RUNNABLE` | 指向所属队列 | 否 |
| 正在执行 | `PROC_RUNNABLE` | 空 | 是 |
| 等待子进程 | `PROC_SLEEPING` | 空 | 否 |
| 退出、等待回收 | `PROC_ZOMBIE` | 空 | 否 |

**备忘：这张表描述事务边界。** 在关中断的 `schedule()` 内部，原任务可以先入队而 `current` 仍然指向它；直到 `proc_run`，处理器上的“当前进程”才改变。若在两个语句中间打断点，看到这个短暂重叠正是预期行为。

### 2.2 `alloc_proc`：清零和构造空对象的区别

[`alloc_proc`](../code/kern/process/proc.c#L50) 先保留原来的 `PROC_UNINIT`、PID `-1` 和内核页表根，随后建立调度器能直接使用的六个初值：

| 字段 | 初值 | 原理和调试提示 |
|---|---|---|
| `rq` | `NULL` | 这是成员资格。单节点斜堆（skew heap）的根也有三个空链接，仅检查 `parent` 会把它误判为脱队。 |
| `run_link` | 前后都指向自己 | 循环链表用自环表示空；清零会得到两个空指针，和 `list_empty` 的定义不同。 |
| `time_slice` | 0 | 表示尚待发放。预算属于策略，第一次入队时才能知道适用上限。 |
| `lab6_run_pool` | `parent/left/right` 均为空 | 节点已经嵌在 PCB 里。入队只改链接，时钟路径无需再分配内存。 |
| `lab6_stride` | 0 | 初次累计值。调度已经开始后，新到者按当前基准加入，见第四节。 |
| `lab6_priority` | 1 | 默认单位权重。用户指定 0 也归一到 1，权重越大，Stride 每次累加越小。 |

一次 [`fork`](../code/kern/process/proc.c#L346) 还会构造子内核栈、页表和陷阱帧（trap frame）。只有这些都成功，才在关中断区登记 PID、连接父子关系并调用 `wakeup_proc`。这条顺序保证调度器拿到的是已经能被恢复的执行现场。

### 2.3 调度类与运行队列：Lab 5 到 Lab 6 的真正变化

对照本组 [Lab 5 的 `sched.c`](https://github.com/hard-male-alliance/os-labs/blob/100102d/code/kern/schedule/sched.c) 与 [当前 `sched.c`](../code/kern/schedule/sched.c)。课程问题让我们比较两个实验的 `struct run_queue`；实际查看 Lab 5 分支后，发现**当时只有全体进程链表，专用的 `run_queue` 从 Lab 6 才出现**。

| 位置 | Lab 5 | Lab 6 | 为什么要改 |
|---|---|---|---|
| 候选集合 | 从当前进程之后沿 `proc_list` 循环扫描，跳过非就绪者 | `run_queue` 只容纳等待 CPU 的任务，另记 `running`、`proc_num` 和预算上限 | 睡眠和僵尸仍可被查找，却与本轮选择无关。 |
| [`sched_init`](../code/kern/schedule/sched.c#L47) | 启动时直接初始化进程表 | 先绑定一个调度类并初始化它的队列 | `proc_init` 自己就要唤醒第一个内核线程。 |
| [`wakeup_proc`](../code/kern/schedule/sched.c#L113) | 设置状态并清等待原因即可 | 还要把普通的非当前任务入队，重复唤醒保持原位置 | 只改 `state` 会生成“可运行却永远选不到”的进程。 |
| [`schedule`](../code/kern/schedule/sched.c#L140) | 选择规则与切换代码写在一起 | 消费请求、处理旧任务、调用策略、处理空闲与切换 | 继续扫描总表会绕开策略；既扫总表又维护队列还会产生两份互相矛盾的候选集合。 |

[`struct sched_class`](../code/kern/schedule/sched.h) 的函数指针把“何时发生事件”与“如何响应事件”分开。以睡眠后醒来为例，框架只知道某个进程重新就绪；RR 要追加到队尾，Stride 要合并斜堆，CFS 还要校准虚拟时间。把这些分支写进 `wakeup_proc`，每新增一种策略都要重新核对唤醒、调度、时钟三条路径。函数表让每个策略自己保证数据结构的完整性。Linux 的[调度类接口](https://github.com/torvalds/linux/blob/v6.1/kernel/sched/sched.h#L2005-L2058)还区分迁移、抢占检查、负载均衡等事件。

| 回调 | 谁在什么时候调用 | 调用完成时的约定 |
|---|---|---|
| `init` | `sched_init`，在创建首个候选者之前 | 队列为空，链表哨兵、堆根和计数已定义 |
| `enqueue` | `wakeup_proc` 接纳新任务；调度时回送仍可运行的旧任务 | 恰好一个成员位置，有正确的归属与预算 |
| `pick_next` | 旧任务去向确定后 | 空集合返回 `NULL`；成功则提交本轮选择，策略可预记本轮费用 |
| `dequeue` | 选择成功后立即执行 | 所选节点离开队列，归属清空，计数减一 |
| `proc_tick` | 计时中断已续订，框架已记录服务量 | 更新策略状态，必要时置 `need_resched` |
| `reweight`（本实验的可选扩展） | 运行者改权，通用层写新权重之前 | 用旧权重结清已用服务，处理剩余预算。只实现课程五项接口的策略也能工作。 |

[运行队列辅助函数](../code/kern/schedule/runqueue.h)统一维护成员资格和数量；策略独自维护顺序。RR 需要常数时间的尾插、取头和按节点摘除；Stride 需要快速获得最小累计值，所以队列同时提供链表哨兵与斜堆根。**两种入口供不同策略选用，同一进程只占一个候选位置。** 扩展策略互斥的记账字段用联合体（union）复用，策略在开机时选定。

### 2.4 初始化、切换与一次完整调度

[`kern_init`](../code/kern/init/init.c) 在清空 BSS、初始化控制台和设备树后，依次完成物理内存、中断控制器、陷阱入口和虚拟内存初始化，再执行：

```text
sched_init → 绑定 SCHED_CLASS，调用 init，打印策略名
proc_init  → 建立 idle(PID 0)，把 current 指向 idle
           → kernel_thread(init_main) → do_fork → wakeup_proc → 首次入队
clock_init → 设置下一个时钟事件和允许的中断源
intr_enable → cpu_idle → schedule → init(PID 1) → 用户程序(PID 2)
```

[构建规则](../code/Makefile)把 `SCHED=rr` 映射为 `default_sched_class`，`SCHED=stride` 映射为 `stride_sched_class`；后一项是提交版默认值。新增算法时，实现五个回调并定义调度类对象，在 [`default_sched.h`](../code/kern/schedule/default_sched.h) 声明，再把短名称加入 `POLICIES`。确有额外状态才扩展 PCB 或运行队列。下一次构建只需按配置重新编译受影响的对象。运行时热切换还涉及整队迁移、时间基准和旧预算换算，本实验的开机选择让一次运行始终使用同一份计费规则。

```mermaid
flowchart TD
    T["S 态时钟中断：保存陷阱帧"] --> I["interrupt_handler：续订时钟、ticks++"]
    I --> K{"current 已建立？"}
    K -- 否 --> Ret["恢复原现场"]
    K -- 是 --> A{"当前是 idle？"}
    A -- 是 --> Idle["置请求，cpu_idle 检查"]
    A -- 否 --> Tick["累计服务量，调用 proc_tick"]
    Tick --> User{"返回 U 态？"}
    User -- 否 --> Ret
    Y["yield 系统调用：置请求"] --> Check
    User -- 是 --> Check{"need_resched？"}
    Check -- 否 --> ExitCheck["检查退出请求，恢复用户现场"]
    Check -- 是 --> S
    Idle --> S
    W["wait 阻塞或 exit：先改状态"] --> S
    S["schedule：关中断、清请求、结算"] --> R{"原任务仍可运行且是普通进程？"}
    R -- 是 --> Enq["enqueue 原任务"]
    R -- 否 --> Pick
    Enq --> Pick["pick_next"]
    Pick --> Has{"有候选者？"}
    Has -- 是 --> Deq["dequeue 选中者"]
    Has -- 否 --> Fallback["选择 idle"]
    Deq --> Same{"与 current 相同？"}
    Fallback --> Same
    Same -- 是 --> Done["沿当前内核调用链继续"]
    Same -- 否 --> Switch["proc_run：更新 current，按需换页表，switch_to"]
    Switch --> Resume["恢复目标的内核调用链，或首次进入 forkret"]
    Done --> Back["按各自入口恢复：内核继续，或经 __trapret 返回 U 态"]
    Resume --> Back
```

图外还有一条独立的入队入口 `fork/唤醒 → wakeup_proc → enqueue`。它也可能把新竞争者带到当前进程面前，例如短作业在 `fork_job` 期间到达，SRTF 在系统调用返回前就能提出重选。

### 2.5 为什么计时中断只提出请求

[时钟驱动](../code/kern/driver/clock.c)使用监督者二进制接口（Supervisor Binary Interface，SBI）设置**绝对截止时间**。本平台 `rdtime` 每秒走 10,000,000 个计数，下一次设为当前值加 100,000，名义间隔为 10 ms。[`interrupt_handler`](../code/kern/trap/trap.c#L88) 先续订，再递增 `ticks`，最后在 `current` 有效时调用 `sched_class_proc_tick(current)`。

`need_resched` 是一个可以合并的请求。时间片耗尽、主动让出或更合适的竞争者到达，都能把它置位。若打断的是正在维护链表的内核代码，先恢复那段内核代码；[用户陷阱处理尾部](../code/kern/trap/trap.c#L151)在返回用户态前检查请求；`idle` 在自己的循环中检查。`wait` 和 `exit` 已经决定离开 CPU，可以直接调度。由此，同一计时路径既能支持 RR 每五拍轮转，又能支持非抢占式算法继续运行。

**容易混淆的两个保存点：** 陷阱帧保存被打断的用户寄存器、`sepc` 和 `sstatus` 等，由 [`trapentry.S`](../code/kern/trap/trapentry.S) 恢复；内核上下文（kernel context）只需保存跨 C 函数调用仍应保留的 `ra / sp / s0–s11`，由 [`switch.S`](../code/kern/process/switch.S) 切换。A 调用 [`proc_run(B)`](../code/kern/process/proc.c#L772) 后，A 的那次函数调用要到 A 再次获选才返回。因此服务时间的边界必须在切换**之前**记下。[RISC-V 监督者架构](https://github.com/riscv/riscv-isa-manual/blob/main/src/priv/supervisor.adoc)

<a id="gdb"></a>

### 2.6 GDB：让断点回答“谁还在队里”

终端一执行 `make debug SCHED=stride PROGRAM=priority`；终端二执行 `make gdb`，若用上面的容器，就在宿主执行 `docker exec -it ucore-lab6 make gdb`。连接后输入 `source tools/dispatch.gdb`。根 Makefile 已经把 GDB 的工作目录切到 `code/`。脚本最后暂停在目标任务的首条用户指令，输入 `continue` 跑完。把首个命令的策略改成 `rr` 就能复查另一条路径。[断点脚本](../code/tools/dispatch.gdb) · [RR 记录](evidence/gdb-rr.log) · [Stride 记录](evidence/gdb-stride.log)

以下是本次 Stride 轨迹。用临时断点停在回调**入口**，表内的“等待数”都是该函数执行前的状态。

| 停止点 | 实际观察 | 能推出什么 |
|---|---|---|
| `sched_class_proc_tick` | `tick=9`，`scause=0x8000000000000005`，PID 3，余 1 拍，请求 0，等待 4 | 最高位表示中断，原因号 5 是监督者计时中断。 |
| `schedule` | PID 3，余 0 拍，请求 1，等待 4 | tick 已发出请求，执行者尚未回队。 |
| `enqueue` | PID 3，请求 0，`rq=NULL`，等待 4 | 调度器先消费旧请求，再处理成员关系。 |
| `pick_next` | PID 3 余 5 拍，已经在队，等待 5 | 补发预算和回队发生在选择之前。 |
| `dequeue` | 候选 PID 4，`pass=0x7fffffff`，仍在队，等待 5 | 选择已预记单位权重的步长；这个孩子还要到用户态才会设置实际权重。 |
| `proc_run` | `current=3`，`next=4`，新任务已经脱队，等待 4 | 摘除已经完成，此时才准备更换当前任务。 |
| `switch_to` | `current=4`；两个参数分别等于旧、新上下文的地址；`satp.PPN` 匹配新页表根 | 该换的页表已换，随后才保存和恢复内核寄存器。 |
| `__trapret → 用户第一条指令` | `SPP=0`，`epc=0x8000f8`，用户 `sp=0x7fffffa0`；返回后 PC、SP、`sscratch` 核对都为 1 | `sret` 回到了预定用户指令，下一次陷阱也能找到这个任务的内核栈顶。 |

RR 的相同轨迹中，等待数是 `5→6→5`，Stride 是 `4→5→4`。两次启动中父进程进入等待的时刻可以不同；排查重复入队时，应核对**同一次交接的增减和归属**，而非记住一个固定队列长度。

<a id="round-robin"></a>

## 三、功能模块二：时间片轮转

[完整 RR 提示词和逐函数规格](prompt.md#rr) · [实现](../code/kern/schedule/default_sched.c)

### 3.1 用一个循环链表表示所有队列长度

假定 A 正在执行，B、C 在等待。A 用完时间片时：

```text
执行者        等待队列（左端先出）       此刻发生的动作
  A           B → C                     A 余量 1 → 0，置请求
  A           B → C → A                 回队，A 的余量补为 5
  A           B → C → A                 选择 B，队列暂时保持原样
  A           C → A                     摘除 B，B 的 rq 清空
  B           C → A                     更新 current，完成交接
```

- **`RR_init`：** 哨兵的两条边都指回自己。`list_next(head) == head` 就是空队列。
- **`RR_enqueue`：** 在哨兵之前插入，等价于追加到队尾。空表、单元素表和多元素表使用同一个操作。若进程还剩 2 拍就阻塞，醒来后仍有 2 拍；只有余量耗尽、为负或超过上限时才补满。
- **`RR_pick_next`：** 取哨兵后面的第一个节点，用 `le2proc` 从成员地址还原 PCB 地址。空表返回 `NULL`，由框架选择 `idle`。把哨兵误当作 PCB 会把“空”解释成一个虚构的进程。
- **`RR_dequeue`：** 按指定节点摘除，`list_del_init` 同时恢复自环。`rq_attach/rq_detach` 维护 `rq` 与 `proc_num`，防止第二次挂接或从错误的队列摘除。
- **`RR_proc_tick`：** 每拍消耗一个单位，零是饱和值。即使中间又经历内核计时中断，请求也保留到 `schedule` 处理。

这五项操作的队列工作都是 $O(1)$。若队里只有 A，它也会走“回队 → 选中 → 出队”这条路径，获得新预算；框架发现 `next == current`，就沿原调用链继续。这比单独写一条“最后一个进程”的调度路径更容易保持计数一致。

### 3.2 在 QEMU 里看到的 RR

[`priority.c`](../code/user/priority.c) 先让父进程设置权重 6，再创建五个权重 1 到 5 的子进程。程序按固定步长采样时间，约 2 秒后以忙循环计数 `acc` 作为退出码。父进程按 PID 等待后，以第一个孩子为分母打印取整比例。

[普通 RR 启动日志](evidence/boot-rr.log)中，五个 `acc` 依次为 **372000、364000、344000、372000、392000**，得到 `1 1 1 1 1`。这些计数接近，符合 RR 忽略权重、按就绪顺序轮转的规则。输出中的 `child pid` 是完成顺序，`main: pid` 是父进程收取退出码的顺序；要看实际切换顺序，应查前面的 GDB 记录。

![RR 在 QEMU 中运行 priority，五个子进程退出并通过内存复核](images/boot-rr.png)

### 3.3 时间片多大才合适

对 $n$ 个同等、持续就绪、每次用满预算的进程，时间片长度为 $Q$，忽略切换成本时，从一轮结束到下一轮开始大约等 $(n-1)Q$。若每次真正切换的代价约为 $C$，一个简化的成本比例是 $C/(Q+C)$。前者希望 $Q$ 小，后者希望 $Q$ 大。现实还有提前阻塞、缓存局部性和任务到达时机，所以需要直接改变 $Q$ 看结果。

用 `make quantum` 运行同一个 `schedmix`。批量部分包含五份 CPU 工作；“晚到短任务”来自独立的第二个场景。切换数统计整个启动过程，含启动、等待、退出与回收。[表格](evidence/quantum.log) · [逐任务记录](evidence/quantum-serial.log)

| 最大时间片 | 批量平均首次响应 | 批量平均周转 | 晚到短任务首次响应 | 派发 / 切换 |
|---:|---:|---:|---:|---:|
| 1 拍，约 10 ms | 16.4 ms | 360.8 ms | 7 ms | 105 / 82 |
| 5 拍，约 50 ms | 78.4 ms | 346.6 ms | 27 ms | 29 / 26 |
| 10 拍，约 100 ms | 138.4 ms | 376.6 ms | 77 ms | 21 / 20 |

从 5 拍缩到 1 拍，平均首次响应缩短了 **62 ms**，切换次数从 26 增到 82，平均周转反而增加 14.2 ms。短时间片能让大家早一点开始，也可能让一个本来很快能完成的任务多等几轮。**首次运行与最终完成是两个目标。** 本组数据支持把 5 拍作为这组混合负载的折中，切换次数衡量切换频度，要估算每次切换耗费的毫秒数还需要计时到具体的切换区间。

### 3.4 优先级 RR 与多核思考

[拓展提示词](prompt.md#priority)把“支持优先级”拆成两个可检验的约束：高等级任务到达时能请求抢占，同等级任务按 FIFO 顺序轮转。已实现的 `SCHED=prio` 在入队时按权重降序稳定插入，同级保留余量；执行者主动降级时也比较当前队首。这里**等级决定先后**，只要最高等级一直有任务，低等级就可能饥饿。若目标是给每个等级保留长期份额，Stride 或 CFS 更合适。

当前实现的并发范围是**单 hart**。屏蔽本地中断只管本核，`current`、`rq` 与 `exec_start` 也各只有一份。若把提示词扩展为多核，需要把约束改成：

1. 每核拥有运行队列、当前任务、空闲任务和计时起点；每个就绪任务只有一个归属，每个执行任务至多同时占用一个核。
2. 唤醒和迁移使用队列锁；跨队列迁移按固定核编号顺序拿锁，在源核结账、从源队列摘除、换算虚时基准、在目标队列发布。远端需要及时响应时，发送处理器间中断（Interprocessor Interrupt，IPI）。
3. 规定亲和性、迁移成本、空闲拉取、负载均衡与跨核地址翻译失效规则。让两个核同时唤醒同一任务，并在迁移期间触发退出，检查单一归属、计费与回收。

<a id="stride"></a>

## 四、功能模块三：Stride 如何把权重变成执行机会

[完整 Stride 提示词和规格](prompt.md#stride) · [策略实现](../code/kern/schedule/default_sched_stride.c) · [课程基本思路](../docs/course/lab6/lab6_3_5_1_base_method.md)

### 4.1 先统一符号，再手算一轮

[Waldspurger 与 Weihl 的原论文](https://web.eecs.umich.edu/~prabal/teaching/resources/eecs582/waldspurger95stride.pdf)把累计进度称为 `pass`，每次增加的量称为 `stride`。课程 PCB 的 `lab6_stride` 保存的是**累计进度**。下文用 $P_i$ 表示累计值，$s_i$ 表示单次步长，$w_i$ 是权重。

```math
B=2^{31}-1,\qquad
s_i=\max\!\left(1,\left\lfloor \frac{B}{\max(1,w_i)}\right\rfloor\right).
```

每次选 $P_i$ 最小的任务，平局按较小 PID，选中后 $P_i\leftarrow P_i+s_i$。权重越大，步长越小，同样向前走一段虚拟距离需要的执行机会就越多。

手算时把步长常数暂取为 6，令 A、B 两个任务权重为 1、2，A 的 PID 更小：

| 本轮开始的累计值（A，B） | 选择 | 本轮结束的累计值 |
|---|---|---|
| (0, 0) | A | (6, 0) |
| (6, 0) | B | (6, 3) |
| (6, 3) | B | (6, 6) |

三个选择后又回到了平局，整个模式平移了 6。A 得到 1 次，B 得到 2 次。**权重大的任务每次增加得慢，所以更常重新成为最小者。**

### 4.2 实现里最微妙的两行：先改根的值，再删除根

`stride_init` 建立空队列。`stride_enqueue` 把 PCB 内嵌节点合并到最小斜堆中，记录返回的新根；`stride_dequeue` 按节点地址删除，接收新根并清理旧节点。`stride_proc_tick` 与 RR 共用节拍规则。

`stride_pick_next` 先记录当前最小值和本次实际获授的预算，再把步长加到选中者上。此时根的键可能已经大于孩子，为什么仍然正确？

- 选中之前，根是全局最小值；本轮胜者已经确定。
- 改根只影响根和孩子的关系，两棵子堆各自仍有序。
- [`rq_dispatch`](../code/kern/schedule/runqueue.h#L87) 下一步立即摘除此根。删除根只需合并两棵子堆，比较器接触的是其中的元素。
- 整对操作处于同一个关中断区。调试时想看候选者，应读取堆根；把 `pick_next` 当作查询再调用一次，会再收费一次。

这就是提示词里把 `pick_next → dequeue` 写成一个事务的理由。空堆时 `pick_next` 返回 `NULL`；成员资格与空闲回退继续使用框架规则。

### 4.3 为什么可以在 32 位回绕后比较

先在数学整数上推导。假设本轮所有活跃任务的累计值都在 $[m,m+S]$ 上，$m$ 是当前最小值，$S$ 是最大单次步长。只推进一名最小者，推进后的值至多为 $m+S$；其他值保持原位。新最小值至少为 $m$，于是新跨度仍至多 $S$。起点相同时跨度为零，归纳得到：

```math
P_{\max}-P_{\min}\le S\le B < 2^{31}.
```

实际存储是模 $2^{32}$ 的低 32 位。只要真实差值在半圈以内，先做**无符号减法**就保留了方向。以 `0xfffffffe` 和 `3` 为例，前者减后者得到 `0xfffffffb`，对应向前还差 5 步，因此前者更早。差值 0 时再比较 PID。恰好半圈时从两端量到对面的距离相同，这解释了为什么选择 `0x7fffffff`。Linux 的 [`time_after`](https://github.com/torvalds/linux/blob/master/include/linux/jiffies.h) 也利用相近计数值的模差判序。

两个工程条件让这个推导真正适用于代码：

1. **外来者怎样定位？** 睡眠很久的进程可能已经落后几圈。直接拿旧值比较会循环论证：我们正需要先保证它落在有效区间里。首次派发以后，新到或唤醒的任务从最近胜者推进前的 `stride_base` 加入；仍在执行、这次只是回队的任务保留自己的新累计值。这样刚加入者也在上述区间内。这是本实验的准入规则；原论文还讨论了用全局进度和剩余距离保留细粒度信用的办法。
2. **比较器返回什么？** [课程斜堆](../code/libs/skew_heap.h)检查的是 `comp(a,b) == -1`。一个表示“更小”的 `-5` 在这个接口里会走到另一支。因此比较器必须把方向规范成 `-1/0/1`。

### 4.4 为什么派发次数渐近正比于权重

对固定且持续就绪的任务集合，令 $n_i$ 是第 $i$ 个任务获选的次数。从共同起点出发，把回绕的值展开为数学整数，则 $P_i=n_i s_i$。由跨度上界，存在共同进度 $m$ 使

```math
m\le n_i s_i\le m+S,\qquad
n_i=\frac{m}{s_i}+O(1).
```

取所有任务的派发总数为分母。随着 $m$ 增大，常数项占比趋近零：

```math
\frac{n_i}{\sum_j n_j}\longrightarrow
\frac{1/s_i}{\sum_j 1/s_j}
\ \approx\ \frac{w_i}{\sum_j w_j}.
```

式中的极限对应实际整数步长，第二步来自 $s_i\approx B/w_i$。整除会引入量化误差；极大权重使步长饱和为 1，此时多个权重会得到相同步长。对课程的 1 至 5，整数误差很小。若每次分到的 CPU 时间都相同，上式也就是时间份额；若频繁提前让出，应另看第六节。

### 4.5 首次派发的价格：为什么两秒实验容易偏

子进程只有先被调度，才有机会执行 `lab6_setpriority(i+1)`。此时第一次 `pick_next` 已按默认权重 1 预记了一整步。即使它立刻改成 5，先前的大步仍会让它等很久。我们增加可选 [`reweight`](../code/kern/schedule/default_sched_stride.c#L99)，让改权只影响剩余的拍数。

设本轮获授 $q$ 拍，还剩 $r$ 拍，预记总价 $D=q\,s_{\rm old}$。每次改权时更新：

```math
D\leftarrow D-r\,s_{\rm old}+r\,s_{\rm new},\qquad
P\leftarrow P_{\rm base}+\lfloor D/q\rfloor.
```

用 64 位保存“步长 × 拍数”，最后再除，多次改权仍能保留之前的定价。改权者在堆外，其键可以直接更新。这里是**按剩余 tick 重定价**，提前 `yield` 仍算一次派发；这与 CFS 按实际运行时长记账的目的不同。

[隔离对照](evidence/reweight.log)使用相同 `priority`、5 拍和 `-icount shift=0,align=off,sleep=off`。仅在对照副本中把 `stride_sched_class.reweight` 置空，保留其余流程。

| 版本 | 按权重 1、2、3、4、5 排列的 `acc` | 权重 1 的工作量占比 | 权重 5 的工作量占比 |
|---|---|---:|---:|
| 第一次全按默认价 | 196000 / 300000 / 400000 / 500000 / 608000 | 9.78% | 30.34% |
| 对剩余预算改价 | 148000 / 260000 / 400000 / 548000 / 648000 | 7.39% | 32.34% |
| 等长整片的长期目标 | 1 ∶ 2 ∶ 3 ∶ 4 ∶ 5 | 6.67% | 33.33% |

[普通 Stride 启动](evidence/boot-stride.log)这次的计数是 **128000 / 200000 / 372000 / 484000 / 616000**，取整后为 `1 2 3 4 5`；[评分时的串口](evidence/grade-stride-serial.log)则得到 `1 2 3 4 4`。两组实测都保留。约 2 秒只有约 40 个完整的 50 ms 量子，程序又每 4000 次才查一次截止时间。第一个孩子计数稍微变动，就会影响所有归一化结果。检验份额应结合更长窗口和精确回放。

![Stride 在普通 QEMU 启动中的五个计数、取整比例与回收结果](images/boot-stride.png)

### 4.6 斜堆的隐藏成本：均摊时间与栈上限是两回事

[斜堆的均摊分析](https://www.cs.cmu.edu/~sleator/papers/adjusting-heaps.pdf)给出的是一串操作的总成本。取根是 $O(1)$，插入和删除最小值是均摊 $O(\log n)$，单次合并仍可能走过一条线性长的右链。本实验每个任务只有两页、共 8192 字节内核栈。

构造办法很简单：交替插入一个新的最小键和一个大键。前者成为新根，把旧树放到左侧；后者触发一次左右交换，旧树落到右侧。每对插入都把旧根沿右边向下推一层。用 4090 个节点构造 2045 层右链，再插入第 4091 个最大键。

我们把递归改成从上到下连接结果：较小根保留旧左子树作为新右子树，下一次胜者接在待填的左链接上。原左子树的父节点仍是当前胜者，所以回程已经没有需要补做的工作。[迭代实现](../code/libs/skew_heap.h)与[深度回放](../code/kern/schedule/replay.c)还验证了按句柄摘除内部节点，再按顺序取尽全部任务。

| 同一项操作 | 骨架递归版 | 提交迭代版 |
|---|---:|---:|
| 极深插入：调用点以下的栈写入水位 | 65,440 B | 24 B |
| 极深插入：来宾 `instret` 增量 | 56,286 | 38,908 |
| 5 个任务，50,000 次派发 | 9,119,882 | 8,353,241 |
| 64 个任务，50,000 次派发 | 17,189,853 | 14,063,873 |
| 1,024 个任务，50,000 次派发 | 26,457,250 | 20,733,817 |

[测量记录](evidence/heap-profile.log) · [复现实验](experiments/heap_profile.py)。两份临时内核都把启动栈扩到 256 KiB，在调用点以下填充 128 KiB 的已知字样，取最低被覆盖位置；24 B 表示**这次调用额外写到的深度**。正式内核保持两页栈，`make replay` 直接在该配置通过。后三行也是来宾退休指令计数，各队列用循环权重 1–5，按顺序加权的 PID 校验和一致，每份镜像重复三次读数一致。指令计数下降约 8.41%、18.19%、21.63%；它衡量这段 RV64 指令路径的工作量，真机加速比还取决于微架构和内存访问。[RISC-V 计数器语义](https://docs.riscv.org/reference/isa/v20260120/unpriv/counters.html)

在仓库根目录由宿主 Git 提供原版头文件，两个实验副本由脚本创建并清理：

```sh
git show faae7b5:code/libs/skew_heap.h |
  docker run --rm -i -u "$(id -u):$(id -g)" -v "$PWD:/workspace" \
    -w /workspace os-labs:lab6 python3 report/experiments/heap_profile.py
```

<a id="compare"></a>

## 五、Challenge 1：用同一组工作比较十种策略

[策略提示词](prompt.md#classic) · [用户负载与指标提示词](prompt.md#workload) · [整张表的测量原文](evidence/compare-serial.log)

### 5.1 先说明每个算法能看到什么

| `SCHED` | 决策规则和实现 | 合适的场景与代价 |
|---|---|---|
| `fifo` | 先进先出（First In, First Out），即先来先服务，队尾入、队首出，执行到阻塞、退出或让出 | 有界批处理，顺序直观；长任务挡在前面时短任务也要排长队 |
| `sjf` | 短作业优先（Shortest Job First），按提交时给出的估时稳定排序，非抢占 | 批量到达且估时可靠；长任务可能在短作业流中久等 |
| `srtf` | 最短剩余时间优先（Shortest Remaining Time First），估时减去已用服务，后到的短作业可抢占 | 交错到达且估时有用；低估到期或未知的任务进入轮转层，持续有已知短任务时可能等得很久 |
| `hrrn` | 最高响应比优先（Highest Response Ratio Next），派发时最大化 $1+W/S$，$W$ 为等待节拍，$S$ 为估计服务节拍 | 需要兼顾短作业和已等待较久的作业；比值随等待改变，每次选择线性扫描 |
| `rr` | 同一队列按时间片轮转 | 通用分时，顺序与开销可预测；任务长度和权重不参与选择 |
| `prio` | 固定等级之间优先抢占，同等级 RR | 需要明确等级的工作；较低等级可能长期等待 |
| `mlfq` | 多级反馈队列（Multilevel Feedback Queue），三级预算 1、2、4 拍，受全局上限约束；每 32 个执行节拍整体提升 | 事先缺少时长提示的交互负载；需要选择预算与提升周期 |
| `lottery` | 彩票调度（Lottery Scheduling），按权重划票区，每轮抽签 | 能表达概率份额；短窗口内的抽样波动较明显 |
| `stride` | 每次派发选累计值最小者，按权重倒数推进 | 持续竞争且量子接近等长时，份额确定，便于复查 |
| `cfs` | 按已获 CPU 服务量更新虚时，选虚时最小者 | 运行段长短差异大时仍能按时间分配；需要更细的记账与预算选择 |

[经典策略代码](../code/kern/schedule/classic.c)里，SJF、SRTF 和固定优先级在等待期间键值稳定，可以在入队时排序，取头只需常数时间。HRRN 的比值随等待而改变，提前排好序就会过期；因此它在选择时用加宽的交叉乘积比较两个分数。[MLFQ](../code/kern/schedule/mlfq.c)用累计 CPU 时间判断是否已经用尽本级预算，跨多次短 `yield` 也能降级。提升发生时，正在睡眠的任务在下一次唤醒时根据轮次补上提升。[彩票策略](../code/kern/schedule/lottery.c)采用队列局部的固定种子 0 和 64 位票数，抽样时丢弃无法整分成票区的余段。

这些选择对应三类不同的信息：已知作业长度、从执行历史推测行为、只要求按权分配。[OSTEP 第 7 章](https://pages.cs.wisc.edu/~remzi/OSTEP/cpu-sched.pdf)与[第 8 章](https://pages.cs.wisc.edu/~remzi/OSTEP/cpu-sched-mlfq.pdf)从工作负载假设出发讨论这个区别。[USENIX ATC 2024 的 ALPS](https://www.usenix.org/conference/atc24/presentation/fu)也把短任务周转与长期公平分开考察。本实验给 SJF/SRTF 提供显式估时，给 MLFQ 的选择依据则是自身消耗的历史，读表时应记住这个信息差。

### 5.2 指标怎么量

[`schedmix.c`](../code/user/schedmix.c)中，A、B、C、D、E 的目标 CPU 服务量分别为 **240、30、240、20、80 ms**，权重为 **1、1、4、1、2**。提交者的估时是 1 拍、权重为 6，使它能优先完成提交；仍然记录每次提交的真实时刻。另一个场景让长任务 L 自己先算约 20 ms，创建权重 5、只需 20 ms 的短任务 S，然后继续算到自己的 240 ms。L 在采集完成时间之后才等待 S，所以 S 提前运行可以归因于调度决定。

本次新增两个实验接口，保留原系统调用号和语义。`fork_job(estimate_ticks, weight)` 在首次入队前写入提示；普通 `fork` 相当于传入未知估时和单位权重。`getcpu_msec()` 读出本任务累计在核时间。若让子进程在第一次执行后才报告长度，SJF 在最需要提示的首次决策时就缺少信息。

| 指标 | 本实验的测量口径 |
|---|---|
| 首次响应时间（response time） | 从发起 `fork_job` 到子进程第一次返回用户态采样，减去它已获得的启动服务。包含父进程创建开销，按整毫秒估计。 |
| 周转时间（turnaround time） | 子进程完成指定 CPU 工作时的 `rdtime` 减去提交时的 `rdtime`。终点在等待、打印和退出之前。 |
| 等待时间（waiting time） | 对测量期间只计算的任务，用周转减实际服务量估算。包含创建开销，独立取整可造成约 1 ms 差异。 |
| 派发 / 切换 | `dispatches` 统计选到普通任务的次数；`switches` 统计执行者真的改变了几次，含空闲边界。两列覆盖整个启动，而前三个平均值只取 A–E。 |

**两只钟要分清。** `gettime_msec()` 保留课程的“已交付 tick × 10”口径。计时中断延迟后，驱动从当前时间重新编程，错过的时间不会凭空补成多个 tick。RR 这次批量场景 `rdtime` 走了 617 ms，tick 只累计 610 ms。于是用 `rdtime` 测总经过时间，用相同计数器在被调度上核的区间内累加服务时间。`scounteren.TM` 允许用户读取时间。`exec_start` 在执行者更换前更新，计入这个任务执行期间的部分内核工作，排队、睡眠期间的时间留给实际运行者。

子进程通过完整的 32 位退出码传回三个样本，父进程统一打印。两个墙钟区间各 11 位，CPU 服务 9 位，符号位留给错误；受控负载范围分别为 0–2047 ms 和 0–511 ms。这样既能避免逐字符控制台输出改变调度顺序，又能让完成时刻独立于父进程的收取顺序。需要单步调试时用 `priority` 配合断点脚本，定量采样时让来宾连续执行。

### 5.3 实测结果与解释

单位为 ms，前四个时间列来自同一批五个作业，S 列来自晚到场景。[自动汇总](evidence/compare.log) · [原始串口](evidence/compare-serial.log)

| 策略 | 平均响应 | 平均周转 | 平均等待 | 最大等待 | 晚到 S 响应 | 派发 / 切换 |
|---|---:|---:|---:|---:|---:|---:|
| RR | 78.4 | 346.6 | 224.6 | 374 | 27 | 29 / 26 |
| Stride | 78.4 | 315.0 | 193.0 | 377 | 27 | 31 / 23 |
| FIFO | 314.0 | 436.0 | 314.0 | 532 | 219 | 15 / 15 |
| SJF | 117.8 | **239.8** | **117.8** | 374 | 219 | 19 / 19 |
| SRTF | 117.8 | **239.8** | **117.8** | 374 | **1** | 19 / 19 |
| HRRN | 235.6 | 357.8 | 235.8 | 374 | 219 | 16 / 16 |
| 优先级 RR | 266.4 | 398.4 | 276.4 | 394 | **1** | 33 / 21 |
| MLFQ | 32.4 | 356.8 | 234.8 | 377 | 7 | 47 / 41 |
| 彩票 | 150.2 | 300.0 | 178.0 | 377 | 27 | 31 / 22 |
| 经典 CFS | **24.4** | 378.8 | 256.8 | 377 | 17 | 42 / 42 |

![十策略混合作业和 RR 时间片扫描的终端实测](images/comparison.png)

以晚到场景为例，把创建与切换开销暂时拿掉，理想时间线如下。实际测量从发起创建就开始计时，所以 SRTF 的响应是 1 ms，SJF 是 219 ms。

```text
                     S 在 L 已用 20 ms 时到达
                     ↓
SJF    [ L 的 20 ms ][      L 继续用 220 ms      ][ S 的 20 ms ]
SRTF   [ L 的 20 ms ][ S 的 20 ms ][      L 再用 220 ms       ]
```

**怎样读这张表？**

- **FIFO 的队首阻塞。** D 只需 20 ms，在 FIFO 下却等了 513 ms；SJF 下等了 2 ms。排在长作业后面会让许多短作业一起等待，这就是护航效应（convoy effect）。把两个同时到达的作业 $x>y$ 交换为短者先做，完成时间之和从 $2x+y$ 变成 $2y+x$，正好减少 $x-y$。这解释了准确估时、同批到达时短作业优先的优势。
- **怎样区分 SJF 与 SRTF？** 批量场景里两者的平均周转都是 239.8 ms。改成先执行 L、再提交 S，SJF 让 S 等了 219 ms；SRTF 在创建系统调用返回时请求重选，S 只等 1 ms。区分两种策略的关键事件是**更短任务在旧任务执行中到达**。
- **好响应和快完成分别奖赏什么？** CFS 的平均首次响应是 24.4 ms，平均周转是 378.8 ms。尽早轮到每个人，与尽早把最短工作做完，会给出两套不同顺序。
- **同样大小的任务怎样看出权重？** A 和 C 都要 240 ms。RR 下 C 的周转为 614 ms，Stride 下变为 416 ms；同时 A 从 577 ms 变为 617 ms。单核总服务能力有限，给一个任务更多份额会改变其他任务的完成时刻。

<a id="cfs"></a>

## 六、Challenge 2：按已用时间追求公平

[完整 CFS 提示词](prompt.md#cfs) · [`cfs.c` 计费入口](../code/kern/schedule/cfs.c#L42) · [时间份额负载](../code/user/schedshare.c)

### 6.1 虚拟运行时间的物理意义

设想一颗能同时给每个任务提供按权分配算力的理想 CPU。真实单核只能一次运行一个任务，因此我们给每个任务记一本账：**它每单位权重已经拿到了多少服务？** 这本账就是虚拟运行时间（virtual runtime，`vruntime`）。同样运行 4 ms，权重 1 的任务增加 4 份，权重 4 的任务只增加 1 份。每次选择虚时最小者，倾向于补偿相对欠服务的任务。

本实现借鉴[经典 CFS 的设计](https://docs.kernel.org/scheduler/sched-design-CFS.html)和 [Linux 6.1 `update_curr`](https://github.com/torvalds/linux/blob/v6.1/kernel/sched/fair.c#L825-L860)，用以下三条规则落实：

1. **增量记账。** 取 `elapsed = runtime - accounted_runtime`，把 `elapsed × 65536 + 上次余数` 除以权重。商加入虚时，余数保留给下一次，最后推进 `accounted_runtime`。一次 tick 紧跟一次重排也只结算一次。改权时先用旧权重结清，再按新旧分母之比换算余数。
2. **公平起点。** 运行者在堆外，所以推进 `min_vruntime` 要同时看运行者和候选堆根。新到者从当前位置起步，睡眠者保留超前的服务债务，过旧的值钳到当前下界。这样沉睡期间经过的大量墙钟时间不会变成醒来后独占 CPU 的信用。
3. **粒度控制。** 以等待者加运行者的总数为 $n$，目标周期 $T=\max(n,Q)$ 拍。选中时按 $\lceil T w_i/\sum_j w_j\rceil$ 分配预算，最多 $Q$ 拍；选择时总权重仍包括胜者。有竞争者时，预算耗尽或虚时领先超过理想粒度就申请重选。一个任务独占 CPU 时继续记账，省去反复选择自身的工作。

Linux 6.1 采用缓存最左节点的红黑树（red-black tree）。这里的操作只要求取最小键和按句柄摘除，复用课程斜堆即可，代价是更新复杂度采用均摊界。课程权重为线性正整数，睡眠者采用零额外优惠的下界规则；Linux 另有 nice 权重表、睡眠补偿、调度组与多核迁移。较新的 Linux 公平调度已向最早合资格虚拟截止时间优先（Earliest Eligible Virtual Deadline First，EEVDF）演进，它还要考虑资格与虚拟截止期。[Linux 的 EEVDF 说明](https://docs.kernel.org/scheduler/sched-eevdf.html)

### 6.2 权重相同，派发公平与时间公平会分开

`make shares` 的第一个窗口长 15,000 ms。五个任务的权重在首次入队前写入，实际提交时刻是 0、1、2、3、4 ms。所有任务使用同一个截止点，以 `getcpu_msec` 返回各自累计的服务量。第二个窗口长 2,000 ms，两个任务权重都为 1，左边任务每用约 2 ms 就让出，右边任务持续计算。[汇总](evidence/shares.log) · [逐窗口记录](evidence/shares-serial.log)

| 策略 | 权重 1 | 权重 2 | 权重 3 | 权重 4 | 权重 5 | 等权短让出 / 忙等（ms） |
|---|---:|---:|---:|---:|---:|---:|
| RR | 2994 | 3000 | 3000 | 3000 | 2999 | 80 / 1917 |
| Stride | 994 | 2000 | 3000 | 4000 | 4999 | 80 / 1917 |
| 彩票 | 1200 | 1550 | 3244 | 4250 | 4749 | 44 / 1953 |
| 经典 CFS | 1003 | 1999 | 2989 | 3999 | 4999 | 996 / 1000 |

第一组中，满负荷按权分配的目标是 **1000、2000、3000、4000、5000 ms**。Stride 各项与目标的最大绝对差为 6 ms。总和略小于窗口长度，还包括提交者用时、切换以及每个进程各自取整的影响。彩票是一条固定种子轨迹；[彩票调度论文](https://www.usenix.org/conference/osdi-94/lottery-scheduling-flexible-proportional-share-resource-management)给出的是按票数的概率分配，短窗口的方差也是这项对照要观察的现象。

第二组里，RR 把让出者送到队尾，Stride 已按一次完整派发收费，忙等者通常能用满一轮。CFS 只记入让出者真正执行的那一小段，它的虚时仍较小，因此可以很快再次获选。由此也能理解 `yield` 的语义：**交回这一次决定权，下一次选谁仍由策略决定。**

用[回放](evidence/replay.log)进一步隔离这个机制：强制 5000 次派发，A 每轮执行四分之一拍的服务量，B 执行一拍，每轮以主动让出结束。Stride 给出 2500∶2500 次派发，实际服务是 625∶2500 拍；CFS 给出 4000∶1000 次派发，服务正好 1000∶1000 拍。这组实验只改变每次派发的执行长度，所以能解释开头那一对悬殊的数字。

![四种份额策略的两个时间窗口与十种策略的进程树压力测试](images/shares.png)

<a id="grade"></a>

## 七、课程评分、回放与进程树验证

### 7.1 `make grade` 的输出与覆盖范围

[评分提示词和验收条件](prompt.md#evidence) · [RR 评分输出](evidence/grade-rr.log) · [Stride 评分输出](evidence/grade-stride.log)

两次实际执行分别为 `make grade SCHED=rr` 和 `make grade SCHED=stride`。下方保留其中一次的原始排版；评分脚本先打印外层检查标签，再进入两个内层检查，第一行会出现两个标签。

```text
make -C code grade
lab6 injection complete
priority:                (3.6s)
  -check result:                               -RR Scheduler:                             OK
  -Stride Scheduler:                         OK
OK
  -check output:                             OK
Total Score: 60/60
```

![RR 与 Stride 两次独立评分均为 60/60](images/grade.png)

[课程注入器](../code/tools/inject.py)只在评分副本的 `sched_init` 尾部调用[两组接口检查](../code/tools/test_lab6.c)。每次都会同时检查 RR 和 Stride，两条 `PASS` 说明两个接口都被测到。要区分实际运行的策略，应看启动用户程序前的 `sched class`：[RR 评分串口](evidence/grade-rr-serial.log)是 `RR_scheduler`，[Stride 评分串口](evidence/grade-stride-serial.log)是 `stride_scheduler`。这两份串口保留到 `init check memory pass.`。

[评分脚本](../code/tools/grade.sh)把 60 分分为两组调度接口各 10 分、`priority` 及进程退出相关输出 30 分、内存与时钟初始化输出 10 分。课程检查覆盖接口与基本生命周期；份额是否接近权重、回绕后顺序是否正确，要由单独的测量和回放回答。适配修改集中在启动方式、计时命令和调试连接，原有判定、分值、注入器和测试断言保持原样。课程 `priority.c` 的忙循环变量补了确定初值 0，工作内容、截止条件和比例计算保持原样。

### 7.2 让 32 位堆与 64 位参考模型逐轮对齐

[`make replay`](evidence/replay.log)在创建正式进程之前运行，使用独立 PCB、独立队列与同一份 `rq_dispatch`。它对真实策略调用回调，给服务量和事件指定精确值，适合把很长的调度史压缩到一次启动中。完成后先复核回放前后的内存基线，再进入正常的 `hello` 用户程序。

| 30,000 个显式节拍，最大预算 5 拍 | 服务量（按任务顺序，单位：拍） | 派发 | 实际更换执行者 |
|---|---|---:|---:|
| RR | 6000 / 6000 / 6000 / 6000 / 6000 | 6000 | 6000 |
| Stride | 2000 / 4000 / 6000 / 8000 / 10000 | 6000 | 5999 |
| 彩票，种子 0 | 1940 / 3915 / 6305 / 8185 / 9655 | 6000 | 4557 |
| CFS，权重 1–5 | 2000 / 4000 / 6000 / 8000 / 10000 | 21000 | 21000 |
| CFS，权重同比乘 858993459，虚时起点接近回绕 | 2000 / 4000 / 6000 / 8000 / 10000 | 21000 | 21000 |

Stride 另外维护一份 64 位展开的累计值数组，线性找出理论胜者。**6000 次选择逐次相符**，同时核对低 32 位累计值。这样即使错误的两次选择最后相互抵消、总数恰好正确，也会在首次偏离时被发现。回放还覆盖零和最大权重、跨轮睡眠、半途改权、MLFQ 的短让出与周期提升、RR 的余量保存和同任务重选。

![回放验证 4091 个任务、30,000 个节拍、短让出、改权和正常用户启动](images/replay.png)

### 7.3 队列正确还要能经得起退出和回收

[`schedtree.c`](../code/user/schedtree.c)让 7 个工作进程各复制 8 个叶进程。叶子修改不同的 COW 页，穿插主动让出与跨拍计算；父进程改权、按创建顺序的逆序收取状态，并核对重复等待的错误码。最后连续五轮由子进程终止父进程，验证收养与回收。

十种策略都打印了 `schedtree pass`，用户程序退出码均为 0，最终 `ready=0`，空闲页与内核堆分配量均回到基线。[压力测试表](evidence/stress.log) · [十段原始输出](evidence/stress-serial.log)

一个有用的对照是 SRTF 的 **323 次派发、197 次切换**。当主动让出者仍是剩余时间最短的进程，调度器会再次选中它。把 `next->runs++` 误当成发生了多少次寄存器切换，会高估这里的切换成本。

### 7.4 与既有用户程序的兼容性

RR 和 Stride 还分别运行了 `spin`、`waitkill`、`forktest`、`badarg`、`exit`、`testbss` 与 `matrix`，14 次启动均达到了程序各自的预期结果，最后 `ready=0` 且内存复核通过。[逐程序命令与串口](evidence/processes.log)

- `spin` 中子进程一直忙等，父进程仍能取回 CPU，`kill` 和 `wait` 均返回 0。这条路径直接检验被动抢占。
- `waitkill` 的主进程以 `-9` 退出，随后另一名子进程成功终止忙等者。主进程退出和所有用户任务清空是两个时刻。
- `testbss` 先检查大块零初始化数据，再有意写到数组之外。[构建日志](evidence/build.log)中的 `-Warray-bounds` 对应[这条语句](../code/user/testbss.c#L33)。运行时观察到用户写缺页 `cause=15` 和退出码 `-6`，内核继续回收。这正是该用例要观察的隔离行为。

## 八、提示词怎样迭代，哪些观察改变了实现

### 8.1 把容易误解的动词改成可检查的约定

[提示词文档](prompt.md)保留原始委托、实际协作摘录，以及按课程 `[PROMPT] / [RELY] / [GUARANTEE] / [SPECIFICATION]` 整理的逐模块全文。本节挑出每个规格中最能约束实现的一句。

| 模块 | 提示词中明确的边界 | 用来检验它的情形 |
|---|---|---|
| 前置依赖 | 子任务拥有完整返回现场后才发布；退出方与回收方分担资源释放 | `forktest`、`waitkill`、`schedtree` |
| PCB | 分开构造“链表自环”“无堆边”“没有队列归属”三个状态 | 单节点堆与空节点的指针形状相同 |
| 时钟与框架 | 先续订，再计拍，再交给策略；用户返回或主动阻塞才进入调度点 | GDB 在 tick 和 `schedule` 入口分别读取余量与请求 |
| RR | 给定有效余量时保留，给定无效余量时补满，摘除后立刻可重新挂接 | A 余 1 拍时让出，B 睡眠，A 再获选仍余 1 拍 |
| Stride | 选择即提交一次费用，下一步摘除同一个根 | 跨零比较、逐次对照 64 位模型、首次改权对照 |
| Challenge 1 | 明确估时来自哪里，短作业到达时长作业是否仍能执行 | 固定批量作业，再单独制造一次晚到 |
| Challenge 2 | 虚时按服务增量推进，改权结清，余数跨次保存 | 四次短让出、放大权重、拍内改权、虚时回绕 |

### 8.2 实际问题与修订

**① 镜像放进了 RAM，固件的下一跳却是 0。** 同一份镜像，骨架 `-device loader,...,addr=0x80200000` 只完成文件放置。OpenSBI 的 `Domain0 Next Address` 是 `0`。改为 `-bios default -kernel bin/ucore.img` 后，下一跳成为 `0x80200000`，内核打印启动标志并完成回收。提示词把“能生成镜像”细化为“核对下一跳、内核入口和 PID 2 程序”。[同一镜像对照](evidence/firmware.log) · [QEMU 的 RISC-V 固件约定](https://www.qemu.org/docs/master/system/target-riscv.html)

**② 子进程设置了权重，第一次计费却仍是旧价。** 这是先调度、后进入用户态的时序问题。将“允许改权”细化为“保留已经消耗的价格、重算剩余预约”，并在 GDB 中确认 PID 4 第一次出队前已经带有 `0x7fffffff`。定量改变见第四节。

**③ 墙钟与 CPU 服务量使用不同来源，会让等待时间失真。** 初版把已交付 tick 的毫秒数减去 `rdtime` 统计的服务量。中断被推迟时，前者可能更小。修订后，周转和服务统一用同一硬件时间源，原 `gettime_msec` 继续作为独立对照，直接打印两只钟的读数。

**④ 把均摊复杂度当成单次栈深度上限。** 从“通过五个进程的优先级实验”扩充为“用交替新最小键和大键构造长右链，测最低栈写入位置并验证任意节点摘除”。这才暴露了递归路径的实际空间开销。迭代版复用节点，无须额外分配辅助栈。

**⑤ 固定来宾镜像，CFS 的切换数仍有波动。** 用 `make -s -C code print-MEASURE_CLOCK` 检查实际展开值，发现 `$(or …,-icount shift=3,align=off,sleep=off)` 里的逗号被 Make 当作函数参数分隔符，实际传给 QEMU 的只有 `-icount shift=3`。修订为先给完整参数串命名，再在 `or` 内引用变量。用**同一个 CFS 进程树镜像**各跑六次：

| 传入 QEMU 的参数 | 六次切换数 | 串口 SHA-256 的不同取值数 |
|---|---|---:|
| `-icount shift=3` | 323、331、321、324、335、332 | 6 |
| `-icount shift=3,align=off,sleep=off` | 320、320、320、320、320、320 | 1 |

[镜像摘要、命令及十二次串口摘要](evidence/clock-control.log)。[结果汇总工具](../code/tools/sched_results.py)还改为从同一次运行保存原始测量段并计算表格。重新运行 10 个混合场景、3 个时间片、4 个份额场景和 10 个进程树场景，四份测量段逐字节一致。这个结论对应指定版本、镜像和输入；普通 QEMU 启动仍保留自然波动。

**⑥ 构建和调试环境也会改变我们正在观察的对象。** 多个 `run-nox-*` 并发写同一份 `proc.o` 会产生链接竞争；现在不同镜像按目标顺序构建，单个镜像内部仍可并行编译。Make 用配置记录追踪策略、程序和时间片变化。评分副本还曾与暂停的 `make debug` 共用端口 1234，导致评分 GDB 驱动了另一台来宾。现在每次评分在独立临时目录使用自己的 Unix 域套接字（Unix domain socket）。实测保留一台暂停的 RR 来宾，同时跑两次评分，两次均为 60/60，原镜像摘要保持一致，随后原调试会话仍从 `0x1000` 启动、命中 `kern_init` 并完成 `hello`。[并发操作记录](evidence/parallel.log) · [QEMU 的调试套接字说明](https://www.qemu.org/docs/master/system/gdb.html#using-unix-sockets)

<a id="memo"></a>

## 九、复习备忘：由现象追到状态

### 9.1 对照操作系统原理

| 原理 | 在这份内核里怎样体现 | 容易混淆的边界 |
|---|---|---|
| 机制与策略分离（mechanism and policy） | 框架维护进程生存期、候选集合和交接点，调度类定义排序与计费 | 选择下一位和真正切换栈属于两个步骤，重复选择自己也算一次派发。 |
| 就绪与运行（ready / running） | 两者共用 `PROC_RUNNABLE`，队列归属与当前执行者区分二者 | 僵尸仍在 PID 表中。仅看 `rq=NULL`，还要区分当前执行者、睡眠者、僵尸与新分配的进程。 |
| 抢占与延迟处理（deferred preemption） | 计时中断置请求，用户返回时处理 | 能在内核中接收中断，和允许在任意内核指令处切换任务，是两个不同的能力。 |
| 上下文切换（context switch） | `switch_to` 交换内核续执行点，`sret` 从陷阱帧恢复特权级和用户指令位置 | 首次执行走 `forkret`；恢复旧任务则回到它上一次暂停的调用链。 |
| 比例份额（proportional share） | 彩票按概率，Stride 按每次派发的步长，CFS 按实际 CPU 增量 | 必须说清公平的单位、观察窗口和持续参与竞争的任务集合。 |
| 均摊分析（amortized analysis） | 斜堆通过交换孩子自调整 | 一串操作的总成本有界，仍需要单独处理某次操作在有限内核栈上的深度。 |

### 9.2 排查顺序

| 看到的现象 | 先看哪里 | 再问一句 |
|---|---|---|
| 已经 `fork` 成功，孩子一直等 | `state / rq / proc_num` | `wakeup_proc` 是否真的把它交给了当前策略？ |
| 每次时钟都换人 | `ticks / time_slice / need_resched` | 请求是在中断层直接写的，还是策略看到预算耗尽才写的？ |
| PID 计数正常，链表却坏了 | `list_link` 与 `run_link` | 两条链是否误用了同一个嵌入节点？ |
| Stride 开始正确，跑久后顺序反转 | 两个累计值的无符号差、`stride_base` | 新到者有没有挟带很久以前的键？比较器是否返回了精确的 `-1`？ |
| 计数比忽高忽低 | `sched class`、原始 `acc`、提交时刻、`cpu_ms` | 看到的是归一化舍入、派发次数还是实际执行时间？ |
| 切换后在返回用户态时出错 | `satp.PPN / context.sp / tf->epc / sscratch` | 当前页表、内核栈、陷阱帧和下一次陷阱栈顶是否都属于同一个进程？ |

### 9.3 还需要哪些系统条件才能回答更大的问题

- **多核与非一致内存访问（Non-Uniform Memory Access，NUMA）：** 本实验只有一个执行者；多核还要在负载均衡、缓存亲和性、迁移成本和跨核唤醒延迟之间取舍。
- **实时调度（real-time scheduling）：** 平均响应和最大样本适合描述本次工作负载。要承诺截止期，还要给出到达模型、最坏执行时间、阻塞上界与可调度性分析。
- **优先级反转与优先级继承（priority inheritance）：** 若高等级任务等待低等级任务持有的互斥量，单看就绪队列会漏掉真正的软件依赖。研究这个问题需要把等待者与资源持有者也纳入调度模型。
- **分组公平与带宽控制（group scheduling / bandwidth control）：** 本实验按进程计量。若目标是给用户、容器或服务划分份额，首先要定义跨进程的资源归属，再做层次化分配。

这次实验改变了我们判断“调度正确”的方式：先说明**谁在竞争、按什么单位计费、在哪个时间窗口观察**，再选择证据。一次断点能证明一次交接的顺序，30,000 个显式节拍能检验长期选择规律，真实用户程序才能把创建、等待、抢占和退出连成一条完整路径。
