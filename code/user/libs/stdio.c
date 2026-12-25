#include <defs.h>
#include <stdio.h>
#include <syscall.h>

// 每输出一个字符就调用一次内核并增加计数。测量调度性能时应避免在计时区间内频繁打印。
static void
cputch(int c, int *cnt) {
    sys_putc(c);
    (*cnt) ++;
}

// 已有可变参数列表时，从这里调用公共格式化器。它每生成一个字符就调用 cputch，
// 把计数器地址一同传给它，最终返回输出的字符数。
int
vcprintf(const char *fmt, va_list ap) {
    int cnt = 0;
    vprintfmt((void*)cputch, &cnt, fmt, ap);
    return cnt;
}

// 省略号允许调用者在格式串后传任意多个参数。先准备参数列表，交给 vcprintf 处理，最后结束读取。
int
cprintf(const char *fmt, ...) {
    va_list ap;

    va_start(ap, fmt);
    int cnt = vcprintf(fmt, ap);
    va_end(ap);

    return cnt;
}

// 直接输出整个字符串，不解释百分号，末尾自动再输出一个换行。返回值包含这个换行。
int
cputs(const char *str) {
    int cnt = 0;
    char c;
    while ((c = *str ++) != '\0') {
        cputch(c, &cnt);
    }
    cputch('\n', &cnt);
    return cnt;
}

