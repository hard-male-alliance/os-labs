#include <defs.h>
#include <assert.h>
#include <proc.h>
#include <sched.h>
#include <stdio.h>
#include <string.h>
#include <default_sched.h>

// 评分脚本通过这条固定格式的输出确认测试已走到最后，任何断言失败都会提前中止。
static void lab6_pass(const char *name)
{
    cprintf("[Test %s] PASS\n", name);
}

// 实验六功能二，检查时间片轮转调度（RR）。
void test_lab6_rr_scheduler(void)
{
    extern struct sched_class default_sched_class;
    
    // 先核对调度器的名字和必需的函数指针，确保框架能调用每项操作。
    assert(default_sched_class.name != NULL);
    assert(strcmp(default_sched_class.name, "RR_scheduler") == 0);
    assert(default_sched_class.init != NULL);
    assert(default_sched_class.enqueue != NULL);
    assert(default_sched_class.dequeue != NULL);
    assert(default_sched_class.pick_next != NULL);
    assert(default_sched_class.proc_tick != NULL);
    
    // 在独立的测试队列上调用真正的初始化函数，检查队列为空、时间片上限设置正确。
    struct run_queue test_rq;
    memset(&test_rq, 0, sizeof(test_rq));
    default_sched_class.init(&test_rq);
    assert(test_rq.proc_num == 0);
    assert(test_rq.max_time_slice == MAX_TIME_SLICE);
    
    // 用局部结构体模拟进程。给它零拍余量，检查入队时能否分到完整时间片。
    struct proc_struct mock_proc;
    memset(&mock_proc, 0, sizeof(mock_proc));
    list_init(&(mock_proc.run_link));
    mock_proc.time_slice = 0;
    mock_proc.pid = 100;
    
    default_sched_class.enqueue(&test_rq, &mock_proc);
    assert(test_rq.proc_num == 1);
    assert(mock_proc.time_slice == MAX_TIME_SLICE);
    
    // 队列中只有进程 100，选人操作应该返回它。这里单独调用各个接口，不实际切换进程。
    struct proc_struct *p = default_sched_class.pick_next(&test_rq);
    assert(p != NULL && p->pid == 100);
    
    // 只剩最后一拍时再来一次时钟中断，余量应归零，并提出重新调度请求。
    mock_proc.time_slice = 1;
    mock_proc.need_resched = 0;
    default_sched_class.proc_tick(&test_rq, &mock_proc);
    assert(mock_proc.time_slice == 0);
    assert(mock_proc.need_resched == 1);
    
    // 显式出队后，再检查队列人数是否归零。
    default_sched_class.dequeue(&test_rq, &mock_proc);
    assert(test_rq.proc_num == 0);
    
    lab6_pass("RR Scheduler");
}

// 实验六功能三，检查步长调度（Stride）。
void test_lab6_stride_scheduler(void)
{
    extern struct sched_class stride_sched_class;
    
    // 检查调度器名称和五个基本操作，避免下面通过空指针调用函数。
    assert(stride_sched_class.name != NULL);
    assert(strcmp(stride_sched_class.name, "stride_scheduler") == 0);
    assert(stride_sched_class.init != NULL);
    assert(stride_sched_class.enqueue != NULL);
    assert(stride_sched_class.dequeue != NULL);
    assert(stride_sched_class.pick_next != NULL);
    assert(stride_sched_class.proc_tick != NULL);
    
    // 空队列不应有进程，斜堆的根指针也应该为空。
    struct run_queue test_rq;
    memset(&test_rq, 0, sizeof(test_rq));
    stride_sched_class.init(&test_rq);
    assert(test_rq.proc_num == 0);
    assert(test_rq.lab6_run_pool == NULL);
    
    // 构造两个模拟进程。101 的权重较小但累计值为零，102 的权重较大但累计值为 100。
    struct proc_struct mock_proc1, mock_proc2;
    
    memset(&mock_proc1, 0, sizeof(mock_proc1));
    skew_heap_init(&(mock_proc1.lab6_run_pool));
    mock_proc1.pid = 101;
    mock_proc1.lab6_priority = 1;
    mock_proc1.lab6_stride = 0;
    
    memset(&mock_proc2, 0, sizeof(mock_proc2));
    skew_heap_init(&(mock_proc2.lab6_run_pool));
    mock_proc2.pid = 102;
    mock_proc2.lab6_priority = 2;
    mock_proc2.lab6_stride = 100;
    
    // 逐个入队，核对第一个节点是否成为堆根，以及第二次入队后人数是否为二。
    stride_sched_class.enqueue(&test_rq, &mock_proc1);
    assert(test_rq.proc_num == 1);
    assert(test_rq.lab6_run_pool != NULL);
    
    stride_sched_class.enqueue(&test_rq, &mock_proc2);
    assert(test_rq.proc_num == 2);
    
    // 先选累计值较小的 101，选中时就应加上步长。权重影响加多少，不直接决定本轮谁胜出。
    struct proc_struct *p = stride_sched_class.pick_next(&test_rq);
    assert(p != NULL && p->pid == 101);
    assert(mock_proc1.lab6_stride > 0);
    
    // 单独测试最后一拍是否清零并触发重新调度。这里没有在出队前再次选人。
    mock_proc1.time_slice = 1;
    mock_proc1.need_resched = 0;
    stride_sched_class.proc_tick(&test_rq, &mock_proc1);
    assert(mock_proc1.time_slice == 0);
    assert(mock_proc1.need_resched == 1);
    
    // 依次移出两个节点，人数应从二减到一再到零，最后堆根重新为空。
    stride_sched_class.dequeue(&test_rq, &mock_proc1);
    assert(test_rq.proc_num == 1);
    
    stride_sched_class.dequeue(&test_rq, &mock_proc2);
    assert(test_rq.proc_num == 0);
    assert(test_rq.lab6_run_pool == NULL);
    
    lab6_pass("Stride Scheduler");
}

