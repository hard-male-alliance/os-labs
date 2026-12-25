#ifndef __LIBS_LIST_H__
#define __LIBS_LIST_H__

#ifndef __ASSEMBLER__

#include <defs.h>

// 双向循环链表。每个节点都有指向前后邻居的指针，最后一个节点再连到表头。
// 例如从表头依次走到 A、B，再下一步就回到表头。表头只作标记，不存放实际进程。
// 链表节点可以直接放在进程等结构体里。带双下划线的内部函数适合已经知道相邻节点时使用。

struct list_entry {
    struct list_entry *prev, *next;
};

typedef struct list_entry list_entry_t;

static inline void list_init(list_entry_t *elm) __attribute__((always_inline));
static inline void list_add(list_entry_t *listelm, list_entry_t *elm) __attribute__((always_inline));
static inline void list_add_before(list_entry_t *listelm, list_entry_t *elm) __attribute__((always_inline));
static inline void list_add_after(list_entry_t *listelm, list_entry_t *elm) __attribute__((always_inline));
static inline void list_del(list_entry_t *listelm) __attribute__((always_inline));
static inline void list_del_init(list_entry_t *listelm) __attribute__((always_inline));
static inline bool list_empty(list_entry_t *list) __attribute__((always_inline));
static inline list_entry_t *list_next(list_entry_t *listelm) __attribute__((always_inline));
static inline list_entry_t *list_prev(list_entry_t *listelm) __attribute__((always_inline));

static inline void __list_add(list_entry_t *elm, list_entry_t *prev, list_entry_t *next) __attribute__((always_inline));
static inline void __list_del(list_entry_t *prev, list_entry_t *next) __attribute__((always_inline));

// 初始化空表或尚未入队的节点。两个方向都指向自己，不必用空指针单独处理首尾。
static inline void
list_init(list_entry_t *elm) {
    elm->prev = elm->next = elm;
}

// 默认把新节点 elm 插到已有节点 listelm 后面。若传入的是表头，新节点就是第一个元素。
static inline void
list_add(list_entry_t *listelm, list_entry_t *elm) {
    list_add_after(listelm, elm);
}

// 在 listelm 前面插入 elm。循环链表中表头的前一位就是队尾，轮转调度据此追加进程。
static inline void
list_add_before(list_entry_t *listelm, list_entry_t *elm) {
    __list_add(elm, listelm->prev, listelm);
}

// 在 listelm 后面插入 elm。先找出原来的后继，再将新节点接在这两个邻居之间。
static inline void
list_add_after(list_entry_t *listelm, list_entry_t *elm) {
    __list_add(elm, listelm, listelm->next);
}

// 删除时只让前后邻居互相连接，原节点里还留着旧指针。此时不能靠 list_empty 判断它是否已离队。
static inline void
list_del(list_entry_t *listelm) {
    __list_del(listelm->prev, listelm->next);
}

// 先摘下节点再让它指向自己。这样 list_empty 会返回真，下一次入队可以检查它没有重复排队。
static inline void
list_del_init(list_entry_t *listelm) {
    list_del(listelm);
    list_init(listelm);
}

// 如果从表头出发一步就回到表头，说明没有数据节点。
static inline bool
list_empty(list_entry_t *list) {
    return list->next == list;
}

// 沿 next 找后继。从最后一个元素再走一步会得到表头，遍历时据此结束。
static inline list_entry_t *
list_next(list_entry_t *listelm) {
    return listelm->next;
}

// 沿 prev 找前驱。传入非空链表的表头就能直接得到最后一个元素。
static inline list_entry_t *
list_prev(list_entry_t *listelm) {
    return listelm->prev;
}

// 已知 prev 和 next 相邻，在中间插入 elm。先让两侧都指向新节点，再让新节点指回两侧。
// 这几次写入之间链表尚不完整，共享链表的调用者需要保护整个修改过程。
static inline void
__list_add(list_entry_t *elm, list_entry_t *prev, list_entry_t *next) {
    prev->next = next->prev = elm;
    elm->next = next;
    elm->prev = prev;
}

// 要去掉中间节点，只要让 prev 的后继改成 next，让 next 的前驱改成 prev。这里只改连接，不释放内存。
static inline void
__list_del(list_entry_t *prev, list_entry_t *next) {
    prev->next = next;
    next->prev = prev;
}

#endif  /* 仅供 C 代码使用的定义结束 */

#endif  /* 头文件保护结束，宏名为 __LIBS_LIST_H__ */

