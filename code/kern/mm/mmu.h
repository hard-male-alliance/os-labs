#ifndef __KERN_MM_MMU_H__
#define __KERN_MM_MMU_H__

#ifndef __ASSEMBLER__
#include <defs.h>
#endif

/*
 * 内存管理单元（MMU）在访问内存时把虚拟地址翻译成物理地址。以 Sv39 的 4 KiB 页为例，
 * 一个 64 位虚拟地址从高位到低位分为以下部分。
 *   第 63 至 39 位     重复第 38 位，称为符号扩展
 *   第 38 至 30 位     PDX1，查根页表
 *   第 29 至 21 位     PDX0，查中间页表
 *   第 20 至 12 位     PTX，查末级页表
 *   第 11 至 0 位      PGOFF，页内偏移，翻译时原样保留
 * 每张表占一页，每项 8 字节，共 512 项，所以每级只需 9 位索引。
 * 非叶项指向下一张表，叶项直接给出映射。若在根或中间层遇到叶项，就分别映射 1 GiB 或 2 MiB 的大页。
 * 表项的第 9、8 位留给软件使用。
 */

// 右移到目标字段，再用 0x1FF 保留最低 9 位，得到根级和中间级索引。
#define PDX1(la) ((((uintptr_t)(la)) >> PDX1SHIFT) & 0x1FF)
#define PDX0(la) ((((uintptr_t)(la)) >> PDX0SHIFT) & 0x1FF)

// 末级页表的索引。
#define PTX(la) ((((uintptr_t)(la)) >> PTXSHIFT) & 0x1FF)

// 去掉页内偏移得到页号。传入物理地址时，结果就是物理页号（PPN）。
#define PPN(la) (((uintptr_t)(la)) >> PTXSHIFT)

// 保留低 12 位。例如地址 0x1234 在页内的偏移是 0x234。
#define PGOFF(la) (((uintptr_t)(la)) & 0xFFF)

// 将三级索引移回各自位置，再按位或上偏移，拼出地址的低 39 位。
#define PGADDR(d1, d0, t, o) ((uintptr_t)((d1) << PDX1SHIFT | (d0) << PDX0SHIFT | (t) << PTXSHIFT | (o)))

// 表项低 10 位是标志。清掉它们，再把页号从第 10 位移到第 12 位，得到页对齐的物理地址。
#define PTE_ADDR(pte) (((uintptr_t)(pte) & ~0x3FF) << (PTXSHIFT - PTE_PPN_SHIFT))
#define PDE_ADDR(pde) PTE_ADDR(pde)

// 每级表的容量和每个表项覆盖的地址范围。
#define NPDEENTRY 512  // 一张目录表中的项数
#define NPTEENTRY 512  // 一张末级页表中的项数

#define PGSIZE 4096                  // 一个普通页的字节数
#define PGSHIFT 12                   // 2 的 12 次方等于一页的字节数
#define PTSIZE (PGSIZE * NPTEENTRY)  // 一张末级表覆盖 2 MiB
#define PTSHIFT 21                   // 2 的 21 次方等于 2 MiB
#define PDSIZE (PTSIZE * NPDEENTRY)  // 一个根表项覆盖 1 GiB

#define PTXSHIFT 12       // 末级索引从第 12 位开始
#define PDX0SHIFT 21      // 中间级索引从第 21 位开始
#define PDX1SHIFT 30      // 根级索引从第 30 位开始
#define PTE_PPN_SHIFT 10  // 表项中的物理页号从第 10 位开始

// 页表项（PTE）的低位标志，可以用按位或组合多种权限。
#define PTE_V 0x001     // 表项有效
#define PTE_R 0x002     // 允许读取
#define PTE_W 0x004     // 允许写入
#define PTE_X 0x008     // 允许取指执行
#define PTE_U 0x010     // 用户态也可访问
#define PTE_G 0x020     // 全局映射，可跨地址空间使用
#define PTE_A 0x040     // 该页已被访问
#define PTE_D 0x080     // 脏页，内容已被写入
#define PTE_COW 0x100   // 写时复制标志，原本可写的私有页暂时只读
#define PTE_SOFT 0x300  // 留给软件的两个位，包含上面的写时复制位

// 只设有效位表示还要查下级表。再加读、写、执行等权限位，就可描述不同用途的叶项。
#define PAGE_TABLE_DIR (PTE_V)
#define READ_ONLY (PTE_R | PTE_V)
#define READ_WRITE (PTE_R | PTE_W | PTE_V)
#define EXEC_ONLY (PTE_X | PTE_V)
#define READ_EXEC (PTE_R | PTE_X | PTE_V)
#define READ_WRITE_EXEC (PTE_R | PTE_W | PTE_X | PTE_V)

#define PTE_USER (PTE_R | PTE_W | PTE_X | PTE_U | PTE_V)

#endif  /* 头文件保护结束，宏名为 __KERN_MM_MMU_H__ */
