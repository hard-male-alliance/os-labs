#ifndef __KERN_MM_KMALLOC_H__
#define __KERN_MM_KMALLOC_H__

#include <defs.h>

#define KMALLOC_MAX_ORDER 10

// 内核经常只需几十字节。这里提供按字节申请和归还的接口，内部再向物理页分配器取整页。
void kmalloc_init(void);

// kmalloc 返回可用内存的首地址，失败返回 NULL。用完要把同一个首地址交给 kfree。
void *kmalloc(size_t n);
void kfree(void *objp);

// 查看当前已分配的字节数，包括分配器记录和对齐开销，便于前后比较是否有泄漏。
size_t kallocated(void);

#endif  /* 头文件保护结束，宏名为 __KERN_MM_KMALLOC_H__ */
