#include <string.h>
#include <riscv.h>

// 从 s 开始数到第一个零字节，不把结束符计入长度。*s++ 先读取当前位置，再让指针向后走一步。
size_t
strlen(const char *s) {
    size_t cnt = 0;
    while (*s ++ != '\0') {
        cnt ++;
    }
    return cnt;
}

// 最多检查 len 个字节。如果提前遇到字符串结束符，返回它前面的字节数。
// 如果前 len 个字节都不是零，就返回 len。先判断计数，再读取字符，避免越过上限。
size_t
strnlen(const char *s, size_t len) {
    size_t cnt = 0;
    while (cnt < len && *s ++ != '\0') {
        cnt ++;
    }
    return cnt;
}

// 把 src 连同结尾的零字节一起复制到 dst，并返回原来的目标地址。
// 两块内存不能重叠，目标至少要能装下 strlen(src) + 1 个字节。
// 若平台提供了专用版本就直接调用，否则使用下面的逐字节循环。
char *
strcpy(char *dst, const char *src) {
#ifdef __HAVE_ARCH_STRCPY
    return __strcpy(dst, src);
#else
    char *p = dst;
    while ((*p ++ = *src ++) != '\0')
        /* 赋值和指针前移已经在循环条件里完成。 */;
    return dst;
#endif  /* 专用实现选择结束，条件宏为 __HAVE_ARCH_STRCPY */
}

// 总共向 dst 写入 len 个字节，返回 dst。遇到源串末尾的零后，src 停在原处，后面就都填零。
// 若源串长度达到或超过 len，目标不会自动多出结束符，使用时要特别留意。
char *
strncpy(char *dst, const char *src, size_t len) {
    char *p = dst;
    while (len > 0) {
        if ((*p = *src) != '\0') {
            src ++;
        }
        p ++, len --;
    }
    return dst;
}

// 依次比较两个字符串，相同就继续，遇到结束符或不同字节就停。
// 返回零表示相同，正数表示 s1 第一个不同的字节较大，负数表示较小。
// 按无符号字节做差，避免高位为 1 的字节被当作负数。
int
strcmp(const char *s1, const char *s2) {
#ifdef __HAVE_ARCH_STRCMP
    return __strcmp(s1, s2);
#else
    while (*s1 != '\0' && *s1 == *s2) {
        s1 ++, s2 ++;
    }
    return (int)((unsigned char)*s1 - (unsigned char)*s2);
#endif  /* 专用实现选择结束，条件宏为 __HAVE_ARCH_STRCMP */
}

// 最多比较 n 个字节。遇到不同字节或结束符就提前停止，前 n 个字节都相同时返回零。
// 例如只比较前三个字节时，scheduler 和 school 的结果相同。
int
strncmp(const char *s1, const char *s2, size_t n) {
    while (n > 0 && *s1 != '\0' && *s1 == *s2) {
        n --, s1 ++, s2 ++;
    }
    return (n == 0) ? 0 : (int)((unsigned char)*s1 - (unsigned char)*s2);
}

// 在字符串结束符之前找第一个等于 c 的字节。找到就返回它的地址，否则返回 NULL。
// 这个简化版本不会把结束符本身作为候选。
char *
strchr(const char *s, char c) {
    while (*s != '\0') {
        if (*s == c) {
            return (char *)s;
        }
        s ++;
    }
    return NULL;
}

// 查找第一个等于 c 的字节。如果没找到，返回末尾零字节的地址，调用者仍可计算走过的长度。
char *
strfind(const char *s, char c) {
    while (*s != '\0') {
        if (*s == c) {
            break;
        }
        s ++;
    }
    return (char *)s;
}

// 从字符串开头解析一个 long 整数。base 指定进制，通常取 2 到 36，传零则按前缀判断。
// 例如输入“ -0x1f!”并让函数自动判断，结果为 -31。若 endptr 非空，函数还会通过它
// 写回停下来的位置，这个例子中就是感叹号的地址。若无需继续解析，可以传 NULL。
long
strtol(const char *s, char **endptr, int base) {
    int neg = 0;
    long val = 0;

    // 只跳过开头的空格和水平制表符。
    while (*s == ' ' || *s == '\t') {
        s ++;
    }

    // 记录正负号，先累计数值，返回时再决定是否取负。
    if (*s == '+') {
        s ++;
    }
    else if (*s == '-') {
        s ++, neg = 1;
    }

    // 本实现识别小写前缀 0x。自动判断时，前导零表示八进制，无前缀则按十进制读。
    if ((base == 0 || base == 16) && (s[0] == '0' && s[1] == 'x')) {
        s += 2, base = 16;
    }
    else if (base == 0 && s[0] == '0') {
        s ++, base = 8;
    }
    else if (base == 0) {
        base = 10;
    }

    // 字母 a 到 z 和 A 到 Z 对应 10 到 35。遇到不合法的字符或数字超过进制允许的范围就停止。
    while (1) {
        int dig;

        if (*s >= '0' && *s <= '9') {
            dig = *s - '0';
        }
        else if (*s >= 'a' && *s <= 'z') {
            dig = *s - 'a' + 10;
        }
        else if (*s >= 'A' && *s <= 'Z') {
            dig = *s - 'A' + 10;
        }
        else {
            break;
        }
        if (dig >= base) {
            break;
        }
        s ++, val = (val * base) + dig;
        // 例如十进制读到 12 再读入 3，就算 12 乘 10 加 3。此实现不检测整数溢出。
    }

    if (endptr) {
        *endptr = (char *) s;
    }
    return (neg ? -val : val);
}

// 将从 s 开始的 n 个字节都填成 c，返回起始地址。常用 memset 把整个结构体清零。
void *
memset(void *s, char c, size_t n) {
#ifdef __HAVE_ARCH_MEMSET
    return __memset(s, c, n);
#else
    char *p = s;
    while (n -- > 0) {
        *p ++ = c;
    }
    return s;
#endif  /* 专用实现选择结束，条件宏为 __HAVE_ARCH_MEMSET */
}

// 把 src 开始的 n 个字节搬到 dst，允许两段内存重叠，返回 dst。
// 例如将数组的前四个字节向右挪一位，从前往后写会覆盖还没读出的第二个字节。
void *
memmove(void *dst, const void *src, size_t n) {
#ifdef __HAVE_ARCH_MEMMOVE
    return __memmove(dst, src, n);
#else
    const char *s = src;
    char *d = dst;
    // 目标起点落在源区间内部且更靠后，就从末尾倒着复制。其他情况可以从开头顺序复制。
    if (s < d && s + n > d) {
        s += n, d += n;
        while (n -- > 0) {
            *-- d = *-- s;
        }
    } else {
        while (n -- > 0) {
            *d ++ = *s ++;
        }
    }
    return dst;
#endif  /* 专用实现选择结束，条件宏为 __HAVE_ARCH_MEMMOVE */
}

// 把 src 开始的 n 个字节顺序复制到 dst，返回 dst。中间遇到零也不会停。
// 调用者应保证源和目标都至少有 n 个可用字节且互不重叠。可能重叠时使用 memmove。
void *
memcpy(void *dst, const void *src, size_t n) {
#ifdef __HAVE_ARCH_MEMCPY
    return __memcpy(dst, src, n);
#else
    const char *s = src;
    char *d = dst;
    while (n -- > 0) {
        *d ++ = *s ++;
    }
    return dst;
#endif  /* 专用实现选择结束，条件宏为 __HAVE_ARCH_MEMCPY */
}

// 比较两块内存的前 n 个字节，遇到第一对不相同的字节就按无符号值相减。
// 若 v1 的字节更大就返回正数，更小就返回负数，全部相同则返回零。
int
memcmp(const void *v1, const void *v2, size_t n) {
    const char *s1 = (const char *)v1;
    const char *s2 = (const char *)v2;
    while (n -- > 0) {
        if (*s1 != *s2) {
            return (int)((unsigned char)*s1 - (unsigned char)*s2);
        }
        s1 ++, s2 ++;
    }
    return 0;
}

