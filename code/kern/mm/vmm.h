#ifndef __KERN_MM_VMM_H__
#define __KERN_MM_VMM_H__

#include <defs.h>
#include <list.h>
#include <memlayout.h>
#include <sync.h>

// 先声明结构体名称，这样下面的区域描述就能用指针指向稍后才完整定义的地址空间。
struct mm_struct;

// 虚拟内存区域（VMA）是权限相同的一段连续虚拟地址，背后的物理页不必连续。
// 采用左闭右开区间 [vm_start, vm_end)，长度直接用终点减起点。
struct vma_struct
{
    struct mm_struct *vm_mm;  // 所属地址空间，同一空间的区域共用根页表
    uintptr_t vm_start;       // 第一个有效字节的地址
    uintptr_t vm_end;         // 紧跟最后一个字节之后的地址
    uint32_t vm_flags;        // 读、写、执行及栈等标志
    list_entry_t list_link;   // 按起始地址排序的链表节点
};

// 已知区域的链表节点，反推它所在的结构体地址。
#define le2vma(le, member) \
    to_struct((le), struct vma_struct, member)

// 每种属性占一位，可以按位或组合。例如可读写的栈同时设置读、写和栈三个标志。
#define VM_READ 0x00000001
#define VM_WRITE 0x00000002
#define VM_EXEC 0x00000004
#define VM_STACK 0x00000008

// 一个 mm_struct 管理一个虚拟地址空间，既有描述允许访问范围的区域表，也有处理器实际查询的页表。
struct mm_struct
{
    list_entry_t mmap_list;         // 按起始地址从小到大排序的区域链表
    struct vma_struct *mmap_cache;  // 缓存最近找到的区域，再次访问可省去遍历
    pde_t *pgdir;                   // 共用的根页表
    int map_count;                  // 区域数，同一区域可包含多页
    void *sm_priv;                  // 预留给换页管理器的私有数据
    int mm_count;                   // 共享该地址空间的进程数
    lock_t mm_lock;                 // 互斥锁，复制映射时避免同时修改
};

struct vma_struct *find_vma(struct mm_struct *mm, uintptr_t addr);
struct vma_struct *vma_create(uintptr_t vm_start, uintptr_t vm_end, uint32_t vm_flags);
void insert_vma_struct(struct mm_struct *mm, struct vma_struct *vma);

struct mm_struct *mm_create(void);
void mm_destroy(struct mm_struct *mm);

void vmm_init(void);
int mm_map(struct mm_struct *mm, uintptr_t addr, size_t len, uint32_t vm_flags,
           struct vma_struct **vma_store);
int mm_unmap(struct mm_struct *mm, uintptr_t addr, size_t len);
int dup_mmap(struct mm_struct *to, struct mm_struct *from);
void exit_mmap(struct mm_struct *mm);
uintptr_t get_unmapped_area(struct mm_struct *mm, size_t len);
int mm_brk(struct mm_struct *mm, uintptr_t addr, size_t len);

extern volatile unsigned int pgfault_num;
extern struct mm_struct *check_mm_struct;

// 系统调用不能直接信任用户传来的指针。先验证整个区间的映射和权限，再复制数据。
bool user_mem_check(struct mm_struct *mm, uintptr_t start, size_t len, bool write);
bool copy_from_user(struct mm_struct *mm, void *dst, const void *src, size_t len, bool writable);
bool copy_to_user(struct mm_struct *mm, void *dst, const void *src, size_t len);

// 这些函数管理地址空间的使用者数量。它与单个物理页的引用计数、区域数是三个不同的概念。
static inline int
mm_count(struct mm_struct *mm)
{
    return mm->mm_count;
}

static inline void
set_mm_count(struct mm_struct *mm, int val)
{
    mm->mm_count = val;
}

static inline int
mm_count_inc(struct mm_struct *mm)
{
    mm->mm_count += 1;
    return mm->mm_count;
}

static inline int
mm_count_dec(struct mm_struct *mm)
{
    mm->mm_count -= 1;
    return mm->mm_count;
}

// 只有实际拥有用户地址空间时才操作锁，内核线程的 mm 可能为空。
static inline void
lock_mm(struct mm_struct *mm)
{
    if (mm != NULL)
    {
        lock(&(mm->mm_lock));
    }
}

static inline void
unlock_mm(struct mm_struct *mm)
{
    if (mm != NULL)
    {
        unlock(&(mm->mm_lock));
    }
}

#endif  /* 头文件保护结束，宏名为 __KERN_MM_VMM_H__ */
