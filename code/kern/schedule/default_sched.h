#ifndef __KERN_SCHEDULE_SCHED_RR_H__
#define __KERN_SCHEDULE_SCHED_RR_H__

#include <sched.h>

// 这里声明各调度策略提供的函数表，定义在同目录的实现文件中。
// 构建参数 SCHED=rr 选中 default_sched_class，其余名称可对照 code/Makefile。
// extern 只让编译器知道这张表的名字和类型。要找实际执行的函数，可在对应文件里查找 .pick_next。
// 初读时先比较前两种策略。假设 A、B 都想一直运行，轮转看谁排在前面，步长看谁的累计值更小。
extern struct sched_class default_sched_class;  // 时间片轮转，见 default_sched.c
extern struct sched_class stride_sched_class;   // 步长调度，见 default_sched_stride.c
extern struct sched_class fifo_sched_class;     // 先来先服务，以下五种都在 classic.c
extern struct sched_class sjf_sched_class;      // 短作业优先，看预计总用时
extern struct sched_class srtf_sched_class;     // 最短剩余时间优先，看预计还要运行多久
extern struct sched_class hrrn_sched_class;     // 最高响应比优先，兼顾等待时间和预计用时
extern struct sched_class prio_sched_class;     // 固定优先级，优先级相同时轮转
extern struct sched_class mlfq_sched_class;     // 多级反馈队列，见 mlfq.c
extern struct sched_class lottery_sched_class;  // 按权重抽签，见 lottery.c
extern struct sched_class cfs_sched_class;      // 完全公平调度，见 cfs.c

#endif  /* 头文件保护结束，宏名为 __KERN_SCHEDULE_SCHED_RR_H__ */

