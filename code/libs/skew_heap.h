#ifndef __LIBS_SKEW_HEAP_H__
#define __LIBS_SKEW_HEAP_H__

// 斜堆是一种二叉树，每个节点都排在自己的孩子之前，所以根就是最优先的节点。
// 这里的“堆”是用来选进程的数据结构，和分配动态内存时说的堆含义不同。
struct skew_heap_entry {
     struct skew_heap_entry *parent, *left, *right;
};

typedef struct skew_heap_entry skew_heap_entry_t;

// 比较函数由使用者提供。若 a 应排在 b 前面，必须返回 -1。
typedef int(*compare_f)(void *a, void *b);

static inline void skew_heap_init(skew_heap_entry_t *a) __attribute__((always_inline));
static inline skew_heap_entry_t *skew_heap_merge(
     skew_heap_entry_t *a, skew_heap_entry_t *b,
     compare_f comp);
static inline skew_heap_entry_t *skew_heap_insert(
     skew_heap_entry_t *a, skew_heap_entry_t *b,
     compare_f comp) __attribute__((always_inline));
static inline skew_heap_entry_t *skew_heap_remove(
     skew_heap_entry_t *a, skew_heap_entry_t *b,
     compare_f comp) __attribute__((always_inline));

// 清空三条链接后，这个节点单独就能构成一棵树。
static inline void
skew_heap_init(skew_heap_entry_t *a)
{
     a->left = a->right = a->parent = NULL;
}

static inline skew_heap_entry_t *
skew_heap_merge(skew_heap_entry_t *a, skew_heap_entry_t *b,
                compare_f comp)
{
    // 合并多次的平均代价按对数增长，但某一次沿右孩子走下去，仍可能经过全部节点。
    // 递归每深入一层就要占用栈，可能用光两页内核栈，因此从上往下循环拼接。
    // link 是“下一处要填的指针”的地址，最初要填的是整棵树的根，随后要填的是左孩子。
    skew_heap_entry_t *root, **link = &root, *parent = NULL;
    while (a && b)
    {
        skew_heap_entry_t *winner;
        // 从两棵树中选出靠前的根，先记住它原来的右子树，留到下一轮继续合并。
        if (comp(a, b) == -1)
        {
            winner = a;
            a = a->right;
        }
        else
        {
            winner = b;
            b = b->right;
        }
        // 把胜者接到新树上。原左子树移到右边，父节点没变，左边留给下一轮的胜者。
        *link = winner;
        winner->parent = parent;
        winner->right = winner->left;
        parent = winner;
        link = &winner->left;
    }
    // 一棵树用完后，另一棵树可以整体接上，只需修正它根节点的父指针。
    *link = a ? a : b;
    if (*link)
        (*link)->parent = parent;
    return root;
}

// 插入等价于把原堆与只含新节点的小堆合并。
static inline skew_heap_entry_t *
skew_heap_insert(skew_heap_entry_t *a, skew_heap_entry_t *b,
                 compare_f comp)
{
     skew_heap_init(b);
     return skew_heap_merge(a, b, comp);
}

// 删除 b 时让它的两个子堆合并来填空。若 b 有父节点，只改父节点相应的孩子，
// 原来的根 a 不变。若删的就是根，则用合并结果作新根，两边都空时结果也是空。
static inline skew_heap_entry_t *
skew_heap_remove(skew_heap_entry_t *a, skew_heap_entry_t *b,
                 compare_f comp)
{
     skew_heap_entry_t *p   = b->parent;
     skew_heap_entry_t *rep = skew_heap_merge(b->left, b->right, comp);
     if (rep) rep->parent = p;
     
     if (p)
     {
          if (p->left == b)
               p->left = rep;
          else p->right = rep;
          return a;
     }
     else return rep;
}

#endif  /* 头文件保护结束，宏名为 __LIBS_SKEW_HEAP_H__ */
