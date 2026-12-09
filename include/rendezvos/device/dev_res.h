#ifndef _RENDEZVOS_DEV_RES_H_
#define _RENDEZVOS_DEV_RES_H_

#include <common/types.h>
#include <common/limits.h>
#include <rendezvos/trap/trap_common.h>

/**
 * Bus opened mmio resources for a device.
 */
struct dev_mmio {
        vaddr vaddr;
        u64 len;
        paddr paddr;
};

typedef u32 hwirq_t;
#define DEV_HWIRQ_INVALID ((hwirq_t)U32_MAX)

struct dev_irq {
        hwirq_t hwirq; /* DEV_HWIRQ_INVALID means no IRQ / not filled */
        enum irq_trigger trigger;
        enum irq_polarity polarity;
};

struct dev_res {
        struct dev_mmio *mmios;
        u32 n_mmio;
        struct dev_irq irq;
};

#endif /* _RENDEZVOS_DEV_RES_H_ */
