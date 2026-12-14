#ifndef _RENDEZVOS_DTB_OPS_H_
#define _RENDEZVOS_DTB_OPS_H_
#include <common/types.h>

struct dtb_device_node;

/**
 * @brief Remember the FDT blob for later @c dtb_read_reg ,
 * called at tree build.
 */
void dtb_set_fdt(const void *fdt);

/**
 * @brief Read the @p index-th @c reg via @c fdt_read_reg.
 *
 * Uses the blob from @c dtb_set_fdt, @p node->fdt_offset, and the parent's
 * @c fdt_offset (-1 if root). Same decode as early raw.
 */
error_t dtb_read_reg(const struct dtb_device_node *node, int index, u64 *addr,
                     u64 *size);

#endif /* _RENDEZVOS_DTB_OPS_H_ */
