#include <defs.h>
#include <list.h>
#include <memlayout.h>
#include <assert.h>
#include <kmalloc.h>
#include <sync.h>
#include <pmm.h>
#include <stdio.h>

/*
 * 简单块链表分配器（SLOB），原作者 Matt Mackall <mpm@selenic.com>，2003 年 12 月 30 日。
 * 整页分配适合页表和栈，但给每个小对象都分一整页会浪费空间。这里把页切成小块，
 * 用一条循环单链表管理空闲块，从上次停下的位置继续找第一个够大的块。
 * 例如两个小对象可以共用一页，先释放一个时只归还小块，整页都空了再退给物理页分配器。
 * 小块以一个 slob_t 的大小为单位，前面留一个块头来记录长度。大块直接申请连续物理页，
 * 大小和起点另记在 bigblocks 链表中。因此调用 kfree 时只需要原来的指针，无需再传长度。
 */

// 本实验只有一个硬件线程。下面的锁操作用保存和恢复本地中断状态保护链表。
#define spin_lock_irqsave(l, f) local_intr_save(f)
#define spin_unlock_irqrestore(l, f) local_intr_restore(f)
typedef unsigned int gfp_t;
#ifndef PAGE_SIZE
#define PAGE_SIZE PGSIZE
#endif

#ifndef L1_CACHE_BYTES
#define L1_CACHE_BYTES 64
#endif

// 向上对齐到指定边界。对齐大小须为 2 的幂，才可以用掩码清除低位。
#ifndef ALIGN
#define ALIGN(addr, size) (((addr) + (size) - 1) & (~((size) - 1)))
#endif

// 空闲块的开头存放长度和下一块的位置。units 的单位是整个结构体的大小，不能直接当字节数用。
struct slob_block
{
	int units;
	struct slob_block *next;
};
typedef struct slob_block slob_t;

// 先加一个单位减一再整除，实现向上取整。即使最后一个单位只用到一个字节，也要占下它。
#define SLOB_UNIT sizeof(slob_t)
#define SLOB_UNITS(size) (((size) + SLOB_UNIT - 1) / SLOB_UNIT)
#define SLOB_ALIGN L1_CACHE_BYTES

// 大块用单独的记录保存连续页的起点和阶数 order。阶数 0、1、2 分别对应 1、2、4 页。
struct bigblock
{
	int order;
	void *pages;
	struct bigblock *next;
};
typedef struct bigblock bigblock_t;

// arena 是常驻的链表起点，初始指向自身。slobfree 记住下一次从哪里继续找。
static slob_t arena = {.next = &arena, .units = 1};
static slob_t *slobfree = &arena;
static bigblock_t *bigblocks;
static size_t allocated_bytes;

// 从物理页分配器取连续页，再把首页描述符换算成内核能直接使用的地址。
static void *__slob_get_free_pages(gfp_t gfp, int order)
{
	struct Page *page = alloc_pages(1 << order);
	if (!page)
		return NULL;
	return page2kva(page);
}

#define __slob_get_free_page(gfp) __slob_get_free_pages(gfp, 0)

static inline void __slob_free_pages(unsigned long kva, int order)
{
	free_pages(kva2page((void *)kva), 1 << order);
}

static void slob_free(void *b, int size, bool release);

static void *slob_alloc(size_t size, gfp_t gfp, int align)
{
	assert((size + SLOB_UNIT) < PAGE_SIZE);

	slob_t *prev, *cur, *aligned = 0;
	int delta = 0, units = SLOB_UNITS(size);
	unsigned long flags;

	spin_lock_irqsave(&slob_lock, flags);
	prev = slobfree;
	// 遍历空闲块。若调用者要求地址对齐，delta 表示块首到对齐位置之间要空出多少个单位。
	for (cur = prev->next;; prev = cur, cur = cur->next)
	{
		if (align)
		{
			aligned = (slob_t *)ALIGN((unsigned long)cur, align);
			delta = aligned - cur;
		}
		if (cur->units >= units + delta)
		{  /* 可用长度必须同时容纳前面的空隙和申请的部分 */
			if (delta)
			{  /* 对齐后前面还有空隙，拆出来继续留在空闲链表中 */
				aligned->units = cur->units - delta;
				aligned->next = cur->next;
				cur->next = aligned;
				cur->units = delta;
				prev = cur;
				cur = aligned;
			}

			if (cur->units == units)  /* 大小刚好相等 */
				prev->next = cur->next;  /* 从空闲链表摘下整块 */
			else
			{  /* 拆出所需部分，把剩下的尾部接回空闲链表 */
				prev->next = cur + units;
				prev->next->units = cur->units - units;
				prev->next->next = cur->next;
				cur->units = units;
			}

			slobfree = prev;
			allocated_bytes += units * SLOB_UNIT;
			spin_unlock_irqrestore(&slob_lock, flags);
			return cur;
		}
		// 绕了一圈还没找到，就先恢复中断状态，申请一整页加入空闲链表，再从新位置继续尝试。
		if (cur == slobfree)
		{
			spin_unlock_irqrestore(&slob_lock, flags);

			cur = (slob_t *)__slob_get_free_page(gfp);
			if (!cur)
				return 0;

			slob_free(cur, PAGE_SIZE, false);
			spin_lock_irqsave(&slob_lock, flags);
			cur = slobfree;
		}
	}
}

// 将两个地址都向下取整到页首。只有页首相同的小块才可以合并，便于整页回收。
static bool slob_same_page(slob_t *a, slob_t *b)
{
	return ROUNDDOWN((uintptr_t)a, PAGE_SIZE) == ROUNDDOWN((uintptr_t)b, PAGE_SIZE);
}

static void slob_free(void *block, int size, bool release)
{
	slob_t *cur, *b = (slob_t *)block;
	unsigned long flags;

	if (!block)
		return;

	// 加入新页时调用者给出长度。释放已分配的小块时，长度已经记在块头里。
	if (size)
		b->units = SLOB_UNITS(size);

	// 找到按地址插回的位置。循环链表从最大地址绕回最小地址的那一段要单独判断。
	spin_lock_irqsave(&slob_lock, flags);
	if (release)
		allocated_bytes -= b->units * SLOB_UNIT;
	for (cur = slobfree; !(b > cur && b < cur->next); cur = cur->next)
		if (cur >= cur->next && (b > cur || b < cur->next))
			break;

	// 先尝试与同页且紧挨着的后一块合并，再尝试和前一块合并，避免留下很多零碎空隙。
	if (slob_same_page(b, cur->next) && b + b->units == cur->next)
	{
		b->units += cur->next->units;
		b->next = cur->next->next;
	}
	else
		b->next = cur->next;

	if (slob_same_page(cur, b) && cur + cur->units == b)
	{
		cur->units += b->units;
		cur->next = b->next;
		b = cur;
	}
	else
		cur->next = b;

	slobfree = cur;
	// 如果合并后凑齐整页，先从小块链表中移除，再把这页交还物理页分配器。
	// 刚为扩容加进来的空页不能立即归还，因此还要检查 release。
	if (release && b->units == PAGE_SIZE / SLOB_UNIT)
	{
		while (cur->next != b)
			cur = cur->next;
		cur->next = b->next;
		slobfree = cur;
		__slob_free_pages((uintptr_t)b, 0);
	}

	spin_unlock_irqrestore(&slob_lock, flags);
}

void slob_init(void)
{
	cprintf("use SLOB allocator\n");
}

inline void
kmalloc_init(void)
{
	slob_init();
	cprintf("kmalloc_init() succeeded!\n");
}

// 读取分配总量时暂时关中断，保证取得的数字来自一次完整更新之后。
size_t kallocated(void)
{
	bool intr_flag;
	local_intr_save(intr_flag);
	size_t bytes = allocated_bytes;
	local_intr_restore(intr_flag);
	return bytes;
}

// 每次右移一位相当于整除 2。记录缩到一页范围所需的次数，供下方选择连续页的阶数。
static int find_order(int size)
{
	int order = 0;
	for (; size > 4096; size >>= 1)
		order++;
	return order;
}

static void *__kmalloc(size_t size, gfp_t gfp)
{
	slob_t *m;
	bigblock_t *bb;
	unsigned long flags;

	// 小对象多申请一个单位存放块头。返回 m 后面的位置，调用者就不会覆盖管理信息。
	if (size < PAGE_SIZE - SLOB_UNIT)
	{
		m = slob_alloc(size + SLOB_UNIT, gfp, 0);
		return m ? (void *)(m + 1) : 0;
	}

	// 大对象先申请管理记录，再按阶数取连续页。成功后把记录接到大块链表表头。
	bb = slob_alloc(sizeof(bigblock_t), gfp, 0);
	if (!bb)
		return 0;

	bb->order = find_order(size);
	bb->pages = (void *)__slob_get_free_pages(gfp, bb->order);

	if (bb->pages)
	{
		spin_lock_irqsave(&block_lock, flags);
		bb->next = bigblocks;
		bigblocks = bb;
		allocated_bytes += (size_t)PAGE_SIZE << bb->order;
		spin_unlock_irqrestore(&block_lock, flags);
		return bb->pages;
	}

	// 若申请连续页失败，管理记录也用不上了，要一起归还。
	slob_free(bb, sizeof(bigblock_t), true);
	return 0;
}

void *
kmalloc(size_t size)
{
	return __kmalloc(size, 0);
}

void kfree(void *block)
{
	bigblock_t *bb, **last = &bigblocks;
	unsigned long flags;

	if (!block)
		return;

	if (!((unsigned long)block & (PAGE_SIZE - 1)))
	{
		// 页对齐的地址可能属于大块。到大块链表中核对，找到才按整页释放。
		spin_lock_irqsave(&block_lock, flags);
		for (bb = bigblocks; bb; last = &bb->next, bb = bb->next)
		{
			if (bb->pages == block)
			{
				// last 指向“当前节点的入口指针”。改写它就能跳过当前节点，删除表头也无需另设分支。
				*last = bb->next;
				allocated_bytes -= (size_t)PAGE_SIZE << bb->order;
				spin_unlock_irqrestore(&block_lock, flags);
				__slob_free_pages((unsigned long)block, bb->order);
				slob_free(bb, sizeof(bigblock_t), true);
				return;
			}
		}
		spin_unlock_irqrestore(&block_lock, flags);
	}

	// 小块返回给调用者时跳过了块头，现在退回一个单位就能找回长度。
	slob_free((slob_t *)block - 1, 0, true);
	return;
}

// 查询分配时实际占用的大小。大块按整页算，小块按包含块头的单位数算。
unsigned int ksize(const void *block)
{
	bigblock_t *bb;
	unsigned long flags;

	if (!block)
		return 0;

	if (!((unsigned long)block & (PAGE_SIZE - 1)))
	{
		spin_lock_irqsave(&block_lock, flags);
		for (bb = bigblocks; bb; bb = bb->next)
			if (bb->pages == block)
			{
				spin_unlock_irqrestore(&slob_lock, flags);
				return PAGE_SIZE << bb->order;
			}
		spin_unlock_irqrestore(&block_lock, flags);
	}

	return ((slob_t *)block - 1)->units * SLOB_UNIT;
}
