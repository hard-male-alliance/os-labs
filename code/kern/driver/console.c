#include <sbi.h>
#include <sync.h>
#include <defs.h>
#include <console.h>

// 键盘中断的预留入口。本实验通过固件读字符，不在这里处理键盘。
void kbd_intr(void) {}

// 串口中断的预留入口。串口能逐个字符收发数据。
void serial_intr(void) {}

// 固件已准备好控制台，因此内核无需在这里再次初始化硬件。
void cons_init(void) {}

// 输出一个字符。保存并关闭本地中断，调用固件后恢复原状态，避免操作中途被打断。
void cons_putc(int c) {
    bool intr_flag;
    local_intr_save(intr_flag);
    {
        sbi_console_putchar((unsigned char)c);
    }
    local_intr_restore(intr_flag);
}

// 向固件查询下一个输入字符，直接返回结果。暂时没有输入时可能返回负值，
// 上层的 getchar 只跳过零，负值会传给 readline。
int cons_getc(void) {
    int c = 0;
    bool intr_flag;
    local_intr_save(intr_flag);
    {
        c = sbi_console_getchar();
    }
    local_intr_restore(intr_flag);
    return c;
}
