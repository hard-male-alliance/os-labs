#include <intr.h>
#include <riscv.h>

// 把 sstatus 中的 SIE 位置 1，允许处理已单独开启的内核态中断。
void intr_enable(void) { set_csr(sstatus, SSTATUS_SIE); }

// 只清除 SIE 位，暂时屏蔽本地中断，其余状态位不变。
void intr_disable(void) { clear_csr(sstatus, SSTATUS_SIE); }
