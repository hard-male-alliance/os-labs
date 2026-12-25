#include <stdio.h>
#include <string.h>
#include <mmu.h>
#include <trap.h>
#include <kmonitor.h>
#include <kdebug.h>

// 内核监视器提供一个简单的命令行，便于在内核中查看信息。
// 每条命令都登记名字、帮助文字和处理函数，运行时查表调用。

struct command {
    const char *name;
    const char *desc;
    // 处理函数返回负数时退出命令循环。
    int(*func)(int argc, char **argv, struct trapframe *tf);
};

static struct command commands[] = {
    {"help", "Display this list of commands.", mon_help},
    {"kerninfo", "Display information about the kernel.", mon_kerninfo},
    {"backtrace", "Print backtrace of stack frame.", mon_backtrace},
};

// 查询内核是否已发生严重错误，实现见同目录的 panic.c。
bool is_kernel_panic(void);

#define NCOMMANDS (sizeof(commands)/sizeof(struct command))

// 命令解析与执行。先定义哪些字符算作分隔符，以及参数数组能装多少项。

#define MAXARGS         16
#define WHITESPACE      " \t\n\r"

// 直接在输入缓冲区中按空白字符切分，argv 中的每个指针都指向原缓冲区里的一个单词。
static int
parse(char *buf, char **argv) {
    int argc = 0;
    while (1) {
        // 跳过连续的空格、制表符等，并写入字符串结束符，隔开相邻参数。
        while (*buf != '\0' && strchr(WHITESPACE, *buf) != NULL) {
            *buf ++ = '\0';
        }
        if (*buf == '\0') {
            break;
        }

        // 记录参数起点后向前扫描到下一个分隔符。达到上限时打印提示。
        if (argc == MAXARGS - 1) {
            cprintf("Too many arguments (max %d).\n", MAXARGS);
        }
        argv[argc ++] = buf;
        while (*buf != '\0' && strchr(WHITESPACE, *buf) == NULL) {
            buf ++;
        }
    }
    return argc;
}

// 把第一个单词当作命令名，在命令表中寻找对应函数。
// 调用时跳过命令名，只把后面的参数和当前陷阱帧传给它。
static int
runcmd(char *buf, struct trapframe *tf) {
    char *argv[MAXARGS];
    int argc = parse(buf, argv);
    if (argc == 0) {
        return 0;
    }
    int i;
    for (i = 0; i < NCOMMANDS; i ++) {
        if (strcmp(commands[i].name, argv[0]) == 0) {
            return commands[i].func(argc - 1, argv + 1, tf);
        }
    }
    cprintf("Unknown command '%s'\n", argv[0]);
    return 0;
}

// 监视器主循环和内置命令的实现。

void
kmonitor(struct trapframe *tf) {
    cprintf("Welcome to the kernel debug monitor!!\n");
    cprintf("Type 'help' for a list of commands.\n");

    // 如果从陷阱进入监视器，就先打印当时保存的寄存器。
    if (tf != NULL) {
        print_trapframe(tf);
    }

    char *buf;
    while (1) {
        if ((buf = readline("K> ")) != NULL) {
            if (runcmd(buf, tf) < 0) {
                break;
            }
        }
    }
}

// 遍历命令表，显示每个命令的名称和用途。
int
mon_help(int argc, char **argv, struct trapframe *tf) {
    int i;
    for (i = 0; i < NCOMMANDS; i ++) {
        cprintf("%s - %s\n", commands[i].name, commands[i].desc);
    }
    return 0;
}

// 调用 kdebug.c 中的函数，显示内核各段的地址和占用空间。
int
mon_kerninfo(int argc, char **argv, struct trapframe *tf) {
    print_kerninfo();
    return 0;
}

// 请求打印调用栈。当前版本的 print_stackframe 尚未实现，会触发 panic。
int
mon_backtrace(int argc, char **argv, struct trapframe *tf) {
    print_stackframe();
    return 0;
}

