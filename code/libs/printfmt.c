#include <defs.h>
#include <riscv.h>
#include <error.h>
#include <stdio.h>
#include <string.h>

// 这里把格式串和参数转换成一串字符。例如 %04d 把 7 输出为 0007。
// 本实验的 %e 用来解释错误编号，E_NO_MEM 和 -E_NO_MEM 对应同一条错误消息。
// 下表用编号作下标，没有登记文字的错误会直接显示编号。

static const char * const error_string[MAXERROR + 1] = {
    [0]                     NULL,
    [E_UNSPECIFIED]         "unspecified error",
    [E_BAD_PROC]            "bad process",
    [E_INVAL]               "invalid parameter",
    [E_NO_MEM]              "out of memory",
    [E_NO_FREE_PROC]        "out of processes",
    [E_FAULT]               "segmentation fault",
    [E_INVAL_ELF]           "invalid elf file",
    [E_KILLED]              "process is killed",
    [E_PANIC]               "panic failure",
};

// 按指定进制输出整数。putch 负责输出一个字符，putdat 由它使用，例如保存计数器。
// base 在这里取 8、10 或 16。width 是最小宽度，不够就用 padc 在左边补齐。
// do_div 把商写回 result 并返回余数。例如 123 除以 10 后，商 12 还要继续处理，余数 3 留到最后。
static void
printnum(void (*putch)(int, void*), void *putdat,
        unsigned long long num, unsigned base, int width, int padc) {
    unsigned long long result = num;
    unsigned mod = do_div(result, base);

    // 递归处理商，先输出高位。每深入一层，就给当前保留的低位留出一个字符的位置。
    if (num >= base) {
        printnum(putch, putdat, result, base, width - 1, padc);
    } else {
        // 到达最高位时先输出需要的填充字符。
        while (-- width > 0)
            putch(padc, putdat);
    }
    // 递归返回后逐层输出余数，十六进制的 10 到 15 分别写成 a 到 f。
    putch("0123456789abcdef"[mod], putdat);

    // 旧版调试记录曾提到递归时栈向低地址增长引起的问题。这里始终调用传入的 putch，
    // 这样同一套格式化逻辑既能输出到控制台，也能写入字符串缓冲区。
}

// 从可变参数列表中取下一个无符号整数。lflag 记录格式串里有几个小写字母 l，
// 分别对应 unsigned int、unsigned long 和 unsigned long long。
static unsigned long long
getuint(va_list *ap, int lflag) {
    if (lflag >= 2) {
        return va_arg(*ap, unsigned long long);
    }
    else if (lflag) {
        return va_arg(*ap, unsigned long);
    }
    else {
        return va_arg(*ap, unsigned int);
    }
}

// 有符号整数要按自己的类型取出。较短的负数转成较长类型时应扩展符号位，不能直接使用上面的无符号版本。
static long long
getint(va_list *ap, int lflag) {
    if (lflag >= 2) {
        return va_arg(*ap, long long);
    }
    else if (lflag) {
        return va_arg(*ap, long);
    }
    else {
        return va_arg(*ap, int);
    }
}

// 常用入口。把省略号所代表的参数整理成 va_list，再交给统一的格式解析函数。
void
printfmt(void (*putch)(int, void*), void *putdat, const char *fmt, ...) {
    va_list ap;

    va_start(ap, fmt);
    vprintfmt(putch, putdat, fmt, ap);
    va_end(ap);
}

// 已经有参数列表时直接调用这里。普通字符逐个交给 putch，读到百分号才开始解释格式。
// 例如 %08x 中，0 指定填充字符，8 是最小宽度，x 表示把参数按十六进制输出。
void
vprintfmt(void (*putch)(int, void*), void *putdat, const char *fmt, va_list ap) {
    register const char *p;
    register int ch, err;
    unsigned long long num;
    int base, width, precision, lflag, altflag;

    while (1) {
        while ((ch = *(unsigned char *)fmt ++) != '%') {
            if (ch == '\0') {
                return;
            }
            putch(ch, putdat);
        }

        // 每读到一个新的百分号都重置格式选项，避免前一个占位符影响后一个。
        char padc = ' ';
        width = precision = -1;
        lflag = altflag = 0;

    reswitch:
        switch (ch = *(unsigned char *)fmt ++) {

        // 字符串左对齐，剩余宽度在右边补空格。
        case '-':
            padc = '-';
            goto reswitch;

        // 指定用零填充空位。
        case '0':
            padc = '0';
            goto reswitch;

        // 连续的数字组成宽度或精度。每次把已有值乘 10，再加当前数字。
        case '1' ... '9':
            for (precision = 0; ; ++ fmt) {
                precision = precision * 10 + ch - '0';
                ch = *fmt;
                if (ch < '0' || ch > '9') {
                    break;
                }
            }
            goto process_precision;

        // 星号表示从参数列表取一个整数，例如 %*d 可以在调用时指定宽度。
        case '*':
            precision = va_arg(ap, int);
            goto process_precision;

        // 小数点把宽度和精度分开。例如 %.3s 最多输出字符串的前三个字节。
        case '.':
            if (width < 0)
                width = 0;
            goto reswitch;

        // 本实现的井号标志让字符串中的不可打印字节显示为问号。
        case '#':
            altflag = 1;
            goto reswitch;

        // 第一组数字先用作宽度，有了宽度后再读到的数字留作精度。
        process_precision:
            if (width < 0)
                width = precision, precision = -1;
            goto reswitch;

        // 一个 l 表示 long，两个 l 表示 long long。
        case 'l':
            lflag ++;
            goto reswitch;

        // 输出单个字符。可变参数中的小整数按 int 读取。
        case 'c':
            putch(va_arg(ap, int), putdat);
            break;

        // 把正负错误编号统一为非负下标，再检查是否有对应的错误文字。
        case 'e':
            err = va_arg(ap, int);
            if (err < 0) {
                err = -err;
            }
            if (err > MAXERROR || (p = error_string[err]) == NULL) {
                printfmt(putch, putdat, "error %d", err);
            }
            else {
                printfmt(putch, putdat, "%s", p);
            }
            break;

        // 输出字符串。空指针用提示文字替代，先处理左侧填充，再按精度输出，最后补足右侧空格。
        case 's':
            if ((p = va_arg(ap, char *)) == NULL) {
                p = "(null)";
            }
            if (width > 0 && padc != '-') {
                for (width -= strnlen(p, precision); width > 0; width --) {
                    putch(padc, putdat);
                }
            }
            for (; (ch = *p ++) != '\0' && (precision < 0 || -- precision >= 0); width --) {
                if (altflag && (ch < ' ' || ch > '~')) {
                    putch('?', putdat);
                }
                else {
                    putch(ch, putdat);
                }
            }
            for (; width > 0; width --) {
                putch(' ', putdat);
            }
            break;

        // 有符号十进制。负数先输出负号，再走公共的数字输出路径。
        case 'd':
            num = getint(&ap, lflag);
            if ((long long)num < 0) {
                putch('-', putdat);
                num = -(long long)num;
            }
            base = 10;
            goto number;

        // 无符号十进制。
        case 'u':
            num = getuint(&ap, lflag);
            base = 10;
            goto number;

        // 无符号八进制。
        case 'o':
            num = getuint(&ap, lflag);
            base = 8;
            goto number;

        // 指针先输出 0x，再用能容纳完整地址的整数按十六进制打印。
        case 'p':
            putch('0', putdat);
            putch('x', putdat);
            num = (unsigned long long)(uintptr_t)va_arg(ap, void *);
            base = 16;
            goto number;

        // 无符号十六进制。各进制共用下面的 number 分支。
        case 'x':
            num = getuint(&ap, lflag);
            base = 16;
        number:
            printnum(putch, putdat, num, base, width, padc);
            break;

        // 两个连续的百分号表示输出一个百分号本身。
        case '%':
            putch(ch, putdat);
            break;

        // 无法识别时先输出百分号，再回退指针，让其余内容作为普通文字输出。
        default:
            putch('%', putdat);
            for (fmt --; fmt[-1] != '%'; fmt --)
                /* 回退动作已写在循环头中。 */;
            break;
        }
    }
}

// 向固定大小的缓冲区输出时，把当前位置、写入边界和计数一起传给回调。
struct sprintbuf {
    char *buf;   // 下一个可写位置
    char *ebuf;  // 留给字符串结束符的位置
    int cnt;     // 假设空间充足，本应生成的字符总数
};

// 每生成一个字符都增加计数。只有缓冲区还有空间时才真正写入，避免越界。
static void
sprintputch(int ch, struct sprintbuf *b) {
    b->cnt ++;
    if (b->buf < b->ebuf) {
        *b->buf ++ = ch;
    }
}

// 把格式化结果写入 str。size 是缓冲区总字节数，需要给最后的零字节留一个位置。
int
snprintf(char *str, size_t size, const char *fmt, ...) {
    va_list ap;
    int cnt;
    va_start(ap, fmt);
    cnt = vsnprintf(str, size, fmt, ap);
    va_end(ap);
    return cnt;
}

// 已有 va_list 时用此入口。返回本应生成的字符数，不含结束符。
// 例如大小为 4 的缓冲区输出 hello，只能存下 hel 和结束符，返回值仍然是 5。
// 因此非负返回值大于等于缓冲区大小时，就知道内容被截断了。
int
vsnprintf(char *str, size_t size, const char *fmt, va_list ap) {
    struct sprintbuf b = {str, str + size - 1, 0};
    if (str == NULL || b.buf > b.ebuf) {
        return -E_INVAL;
    }
    // 把写入缓冲区的函数当作字符输出回调，复用同一套格式解析逻辑。
    vprintfmt((void*)sprintputch, &b, fmt, ap);
    // 即使输出被截断，也在最后一个实际写入的字符后补上结束符。
    *b.buf = '\0';
    return b.cnt;
}

