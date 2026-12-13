#ifndef _RENDEZVOS_DEVICE_H_
#define _RENDEZVOS_DEVICE_H_

#include <rendezvos/device/device_types.h>
#include <rendezvos/error.h>
#include <rendezvos/trap/irq_space_common.h>

struct trap_frame;

extern struct device_node *dev_root;

error_t device_prepare(struct device_node *dev, u32 irq_index);

/**
 * @brief Tear down prepare: @c disable_hw (if any) → unmap MMIO → free @c res.
 *
 * Always clears @c dev->res so a later @c device_prepare can retry. Returns
 * @c disable_hw's error if that hook failed; resources are still released.
 */
error_t device_unprepare(struct device_node *dev);

struct dev_mmio *device_get_mmio(struct device_node *dev, u32 index);

/**
 * @brief Claim + ISR + unmask on **this** CPU (affinity = current).
 * Requires prior @c device_prepare. No interrupt → @c -E_REND_NOFOUND.
 */
error_t device_request_irq(struct device_node *dev,
                           void (*handler)(struct trap_frame *tf), u64 irq_attr,
                           local_irq_id_t *local_out);

/**
 * @brief Mask + free the claim. Must run on the owning CPU.
 */
error_t device_release_irq(struct device_node *dev, local_irq_id_t local);

#endif /* _RENDEZVOS_DEVICE_H_ */
