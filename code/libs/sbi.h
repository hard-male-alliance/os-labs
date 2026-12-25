/*
 * 版权所有 © 2015 加利福尼亚大学董事会（Regents of the University of California）。
 * 本程序是自由软件。你可以依照自由软件基金会发布的第 2 版 GNU 通用公共许可证（GPL）
 * 的条款重新分发或修改本程序，也可以同时进行这两项操作。
 * 发布本程序是希望它能有用，但不提供任何担保，甚至不包括对适销性或特定用途适用性的
 * 默示担保。详细条款请参阅 GNU 通用公共许可证。
 */

#ifndef __SBI_H__
#define __SBI_H__

#include <defs.h>

// SBI 是内核向更高权限的固件请求服务的接口。这里使用传统调用号，依次涉及定时器、控制台、
// 处理器间中断、远程同步和关机。
#define SBI_SET_TIMER 0
#define SBI_CONSOLE_PUTCHAR 1
#define SBI_CONSOLE_GETCHAR 2
#define SBI_CLEAR_IPI 3
#define SBI_SEND_IPI 4
#define SBI_REMOTE_FENCE_I 5
#define SBI_REMOTE_SFENCE_VMA 6
#define SBI_REMOTE_SFENCE_VMA_ASID 7
#define SBI_SHUTDOWN 8

// 按约定将服务编号放到 a7，参数放到 a0 至 a2。ecall 让固件接手，返回值从 a0 取回。
// 与用户进程向内核发起的系统调用相比，这里调用方已经在内核态，两种调用的编号约定也不同。
#define SBI_CALL(which, arg0, arg1, arg2) ({			\
	register uintptr_t a0 asm ("a0") = (uintptr_t)(arg0);	\
	register uintptr_t a1 asm ("a1") = (uintptr_t)(arg1);	\
	register uintptr_t a2 asm ("a2") = (uintptr_t)(arg2);	\
	register uintptr_t a7 asm ("a7") = (uintptr_t)(which);	\
	asm volatile ("ecall"					\
		      : "+r" (a0)				\
		      : "r" (a1), "r" (a2), "r" (a7)		\
		      : "memory");				\
	a0;							\
})

// 这些简化的封装适用于传统 SBI 接口。按实参个数选择宏，未使用的位置补零。
#define SBI_CALL_0(which) SBI_CALL(which, 0, 0, 0)
#define SBI_CALL_1(which, arg0) SBI_CALL(which, arg0, 0, 0)
#define SBI_CALL_2(which, arg0, arg1) SBI_CALL(which, arg0, arg1, 0)

// 控制台接口一次处理一个字符。读不到输入时固件可以返回负值。
static inline void sbi_console_putchar(int ch)
{
	SBI_CALL_1(SBI_CONSOLE_PUTCHAR, ch);
}

static inline int sbi_console_getchar(void)
{
	return SBI_CALL_0(SBI_CONSOLE_GETCHAR);
}

// 参数是 64 位的绝对触发时刻。32 位平台需要拆成低、高两半，64 位平台一个寄存器就能传完。
static inline void sbi_set_timer(uint64_t stime_value)
{
#if __riscv_xlen == 32
	SBI_CALL_2(SBI_SET_TIMER, stime_value, stime_value >> 32);
#else
	SBI_CALL_1(SBI_SET_TIMER, stime_value);
#endif
}

// 请求固件关闭机器，实验正常结束时也用它退出模拟器。
static inline void sbi_shutdown(void)
{
	SBI_CALL_0(SBI_SHUTDOWN);
}

// 处理器间中断（IPI）让一个硬件线程通知另一个。掩码用不同的位指明目标线程。
static inline void sbi_clear_ipi(void)
{
	SBI_CALL_0(SBI_CLEAR_IPI);
}

static inline void sbi_send_ipi(const unsigned long *hart_mask)
{
	SBI_CALL_1(SBI_SEND_IPI, hart_mask);
}

// 请求目标线程同步指令读取，使它们能取到更新后的指令。
static inline void sbi_remote_fence_i(const unsigned long *hart_mask)
{
	SBI_CALL_1(SBI_REMOTE_FENCE_I, hart_mask);
}

// 下列接口用于请求其他硬件线程刷新地址转换缓存。当前简化实现只传目标掩码，
// 未转发范围和地址空间编号参数，本单硬件线程实验不依靠这些远程操作。
static inline void sbi_remote_sfence_vma(const unsigned long *hart_mask,
					 unsigned long start,
					 unsigned long size)
{
	SBI_CALL_1(SBI_REMOTE_SFENCE_VMA, hart_mask);
}

static inline void sbi_remote_sfence_vma_asid(const unsigned long *hart_mask,
					      unsigned long start,
					      unsigned long size,
					      unsigned long asid)
{
	SBI_CALL_1(SBI_REMOTE_SFENCE_VMA_ASID, hart_mask);
}

#endif  /* 头文件保护结束，宏名为 __SBI_H__ */
