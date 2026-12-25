#ifndef __KERN_DEBUG_ASSERT_H__
#define __KERN_DEBUG_ASSERT_H__

#include <defs.h>

void __warn(const char *file, int line, const char *fmt, ...);
void __noreturn __panic(const char *file, int line, const char *fmt, ...);

// 宏在调用处展开，__FILE__ 和 __LINE__ 自动带上出错的文件名与行号。警告后可以继续，严重错误会停机。
#define warn(...)                                       \
    __warn(__FILE__, __LINE__, __VA_ARGS__)

#define panic(...)                                      \
    __panic(__FILE__, __LINE__, __VA_ARGS__)

// 断言用来检查程序员认为一定成立的条件。若条件为假，#x 把原表达式转为字符串，便于定位。
#define assert(x)                                       \
    do {                                                \
        if (!(x)) {                                     \
            panic("assertion failed: %s", #x);          \
        }                                               \
    } while (0)

// 编译期断言要求 x 是常量表达式。若值为零，两个 case 的编号重复，编译器就会报错。
#define static_assert(x)                                \
    switch (x) { case 0: case (x): ; }

#endif  /* 头文件保护结束，宏名为 __KERN_DEBUG_ASSERT_H__ */

