#ifndef __KERN_TRAP_TRAP_H__
#define __KERN_TRAP_TRAP_H__

#include <defs.h>

// 处理器不会自动把所有通用寄存器写到栈上。trapentry.S 为 x0 到 x31 依次预留位置，
// 这里按相同顺序命名，C 代码就能直接读写那段内存。
struct pushregs
{
    uintptr_t zero;  // 恒为零，保留槽位以便按寄存器编号定位
    uintptr_t ra;    // 函数返回地址
    uintptr_t sp;    // 栈指针，指向被打断时的栈顶
    uintptr_t gp;    // 全局指针，用于访问全局数据
    uintptr_t tp;    // 线程指针
    uintptr_t t0;    // 临时寄存器，调用函数后可能改变
    uintptr_t t1;    // 临时寄存器，调用函数后可能改变
    uintptr_t t2;    // 临时寄存器，调用函数后可能改变
    uintptr_t s0;    // 被调用者保存，也可用作定位当前栈帧的指针
    uintptr_t s1;    // 被调用的函数要保留原值
    // 这里列的是普通函数的传参约定。用户发起系统调用时，本实验用 a0 放调用号，a1 起放参数。
    uintptr_t a0;   // 第一个函数参数，也可传回返回值
    uintptr_t a1;   // 第二个函数参数，也可传回返回值
    uintptr_t a2;   // 第三个函数参数
    uintptr_t a3;   // 第四个函数参数
    uintptr_t a4;   // 第五个函数参数
    uintptr_t a5;   // 第六个函数参数
    uintptr_t a6;   // 第七个函数参数
    uintptr_t a7;   // 第八个函数参数
    uintptr_t s2;   // 被调用的函数要保留原值
    uintptr_t s3;   // 被调用的函数要保留原值
    uintptr_t s4;   // 被调用的函数要保留原值
    uintptr_t s5;   // 被调用的函数要保留原值
    uintptr_t s6;   // 被调用的函数要保留原值
    uintptr_t s7;   // 被调用的函数要保留原值
    uintptr_t s8;   // 被调用的函数要保留原值
    uintptr_t s9;   // 被调用的函数要保留原值
    uintptr_t s10;  // 被调用的函数要保留原值
    uintptr_t s11;  // 被调用的函数要保留原值
    uintptr_t t3;   // 临时寄存器，调用函数后可能改变
    uintptr_t t4;   // 临时寄存器，调用函数后可能改变
    uintptr_t t5;   // 临时寄存器，调用函数后可能改变
    uintptr_t t6;   // 临时寄存器，调用函数后可能改变
};

// 陷阱帧保存恢复执行所需的现场。前 32 项是通用寄存器，末尾四项来自处理器控制寄存器。
struct trapframe
{
    struct pushregs gpr;
    uintptr_t status;  // 状态，包括进入内核前的权限和中断开关
    uintptr_t epc;     // 返回时要继续执行的指令地址
    uintptr_t tval;    // 补充信息，例如发生缺页的虚拟地址
    uintptr_t cause;   // 进入内核的原因，最高位区分中断和异常
};

void trap(struct trapframe *tf);
void idt_init(void);
void print_trapframe(struct trapframe *tf);
void print_regs(struct pushregs *gpr);
bool trap_in_kernel(struct trapframe *tf);

#endif  /* 头文件保护结束，宏名为 __KERN_TRAP_TRAP_H__ */
