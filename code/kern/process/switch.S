#include <riscv.h>

    .text
    .globl switch_to
switch_to:
    # LAB4 function3 2413077 2410824 2413174  在两个内核执行现场间切换
    # 这里按函数调用约定保存寄存器。调用者已负责保护调用后还要用的临时值，
    # 因此只需保存返回地址 ra、栈指针 sp 和约定由被调用者保留的 s0 至 s11。
    # a0 指向旧进程的 context，每个寄存器占 8 字节，偏移要与 proc.h 的字段顺序一致。
    STORE ra, 0*REGBYTES(a0)
    STORE sp, 1*REGBYTES(a0)
    STORE s0, 2*REGBYTES(a0)
    STORE s1, 3*REGBYTES(a0)
    STORE s2, 4*REGBYTES(a0)
    STORE s3, 5*REGBYTES(a0)
    STORE s4, 6*REGBYTES(a0)
    STORE s5, 7*REGBYTES(a0)
    STORE s6, 8*REGBYTES(a0)
    STORE s7, 9*REGBYTES(a0)
    STORE s8, 10*REGBYTES(a0)
    STORE s9, 11*REGBYTES(a0)
    STORE s10, 12*REGBYTES(a0)
    STORE s11, 13*REGBYTES(a0)
    # a1 指向新进程的 context。恢复 sp 就换了栈，最后 ret 跳到刚恢复的 ra。
    # 第一次运行会进入 forkret，以前运行过的进程则回到它自己的 proc_run。
    LOAD ra, 0*REGBYTES(a1)
    LOAD sp, 1*REGBYTES(a1)
    LOAD s0, 2*REGBYTES(a1)
    LOAD s1, 3*REGBYTES(a1)
    LOAD s2, 4*REGBYTES(a1)
    LOAD s3, 5*REGBYTES(a1)
    LOAD s4, 6*REGBYTES(a1)
    LOAD s5, 7*REGBYTES(a1)
    LOAD s6, 8*REGBYTES(a1)
    LOAD s7, 9*REGBYTES(a1)
    LOAD s8, 10*REGBYTES(a1)
    LOAD s9, 11*REGBYTES(a1)
    LOAD s10, 12*REGBYTES(a1)
    LOAD s11, 13*REGBYTES(a1)
    ret
