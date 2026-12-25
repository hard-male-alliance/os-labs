#ifndef __LIBS_STDIO_H__
#define __LIBS_STDIO_H__

#include <defs.h>
#include <stdarg.h>

// 字符与文本输入输出。内核实现见 kern/libs/stdio.c，用户程序使用自己的封装。
int cprintf(const char *fmt, ...);
int vcprintf(const char *fmt, va_list ap);
void cputchar(int c);
int cputs(const char *str);
int getchar(void);

// 在 kern/libs/readline.c 中读取一行，返回共用缓冲区的地址。
char *readline(const char *prompt);

// libs/printfmt.c 负责解析格式串。putch 指定每个字符送到哪里，putdat 保存输出过程需要的状态。
void printfmt(void (*putch)(int, void *), void *putdat, const char *fmt, ...);
void vprintfmt(void (*putch)(int, void *), void *putdat, const char *fmt, va_list ap);
int snprintf(char *str, size_t size, const char *fmt, ...);
int vsnprintf(char *str, size_t size, const char *fmt, va_list ap);

#endif  /* 头文件保护结束，宏名为 __LIBS_STDIO_H__ */

