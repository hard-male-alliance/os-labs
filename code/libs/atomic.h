#ifndef __LIBS_ATOMIC_H__
#define __LIBS_ATOMIC_H__

// 原子操作把读取、修改和写回合成不可分割的一步。普通 C 语句可能在读完还没写回时被打断，
// 两个执行者就可能都以为自己拿到了同一把锁。这里用 RISC-V 的原子内存操作指令（AMO）。

static inline void set_bit(int nr, volatile void *addr)
    __attribute__((always_inline));
static inline void clear_bit(int nr, volatile void *addr)
    __attribute__((always_inline));
static inline void change_bit(int nr, volatile void *addr)
    __attribute__((always_inline));
static inline bool test_bit(int nr, volatile void *addr)
    __attribute__((always_inline));
static inline bool test_and_set_bit(int nr, volatile void *addr)
    __attribute__((always_inline));
static inline bool test_and_clear_bit(int nr, volatile void *addr)
    __attribute__((always_inline));

#define BITS_PER_LONG __riscv_xlen

// 根据寄存器宽度拼出指令名称，.d 处理 64 位，.w 处理 32 位。井号把操作名转成字符串。
#if (BITS_PER_LONG == 64)
#define __AMO(op) "amo" #op ".d"
#elif (BITS_PER_LONG == 32)
#define __AMO(op) "amo" #op ".w"
#else
#error "Unexpected BITS_PER_LONG"
#endif

// 位编号从零开始。以 64 位为例，第 65 位在下标 1 的字里，对应掩码为 1 左移 1 位。
#define BIT_MASK(nr) (1UL << ((nr) % BITS_PER_LONG))
#define BIT_WORD(nr) ((nr) / BITS_PER_LONG)

// 更新目标字的同时取回旧值，再用掩码留下原来的目标位。加号表示这块内存既要读也要写。
#define __test_and_op_bit(op, mod, nr, addr)                         \
    ({                                                               \
        unsigned long __res, __mask;                                 \
        __mask = BIT_MASK(nr);                                       \
        __asm__ __volatile__(__AMO(op) " %0, %2, %1"                 \
                             : "=r"(__res), "+A"(addr[BIT_WORD(nr)]) \
                             : "r"(mod(__mask)));                    \
        ((__res & __mask) != 0);                                     \
    })

// 若调用者不需要旧值，则让处理器把结果写到恒为零的寄存器，直接丢弃。
#define __op_bit(op, mod, nr, addr)                 \
    __asm__ __volatile__(__AMO(op) " zero, %1, %0"  \
                         : "+A"(addr[BIT_WORD(nr)]) \
                         : "r"(mod(BIT_MASK(nr))))

// 选择保留或翻转掩码。按位取反使原来唯一的 1 变成唯一的 0，方便清位。
#define __NOP(x) (x)
#define __NOT(x) (~(x))

// 从 addr 开始数，把第 nr 位原子地置 1。按位或只会改变掩码为 1 的位置。
// 位编号允许跨多个机器字，调用者要确保对应内存有效且对齐。
static inline void set_bit(int nr, volatile void *addr) {
    __op_bit(or, __NOP, nr, ((volatile unsigned long *)addr));
}

// 将第 nr 位原子地清零。和取反后的掩码做按位与，其他位保持原样。
static inline void clear_bit(int nr, volatile void *addr) {
    __op_bit(and, __NOT, nr, ((volatile unsigned long *)addr));
}

// 对目标位做异或，原来为零就变一，原来为一就变零。
static inline void change_bit(int nr, volatile void *addr) {
    __op_bit (xor, __NOP, nr, ((volatile unsigned long *)addr));
}

// 只检查 addr 指向的一个机器字。右移 nr 位后取最低位，nr 应小于该字的位数。
static inline bool test_bit(int nr, volatile void *addr) {
    return (((*(volatile unsigned long *)addr) >> nr) & 1);
}

// 把目标位置 1，并返回修改前的值。比如尝试加锁时，返回零表示原来空闲，本次成功取得锁。
static inline bool test_and_set_bit(int nr, volatile void *addr) {
    return __test_and_op_bit(or, __NOP, nr, ((volatile unsigned long *)addr));
}

// 把目标位清零，并返回原来的值。解锁时可据此发现锁本来就是空闲的。
static inline bool test_and_clear_bit(int nr, volatile void *addr) {
    return __test_and_op_bit(and, __NOT, nr, ((volatile unsigned long *)addr));
}

#endif  /* 头文件保护结束，宏名为 __LIBS_ATOMIC_H__ */
