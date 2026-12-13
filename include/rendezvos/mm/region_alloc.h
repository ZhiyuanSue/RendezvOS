#ifndef _RENDEZVOS_REGION_ALLOC_H_
#define _RENDEZVOS_REGION_ALLOC_H_

#include <common/dsa/list.h>
#include <common/mm.h>
#include <common/types.h>
#include <rendezvos/error.h>

/**
 * range allocator framework with first/next/best/worst fit algorithm.
 */

struct region_node {
        struct list_entry node;
        struct region reg;
};

struct region_allocator {
        struct list_entry free_list;
        /** Pick a free region with enough @c len; may update @c last_access. */
        struct region_node *(*select)(struct region_allocator *allocator, u64 len);
        /** Next-fit search position. */
        struct list_entry *last_access;
        struct region_node *(*node_alloc)(void);
        void (*node_free)(struct region_node *node);
};

typedef struct region_node *(*region_select_fn)(struct region_allocator *allocator,
                                               u64 len);

extern struct region_node *region_alloc_first_fit(struct region_allocator *allocator,
                                                 u64 len);
extern struct region_node *region_alloc_next_fit(struct region_allocator *allocator,
                                                u64 len);
extern struct region_node *region_alloc_best_fit(struct region_allocator *allocator,
                                                u64 len);
extern struct region_node *region_alloc_worst_fit(struct region_allocator *allocator,
                                                 u64 len);

/**
 * @brief Initialize an allocator. Should choose one range and give a select way.
 */
error_t region_allocator_init(struct region_allocator *allocator,
                              region_select_fn select, u64 addr, u64 len,
                              struct region_node *(*node_alloc)(void),
                              void (*node_free)(struct region_node *));

error_t region_allocator_alloc(struct region_allocator *allocator, u64 len,
                               u64 *out_start);

/**
 * @brief Return [ @p addr, @p addr+ @p len ) to the free list.
 */
error_t region_allocator_free(struct region_allocator *allocator, u64 addr, u64 len);

#endif /* _RENDEZVOS_REGION_ALLOC_H_ */
