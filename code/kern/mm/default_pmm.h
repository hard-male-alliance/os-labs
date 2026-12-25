#ifndef __KERN_MM_DEFAULT_PMM_H__
#define __KERN_MM_DEFAULT_PMM_H__

#include <pmm.h>

// 默认物理页分配器使用最佳适应算法。free_area 保存空闲块链表和空闲页总数。
extern const struct pmm_manager default_pmm_manager;
extern free_area_t free_area;
#endif  /* 默认物理页分配器的头文件保护结束 */
