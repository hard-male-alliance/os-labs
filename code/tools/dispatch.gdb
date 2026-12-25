# 在仓库根目录打开两个终端。第一个运行 make debug SCHED=rr PROGRAM=priority，模拟器会暂停等待。
# 第二个运行 make gdb，连上后在调试器里输入 source tools/dispatch.gdb。想看步长调度就把 rr 换成 stride。
# 本脚本观察单个硬件线程上的一次切换。输出中 pid 是进程号，slice 是剩余拍数，ready 是排队人数。
# tbreak 设置只生效一次的临时断点。停在函数第一条指令处，即使用了 -O2 优化，仍能按调用约定
# 从 a0 和 a1 读参数。最后停在下一位进程执行 sret 后的用户指令处，输入 continue 可继续运行。
set pagination off
set $queue = &'sched.c'::rq
# 选取进程 3 即将用完最后一拍的时刻，保存旧进程指针，观察调度请求如何从无到有。
tbreak *sched_class_proc_tick if current->pid == 3 && current->time_slice == 1
continue
set $ops = 'sched.c'::sched_class
set $prev = current
printf "tick     class=%s tick=%lu scause=%#lx pid=%d slice=%d request=%d ready=%u\n", $ops->name, ticks, $scause, $prev->pid, $prev->time_slice, $prev->need_resched, $queue->proc_num
bt 5

# 依次停在调度入口、旧进程重新入队、挑选下一位的位置，对比队列人数。
tbreak *schedule
continue
printf "schedule pid=%d slice=%d request=%d ready=%u\n", current->pid, current->time_slice, current->need_resched, $queue->proc_num
tbreak *($ops->enqueue)
continue
printf "enqueue  pid=%d request=%d queued=%d ready=%u\n", $prev->pid, $prev->need_resched, $prev->rq != 0, $queue->proc_num
tbreak *($ops->pick_next)
continue
printf "pick     prev=%d slice=%d queued=%d ready=%u\n", $prev->pid, $prev->time_slice, $prev->rq == $queue, $queue->proc_num

# 出队前从第二个参数取到获选者，进入 proc_run 时检查它是否已从队列摘下。
tbreak *($ops->dequeue)
continue
set $next = (struct proc_struct *)$a1
printf "dequeue  next=%d pass=%#x queued=%d ready=%u\n", $next->pid, $next->lab6_stride, $next->rq == $queue, $queue->proc_num
tbreak *proc_run
continue
printf "proc_run current=%d next=%d queued=%d ready=%u\n", current->pid, $next->pid, $next->rq != 0, $queue->proc_num

# 核对新旧上下文的指针，并把根页表地址右移 12 位，与 satp 中的物理页号比较。
tbreak *switch_to
continue
printf "switch   current=%d from=&prev->context:%d to=&next->context:%d\n", current->pid, $a0 == &$prev->context, $a1 == &$next->context
printf "address  satp.PPN matches next pgdir: %d\n", ($satp & 0xfffffffffff) == ($next->pgdir >> 12)
tbreak *__trapret
continue
# 陷阱帧记录了返回地址和用户栈指针。跨过 sret 后核对两者，还要检查 sscratch 是否指向内核栈顶。
set $frame = (struct trapframe *)$sp
printf "trapret  pid=%d SPP=%d epc=%#lx sp=%#lx\n", current->pid, ($frame->status >> 8) & 1, $frame->epc, $frame->gpr.sp
set $userpc = $frame->epc
set $usersp = $frame->gpr.sp
set $kstacktop = (unsigned long)($frame + 1)
tbreak *$userpc
continue
printf "resume   pc==epc:%d sp==user_sp:%d sscratch==kernel_top:%d\n", $pc == $userpc, $sp == $usersp, $sscratch == $kstacktop
