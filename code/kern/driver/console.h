#ifndef __KERN_DRIVER_CONSOLE_H__
#define __KERN_DRIVER_CONSOLE_H__

// 控制台是内核收发文本的通道。这里只读写单个字符，整行读取和格式化输出在 kern/libs 中。
void cons_init(void);
void cons_putc(int c);
int cons_getc(void);
void serial_intr(void);
void kbd_intr(void);

#endif  /* 头文件保护结束，宏名为 __KERN_DRIVER_CONSOLE_H__ */

