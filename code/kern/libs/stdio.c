#include <defs.h>
#include <stdio.h>
#include <console.h>

// 内核的控制台输入输出。下层驱动收发一个字符，这一层负责字符串和格式化。

// 输出一个字符，并通过指针增加调用者的计数。格式化器每生成一个字符就调用一次。
static void
cputch(int c, int *cnt)
{
    cons_putc(c);
    (*cnt)++;
}

// 已经持有可变参数列表 va_list 时，从这里格式化输出。
// 把字符输出函数和计数器地址一起交给 vprintfmt，结束时返回实际输出字符数。
int vcprintf(const char *fmt, va_list ap)
{
    int cnt = 0;
    vprintfmt((void *)cputch, &cnt, fmt, ap);
    return cnt;
}

// 平时直接调用 cprintf。省略号代表数量和类型由格式串决定的参数。
// va_start 准备读取这些参数，vcprintf 负责输出，va_end 结束读取。
int cprintf(const char *fmt, ...)
{
    va_list ap;
    int cnt;
    va_start(ap, fmt);
    cnt = vcprintf(fmt, ap);
    va_end(ap);
    return cnt;
}

// 直接输出一个字符，不解析格式符。
void cputchar(int c)
{
    cons_putc(c);
}

// 逐个输出字符串中的字符，最后补一个换行。返回的字符数包含换行，不含字符串结束符。
int cputs(const char *str)
{
    int cnt = 0;
    char c;
    while ((c = *str++) != '\0')
    {
        cputch(c, &cnt);
    }
    cputch('\n', &cnt);
    return cnt;
}

// 读到零就继续查询，其他值直接返回，包括供 readline 判断的负值。
int getchar(void)
{
    int c;
    while ((c = cons_getc()) == 0)
        /* 暂时没有非零值，继续轮询。 */;
    return c;
}
