#include <vmm.h>
#include <sync.h>
#include <string.h>
#include <assert.h>
#include <stdio.h>
#include <error.h>
#include <pmm.h>
#include <proc.h>
#include <riscv.h>
#include <kmalloc.h>

/*
 * 每个地址空间（mm）按起始地址保存一组互不重叠的虚拟内存区域（VMA），还记住上次找到的区域。
 * 每段范围 [start, end) 包含起点、不含终点。区域描述程序应当拥有什么权限，
 * 页表则控制眼下硬件能做什么。例如创建子进程后，数据区逻辑上仍可写，
 * 共享的页表映射却暂时禁止写入，让内核有机会在第一次写入时分离副本。
 */

static void check_vmm(void);
static void check_vma_struct(void);

// 分配并初始化一个空地址空间，根页表由进程管理模块另行准备。
struct mm_struct *
mm_create(void)
{
    struct mm_struct *mm = kmalloc(sizeof(struct mm_struct));

    if (mm != NULL)
    {
        list_init(&(mm->mmap_list));
        mm->mmap_cache = NULL;
        mm->pgdir = NULL;
        mm->map_count = 0;

        mm->sm_priv = NULL;

        set_mm_count(mm, 0);
        lock_init(&(mm->mm_lock));
    }
    return mm;
}

// 创建单个区域的描述符。这里只填范围和权限，稍后才把它加入地址空间。
struct vma_struct *
vma_create(uintptr_t vm_start, uintptr_t vm_end, uint32_t vm_flags)
{
    struct vma_struct *vma = kmalloc(sizeof(struct vma_struct));

    if (vma != NULL)
    {
        vma->vm_start = vm_start;
        vma->vm_end = vm_end;
        vma->vm_flags = vm_flags;
    }
    return vma;
}

// 查找包含 addr 的区域。程序常常连续访问相邻地址，先看上次命中的区域可以少走很多节点。
struct vma_struct *
find_vma(struct mm_struct *mm, uintptr_t addr)
{
    struct vma_struct *vma = NULL;
    if (mm != NULL)
    {
        vma = mm->mmap_cache;
        if (!(vma != NULL && vma->vm_start <= addr && vma->vm_end > addr))
        {
            bool found = 0;
            list_entry_t *list = &(mm->mmap_list), *le = list;
            // 缓存没有命中就逐个检查。若地址落在两个区域之间的空隙，返回 NULL。
            while ((le = list_next(le)) != list)
            {
                vma = le2vma(le, list_link);
                if (vma->vm_start <= addr && addr < vma->vm_end)
                {
                    found = 1;
                    break;
                }
            }
            if (!found)
            {
                vma = NULL;
            }
        }
        if (vma != NULL)
        {
            mm->mmap_cache = vma;
        }
    }
    return vma;
}

// 检查两个相邻区域是否非空且互不重叠。前一区域的终点可以等于后一区域的起点。
static inline void
check_vma_overlap(struct vma_struct *prev, struct vma_struct *next)
{
    assert(prev->vm_start < prev->vm_end);
    assert(prev->vm_end <= next->vm_start);
    assert(next->vm_start < next->vm_end);
}

// 按起始地址升序插入。先找第一个起点更大的区域，新节点放在它前面。
void insert_vma_struct(struct mm_struct *mm, struct vma_struct *vma)
{
    assert(vma->vm_start < vma->vm_end);
    list_entry_t *list = &(mm->mmap_list);
    list_entry_t *le_prev = list, *le_next;

    list_entry_t *le = list;
    while ((le = list_next(le)) != list)
    {
        struct vma_struct *mmap_prev = le2vma(le, list_link);
        if (mmap_prev->vm_start > vma->vm_start)
        {
            break;
        }
        le_prev = le;
    }

    le_next = list_next(le_prev);

    // 链表已经排好序，只要分别与紧邻的前后两个区域比较即可。表头本身不代表区域。
    if (le_prev != list)
    {
        check_vma_overlap(le2vma(le_prev, list_link), vma);
    }
    if (le_next != list)
    {
        check_vma_overlap(vma, le2vma(le_next, list_link));
    }

    vma->vm_mm = mm;
    list_add_after(le_prev, &(vma->list_link));

    mm->map_count++;
}

// 最后一个使用者离开后才能销毁管理结构。实际映射由 exit_mmap 另行清理。
void mm_destroy(struct mm_struct *mm)
{
    assert(mm_count(mm) == 0);

    list_entry_t *list = &(mm->mmap_list), *le;
    while ((le = list_next(list)) != list)
    {
        list_del(le);
        kfree(le2vma(le, list_link));  // 逐个释放已摘下的区域描述符
    }
    kfree(mm);  // 最后释放地址空间本身的记录
    mm = NULL;
}

// 先检查用户地址范围，再将起点向下、终点向上对齐到页边界，覆盖调用者需要的每一个字节。
int mm_map(struct mm_struct *mm, uintptr_t addr, size_t len, uint32_t vm_flags,
           struct vma_struct **vma_store)
{
    if (!USER_ACCESS(addr, addr + len))
        return -E_INVAL;
    uintptr_t start = ROUNDDOWN(addr, PGSIZE), end = ROUNDUP(addr + len, PGSIZE);
    list_entry_t *list = &mm->mmap_list;
    for (list_entry_t *le = list_next(list); le != list; le = list_next(le))
    {
        struct vma_struct *vma = le2vma(le, list_link);
        // 后面的起点只会更大，越过新区间就可以停。否则若当前终点也超过新起点，两段就重叠了。
        if (vma->vm_start >= end)
            break;
        if (vma->vm_end > start)
            return -E_INVAL;
    }

    // 登记成功后可按需把新区域的地址交给调用方。此处还没有分配存放数据的物理页。
    struct vma_struct *vma = vma_create(start, end, vm_flags);
    if (vma == NULL)
        return -E_NO_MEM;
    insert_vma_struct(mm, vma);
    if (vma_store != NULL)
        *vma_store = vma;
    return 0;
}

//lab5 function3 2413077 2410824 2413174  为子进程复制虚拟内存区域
int dup_mmap(struct mm_struct *to, struct mm_struct *from)
{
    int ret = 0;
    list_entry_t *list = &from->mmap_list;
    for (list_entry_t *le = list_next(list); le != list; le = list_next(le))
    {
        // 源链表已经有序，依次把副本追加到子进程的链表末尾，再由 copy_range 处理各页的共享和写保护。
        struct vma_struct *vma = le2vma(le, list_link);
        struct vma_struct *copy = vma_create(vma->vm_start, vma->vm_end, vma->vm_flags);
        if (copy == NULL)
        {
            ret = -E_NO_MEM;
            break;
        }
        copy->vm_mm = to;
        list_add_before(&to->mmap_list, &copy->list_link);
        to->map_count++;
        ret = copy_range(to->pgdir, from->pgdir, vma->vm_start, vma->vm_end, false);
        if (ret != 0)
            break;
    }
    // 即使创建孩子中途失败，父进程部分页也可能已经取消写权限。刷新地址转换缓存，防止沿用旧权限。
    flush_tlb();
    return ret;
}

// 确认没有进程还在使用这份地址空间，再释放用户映射和下级页表。
void exit_mmap(struct mm_struct *mm)
{
    assert(mm_count(mm) == 0);
    free_user_pgdir(mm->pgdir);
}

// 输出当前根页表地址，并查看每个区域第一页的读、写、执行权限。首项的状态不一定代表整段。
void print_pgdir(void)
{
    struct mm_struct *mm = current->mm;
    cprintf("page table root: %p\n", mm != NULL ? mm->pgdir : boot_pgdir_va);
    if (mm == NULL)
        return;

    list_entry_t *list = &mm->mmap_list;
    for (list_entry_t *le = list_next(list); le != list; le = list_next(le))
    {
        struct vma_struct *vma = le2vma(le, list_link);
        pte_t *pte = get_pte(mm->pgdir, vma->vm_start, false);
        unsigned perm = pte != NULL ? (unsigned)*pte : 0;
        cprintf("  [%p, %p) %c%c%c (first PTE %#x)\n",
                (void *)vma->vm_start, (void *)vma->vm_end,
                perm & PTE_R ? 'r' : '-', perm & PTE_W ? 'w' : '-',
                perm & PTE_X ? 'x' : '-', perm & 0x3ff);
    }
}

// 用户传来的地址不一定可用。先验证整个源区间，再把数据复制进内核。
bool copy_from_user(struct mm_struct *mm, void *dst, const void *src, size_t len, bool writable)
{
    if (!user_mem_check(mm, (uintptr_t)src, len, writable))
    {
        return 0;
    }
    memcpy(dst, src, len);
    return 1;
}

bool copy_to_user(struct mm_struct *mm, void *dst, const void *src, size_t len)
{
    uintptr_t addr = (uintptr_t)dst;
    if (!user_mem_check(mm, addr, len, true))
        return false;

    // waitpid 可能要把退出状态写回仍与孩子共享的用户栈。区域允许写入，实际页表项可能还处于
    // 写时复制状态。先逐页检查并解除需要写入的页的共享，再动第一个字节，避免写到一半才失败。
    if (mm != NULL)
    {
        uintptr_t end = addr + len;
        for (uintptr_t va = ROUNDDOWN(addr, PGSIZE); va < end; va += PGSIZE)
        {
            pte_t *pte = get_pte(mm->pgdir, va, false);
            if (pte == NULL || !(*pte & PTE_V))
                return false;
            if (!(*pte & PTE_W) && resolve_cow(mm->pgdir, va) != 0)
                return false;
        }
    }
    memcpy(dst, src, len);
    return true;
}

// 初始化虚拟内存管理。当前版本主要通过运行区域管理测试来检验实现。
void vmm_init(void)
{
    check_vmm();
}

// 检查区域的插入顺序和按地址查找的结果。
static void
check_vmm(void)
{
    // 若要检查内存回收，可在这里用 nr_free_pages() 记录测试前的空闲页数。

    check_vma_struct();
    // 这里未启用独立的缺页测试，写时复制由进程相关用例覆盖。

    cprintf("check_vmm() succeeded.\n");
}

static void
check_vma_struct(void)
{
    // 本用例只创建区域描述符，不给每个区域分配数据页。

    struct mm_struct *mm = mm_create();
    assert(mm != NULL);

    int step1 = 10, step2 = step1 * 10;

    int i;
    // 先倒序插入 10 段，再正序追加到 100 段，同时检查从表头和表尾插入的情况。
    for (i = step1; i >= 1; i--)
    {
        struct vma_struct *vma = vma_create(i * 5, i * 5 + 2, 0);
        assert(vma != NULL);
        insert_vma_struct(mm, vma);
    }

    for (i = step1 + 1; i <= step2; i++)
    {
        struct vma_struct *vma = vma_create(i * 5, i * 5 + 2, 0);
        assert(vma != NULL);
        insert_vma_struct(mm, vma);
    }

    list_entry_t *le = list_next(&(mm->mmap_list));

    // 无论插入顺序如何，沿链表走都应看到起始地址依次为 5、10、15 等。
    for (i = 1; i <= step2; i++)
    {
        assert(le != &(mm->mmap_list));
        struct vma_struct *mmap = le2vma(le, list_link);
        assert(mmap->vm_start == i * 5 && mmap->vm_end == i * 5 + 2);
        le = list_next(le);
    }

    // 例如区域 [5, 7) 只包含 5 和 6。后面 7、8、9 都应查不到，直到下一段从 10 开始。
    for (i = 5; i <= 5 * step2; i += 5)
    {
        struct vma_struct *vma1 = find_vma(mm, i);
        assert(vma1 != NULL);
        struct vma_struct *vma2 = find_vma(mm, i + 1);
        assert(vma2 != NULL);
        struct vma_struct *vma3 = find_vma(mm, i + 2);
        assert(vma3 == NULL);
        struct vma_struct *vma4 = find_vma(mm, i + 3);
        assert(vma4 == NULL);
        struct vma_struct *vma5 = find_vma(mm, i + 4);
        assert(vma5 == NULL);

        assert(vma1->vm_start == i && vma1->vm_end == i + 2);
        assert(vma2->vm_start == i && vma2->vm_end == i + 2);
    }

    // 第一个区域从 5 开始，前面更低的地址都不应命中。
    for (i = 4; i >= 0; i--)
    {
        struct vma_struct *vma_below_5 = find_vma(mm, i);
        if (vma_below_5 != NULL)
        {
            cprintf("vma_below_5: i %x, start %x, end %x\n", i, vma_below_5->vm_start, vma_below_5->vm_end);
        }
        assert(vma_below_5 == NULL);
    }

    mm_destroy(mm);

    cprintf("check_vma_struct() succeeded!\n");
}
// 判断整段内存是否允许指定操作。一个缓冲区可能跨越多个区域，不能只检查首字节。
bool user_mem_check(struct mm_struct *mm, uintptr_t addr, size_t len, bool write)
{
    if (mm != NULL)
    {
        if (!USER_ACCESS(addr, addr + len))
        {
            return 0;
        }
        struct vma_struct *vma;
        uintptr_t start = addr, end = addr + len;
        // 每次检查一个区域，遇到空洞或缺少权限就失败，全部覆盖才成功。
        while (start < end)
        {
            if ((vma = find_vma(mm, start)) == NULL || start < vma->vm_start)
            {
                return 0;
            }
            if (!(vma->vm_flags & ((write) ? VM_WRITE : VM_READ)))
            {
                return 0;
            }
            start = vma->vm_end;
        }
        return 1;
    }
    // 没有用户地址空间时按内核地址范围判断，供内核线程使用。
    return KERN_ACCESS(addr, addr + len);
}
