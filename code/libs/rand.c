#include <riscv.h>
#include <stdlib.h>

static unsigned long long next = 1;

// 生成 0 到 RAND_MAX 之间的伪随机数。每次乘上常数再加一个常数，用掩码保留低 48 位作为新状态。
// 右移去掉低位后，do_div 返回除法余数，把结果限制在指定区间。
int
rand(void) {
    next = (next * 0x5DEECE66DLL + 0xBLL) & ((1LL << 48) - 1);
    unsigned long long result = (next >> 12);
    return (int)do_div(result, RAND_MAX + 1);
}

// 用 seed 设置起始状态，称为播种。相同的种子会产生相同的序列，方便重复测试。
void
srand(unsigned int seed) {
    next = seed;
}

