#include <stdio.h>
#include <ulib.h>

// 未显式赋值的全局变量初始为零。这个旧用例尝试观察除零后能否继续执行。
int zero;

int
main(void) {
    // C 语言没有规定整数除零的结果，编译器可以改写这段运算。即使执行了 RISC-V 的 div 指令，
    // 除数为零时它也会把商的每一位都设成 1，不会引发除零异常。
    cprintf("value is %d.\n", 1 / zero);
    panic("FAIL: T.T\n");
}

