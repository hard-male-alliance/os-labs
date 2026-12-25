#ifndef __KERN_SYNC_SYNC_H__
#define __KERN_SYNC_SYNC_H__

#include <defs.h>
#include <intr.h>
#include <sched.h>
#include <riscv.h>
#include <assert.h>
#include <atomic.h>

// 临界区是不能让其他执行路径看到中间结果的代码段。单硬件线程上先记住中断开关，
// 再关中断，可避免更新就绪队列时被本地时钟打断。SIE 位为 1 表示允许中断。
static inline bool __intr_save(void)
{
    if (read_csr(sstatus) & SSTATUS_SIE)
    {
        intr_disable();
        return 1;
    }
    return 0;
}

// 进入前已经关中断就保持关闭，避免内层临界区提前打开外层关闭的中断。
static inline void __intr_restore(bool flag)
{
    if (flag)
    {
        intr_enable();
    }
}

// 用 do 和只执行一次的循环把多条语句包成一条，放在 if 后面也能安全使用。
#define local_intr_save(x) \
    do                     \
    {                      \
        x = __intr_save(); \
    } while (0)
#define local_intr_restore(x) __intr_restore(x);

// 锁用第 0 位记录是否有人占用。volatile 提醒编译器每次访问内存，互斥还依赖下方的原子操作。
typedef volatile bool lock_t;

static inline void
lock_init(lock_t *lock)
{
    *lock = 0;
}

// 在一次不可分割的操作中读取旧值并置 1。旧值为零才表示本次成功取得锁。
static inline bool
try_lock(lock_t *lock)
{
    return !test_and_set_bit(0, lock);
}

// 取不到就让调度器选人，等再次运行时重试，让持锁者有机会完成工作。
static inline void
lock(lock_t *lock)
{
    while (!try_lock(lock))
    {
        schedule();
    }
}

// 清零并检查旧值。若本来就没上锁，说明加锁和解锁没有配对。
static inline void
unlock(lock_t *lock)
{
    if (!test_and_clear_bit(0, lock))
    {
        panic("Unlock failed.\n");
    }
}

#endif  /* 头文件保护结束，宏名为 __KERN_SYNC_SYNC_H__ */
