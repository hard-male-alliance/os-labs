#include <assert.h>
#include <defs.h>
#include <stdio.h>

// 打印内核入口和各段的结束位置。从 kern_init 到 end 的字节数加 1023 再除以 1024，
// 相当于向上取整到整 KiB，即使最后一块没用满也计入。
void print_kerninfo(void) {
    extern char etext[], edata[], end[], kern_init[];
    cprintf("Special kernel symbols:\n");
    // 开启 Sv39 分页后，同一份代码可以通过高位虚拟地址访问。
    // 这里输出虚拟地址，便于和链接符号对照或给分页后的代码设置断点。
    cprintf("  entry  %p (virtual)\n", (void *)kern_init);
    cprintf("  etext  %p (virtual)\n", (void *)etext);
    cprintf("  edata  %p (virtual)\n", (void *)edata);
    cprintf("  end    %p (virtual)\n", (void *)end);
    cprintf("Kernel executable memory footprint: %lluKB\n",
            ((uintptr_t)end - (uintptr_t)kern_init + 1023) / 1024);
}

// 预留的地址查询接口。设想是从一条指令的地址找到所在函数及其起始地址。
// 本实验未实现，调用会触发内核严重错误。
void print_debuginfo(uintptr_t eip) { panic("Not Implemented!"); }

/*
 * 栈回溯用来回答“哪个函数调用了我”。例如 A 调用 B，B 调用 C，C 中断言失败，
 * 沿着保存的返回地址向上查，就有机会找到最初传入错误参数的 A。
 * 函数调用时存放返回地址和局部变量的一段栈空间叫栈帧。栈向低地址增长，
 * 分配空间要减小栈指针，释放时再加回来。若编译器保留了帧指针，各层还可记录
 * 上一帧的位置，沿这条链逐层查找，遇到栈边界就要停止。
 * 旧版 x86 讲义中的 esp、ebp、eip 分别涉及栈指针、帧指针和指令地址。
 * 本实验采用 RISC-V，栈指针是 sp，可用 s0 作帧指针，调用返回地址放在 ra。
 * 优化时可能省略帧指针，不能假定链总是存在。这里仅保留接口，调用会触发 panic。
 */
void print_stackframe(void) {
    panic("Not Implemented!");
}
