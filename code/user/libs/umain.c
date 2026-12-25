#include <ulib.h>

int main(void);

// 汇编入口调用这个包装函数。这样用户只要从 main 返回一个整数，父进程就能通过等待接口读到它。
void
umain(void) {
    int ret = main();
    exit(ret);
}

