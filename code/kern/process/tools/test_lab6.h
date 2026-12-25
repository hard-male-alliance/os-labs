#ifndef __LAB6_GRADE_TEST_H__
#define __LAB6_GRADE_TEST_H__

// 评分脚本在临时副本的 sched_init 末尾调用这两项测试，分别检查时间片轮转和步长调度。
void test_lab6_rr_scheduler(void);
void test_lab6_stride_scheduler(void);

#endif
