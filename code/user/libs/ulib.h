#ifndef __USER_LIBS_ULIB_H__
#define __USER_LIBS_ULIB_H__

#include <defs.h>

void __warn(const char *file, int line, const char *fmt, ...);
void __noreturn __panic(const char *file, int line, const char *fmt, ...);

// 警告和严重错误都带上调用位置。用户程序发生严重错误时会退出，父进程能取得错误码。
#define warn(...)                                       \
    __warn(__FILE__, __LINE__, __VA_ARGS__)

#define panic(...)                                      \
    __panic(__FILE__, __LINE__, __VA_ARGS__)

// 运行时检查条件，失败时 #x 会把条件表达式本身转成字符串，方便定位。
#define assert(x)                                       \
    do {                                                \
        if (!(x)) {                                     \
            panic("assertion failed: %s", #x);          \
        }                                               \
    } while (0)

// 编译期检查常量条件。若 x 为零，两个 case 会有相同编号，编译时就会报错。
#define static_assert(x)                                \
    switch (x) { case 0: case (x): ; }

// exit 交出退出状态且不再返回。fork 创建子进程后，父子从相同位置往下执行。
void __noreturn exit(int error_code);
int fork(void);
// 带调度提示的 fork，从第一次选进程起就生效。预计节拍数为零表示未知，权重为零按 1 处理。
// 与普通 fork 一样，子进程收到零，父进程收到孩子的进程号，失败才返回负数。
int fork_job(uint32_t estimate_ticks, uint32_t weight);
// 等任意孩子用 wait，指定孩子并接收退出状态用 waitpid。
int wait(void);
int waitpid(int pid, int *store);
// exec 更换当前程序，yield 主动让出处理器，kill 按进程号请求终止目标。
int exec(const char *name, const unsigned char *binary, size_t size);
void yield(void);
int kill(int pid);
int getpid(void);
void print_pgdir(void);
// 全局节拍时钟，等待期间也会走。
unsigned int gettime_msec(void);
// 从进程创建以来实际占用处理器的毫秒数，不包含离开处理器的时间。
unsigned int getcpu_msec(void);
void lab6_setpriority(uint32_t priority);

#endif  /* 头文件保护结束，宏名为 __USER_LIBS_ULIB_H__ */

