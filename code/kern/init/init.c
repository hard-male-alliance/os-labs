#include <defs.h>
#include <stdio.h>
#include <string.h>
#include <console.h>
#include <kdebug.h>
#include <picirq.h>
#include <trap.h>
#include <clock.h>
#include <intr.h>
#include <pmm.h>
#include <dtb.h>
#include <vmm.h>
#include <sched.h>
#include <proc.h>
#include <kmonitor.h>

int kern_init(void) __attribute__((noreturn));
void grade_backtrace(void);

// 汇编准备好页表和栈后从这里进入 C 代码。按下面的调用顺序可以跟到第一次进程调度。
int kern_init(void)
{
    // 链接脚本给出未初始化全局数据区（BSS）的边界。清零后，静态变量才有 C 语言约定的初值。
    extern char edata[], end[];
    memset(edata, 0, end - edata);
    cons_init();  // 准备控制台，以便随后打印启动信息

    const char *message = "(THU.CST) os is loading ...";
    cprintf("%s\n\n", message);

    print_kerninfo();

    // 调试调用栈时可在这里调用 grade_backtrace()，正常启动跳过。

    dtb_init();  // 从设备树读取物理内存的起点和大小

    pmm_init();  // 管理实际物理页，后续创建页表和进程栈要用

    pic_init();  // 保留中断控制器初始化入口，当前平台实现为空
    idt_init();  // 设置陷阱入口，统一接收中断和异常

    vmm_init();  // 初始化虚拟内存管理，负责进程地址空间
    // 必须先初始化调度器。proc_init 创建初始进程时就会沿 do_fork 到 wakeup_proc
    // 这条路径首次入队，需要已经选好策略并建好就绪队列。
    sched_init();
    proc_init();

    // 现在 current 已指向空闲进程，可以开始接收时钟节拍了。
    clock_init();
    intr_enable();  // 打开本地中断总开关

    cpu_idle();  // 进入空闲循环，检查调度请求并让出处理器
}
