#include <common/stddef.h>
#include <rendezvos/mm/region_alloc.h>

/* --- placement policies --- */

struct region_node *region_alloc_first_fit(struct region_allocator *allocator,
                                           u64 len)
{
        struct list_entry *pos;

        list_for_each(pos, &allocator->free_list)
        {
                struct region_node *node =
                        container_of(pos, struct region_node, node);

                if (node->reg.len >= len)
                        return node;
        }
        return NULL;
}

struct region_node *region_alloc_next_fit(struct region_allocator *allocator,
                                          u64 len)
{
        struct list_entry *start;
        struct list_entry *pos;

        if (list_empty(&allocator->free_list))
                return NULL;

        if (!allocator->last_access
            || allocator->last_access == &allocator->free_list)
                allocator->last_access = allocator->free_list.next;

        start = allocator->last_access;
        pos = start;
        do {
                struct region_node *node =
                        container_of(pos, struct region_node, node);

                if (node->reg.len >= len) {
                        allocator->last_access = pos->next;
                        if (allocator->last_access == &allocator->free_list)
                                allocator->last_access =
                                        allocator->free_list.next;
                        return node;
                }
                pos = pos->next;
                if (pos == &allocator->free_list)
                        pos = allocator->free_list.next;
        } while (pos != start);

        return NULL;
}

struct region_node *region_alloc_best_fit(struct region_allocator *allocator,
                                          u64 len)
{
        struct list_entry *pos;
        struct region_node *chosen = NULL;

        list_for_each(pos, &allocator->free_list)
        {
                struct region_node *node =
                        container_of(pos, struct region_node, node);

                if (node->reg.len < len)
                        continue;
                if (!chosen || node->reg.len < chosen->reg.len)
                        chosen = node;
        }
        return chosen;
}

struct region_node *region_alloc_worst_fit(struct region_allocator *allocator,
                                           u64 len)
{
        struct list_entry *pos;
        struct region_node *chosen = NULL;

        list_for_each(pos, &allocator->free_list)
        {
                struct region_node *node =
                        container_of(pos, struct region_node, node);

                if (node->reg.len < len)
                        continue;
                if (!chosen || node->reg.len > chosen->reg.len)
                        chosen = node;
        }
        return chosen;
}

/* --- allocator framework --- */

error_t region_allocator_init(struct region_allocator *allocator,
                              region_select_fn select, u64 addr, u64 len,
                              struct region_node *(*node_alloc)(void),
                              void (*node_free)(struct region_node *))
{
        struct region seed;
        struct region_node *node;

        region_set(&seed, addr, len);
        if (!allocator || !select || !node_alloc || !node_free || !len)
                return -E_IN_PARAM;
        if (region_overflow(&seed))
                return -E_IN_PARAM;

        node = node_alloc();
        if (!node)
                return -E_REND_NO_MEM;

        INIT_LIST_HEAD(&allocator->free_list);
        INIT_LIST_HEAD(&node->node);
        node->reg = seed;
        list_add_tail(&node->node, &allocator->free_list);

        allocator->select = select;
        allocator->last_access = &allocator->free_list;
        allocator->node_alloc = node_alloc;
        allocator->node_free = node_free;
        return REND_SUCCESS;
}

error_t region_allocator_alloc(struct region_allocator *allocator, u64 len,
                               u64 *out_start)
{
        if (!allocator || !allocator->select || !len || !out_start)
                return -E_IN_PARAM;

        struct region_node *chosen = allocator->select(allocator, len);
        if (!chosen)
                return -E_REND_NO_MEM;

        *out_start = chosen->reg.addr;
        if (chosen->reg.len == len) {
                if (allocator->last_access == &chosen->node)
                        allocator->last_access = chosen->node.next;
                list_del(&chosen->node);
                allocator->node_free(chosen);
                return REND_SUCCESS;
        }

        region_set(&chosen->reg, chosen->reg.addr + len, chosen->reg.len - len);
        return REND_SUCCESS;
}

error_t region_allocator_free(struct region_allocator *allocator, u64 addr,
                              u64 len)
{
        struct list_entry *pos;
        struct region_node *prev = NULL;
        struct region_node *next = NULL;
        struct region freed;

        region_set(&freed, addr, len);
        if (!allocator || !allocator->node_alloc || !allocator->node_free)
                return -E_IN_PARAM;
        if (!len)
                return REND_SUCCESS;
        if (region_overflow(&freed))
                return -E_IN_PARAM;

        list_for_each(pos, &allocator->free_list)
        {
                struct region_node *cur =
                        container_of(pos, struct region_node, node);

                if (cur->reg.addr >= freed.addr)
                        break;
        }
        if (pos != &allocator->free_list)
                next = container_of(pos, struct region_node, node);
        if (pos->prev != &allocator->free_list)
                prev = container_of(pos->prev, struct region_node, node);

        if (prev && region_overlap(&prev->reg, &freed))
                return -E_IN_PARAM;
        if (next && region_overlap(&freed, &next->reg))
                return -E_IN_PARAM;

        bool join_prev = prev && region_left_adjacent(&prev->reg, &freed);
        bool join_next = next && region_left_adjacent(&freed, &next->reg);

        /* Isolated hole: insert a new free-list node. */
        if (!join_prev && !join_next) {
                struct region_node *node = allocator->node_alloc();
                if (!node)
                        return -E_REND_NO_MEM;
                INIT_LIST_HEAD(&node->node);
                node->reg = freed;
                __list_add(&node->node, pos->prev, pos);
                return REND_SUCCESS;
        }

        /* At least one neighbor joins, grow next first, then maybe fold prev.
         */
        if (join_next) {
                region_set(&next->reg, freed.addr, freed.len + next->reg.len);
        }
        if (join_prev) {
                if (join_next) {
                        region_set(&next->reg,
                                   prev->reg.addr,
                                   prev->reg.len + next->reg.len);
                        if (allocator->last_access == &prev->node)
                                allocator->last_access = prev->node.next;
                        list_del(&prev->node);
                        allocator->node_free(prev);
                } else {
                        region_set(&prev->reg,
                                   prev->reg.addr,
                                   prev->reg.len + freed.len);
                }
        }
        return REND_SUCCESS;
}
