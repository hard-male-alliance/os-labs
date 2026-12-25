#include <stdlib.h>

// 乘法散列用的固定常数，可写成 2³¹ + 2²⁹ − 2²⁵ + 2²² − 2¹⁹ − 2¹⁶ + 1。
#define GOLDEN_RATIO_PRIME_32       0x9e370001UL

// 哈希函数把整数分散到一组编号有限的桶里。先取乘积的低 32 位，再选其中较分散的高 bits 位。
// 例如 bits 为 3，结果就在 0 到 7 之间。不同输入仍可能落到同一个桶，查找时还要核对原值。
uint32_t
hash32(uint32_t val, unsigned int bits) {
    uint32_t hash = val * GOLDEN_RATIO_PRIME_32;
    return (hash >> (32 - bits));
}

