#include <common/mm.h>
#include <common/stddef.h>
#include <common/string.h>
#include <rendezvos/device/device.h>
#include <rendezvos/mm/allocator.h>
#include <rendezvos/mm/mm_kernel_utils.h>
#include <rendezvos/mm/pmm.h>
#include <rendezvos/smp/percpu.h>
#include <rendezvos/trap/irq_notify.h>
#include <rendezvos/trap/trap.h>

struct device_node *dev_root;
cas_lock_t device_tree_lock; /* BSS 0 = unlocked; reserved for dynamic tree */

/* Defined per-arch in device/irq_route.c; only called from this file. */
error_t arch_device_irq_route(struct device_node *dev, u32 specifier_index);

struct device_node *
device_find_matching(struct device_node *from,
                     const struct device_match *matches,
                     const struct device_match **hit)
{
        struct tree_node *node;
        const struct device_match *candidate;

        if (!matches || !dev_root)
                return NULL;
        if (hit)
                *hit = NULL;

        if (!from)
                node = &dev_root->node;
        else
                node = tree_node_get_next(&from->node);

        for (; node; node = tree_node_get_next(node)) {
                struct device_node *dev =
                        container_of(node, struct device_node, node);

                if (!dev->ops || !dev->ops->match)
                        continue;
                for (candidate = matches; candidate->type != DEVICE_MATCH_END; candidate++) {
                        if (!dev->ops->match(dev, candidate))
                                continue;
                        if (hit)
                                *hit = candidate;
                        return dev;
                }
        }
        return NULL;
}

static error_t device_fill(struct device_node *dev, u32 irq_index)
{
#define DEVICE_RES_SCRATCH_BYTES         \
        (offsetof(struct dev_res, mmios) \
         + (size_t)DEV_MMIO_MAX * sizeof(struct dev_mmio))

        /* Scratch is on the stack; no free. */
        u8 scratch_bytes[DEVICE_RES_SCRATCH_BYTES]
                __attribute__((aligned(__alignof__(struct dev_res))));
        struct dev_res *scratch = (struct dev_res *)scratch_bytes;
        struct allocator *cpu_kallocator = percpu(kallocator);
        struct dev_res *res;
        size_t real_dev_bytes;
        error_t err;

        if (!dev || !dev->ops)
                return -E_IN_PARAM;
        /* Fill once; a second prepare is an error. */
        if (dev->res)
                return -E_IN_PARAM;

        if (!cpu_kallocator || !cpu_kallocator->m_alloc) {
                dev->res = NULL;
                return -E_REND_NO_MEM;
        }

        memset(scratch, 0, DEVICE_RES_SCRATCH_BYTES);
        scratch->irq.hwirq = DEV_HWIRQ_INVALID;

        dev->res = scratch;
        if (dev->ops->fill) {
                err = dev->ops->fill(dev, irq_index);
                if (err != REND_SUCCESS) {
                        dev->res = NULL;
                        return err;
                }
        }

        if (scratch->n_mmio > DEV_MMIO_MAX) {
                dev->res = NULL;
                return -E_REND_OVERFLOW;
        }

        real_dev_bytes = offsetof(struct dev_res, mmios)
                         + (size_t)scratch->n_mmio * sizeof(struct dev_mmio);

        res = cpu_kallocator->m_alloc(cpu_kallocator, real_dev_bytes);
        if (!res) {
                dev->res = NULL;
                return -E_REND_NO_MEM;
        }
        memcpy(res, scratch, real_dev_bytes);
        dev->res = res;

        if (dev->ops->enable_hw) {
                err = dev->ops->enable_hw(dev);
                if (err != REND_SUCCESS) {
                        (void)device_unprepare(dev);
                        return err;
                }
        }
        return REND_SUCCESS;
}

static error_t device_map_mmio(paddr phys, u64 len, struct dev_mmio *out)
{
        error_t err;
        ENTRY_FLAGS_t eflags = PAGE_ENTRY_DEVICE | PAGE_ENTRY_UNCACHED
                               | PAGE_ENTRY_GLOBAL | PAGE_ENTRY_READ
                               | PAGE_ENTRY_VALID | PAGE_ENTRY_WRITE;
        vaddr va;

        if (!out || !len)
                return -E_IN_PARAM;

        err = map_kernel_mmio_range(phys, (size_t)len, eflags, &va);
        if (err != REND_SUCCESS)
                return err;

        out->vaddr = va;
        return REND_SUCCESS;
}

static error_t device_mmio_enable(struct device_node *dev)
{
        u32 i;
        error_t err;

        if (!dev || !dev->res)
                return -E_IN_PARAM;
        if (!dev->res->n_mmio)
                return REND_SUCCESS;

        for (i = 0; i < dev->res->n_mmio; i++) {
                struct dev_mmio *mmio_region = &dev->res->mmios[i];

                if (!mmio_region->len)
                        continue;
                if (mmio_region->vaddr)
                        continue;
                err = device_map_mmio(mmio_region->paddr, mmio_region->len, mmio_region);
                if (err != REND_SUCCESS)
                        return err;
        }
        return REND_SUCCESS;
}

error_t device_prepare(struct device_node *dev, u32 irq_index)
{
        error_t err;

        err = device_fill(dev, irq_index);
        if (err != REND_SUCCESS)
                return err;
        err = arch_device_irq_route(dev, irq_index);
        if (err != REND_SUCCESS) {
                (void)device_unprepare(dev);
                return err;
        }
        err = device_mmio_enable(dev);
        if (err != REND_SUCCESS) {
                (void)device_unprepare(dev);
                return err;
        }
        return REND_SUCCESS;
}

error_t device_unprepare(struct device_node *dev)
{
        struct allocator *cpu_kallocator;
        error_t err = REND_SUCCESS;

        if (!dev || !dev->res)
                return -E_IN_PARAM;

        if (dev->ops && dev->ops->disable_hw)
                err = dev->ops->disable_hw(dev);

        for (u32 i = 0; i < dev->res->n_mmio; i++) {
                struct dev_mmio *mmio_region = &dev->res->mmios[i];

                if (!mmio_region->len || !mmio_region->vaddr)
                        continue;
                (void)unmap_kernel_mmio_range(mmio_region->vaddr, (size_t)mmio_region->len);
                mmio_region->vaddr = 0;
        }

        cpu_kallocator = percpu(kallocator);
        if (cpu_kallocator && cpu_kallocator->m_free)
                cpu_kallocator->m_free(cpu_kallocator, dev->res);
        dev->res = NULL;
        return err;
}

error_t device_request_irq(struct device_node *dev,
                                  void (*ack)(void *ctx), void *ack_ctx,
                                  u64 irq_attr, local_irq_id_t *local_out)
{
        struct dev_irq *irq;
        struct arch_global_irq *entry = NULL;
        cpu_id_t cpu_id = percpu(cpu_number);
        global_irq_id_t gid;
        local_irq_id_t local;
        error_t err;

        if (!dev || !dev->res)
                return -E_IN_PARAM;

        irq = &dev->res->irq;
        if (irq->hwirq == DEV_HWIRQ_INVALID)
                return -E_REND_NOFOUND;

        /* After route, hwirq is the irq_global_alloc gid. */
        gid = (global_irq_id_t)irq->hwirq;
        err = irq_global_alloc(gid, cpu_id, &local);
        if (err != REND_SUCCESS)
                return err;

        err = irq_global_find(local, cpu_id, &entry);
        if (err != REND_SUCCESS) {
                (void)irq_global_free(gid);
                return err;
        }
        irq_global_ack_set(entry, ack, ack_ctx);
        irq_atomic_attr_store(&entry->irq_attr, irq_attr_set_used(irq_attr));

        err = irq_enable(local, cpu_id, irq->trigger, irq->polarity);
        if (err != REND_SUCCESS) {
                struct irq_notify_bind unbind = {0};

                /* Delivery state is not occupancy: clear it before free. */
                irq_global_ack_set(entry, NULL, NULL);
                (void)irq_notify_global_bind(cpu_id, local, &unbind);
                (void)irq_global_free(gid);
                return err;
        }
        if (local_out)
                *local_out = local;
        return REND_SUCCESS;
}

error_t device_release_irq(struct device_node *dev, local_irq_id_t local)
{
        struct arch_global_irq *entry;
        struct irq_notify_bind unbind = {0};
        error_t err;

        if (!dev || local == IRQ_LOCAL_ID_INVALID || !dev->res)
                return -E_IN_PARAM;
        if (dev->res->irq.hwirq == DEV_HWIRQ_INVALID)
                return -E_REND_NOFOUND;

        err = irq_global_find(local, CPU_ID_INVALID, &entry);
        if (err != REND_SUCCESS)
                return err;
        if (entry->cpu_id != percpu(cpu_number))
                return -E_IN_PARAM;

        err = irq_disable(local);
        if (err != REND_SUCCESS)
                return err;
        /* Unbind while local id is still mapped; free does not drop dest. */
        err = irq_notify_global_bind(entry->cpu_id, local, &unbind);
        if (err != REND_SUCCESS)
                return err;
        irq_global_ack_set(entry, NULL, NULL);
        return irq_global_free((global_irq_id_t)dev->res->irq.hwirq);
}

struct dev_mmio *device_get_mmio(struct device_node *dev, u32 index)
{
        struct dev_mmio *mmio;

        if (!dev || !dev->res)
                return NULL;
        if (index >= dev->res->n_mmio)
                return NULL;
        mmio = &dev->res->mmios[index];
        if (!mmio->len)
                return NULL;
        return mmio;
}
