# Source after connecting to the paused single-hart priority image (RR or
# Stride). Function-entry breakpoints keep a0/a1 meaningful even at -O2.
# All breakpoints are temporary. The final stop is the next task's first
# user instruction after sret; use "continue" to finish the workload.
set pagination off
set $queue = &'sched.c'::rq
tbreak *sched_class_proc_tick if current->pid == 3 && current->time_slice == 1
continue
set $ops = 'sched.c'::sched_class
set $prev = current
printf "tick     class=%s tick=%lu scause=%#lx pid=%d slice=%d request=%d ready=%u\n", $ops->name, ticks, $scause, $prev->pid, $prev->time_slice, $prev->need_resched, $queue->proc_num
bt 5

tbreak *schedule
continue
printf "schedule pid=%d slice=%d request=%d ready=%u\n", current->pid, current->time_slice, current->need_resched, $queue->proc_num
tbreak *($ops->enqueue)
continue
printf "enqueue  pid=%d request=%d queued=%d ready=%u\n", $prev->pid, $prev->need_resched, $prev->rq != 0, $queue->proc_num
tbreak *($ops->pick_next)
continue
printf "pick     prev=%d slice=%d queued=%d ready=%u\n", $prev->pid, $prev->time_slice, $prev->rq == $queue, $queue->proc_num

tbreak *($ops->dequeue)
continue
set $next = (struct proc_struct *)$a1
printf "dequeue  next=%d pass=%#x queued=%d ready=%u\n", $next->pid, $next->lab6_stride, $next->rq == $queue, $queue->proc_num
tbreak *proc_run
continue
printf "proc_run current=%d next=%d queued=%d ready=%u\n", current->pid, $next->pid, $next->rq != 0, $queue->proc_num

tbreak *switch_to
continue
printf "switch   current=%d from=&prev->context:%d to=&next->context:%d\n", current->pid, $a0 == &$prev->context, $a1 == &$next->context
printf "address  satp.PPN matches next pgdir: %d\n", ($satp & 0xfffffffffff) == ($next->pgdir >> 12)
tbreak *__trapret
continue
set $frame = (struct trapframe *)$sp
printf "trapret  pid=%d SPP=%d epc=%#lx sp=%#lx\n", current->pid, ($frame->status >> 8) & 1, $frame->epc, $frame->gpr.sp
set $userpc = $frame->epc
set $usersp = $frame->gpr.sp
set $kstacktop = (unsigned long)($frame + 1)
tbreak *$userpc
continue
printf "resume   pc==epc:%d sp==user_sp:%d sscratch==kernel_top:%d\n", $pc == $userpc, $sp == $usersp, $sscratch == $kstacktop
