#ifndef __KERN_MM_MEMLAYOUT_H__
#define __KERN_MM_MEMLAYOUT_H__

// 内存布局约定。虚拟地址是程序看到的编号，物理地址是实际内存的位置，页表记录二者的对应关系。

/*
 * 从高地址到低地址看本实验的 RV64 虚拟地址空间。方括号一端包含在内，圆括号一端不包含。
 *   [KERNBASE, KERNTOP)   内核镜像和管理的物理内存，用户程序不能直接访问。
 *   0xffffffffc0000000    启动时直接映射区的起点，对应物理地址 0x80000000。
 *   0x80000000            用户地址上界 USERTOP，用户栈从这里向低地址增长。
 *   0x00800000            用户代码所在区域起点，具体链接地址见 tools/user.ld。
 *   0x00200000            用户地址下界 USERBASE，更低的地址不能作为普通用户缓冲区。
 * 一个地址处在允许的范围内，仍需有相应的映射和权限才能访问。
 * 例如栈底特意空出一页，越界访问时就会触发异常。
 */

// 内核从物理地址 0x80200000 装入，对应下面的高位虚拟地址。前 2 MiB 留给固件等启动用途。
#define KERNBASE 0xFFFFFFFFC0200000
#define KMEMSIZE 0x7E00000  // 这段内核管理范围的大小上限，126 MiB
#define KERNTOP (KERNBASE + KMEMSIZE)

// 直接映射区内，物理地址加此固定偏移就得到内核虚拟地址。
#define PHYSICAL_MEMORY_OFFSET 0xFFFFFFFF40000000

// 每个进程进入内核时使用单独的内核栈。页是按固定大小划分的内存单元，这里每页 4096 字节。
#define KSTACKPAGE 2                      // 内核栈占两页
#define KSTACKSIZE (KSTACKPAGE * PGSIZE)  // 内核栈的总字节数

#define USERTOP 0x80000000
#define USTACKTOP USERTOP
#define USTACKPAGE 256                    // 用户栈区域共预留 256 页，包含一页保护区
#define USTACKSIZE (USTACKPAGE * PGSIZE)  // 预留范围的总字节数

#define USERBASE 0x00200000
#define UTEXT 0x00800000  // 用户程序通常从这页开始
#define USTAB USERBASE    // 旧式调试符号数据的约定位置

// 判断整个非空区间是否在相应地址范围内。start 小于 end 也能排除加法回绕造成的反向区间。
#define USER_ACCESS(start, end) \
    (USERBASE <= (start) && (start) < (end) && (end) <= USERTOP)

#define KERN_ACCESS(start, end) \
    (KERNBASE <= (start) && (start) < (end) && (end) <= KERNTOP)

#ifndef __ASSEMBLER__

#include <defs.h>
#include <atomic.h>
#include <list.h>

// 页表项和目录项都用一个能容纳地址的无符号整数保存。汇编只需要上面的常量，跳过 C 类型定义。
typedef uintptr_t pte_t;
typedef uintptr_t pde_t;
typedef pte_t swap_entry_t;  // 预留给换页机制，表项也能记录页面在外存的位置

// 每个物理页都有一份 Page 描述。它只记录该页的状态，页里实际存储的数据在别处。
// 描述符数组的下标可以换算成物理页号，具体转换见 pmm.h。
struct Page
{
    int ref;                     // 引用计数，记录该页还有多少引用
    uint64_t flags;              // 用一个整数的不同位记录多种状态
    unsigned int property;       // 空闲块首页记录这块连续空间共有几页
    list_entry_t page_link;      // 把空闲块的首页接到空闲链表上
    list_entry_t pra_page_link;  // 预留给页面置换算法的链表节点
    uintptr_t pra_vaddr;         // 预留给页面置换算法的虚拟地址
};

// 以下数字是 flags 中的位编号。第 0 位对应掩码 1，第 1 位对应掩码 2。
#define PG_reserved 0  // 置位表示内核保留页，普通页分配器不能分配或释放
#define PG_property 1  // 置位表示空闲块首页。未置位也可能只是块内的后续页

// 每组三个操作依次为置位、清零和检查。只改变目标位，保留其余标志。
#define SetPageReserved(page) set_bit(PG_reserved, &((page)->flags))
#define ClearPageReserved(page) clear_bit(PG_reserved, &((page)->flags))
#define PageReserved(page) test_bit(PG_reserved, &((page)->flags))
#define SetPageProperty(page) set_bit(PG_property, &((page)->flags))
#define ClearPageProperty(page) clear_bit(PG_property, &((page)->flags))
#define PageProperty(page) test_bit(PG_property, &((page)->flags))

// 从链表节点地址反推出包含它的 Page 描述符地址。
#define le2page(le, member) \
    to_struct((le), struct Page, member)

// 用双向链表记录空闲块。一个块可以包含多页，因此节点数不等于空闲页数。
typedef struct
{
    list_entry_t free_list;  // 表头，只用来连接首尾
    unsigned int nr_free;    // 所有空闲块所含页数之和
} free_area_t;

#endif  /* 仅供 C 代码使用的定义结束 */

#endif  /* 头文件保护结束，宏名为 __KERN_MM_MEMLAYOUT_H__ */
