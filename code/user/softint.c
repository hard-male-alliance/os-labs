#include <stdio.h>
#include <ulib.h>

int
main(void) {
    // 旧版 x86 用例会主动触发编号为 14 的软件中断。该指令在这里没有执行，当前路径只测试正常退出。
    exit(0);
    panic("FAIL: T.T\n");
}

