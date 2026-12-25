#include <defs.h>
#include <stdio.h>
#include <intr.h>
#include <kmonitor.h>
#include <sbi.h>

static bool is_panic = 0;

// 遇到无法继续运行的错误就调用此函数。若打印错误时再次出错，
// 直接跳到停机路径，避免反复调用自己耗尽栈。
void
__panic(const char *file, int line, const char *fmt, ...) {
    if (is_panic) {
        goto panic_dead;
    }
    is_panic = 1;

    // 先显示出错文件与行号，再用可变参数列表把具体错误填入格式字符串。
    va_list ap;
    va_start(ap, fmt);
    cprintf("kernel panic at %s:%d:\n    ", file, line);
    vcprintf(fmt, ap);
    cprintf("\n");
    va_end(ap);

panic_dead:
    // 先通过固件请求关机。如果固件仍返回，就关中断并反复进入监视器，避免继续执行出错的代码。
    sbi_shutdown();
    intr_disable();
    while (1) {
        kmonitor(NULL);
    }
}

// 警告和严重错误都打印位置与原因，但警告处理完会返回调用者。
void
__warn(const char *file, int line, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    cprintf("kernel warning at %s:%d:\n    ", file, line);
    vcprintf(fmt, ap);
    cprintf("\n");
    va_end(ap);
}

// 查询是否已进入严重错误处理流程。
bool
is_kernel_panic(void) {
    return is_panic;
}

