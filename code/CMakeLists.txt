# 这是便于编辑器浏览的旧工程清单，含本分支没有的历史文件。实际构建实验六请使用 Makefile。
cmake_minimum_required(VERSION 3.17)
project(lab6 C)

set(CMAKE_C_STANDARD 11)

# 指定查找头文件的目录，便于编辑器解析源码中的包含关系。
include_directories(.)
include_directories(kern)
include_directories(kern/debug)
include_directories(kern/driver)
include_directories(kern/fs)
include_directories(kern/init)
include_directories(kern/libs)
include_directories(kern/mm)
include_directories(kern/process)
include_directories(kern/schedule)
include_directories(kern/sync)
include_directories(kern/syscall)
include_directories(kern/trap)
include_directories(libs)
include_directories(tools)
include_directories(user)
include_directories(user/libs)

# 按模块列出项目文件。实际内核和各用户程序需要分别链接，具体规则见同目录 Makefile。
add_executable(lab6
        kern/debug/assert.h
        kern/debug/kdebug.c
        kern/debug/kdebug.h
        kern/debug/kmonitor.c
        kern/debug/kmonitor.h
        kern/debug/panic.c
        kern/debug/stab.h
        # 驱动程序负责和硬件交互，例如设置定时器。
        kern/driver/clock.c
        kern/driver/clock.h
        kern/driver/console.c
        kern/driver/console.h
        kern/driver/ide.c
        kern/driver/ide.h
        kern/driver/intr.c
        kern/driver/intr.h
        kern/driver/kbdreg.h
        kern/driver/picirq.c
        kern/driver/picirq.h
        kern/fs/fs.h
        kern/fs/swapfs.c
        kern/fs/swapfs.h
        kern/init/init.c
        kern/libs/readline.c
        kern/libs/stdio.c
        # mm 是内存管理目录，负责管理物理页、页表和进程的虚拟地址空间。
        kern/mm/default_pmm.c
        kern/mm/default_pmm.h
        kern/mm/kmalloc.c
        kern/mm/kmalloc.h
        kern/mm/memlayout.h
        kern/mm/mmu.h
        kern/mm/pmm.c
        kern/mm/pmm.h
        kern/mm/swap.c
        kern/mm/swap.h
        kern/mm/swap_fifo.c
        kern/mm/swap_fifo.h
        kern/mm/vmm.c
        kern/mm/vmm.h
        # 进程管理记录谁在运行、谁在等待，调度器负责选出下一位运行者。
        kern/process/proc.c
        kern/process/proc.h
        kern/schedule/default_sched.h
        kern/schedule/default_sched_stride.c
        kern/schedule/sched.c
        kern/schedule/sched.h
        kern/sync/sync.h
        kern/syscall/syscall.c
        kern/syscall/syscall.h
        kern/trap/trap.c
        kern/trap/trap.h
        # 公共库提供链表、字符串等内核和用户程序都可以用到的基础功能。
        libs/atomic.h
        libs/defs.h
        libs/elf.h
        libs/error.h
        libs/hash.c
        libs/list.h
        libs/printfmt.c
        libs/rand.c
        libs/riscv.h
        libs/sbi.h
        libs/skew_heap.h
        libs/stdarg.h
        libs/stdio.h
        libs/stdlib.h
        libs/string.c
        libs/string.h
        libs/unistd.h
        tools/sign.c
        tools/vector.c
        # 用户库把系统调用封装成普通函数，下面各个用户程序可以直接调用。
        user/libs/panic.c
        user/libs/stdio.c
        user/libs/syscall.c
        user/libs/syscall.h
        user/libs/ulib.c
        user/libs/ulib.h
        user/libs/umain.c
        user/badarg.c
        user/badsegment.c
        user/divzero.c
        user/exit.c
        user/faultread.c
        user/faultreadkernel.c
        user/forktest.c
        user/forktree.c
        user/hello.c
        user/matrix.c
        user/pgdir.c
        user/priority.c
        user/softint.c
        user/spin.c
        user/testbss.c
        user/waitkill.c
        user/yield.c)
