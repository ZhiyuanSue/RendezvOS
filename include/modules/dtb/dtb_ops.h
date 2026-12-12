#ifndef _RENDEZVOS_DTB_OPS_H_
#define _RENDEZVOS_DTB_OPS_H_
#include <common/types.h>

struct dtb_device_node;

/**
 * Compatible match table entry (+ optional driver data).
 * Tables end with compatible == NULL.
 */
struct dtb_device_id {
        const char *compatible;
        const void *data;
};

/**
 * @brief Walk @p matches; return first hit via @c dtb_node_find_by_compatible.
 * @param from Start node (NULL → DTB @c dev_root)
 * @param match_out Optional: set to the matching table entry
 */
struct dtb_device_node *
dtb_find_matching_node(struct dtb_device_node *from,
                       const struct dtb_device_id *matches,
                       const struct dtb_device_id **match_out);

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
