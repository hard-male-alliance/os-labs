#ifndef __LIBS_STDARG_H__
#define __LIBS_STDARG_H__

// 可变参数的保存位置与平台调用约定有关，由编译器提供遍历它们所需的类型。
typedef __builtin_va_list va_list;

// 从最后一个固定参数之后开始，按给定类型逐个读取参数。读取类型必须与调用方传来的类型匹配。
#define va_start(ap, last)              (__builtin_va_start(ap, last))
#define va_arg(ap, type)                (__builtin_va_arg(ap, type))
#define va_end(ap)  /* 结束遍历，本实验的宏无需额外清理 */

#endif  /* 头文件保护结束，宏名为 __LIBS_STDARG_H__ */

