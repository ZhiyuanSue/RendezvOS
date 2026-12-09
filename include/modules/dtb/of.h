#ifndef _RENDEZVOS_OF_H_
#define _RENDEZVOS_OF_H_
#include <common/types.h>
#include <rendezvos/error.h>

struct dtb_device_node;

/**
 * Compatible match table entry (+ optional driver data).
 * Tables end with compatible == NULL.
 */
struct of_device_id {
        const char *compatible;
        const void *data;
};

/**
 * @brief Walk @p matches; return first node whose compatible list hits.
 * @param from Start node (if NULL, search from dev_root)
 * @param match_out Optional: set to the matching table entry
 */
struct dtb_device_node *
of_find_matching_node(struct dtb_device_node *from,
                      const struct of_device_id *matches,
                      const struct of_device_id **match_out);

/**
 * @brief Remember the FDT blob for later @c of_read_reg ,
 * called at tree build.
 */
void of_set_fdt(const void *fdt);

/**
 * @brief Read the @p index-th @c reg via @c fdt_read_reg.
 *
 * Uses the blob from @c of_set_fdt, @p node->fdt_offset, and the parent's
 * @c fdt_offset (-1 if root). Same decode as early raw.
 */
error_t of_read_reg(const struct dtb_device_node *node, int index, u64 *addr,
                    u64 *size);

#endif
