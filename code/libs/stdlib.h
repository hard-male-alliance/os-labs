#ifndef __LIBS_STDLIB_H__
#define __LIBS_STDLIB_H__

#include <defs.h>

// rand 可能返回的最大值，包括这个值本身。
#define RAND_MAX    2147483647UL

// 伪随机数和设置种子的实现见 libs/rand.c。
int rand(void);
void srand(unsigned int seed);

// 把一个整数分配到有限个桶之一，见 libs/hash.c。
uint32_t hash32(uint32_t val, unsigned int bits);

#endif  /* 通用工具头文件保护结束 */

