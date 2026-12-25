#include <pmm.h>
#include <list.h>
#include <default_pmm.h>

//lab2 function2-2 2413077 2410824 2413174  最佳适应物理页分配器
free_area_t free_area;

#define free_list (free_area.free_list)
#define nr_free (free_area.nr_free)

// 空闲块按地址排序，每个块只把第一页的描述符挂进链表，property 记录块的总页数。
static void
best_fit_init(void) {
    list_init(&free_list);
    nr_free = 0;
}

static void
best_fit_free_pages(struct Page *base, size_t n) {
    // 要归还的区间必须非空且完整落在描述符数组内。先检查起点，再用剩余长度检查页数。
    assert(n > 0);
    assert(base >= pages && base < pages + (npage - nbase));
    assert(n <= (size_t)(pages + (npage - nbase) - base));

    // 找到右边最近的空闲块，再回退一个节点得到左邻居。两侧都不能和归还区间重叠。
    list_entry_t *next = list_next(&free_list);
    while (next != &free_list && le2page(next, page_link) < base) {
        next = list_next(next);
    }
    list_entry_t *prev = list_prev(next);
    if (prev != &free_list) {
        struct Page *p = le2page(prev, page_link);
        assert(p + p->property <= base);
    }
    if (next != &free_list) {
        assert(base + n <= le2page(next, page_link));
    }
    // 逐页清理旧记录，然后只在首页写入整个块的长度，并把它加入链表。
    for (struct Page *p = base; p < base + n; p++) {
        assert(!PageReserved(p) && !PageProperty(p));
        p->flags = 0;
        p->property = 0;
        set_page_ref(p, 0);
    }
    base->property = n;
    SetPageProperty(base);
    list_add_before(next, &base->page_link);
    nr_free += n;

    // 左邻居的起点加长度若刚好等于 base，两块就能合成一块，合并后的起点随之左移。
    if (prev != &free_list) {
        struct Page *p = le2page(prev, page_link);
        if (p + p->property == base) {
            p->property += base->property;
            ClearPageProperty(base);
            base->property = 0;
            list_del_init(&base->page_link);
            base = p;
        }
    }
    // 再检查右边。例如两侧各空闲一页，中间一页归还后就能申请连续三页。
    // 合并只改变块数，页数已经在插入时加过了。
    if (next != &free_list) {
        struct Page *p = le2page(next, page_link);
        if (base + base->property == p) {
            base->property += p->property;
            ClearPageProperty(p);
            p->property = 0;
            list_del_init(&p->page_link);
        }
    }
}

static void
best_fit_init_memmap(struct Page *base, size_t n) {
    assert(n > 0);
    // 启动时所有页最初都标为保留。这里只解除已经确认能分配的那段内存的保留状态。
    for (struct Page *p = base; p < base + n; p++) {
        assert(PageReserved(p));
        p->flags = 0;
        p->property = 0;
        set_page_ref(p, 0);
    }
    // 初始化和日常释放都要按地址插入并合并相邻块，因此共用同一个释放函数。
    best_fit_free_pages(base, n);
}

// 最佳适应会挑能装下请求的最小空闲块。例如要 3 页，遇到 8、4、6 页的块就选 4 页。
// 遇到刚好 3 页就可以提前停止，因为不可能再找到更合适的块。
static struct Page *
best_fit_alloc_pages(size_t n) {
    assert(n > 0);
    if (n > nr_free) {
        return NULL;
    }
    struct Page *best = NULL;
    for (list_entry_t *le = list_next(&free_list); le != &free_list; le = list_next(le)) {
        struct Page *p = le2page(le, page_link);
        if (p->property >= n && (best == NULL || p->property < best->property)) {
            best = p;
        }
        if (best != NULL && best->property == n) {
            break;
        }
    }
    // 总页数足够也可能因为分散在多个小块里而失败，这就是外部碎片。
    if (best == NULL) {
        return NULL;
    }
    // 从选中块的前端分出 n 页。若有剩余，把新的首页接在原节点后，再摘掉旧首页。
    if (best->property > n) {
        struct Page *remainder = best + n;
        remainder->property = best->property - n;
        SetPageProperty(remainder);
        list_add_after(&best->page_link, &remainder->page_link);
    }
    list_del_init(&best->page_link);
    ClearPageProperty(best);
    best->property = 0;
    nr_free -= n;
    return best;
}

static size_t
best_fit_nr_free_pages(void) {
    return nr_free;
}

// 先申请三页，检查它们互不相同、尚未建立映射且没有超出物理内存范围。
static void
basic_check(void)
{
    struct Page *p0, *p1, *p2;
    p0 = p1 = p2 = NULL;
    assert((p0 = alloc_page()) != NULL);
    assert((p1 = alloc_page()) != NULL);
    assert((p2 = alloc_page()) != NULL);

    assert(p0 != p1 && p0 != p2 && p1 != p2);
    assert(page_ref(p0) == 0 && page_ref(p1) == 0 && page_ref(p2) == 0);

    assert(page2pa(p0) < npage * PGSIZE);
    assert(page2pa(p1) < npage * PGSIZE);
    assert(page2pa(p2) < npage * PGSIZE);

    // 暂存原空闲表和计数，隔离出只含这三页的小环境，方便验证用尽和归还后的行为。
    list_entry_t free_list_store = free_list;
    list_init(&free_list);
    assert(list_empty(&free_list));

    unsigned int nr_free_store = nr_free;
    nr_free = 0;

    assert(alloc_page() == NULL);

    free_page(p0);
    free_page(p1);
    free_page(p2);
    assert(nr_free == 3);

    assert((p0 = alloc_page()) != NULL);
    assert((p1 = alloc_page()) != NULL);
    assert((p2 = alloc_page()) != NULL);

    assert(alloc_page() == NULL);

    free_page(p0);
    assert(!list_empty(&free_list));

    struct Page *p;
    // 小环境里现在只剩 p0 可用，再申请一页就应该恰好拿回 p0。
    assert((p = alloc_page()) == p0);
    assert(alloc_page() == NULL);

    assert(nr_free == 0);
    // 先恢复真正的空闲表和计数，再把三页还给它，避免测试结束时有页面失踪。
    free_list = free_list_store;
    nr_free = nr_free_store;

    free_page(p);
    free_page(p1);
    free_page(p2);
}

// 实验二保留的分配器自检。课程要求保留 basic_check 和 default_check 的测试逻辑。
// 本分支实际注册的是最佳适应算法，下面还会检查连续页的拆分与合并。
static void
default_check(void)
{
    int count = 0, total = 0;
    list_entry_t *le = &free_list;
    // 先核对链表各块长度的总和，再记住测试前的块数和页数，便于最后核对。
    while ((le = list_next(le)) != &free_list)
    {
        struct Page *p = le2page(le, page_link);
        assert(PageProperty(p));
        count++, total += p->property;
    }
    assert(total == nr_free_pages());

    basic_check();

    struct Page *p0 = alloc_pages(5), *p1, *p2;
    assert(p0 != NULL);
    assert(!PageProperty(p0));

    list_entry_t free_list_store = free_list;
    list_init(&free_list);
    assert(list_empty(&free_list));
    assert(alloc_page() == NULL);

    unsigned int nr_free_store = nr_free;
    nr_free = 0;

    // 单独考察五页。只归还末尾三页时，申请四页必须失败，申请三页应刚好取走这一整块。
    free_pages(p0 + 2, 3);
    assert(alloc_pages(4) == NULL);
    assert(PageProperty(p0 + 2) && p0[2].property == 3);
    assert((p1 = alloc_pages(3)) != NULL);
    assert(alloc_page() == NULL);
    assert(p0 + 2 == p1);

    // 留住第二页 p2，让一页和三页两个空闲块隔开，检查分配器能否选出合适的块。
    p2 = p0 + 1;
    free_page(p0);
    free_pages(p1, 3);
    assert(PageProperty(p0) && p0->property == 1);
    assert(PageProperty(p1) && p1->property == 3);

    assert((p0 = alloc_page()) == p2 - 1);
    free_page(p0);
    assert((p0 = alloc_pages(2)) == p2 + 1);

    // 先归还取走的两页，再归还中间的 p2。左右两边应重新合成一个五页块。
    free_pages(p0, 2);
    free_page(p2);

    assert((p0 = alloc_pages(5)) != NULL);
    assert(alloc_page() == NULL);

    assert(nr_free == 0);
    nr_free = nr_free_store;

    free_list = free_list_store;
    free_pages(p0, 5);

    // 遍历恢复后的链表，从最初的统计中逐项扣减。两者都回到零才说明没有丢块或丢页。
    le = &free_list;
    while ((le = list_next(le)) != &free_list)
    {
        struct Page *p = le2page(le, page_link);
        count--, total -= p->property;
    }
    assert(count == 0);
    assert(total == 0);
}

// 把本文件的实现登记到公共接口，其他模块通过 pmm_manager 调用。
const struct pmm_manager default_pmm_manager = {
    .name = "default_pmm_manager",
    .init = best_fit_init,
    .init_memmap = best_fit_init_memmap,
    .alloc_pages = best_fit_alloc_pages,
    .free_pages = best_fit_free_pages,
    .nr_free_pages = best_fit_nr_free_pages,
    .check = default_check,
};
