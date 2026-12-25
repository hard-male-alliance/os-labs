#include <riscv.h>

    # 用宏把保存与恢复过程展开到调用处。局部标签只在本次展开中有效。
    .altmacro
    .align 2
    .macro SAVE_ALL
    LOCAL _restore_kernel_sp
    LOCAL _save_context

    # 交换栈指针 sp 和临时寄存器 sscratch。从用户态进入时，sp 得到当前进程的内核栈顶，
    # 原用户栈指针暂存在 sscratch。从内核态进入时交换后 sp 为零，要从 sscratch 读回原栈指针。
    csrrw sp, sscratch, sp
    bnez sp, _save_context

_restore_kernel_sp:
    csrr sp, sscratch
_save_context:
    # 栈向低地址增长。给 32 个通用寄存器和 4 个控制寄存器留出一整份陷阱帧。
    addi sp, sp, -36 * REGBYTES
    # 按寄存器编号保存。x2 就是 sp，它的原值还在 sscratch，稍后补进第 2 号槽位。
    STORE x0, 0*REGBYTES(sp)
    STORE x1, 1*REGBYTES(sp)
    STORE x3, 3*REGBYTES(sp)
    STORE x4, 4*REGBYTES(sp)
    STORE x5, 5*REGBYTES(sp)
    STORE x6, 6*REGBYTES(sp)
    STORE x7, 7*REGBYTES(sp)
    STORE x8, 8*REGBYTES(sp)
    STORE x9, 9*REGBYTES(sp)
    # x10 至 x17 又叫 a0 至 a7。系统调用的编号和参数也放在这组寄存器里。
    STORE x10, 10*REGBYTES(sp)
    STORE x11, 11*REGBYTES(sp)
    STORE x12, 12*REGBYTES(sp)
    STORE x13, 13*REGBYTES(sp)
    STORE x14, 14*REGBYTES(sp)
    STORE x15, 15*REGBYTES(sp)
    STORE x16, 16*REGBYTES(sp)
    STORE x17, 17*REGBYTES(sp)
    STORE x18, 18*REGBYTES(sp)
    STORE x19, 19*REGBYTES(sp)
    STORE x20, 20*REGBYTES(sp)
    STORE x21, 21*REGBYTES(sp)
    STORE x22, 22*REGBYTES(sp)
    STORE x23, 23*REGBYTES(sp)
    STORE x24, 24*REGBYTES(sp)
    STORE x25, 25*REGBYTES(sp)
    STORE x26, 26*REGBYTES(sp)
    STORE x27, 27*REGBYTES(sp)
    STORE x28, 28*REGBYTES(sp)
    STORE x29, 29*REGBYTES(sp)
    STORE x30, 30*REGBYTES(sp)
    STORE x31, 31*REGBYTES(sp)

    # 把旧栈指针读到 s0，同时把 sscratch 清零，这样嵌套陷阱会认出当前在内核态。
    # 再依次读取状态、返回地址、出错地址等附加信息（0x143 即 stval）和陷阱原因。
    csrrw s0, sscratch, x0
    csrr s1, sstatus
    csrr s2, sepc
    csrr s3, 0x143
    csrr s4, scause

    STORE s0, 2*REGBYTES(sp)
    STORE s1, 32*REGBYTES(sp)
    STORE s2, 33*REGBYTES(sp)
    STORE s3, 34*REGBYTES(sp)
    STORE s4, 35*REGBYTES(sp)
    .endm

    .macro RESTORE_ALL

    #lab5 function1 2413077 2410824 2413174  从栈中的陷阱帧恢复寄存器
    LOAD t0, 32*REGBYTES(sp)
    LOAD t1, 33*REGBYTES(sp)
    # sret 按保存的 SPP 位决定返回权限。回用户态前，把本进程的内核栈顶写进 sscratch，
    # 供下次陷阱使用。即使中间曾切到别的进程又切回来，也必须用当前这份栈。
    # 若要返回内核态则保持 sscratch 为零。
    andi t2, t0, SSTATUS_SPP
    bnez t2, .Lrestore_csrs
    addi t2, sp, 36 * REGBYTES
    csrw sscratch, t2
.Lrestore_csrs:
    csrw sstatus, t0
    csrw sepc, t1

    LOAD x1, 1*REGBYTES(sp)
    LOAD x3, 3*REGBYTES(sp)
    LOAD x4, 4*REGBYTES(sp)
    LOAD x5, 5*REGBYTES(sp)
    LOAD x6, 6*REGBYTES(sp)
    LOAD x7, 7*REGBYTES(sp)
    LOAD x8, 8*REGBYTES(sp)
    LOAD x9, 9*REGBYTES(sp)
    # 从系统调用返回时，内核已把返回值写入陷阱帧的 a0 槽，恢复 x10 就把它交给了用户程序。
    LOAD x10, 10*REGBYTES(sp)
    LOAD x11, 11*REGBYTES(sp)
    LOAD x12, 12*REGBYTES(sp)
    LOAD x13, 13*REGBYTES(sp)
    LOAD x14, 14*REGBYTES(sp)
    LOAD x15, 15*REGBYTES(sp)
    LOAD x16, 16*REGBYTES(sp)
    LOAD x17, 17*REGBYTES(sp)
    LOAD x18, 18*REGBYTES(sp)
    LOAD x19, 19*REGBYTES(sp)
    LOAD x20, 20*REGBYTES(sp)
    LOAD x21, 21*REGBYTES(sp)
    LOAD x22, 22*REGBYTES(sp)
    LOAD x23, 23*REGBYTES(sp)
    LOAD x24, 24*REGBYTES(sp)
    LOAD x25, 25*REGBYTES(sp)
    LOAD x26, 26*REGBYTES(sp)
    LOAD x27, 27*REGBYTES(sp)
    LOAD x28, 28*REGBYTES(sp)
    LOAD x29, 29*REGBYTES(sp)
    LOAD x30, 30*REGBYTES(sp)
    LOAD x31, 31*REGBYTES(sp)
    # 最后才恢复 x2。若提前换掉 sp，后面就不能再按原偏移读取陷阱帧。
    LOAD x2, 2*REGBYTES(sp)
    .endm

    .globl __alltraps
__alltraps:
    SAVE_ALL

    #lab3 function1 2413077 2410824 2413174  调用 C 语言的陷阱处理函数
    # 按调用约定把陷阱帧地址放入第一个参数寄存器 a0。
    mv a0, sp
    call trap
    # trap 返回时 sp 应与调用前相同，仍指向本进程的陷阱帧。

    .globl __trapret
__trapret:
    RESTORE_ALL
    # 从 sepc 指定的位置继续执行，并恢复相应的权限和中断状态。
    sret
 
    .globl forkrets
forkrets:
    # 新进程第一次运行没有真实的中断现场，改用创建时准备的陷阱帧，复用同一返回路径。
    move sp, a0
    j __trapret
