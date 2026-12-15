#ifndef _RENDEZVOS_DEVICE_TYPES_H_
#define _RENDEZVOS_DEVICE_TYPES_H_
/**
 * Device layout only.
 */
#include <common/dsa/tree.h>
#include <common/irq_attr.h>
#include <common/limits.h>
#include <common/types.h>

struct dev_mmio {
        vaddr vaddr;
        u64 len;
        paddr paddr;
};

/* Max MMIO windows in one fill scratch / overflow ceiling. */
#define DEV_MMIO_MAX 16u

typedef u32 hwirq_t;
#define DEV_HWIRQ_INVALID ((hwirq_t)U32_MAX)

struct dev_irq {
        /* first used for data read from backend; then arch route may overwrite
         * with gid to remap it. DEV_HWIRQ_INVALID = none / not filled. */
        hwirq_t hwirq;
        enum irq_trigger trigger;
        enum irq_polarity polarity;
};

struct dev_res {
        struct dev_irq irq;
        u32 n_mmio;
        struct dev_mmio mmios[];
};

struct device_ops;

/**
 * Firmware match key for @c device_find_matching (not a new id space).
 * Tables end with @c DEVICE_MATCH_END.
 */
enum device_match_type {
        DEVICE_MATCH_END = 0,
        DEVICE_MATCH_PCI = 1,
        DEVICE_MATCH_DT_COMPAT = 2, /* DT compatible string list entry */
        DEVICE_MATCH_DT_NAME = 3, /* DT node name */
        DEVICE_MATCH_DT_TYPE = 4, /* DT device_type property */
};

struct device_match {
        enum device_match_type type;
        u16 vendor; /* DEVICE_MATCH_PCI */
        u16 device; /* DEVICE_MATCH_PCI */
        const char *str; /* DT_COMPAT / DT_NAME / DT_TYPE */
        const void *data; /* optional cookie for the caller */
};

struct device_node {
        struct tree_node node;
        const struct device_ops *ops;
        struct dev_res *res;
        /* Reserved for dynamic node lifetime (get/put). Unused.*/
        i32 refcount;
};

struct device_ops {
        error_t (*fill)(struct device_node *dev, u32 index);
        error_t (*enable_hw)(struct device_node *dev);
        error_t (*disable_hw)(struct device_node *dev);
        bool (*match)(struct device_node *dev, const struct device_match *target);
};

#endif /* _RENDEZVOS_DEVICE_TYPES_H_ */
