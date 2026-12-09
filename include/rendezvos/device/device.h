#ifndef _RENDEZVOS_DEVICE_H_
#define _RENDEZVOS_DEVICE_H_

#include <common/bit.h>
#include <common/dsa/tree.h>
#include <common/types.h>
#include "dev_res.h"

struct device_node {
        struct tree_node node;
#define DEV_FLAG_KIND_MASK 0xfu
#define DEV_FLAG_KIND_NONE 0u
#define DEV_FLAG_KIND_PCI  1u
#define DEV_FLAG_KIND_DTB  2u
        u32 flags;
        struct dev_res *res;
};

extern struct device_node *dev_root;

static inline u32 device_get_kind(const struct device_node *dev)
{
        return dev ? (dev->flags & DEV_FLAG_KIND_MASK) : DEV_FLAG_KIND_NONE;
}

static inline void device_set_kind(struct device_node *dev, u32 kind)
{
        if (!dev)
                return;
        dev->flags = clear_mask_u32(dev->flags, DEV_FLAG_KIND_MASK);
        dev->flags = set_mask_u32(dev->flags, kind & DEV_FLAG_KIND_MASK);
}

#endif /* _RENDEZVOS_DEVICE_H_ */
