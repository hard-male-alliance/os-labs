#ifndef __KERN_MM_PMM_H__
#define __KERN_MM_PMM_H__

#include <defs.h>
#include <mmu.h>
#include <memlayout.h>
#include <atomic.h>
#include <assert.h>

// 物理内存管理器（PMM）负责把物理页分给内核并回收。下表规定一套公共操作，
// 每个函数指针对应一种操作。只要接口相同，换分配算法时调用方就不必改写。
// 可以对照 default_pmm.c 中的最佳适应算法阅读。
struct pmm_manager
{
    const char *name;                                  // 管理器名称
    void (*init)(void);                                // 初始化空闲链表和计数器
    void (*init_memmap)(struct Page *base, size_t n);  // 登记从 base 开始的 n 个空闲页
    struct Page *(*alloc_pages)(size_t n);             // 申请 n 个连续页，失败返回空指针
    void (*free_pages)(struct Page *base, size_t n);   // 从给定的首页开始归还 n 页
    size_t (*nr_free_pages)(void);                     // 当前空闲页数
    void (*check)(void);                               // 运行分配和释放的自检
};

extern const struct pmm_manager *pmm_manager;
extern pde_t *boot_pgdir_va;
extern const size_t nbase;
extern uintptr_t boot_pgdir_pa;

void pmm_init(void);

struct Page *alloc_pages(size_t n);
void free_pages(struct Page *base, size_t n);
size_t nr_free_pages(void);

#define alloc_page() alloc_pages(1)
#define free_page(page) free_pages(page, 1)

// 从页表查到表项或它所映射的物理页。create 决定查找时能否分配缺少的下级页表。
pte_t *get_pte(pde_t *pgdir, uintptr_t la, bool create);
struct Page *get_page(pde_t *pgdir, uintptr_t la, pte_t **ptep_store);
void page_remove(pde_t *pgdir, uintptr_t la);
int page_insert(pde_t *pgdir, struct Page *page, uintptr_t la, uint32_t perm);

void load_esp0(uintptr_t esp0);
void tlb_invalidate(pde_t *pgdir, uintptr_t la);
struct Page *pgdir_alloc_page(pde_t *pgdir, uintptr_t la, uint32_t perm);
// unmap_range 取消数据页映射，exit_range 再清理已经没有有效表项的下级页表。
void unmap_range(pde_t *pgdir, uintptr_t start, uintptr_t end);
void exit_range(pde_t *pgdir, uintptr_t start, uintptr_t end);
void free_user_pgdir(pde_t *pgdir);
// 写时复制让父子进程先共用物理页，第一次需要写入时再决定是否要复制。
int resolve_cow(pde_t *pgdir, uintptr_t addr);
int copy_range(pde_t *to, pde_t *from, uintptr_t start, uintptr_t end, bool share);

void print_pgdir(void);

// 直接映射区中，内核虚拟地址减去固定偏移就是物理地址。
// 传入低于 KERNBASE 的地址会报错。用户虚拟地址要查进程页表，不能套用这个公式。
#define PADDR(kva)                                                 \
    ({                                                             \
        uintptr_t __m_kva = (uintptr_t)(kva);                      \
        if (__m_kva < KERNBASE)                                    \
        {                                                          \
            panic("PADDR called with invalid kva %08lx", __m_kva); \
        }                                                          \
        __m_kva - va_pa_offset;                                    \
    })

// 已知直接映射范围内的物理地址时，加回偏移就能通过内核指针访问。
// 宏检查页号上界，调用方还要确保它属于实际内存范围。
#define KADDR(pa)                                                \
    ({                                                           \
        uintptr_t __m_pa = (pa);                                 \
        size_t __m_ppn = PPN(__m_pa);                            \
        if (__m_ppn >= npage)                                    \
        {                                                        \
            panic("KADDR called with invalid pa %08lx", __m_pa); \
        }                                                        \
        (void *)(__m_pa + va_pa_offset);                         \
    })

extern struct Page *pages;
extern size_t npage;
extern uint_t va_pa_offset;

// 两个 Page 指针相减得到相隔多少个描述符。数组从 nbase 号物理页开始，所以还要加回起始页号。
static inline ppn_t
page2ppn(struct Page *page)
{
    return page - pages + nbase;
}

// 页号乘以页大小就是页首物理地址，左移 12 位等价于乘 4096。
static inline uintptr_t
page2pa(struct Page *page)
{
    return page2ppn(page) << PGSHIFT;
}

// 从物理地址反查描述符时，先取页号，再减去数组起始页号得到下标。
static inline struct Page *
pa2page(uintptr_t pa)
{
    if (PPN(pa) >= npage)
    {
        panic("pa2page called with invalid pa");
    }
    return &pages[PPN(pa) - nbase];
}

// 把“描述符和物理地址互转”与“物理地址和内核地址互转”组合起来使用。
static inline void *
page2kva(struct Page *page)
{
    return KADDR(page2pa(page));
}

static inline struct Page *
kva2page(void *kva)
{
    return pa2page(PADDR(kva));
}

// 有效页表项中保存的是物理页号。先还原页首物理地址，再查描述符数组。
static inline struct Page *
pte2page(pte_t pte)
{
    if (!(pte & PTE_V))
    {
        panic("pte2page called with invalid pte");
    }
    return pa2page(PTE_ADDR(pte));
}

static inline struct Page *
pde2page(pde_t pde)
{
    return pa2page(PDE_ADDR(pde));
}

// 引用计数记录一页被多少处使用。增加映射时加一，解除映射时减一，降到零才可回收。
static inline int
page_ref(struct Page *page)
{
    return page->ref;
}

static inline void
set_page_ref(struct Page *page, int val)
{
    page->ref = val;
}

static inline int
page_ref_inc(struct Page *page)
{
    page->ref += 1;
    return page->ref;
}

static inline int
page_ref_dec(struct Page *page)
{
    page->ref -= 1;
    return page->ref;
}

// 地址转换缓存（TLB）保存最近的翻译结果。修改页表后用 sfence.vma 让处理器重新查表。
static inline void flush_tlb()
{
    asm volatile("sfence.vma" ::: "memory");
}

// 创建表项时把页号左移，低位填入有效标志和权限。注意这里传入的是页号。
static inline pte_t pte_create(uintptr_t ppn, int type)
{
    return (ppn << PTE_PPN_SHIFT) | PTE_V | type;
}

// 目录项只标为有效，不给读写执行权限，告诉处理器继续查下一级页表。
static inline pte_t ptd_create(uintptr_t ppn)
{
    return pte_create(ppn, PTE_V);
}

extern char bootstack[], bootstacktop[];

#endif  /* 头文件保护结束，宏名为 __KERN_MM_PMM_H__ */
