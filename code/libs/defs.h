#ifndef __LIBS_DEFS_H__
#define __LIBS_DEFS_H__

// 空指针表示没有指向有效对象。例如分配内存失败就可返回 NULL。
#ifndef NULL
#define NULL ((void *)0)
#endif

// 给编译器的提示依次表示强制内联、禁止内联和函数不会返回。内联就是把函数体展开到调用处。
#define __always_inline inline __attribute__((always_inline))
#define __noinline __attribute__((noinline))
#define __noreturn __attribute__((noreturn))

// 本实验用整数表示真假。比较表达式成立时为 1，不成立时为 0。
typedef long long bool;
enum { false = 0, true = 1 };

// 名称中的数字表示位数，前缀 u 表示无符号。固定宽度便于对应硬件字段和可执行文件格式。
typedef char int8_t;
typedef unsigned char uint8_t;
typedef short int16_t;
typedef unsigned short uint16_t;
typedef int int32_t;
typedef unsigned int uint32_t;
typedef long long int64_t;
typedef unsigned long long uint64_t;
// XLEN 是通用寄存器的位数。本实验采用 RV64，因此选 64 位的整数类型。
#if __riscv_xlen == 64
  typedef uint64_t uint_t;
  typedef int64_t sint_t;
#elif __riscv_xlen == 32
  typedef uint32_t uint_t;
  typedef int32_t sint_t;
#endif

// 用与寄存器同宽的整数保存指针，避免把 64 位内核地址的高半部分截掉。
typedef sint_t intptr_t;
typedef uint_t uintptr_t;

// 用来表示对象大小或字节数的无符号类型。
typedef uintptr_t size_t;

// 物理页号，即物理地址除以一页的字节数。
typedef size_t ppn_t;

// 向下取到 n 的整数倍。例如 n 为 4096 时，地址 4099 减去余数 3 得到页首 4096。
// 括号里的花括号是 GCC 扩展写法，最后一个表达式给出整个宏的结果，typeof 保留原类型。
#define ROUNDDOWN(a, n) ({                                          \
            size_t __a = (size_t)(a);                               \
            (typeof(a))(__a - __a % (n));                           \
        })

// 先加 n 减一再向下取整，就得到不小于 a 的最小倍数。已经对齐的值保持不变。
#define ROUNDUP(a, n) ({                                            \
            size_t __n = (size_t)(n);                               \
            (typeof(a))(ROUNDDOWN((size_t)(a) + __n - 1, __n));     \
        })

// 求成员相对于结构体起点的字节偏移。这里取成员地址来算偏移，不读取零地址的内容。
#define offsetof(type, member)                                      \
    ((size_t)(&((type *)0)->member))

// 从成员指针找回整个结构体。先转成 char 指针，保证每退一步恰好退一个字节。
// 例如 run_link 在进程控制块内偏移 80 字节，已知它的地址就往前退 80 字节。
// 这里的数字仅作示例，实际偏移由 offsetof 按结构体布局算出。
#define to_struct(ptr, type, member)                               \
    ((type *)((char *)(ptr) - offsetof(type, member)))

#endif  /* 头文件保护结束，宏名为 __LIBS_DEFS_H__ */

