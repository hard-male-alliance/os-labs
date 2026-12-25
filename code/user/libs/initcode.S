.text
.globl _start
_start:
    # 用户程序从 _start 开始执行。旧版 x86 用 ebp 标记栈回溯的终点，当前 RISC-V 入口没有这一步。

    # 旧版还会把栈指针向低地址移动，以免回溯时越界。本实验已由内核在陷阱帧中设置好用户栈顶 sp。

    # 先进入 umain，由它调用用户编写的 main，并把返回值交给 exit。
    call umain
    # 若 umain 意外返回，1b 表示向前面找最近的数字标签 1，于是这条指令会跳回自身。
1:  j 1b
