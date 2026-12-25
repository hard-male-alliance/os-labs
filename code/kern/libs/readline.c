#include <stdio.h>

#define BUFSIZE 1024
static char buf[BUFSIZE];

// 读取一行。prompt 是可选的提示文字，为空指针或空串时没有可见提示。
// 回车或换行结束输入，读到负值则返回 NULL。结果放在共用的静态缓冲区里，
// 若下一次调用后还要用这行文字，需提前复制一份。
char *
readline(const char *prompt) {
    if (prompt != NULL) {
        cprintf("%s", prompt);
    }
    int i = 0, c;
    while (1) {
        c = getchar();
        if (c < 0) {
            return NULL;
        }
        // 只接收能显示的字符，并留一个位置放字符串结束符。缓冲区满后忽略多余字符。
        else if (c >= ' ' && i < BUFSIZE - 1) {
            cputchar(c);
            buf[i ++] = c;
        }
        // 退格时减少已用长度，下一个字符会覆盖刚删除的位置。
        else if (c == '\b' && i > 0) {
            cputchar(c);
            i --;
        }
        else if (c == '\n' || c == '\r') {
            cputchar(c);
            buf[i] = '\0';
            return buf;
        }
    }
}

