#include <ulib.h>
#include <stdio.h>
#include <string.h>

#define DEPTH 4

void forktree(const char *cur);

// 用字符串记录从根走到当前节点的路径，末尾多留一字节给结束符。达到深度上限就不再创建孩子。
void
forkchild(const char *cur, char branch) {
    char nxt[DEPTH + 1];

    if (strlen(cur) >= DEPTH)
        return;

    // 给路径追加一个分支字符，例如从 01 走右边得到 011。只有孩子递归创建下一层。
    snprintf(nxt, DEPTH + 1, "%s%c", cur, branch);
    if (fork() == 0) {
        forktree(nxt);
        yield();
        exit(0);
    }
}

// 每个节点尝试创建左右两个孩子。输出先后由调度决定，亲属关系应看路径，不能只看打印顺序。
void
forktree(const char *cur) {
    cprintf("%04x: I am '%s'\n", getpid(), cur);

    forkchild(cur, '0');
    forkchild(cur, '1');
}

int
main(void) {
    // 空串代表树根。这里不逐个等待，父进程先退出时还活着的孩子由初始进程接管。
    forktree("");
    return 0;
}

