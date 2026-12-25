#include <default_pmm.h>
#include <defs.h>
#include <error.h>
#include <kmalloc.h>
#include <memlayout.h>
#include <mmu.h>
#include <pmm.h>
#include <sbi.h>
#include <dtb.h>
#include <stdio.h>
#include <string.h>
#include <sync.h>
#include <vmm.h>
#include <riscv.h>

// 物理页描述符数组的内核虚拟地址，pages[0] 对应 nbase 号物理页。
struct Page *pages;
// 受管理物理页号的上界（不含），描述符个数是 npage 减 nbase。
size_t npage = 0;
// 直接映射区满足“内核虚拟地址等于物理地址加固定偏移”。
uint_t va_pa_offset;
// 本实验平台的物理内存从 0x80000000 开始，除以每页字节数得到起始页号。
const size_t nbase = DRAM_BASE / PGSIZE;

// 启动根页表的虚拟地址，内核通过这个指针访问表项。
pde_t *boot_pgdir_va = NULL;
// 同一张根页表的物理地址，供设置处理器的 satp 寄存器使用。
uintptr_t boot_pgdir_pa;

// 当前物理页分配器的函数表，具体算法见 default_pmm.c。
const struct pmm_manager *pmm_manager;

static void check_alloc_page(void);
static void check_pgdir(void);
static void check_boot_pgdir(void);

// 选定物理页分配器，先建好空闲链表等内部结构。
static void init_pmm_manager(void)
{
    pmm_manager = &default_pmm_manager;
    cprintf("memory management: %s (best fit)\n", pmm_manager->name);
    pmm_manager->init();
}

// 把从 base 开始的 n 张物理页登记为空闲空间。
static void init_memmap(struct Page *base, size_t n)
{
    pmm_manager->init_memmap(base, n);
}

// 申请连续的 n 页，返回首页的描述符。操作时暂时关中断，防止更新链表的中途被打断。
struct Page *alloc_pages(size_t n)
{
    struct Page *page = NULL;
    bool intr_flag;
    local_intr_save(intr_flag);
    {
        page = pmm_manager->alloc_pages(n);
    }
    local_intr_restore(intr_flag);
    return page;
}

// 将从 base 开始的 n 个连续页归还给分配器。
void free_pages(struct Page *base, size_t n)
{
    bool intr_flag;
    local_intr_save(intr_flag);
    {
        pmm_manager->free_pages(base, n);
    }
    local_intr_restore(intr_flag);
}

// 读取当前空闲的物理页数。若想知道字节数，还要乘以 PGSIZE。
size_t nr_free_pages(void)
{
    size_t ret;
    bool intr_flag;
    local_intr_save(intr_flag);
    {
        ret = pmm_manager->nr_free_pages();
    }
    local_intr_restore(intr_flag);
    return ret;
}

//lab2 function1 2413077 2410824 2413174  确定哪些物理页可以交给分配器
static void page_init(void) {
    extern char end[];
    uint64_t mem_base = get_memory_base();
    uint64_t mem_size = get_memory_size();

    // 先把内核地址范围换算成物理地址，才能和设备树报告的内存范围比较。
    const uintptr_t kernel_start = KERNBASE - PHYSICAL_MEMORY_OFFSET;
    const uintptr_t mapped_end = KERNTOP - PHYSICAL_MEMORY_OFFSET;
    va_pa_offset = PHYSICAL_MEMORY_OFFSET;
    // 用“最大值减起点”检查长度，避免起点加长度超过 64 位后绕回一个小地址。
    if (mem_base == 0 || mem_size == 0 || mem_size > (uint64_t)-1 - mem_base) {
        panic("invalid physical memory range from DTB");
    }
    uint64_t mem_end = mem_base + mem_size;
    if (mem_base > kernel_start || mem_end <= kernel_start) {
        panic("DTB memory does not contain the kernel");
    }
    cprintf("physical memory map:\n");
    cprintf("  memory: [0x%016lx, 0x%016lx)\n", mem_base, mem_end);

    // 设备树报告实际内存大小，内核能管理的范围还受映射上限约束。取二者较小值并舍去不足一页的尾部。
    uintptr_t managed_end = ROUNDDOWN(mem_end < mapped_end ? mem_end : mapped_end, PGSIZE);
    uintptr_t kernel_end = PADDR(end);
    if (kernel_end < kernel_start || kernel_end > managed_end) {
        panic("kernel lies outside manageable physical memory");
    }
    // 描述符数组也要占内存，把它放在内核镜像之后的第一个整页边界。先确认剩余空间装得下。
    uintptr_t descriptors_pa = ROUNDUP(kernel_end, PGSIZE);
    npage = PPN(managed_end);
    if (npage <= nbase) {
        panic("no manageable physical pages");
    }
    size_t descriptors_size = (npage - nbase) * sizeof(struct Page);
    if (descriptors_pa > managed_end || descriptors_size > managed_end - descriptors_pa) {
        panic("physical memory cannot hold page descriptors");
    }
    // 一开始把所有页标为保留。这样固件、内核和描述符自身占用的内存都不会被误分配。
    pages = (struct Page *)(descriptors_pa + va_pa_offset);
    for (size_t i = 0; i < npage - nbase; i++) {
        pages[i].flags = 0;
        pages[i].property = 0;
        set_page_ref(&pages[i], 0);
        list_init(&pages[i].page_link);
        SetPageReserved(&pages[i]);
    }

    // 数组末尾向上对齐到下一页，只有从这里到 managed_end 的完整页面才可以自由分配。
    uintptr_t free_start = ROUNDUP(descriptors_pa + descriptors_size, PGSIZE);
    cprintf("  managed: [0x%016lx, 0x%016lx), free starts at 0x%016lx\n",
            (uintptr_t)DRAM_BASE, managed_end, free_start);
    if (free_start < managed_end) {
        init_memmap(pa2page(free_start), (managed_end - free_start) / PGSIZE);
    }
}

// 要建页表先要有空闲页，要管理空闲页又要能访问内存。entry.S 已经建立直接映射，
// 所以此处可以先访问物理内存并建好分配器，再分配其他页表。
void pmm_init(void)
{
    init_pmm_manager();

    // 识别物理内存，留出已占用部分，再交给分配器建立空闲页链表。
    page_init();

    // 先做页分配和释放自检。后面的页表操作依赖这里的分配器。
    check_alloc_page();

    // 记录启动页表的两种地址，检查普通页映射和启动时的大页映射，再初始化小块内存分配器。
    extern char boot_page_table_sv39[];
    boot_pgdir_va = (pte_t *)boot_page_table_sv39;
    boot_pgdir_pa = PADDR(boot_pgdir_va);

    check_pgdir();

    static_assert(KERNBASE % PTSIZE == 0 && KERNTOP % PTSIZE == 0);

    check_boot_pgdir();

    kmalloc_init();
}

// 页表占一整页。新页必须清零，否则旧数据的最低位可能被当作有效标志。
static struct Page *alloc_pagetable(void)
{
    struct Page *page = alloc_page();
    if (page != NULL)
    {
        set_page_ref(page, 1);
        memset(page2kva(page), 0, PGSIZE);
    }
    return page;
}

// 将根页表物理页号与 Sv39 模式组合，判断处理器此刻是否正在使用这张表。
static bool pgdir_active(pde_t *pgdir)
{
    return read_csr(satp) == (((uintptr_t)SATP_MODE_SV39 << 60) |
                              (PADDR(pgdir) >> PGSHIFT));
}

// Sv39 用三个 9 位索引逐级查表。此函数要找 4 KiB 页对应的末级表项地址。
// 若上层表项已有读、写或执行权限，它直接映射大页（如启动映射），不能继续向下。
// 否则会把普通内存误当成一张页表。
pte_t *get_pte(pde_t *pgdir, uintptr_t la, bool create)
{
    pde_t *root = &pgdir[PDX1(la)];
    struct Page *new_root_child = NULL;
    pde_t *middle;
    if (*root & PTE_V)
    {
        if (*root & (PTE_R | PTE_W | PTE_X))
            return NULL;
        middle = KADDR(PDE_ADDR(*root));
    }
    else
    {
        // 查询时缺表就返回空指针。只有调用者要求创建时才分配新的中间表。
        if (!create || (new_root_child = alloc_pagetable()) == NULL)
            return NULL;
        middle = page2kva(new_root_child);
    }

    pde_t *entry = &middle[PDX0(la)];
    if (!(*entry & PTE_V))
    {
        struct Page *leaf = create ? alloc_pagetable() : NULL;
        if (leaf == NULL)
        {
            // 末级表申请失败，刚申请但还没挂到根上的中间表也要归还。
            if (new_root_child != NULL)
                free_page(new_root_child);
            return NULL;
        }
        // 从下往上接好整条路径，最后才把新分支挂到根上。这样分配失败时原树保持不变，
        // 查表时也看不到只建了一半的分支。
        *entry = ptd_create(page2ppn(leaf));
        if (new_root_child != NULL)
            *root = ptd_create(page2ppn(new_root_child));
        if (pgdir_active(pgdir))
            flush_tlb();
    }
    else if (*entry & (PTE_R | PTE_W | PTE_X))
    {
        return NULL;
    }

    // 找到末级表之后按 PTX 取出表项的地址。能找到槽位，并不意味着槽位中已有有效映射。
    return &((pte_t *)KADDR(PDE_ADDR(*entry)))[PTX(la)];
}

// 查虚拟地址 la 对应的物理页。调用者若还想知道表项地址，可提供 ptep_store 来接收。
struct Page *get_page(pde_t *pgdir, uintptr_t la, pte_t **ptep_store)
{
    pte_t *ptep = get_pte(pgdir, la, 0);
    if (ptep_store != NULL)
    {
        *ptep_store = ptep;
    }
    if (ptep != NULL && *ptep & PTE_V)
    {
        return pte2page(*ptep);
    }
    return NULL;
}

//LAB4 function1 2413077 2410824 2413174  管理物理页的引用
static void put_page(struct Page *page)
{
    // 同一页可能被多个地址共享。只撤掉一个引用时不能立即释放，必须等计数归零。
    if (page_ref_dec(page) == 0)
        free_page(page);
}

// 建立或替换一个映射。若新旧指向同一页，只改权限，引用计数不变。
int page_insert(pde_t *pgdir, struct Page *page, uintptr_t la, uint32_t perm)
{
    pte_t *ptep = get_pte(pgdir, la, 1);
    if (ptep == NULL)
        return -E_NO_MEM;

    struct Page *old = (*ptep & PTE_V) ? pte2page(*ptep) : NULL;
    if (old != page)
        page_ref_inc(page);

    // 先写入新表项并让旧的缓存失效，再释放旧引用，避免处理器仍用旧翻译访问已回收的页。
    *ptep = pte_create(page2ppn(page), perm);
    tlb_invalidate(pgdir, la);
    if (old != NULL && old != page)
        put_page(old);
    return 0;
}

// 取消单个映射。空表项可以直接跳过，有效项则先清零再扣减引用。
static void page_remove_pte(pde_t *pgdir, uintptr_t la, pte_t *ptep)
{
    if (ptep == NULL || !(*ptep & PTE_V))
        return;

    struct Page *page = pte2page(*ptep);
    *ptep = 0;
    tlb_invalidate(pgdir, la);
    put_page(page);
}

void page_remove(pde_t *pgdir, uintptr_t la)
{
    page_remove_pte(pgdir, la, get_pte(pgdir, la, false));
}

// 取消整个用户区间的映射。首尾必须按页对齐，end 本身不在区间内。
void unmap_range(pde_t *pgdir, uintptr_t start, uintptr_t end)
{
    assert(PGOFF(start) == 0 && PGOFF(end) == 0 && USER_ACCESS(start, end));
    while (start < end)
    {
        pte_t *pte = get_pte(pgdir, start, false);
        if (pte == NULL)
        {
            // 缺少整张末级页表时，直接跳到下一个 2 MiB 边界，不用对 512 个空位置逐个查询。
            start = ROUNDDOWN(start, PTSIZE) + PTSIZE;
            continue;
        }
        page_remove_pte(pgdir, start, pte);
        start += PGSIZE;
    }
}

static void prune_table(pde_t *pgdir, pde_t *entry)
{
    if (!(*entry & PTE_V))
        return;
    pte_t *table = KADDR(PDE_ADDR(*entry));
    // 两个虚拟内存区域可能共用一张页表。只清空其中一段还不够，
    // 要检查全部 512 个表项，确认都无效后才可释放这张表。
    for (size_t i = 0; i < NPTEENTRY; i++)
        if (table[i] & PTE_V)
            return;

    *entry = 0;
    if (pgdir_active(pgdir))
        flush_tlb();
    put_page(kva2page(table));
}

// 先检查末级表是否可释放，走完一张中间表所辖范围后，再检查中间表本身。
void exit_range(pde_t *pgdir, uintptr_t start, uintptr_t end)
{
    assert(PGOFF(start) == 0 && PGOFF(end) == 0 && USER_ACCESS(start, end));
    for (uintptr_t va = ROUNDDOWN(start, PTSIZE); va < end; va += PTSIZE)
    {
        pde_t *root = &pgdir[PDX1(va)];
        if (!(*root & PTE_V))
            continue;
        pde_t *middle = KADDR(PDE_ADDR(*root));
        prune_table(pgdir, &middle[PDX0(va)]);
        if (va + PTSIZE >= end || PDX0(va) == NPDEENTRY - 1)
            prune_table(pgdir, root);
    }
}

// 只刷新当前生效页表中这个虚拟地址的缓存。切换根页表时另有一次整体刷新。
void tlb_invalidate(pde_t *pgdir, uintptr_t la)
{
    if (pgdir_active(pgdir))
        asm volatile("sfence.vma %0, zero" : : "r"(la) : "memory");
}

// 先申请一个物理页，再按给定权限把虚拟地址 la 指向它。
// 若建立映射失败，物理页还没有使用者，必须在这里归还。
struct Page *pgdir_alloc_page(pde_t *pgdir, uintptr_t la, uint32_t perm)
{
    struct Page *page = alloc_page();
    if (page != NULL)
    {
        if (page_insert(pgdir, page, la, perm) != 0)
        {
            free_page(page);
            return NULL;
        }
        // 本实验未启用页面换出。若接入换页管理器，可在映射成功后用 swap_map_swappable 登记。
        page->pra_vaddr = la;
        assert(page_ref(page) == 1);
        // 调试页面置换时可在这里核对物理页下标、关联的虚拟地址和置换链表的前后节点。
    }

    return page;
}

// 调用当前分配器自己的测试，检查分配、释放和空闲计数。
static void check_alloc_page(void)
{
    pmm_manager->check();
    cprintf("check_alloc_page() succeeded!\n");
}

static void check_pgdir(void)
{
    // 本平台的内存起点已经是 2 GiB，npage 包含起点之前的页号偏移。
    // 因此不能把 npage 直接当作可用页数和 KMEMSIZE / PGSIZE 比较。
    size_t nr_free_store;

    nr_free_store = nr_free_pages();

    assert(npage <= KERNTOP / PGSIZE);
    assert(boot_pgdir_va != NULL && (uint32_t)PGOFF(boot_pgdir_va) == 0);
    assert(get_page(boot_pgdir_va, 0x0, NULL) == NULL);

    struct Page *p1, *p2;
    p1 = alloc_page();
    // 先把虚拟地址零映射到 p1，再分别通过查表函数和逐级取下标核对结果。
    assert(page_insert(boot_pgdir_va, p1, 0x0, 0) == 0);

    pte_t *ptep;
    assert((ptep = get_pte(boot_pgdir_va, 0x0, 0)) != NULL);
    assert(pte2page(*ptep) == p1);
    assert(page_ref(p1) == 1);

    pde_t *middle = KADDR(PDE_ADDR(boot_pgdir_va[0]));
    ptep = (pte_t *)KADDR(PDE_ADDR(middle[0])) + 1;
    assert(get_pte(boot_pgdir_va, PGSIZE, 0) == ptep);

    p2 = alloc_page();
    assert(page_insert(boot_pgdir_va, p2, PGSIZE, PTE_U | PTE_W) == 0);
    assert((ptep = get_pte(boot_pgdir_va, PGSIZE, 0)) != NULL);
    assert(*ptep & PTE_U);
    assert(*ptep & PTE_W);
    // 用户权限只属于叶项。Sv39 要求非叶项的用户、已访问和已写入位保持为零，
    // 这里把经过的根表项和中间表项都检查一遍。
    assert((boot_pgdir_va[0] & (PTE_U | PTE_A | PTE_D)) == 0);
    assert((middle[0] & (PTE_U | PTE_A | PTE_D)) == 0);
    assert(page_ref(p2) == 1);

    // 让两个虚拟页都指向 p1。p1 应有两份引用，原来的 p2 应被释放。随后逐一解除映射。
    assert(page_insert(boot_pgdir_va, p1, PGSIZE, 0) == 0);
    assert(page_ref(p1) == 2);
    assert(page_ref(p2) == 0);
    assert((ptep = get_pte(boot_pgdir_va, PGSIZE, 0)) != NULL);
    assert(pte2page(*ptep) == p1);
    assert((*ptep & PTE_U) == 0);

    page_remove(boot_pgdir_va, 0x0);
    assert(page_ref(p1) == 1);
    assert(page_ref(p2) == 0);

    page_remove(boot_pgdir_va, PGSIZE);
    assert(page_ref(p1) == 0);
    assert(page_ref(p2) == 0);

    assert(page_ref(pde2page(boot_pgdir_va[0])) == 1);

    // 数据页的映射已经解除，存放页表的两页内存还要手动归还。先释放下层表，
    // 再释放中间表，最后清掉根表入口并刷新地址转换缓存。空闲页数应当回到测试前。
    free_page(pde2page(middle[0]));
    free_page(pde2page(boot_pgdir_va[0]));
    boot_pgdir_va[0] = 0;
    flush_tlb();

    assert(nr_free_store == nr_free_pages());

    cprintf("check_pgdir() succeeded!\n");
}

static void check_boot_pgdir(void)
{
    size_t nr_free_store;
    nr_free_store = nr_free_pages();

    // 启动汇编用一个 Sv39 根级叶项覆盖整个管理区间。检查起始物理地址、权限和末尾归属。
    pte_t direct = boot_pgdir_va[PDX1(KERNBASE)];
    assert((direct & (PTE_V | PTE_R | PTE_W | PTE_X)) ==
           (PTE_V | PTE_R | PTE_W | PTE_X));
    assert(PTE_ADDR(direct) == DRAM_BASE);
    assert(PDX1((uintptr_t)KADDR(npage * PGSIZE - 1)) == PDX1(KERNBASE));

    assert(boot_pgdir_va[0] == 0);

    struct Page *p;
    p = alloc_page();
    // 将两个相差一页的地址指向同一物理页。在一个地址写字符串，另一个地址应立即读到相同内容。
    assert(page_insert(boot_pgdir_va, p, 0x100, PTE_W | PTE_R) == 0);
    assert(page_ref(p) == 1);
    assert(page_insert(boot_pgdir_va, p, 0x100 + PGSIZE, PTE_W | PTE_R) == 0);
    assert(page_ref(p) == 2);

    const char *str = "ucore: Hello world!!";
    strcpy((void *)0x100, str);
    assert(strcmp((void *)0x100, (void *)(0x100 + PGSIZE)) == 0);

    *(char *)(page2kva(p) + 0x100) = '\0';
    assert(strlen((const char *)0x100) == 0);

    pde_t *pd1 = boot_pgdir_va, *pd0 = page2kva(pde2page(boot_pgdir_va[0]));
    free_page(p);
    free_page(pde2page(pd0[0]));
    free_page(pde2page(pd1[0]));
    boot_pgdir_va[0] = 0;
    flush_tlb();

    assert(nr_free_store == nr_free_pages());

    cprintf("check_boot_pgdir() succeeded!\n");
}

//lab5 function3 2413077 2410824 2413174  复制用户页映射并处理写时复制
int copy_range(pde_t *to, pde_t *from, uintptr_t start, uintptr_t end, bool share)
{
    assert(PGOFF(start) == 0 && PGOFF(end) == 0 && USER_ACCESS(start, end));

    while (start < end)
    {
        pte_t *src = get_pte(from, start, false);
        // 源地址没有对应的末级页表时，整段都可以跳过。
        if (src == NULL)
        {
            start = ROUNDDOWN(start, PTSIZE) + PTSIZE;
            continue;
        }
        if (*src & PTE_V)
        {
            // fork 后代码和原本可写的私有数据页都可能显示为只读。只有后者加上写时复制（COW）标志，
            // 表示第一次写入时可以分离出副本。若尚未写入就再次 fork，必须保留已有的标志。
            uint32_t perm = *src & (PTE_USER | PTE_COW);
            if (!share && (perm & PTE_W))
                perm = (perm & ~PTE_W) | PTE_COW;
            int ret = page_insert(to, pte2page(*src), start, perm);
            if (ret != 0)
                return ret;
            // 子进程映射成功后再取消父进程的写权限，让双方写入时都必须先触发异常。
            if ((*src & PTE_W) && (perm & PTE_COW))
                *src = (*src & ~PTE_W) | PTE_COW;
        }
        start += PGSIZE;
    }
    return 0;
}

// 先把故障地址对齐到页首。只有带 COW 标志的有效用户页才允许恢复写权限，代码页仍不可写。
int resolve_cow(pde_t *pgdir, uintptr_t addr)
{
    uintptr_t va = ROUNDDOWN(addr, PGSIZE);
    if (!USER_ACCESS(va, va + PGSIZE))
        return -E_FAULT;
    pte_t *pte = get_pte(pgdir, va, false);
    if (pte == NULL || (*pte & (PTE_V | PTE_U | PTE_COW)) != (PTE_V | PTE_U | PTE_COW))
        return -E_FAULT;

    struct Page *page = pte2page(*pte);
    uint32_t perm = (*pte & PTE_USER) | PTE_W;
    // 其他进程可能已经退出，或写入时复制了自己的那份。只剩一个引用就能直接恢复可写，
    // 不必再搬运整页数据。
    if (page_ref(page) == 1)
        return page_insert(pgdir, page, va, perm);

    // 仍有多个使用者时，先申请一页并复制旧内容，再只替换当前地址空间中的映射。
    struct Page *copy = alloc_page();
    if (copy == NULL)
        return -E_NO_MEM;
    memcpy(page2kva(copy), page2kva(page), PGSIZE);
    int ret = page_insert(pgdir, copy, va, perm);
    if (ret != 0)
        free_page(copy);
    return ret;
}

// 递归清理用户页表。上层条目指向下一张表，要先清理它的孩子。末级条目指向数据页，直接减少引用。
static void free_user_table(pde_t *table, unsigned level, unsigned entries)
{
    for (unsigned i = 0; i < entries; i++)
    {
        pte_t entry = table[i];
        if (!(entry & PTE_V))
            continue;
        table[i] = 0;
        struct Page *page = pte2page(entry);
        if (level != 0)
            free_user_table(page2kva(page), level - 1, NPTEENTRY);
        put_page(page);
    }
}

void free_user_pgdir(pde_t *pgdir)
{
    // 整个地址空间退出时，调用方已切走根页表。只走实际存在的用户分支，创建中途失败也能这样清理。
    // 高位的内核映射由所有进程共享，不能随一个进程一起释放。
    assert(!pgdir_active(pgdir));
    free_user_table(pgdir, 2, USERTOP / PDSIZE);
}
