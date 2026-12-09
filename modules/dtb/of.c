#include <common/stddef.h>
#include <common/types.h>
#include <modules/dtb/dev_tree.h>
#include <modules/dtb/dtb.h>
#include <modules/dtb/of.h>

static const void *of_fdt;

struct dtb_device_node *
of_find_matching_node(struct dtb_device_node *from,
                      const struct of_device_id *matches,
                      const struct of_device_id **match_out)
{
        const struct of_device_id *id;
        struct dtb_device_node *node;

        if (!matches)
                return NULL;

        for (id = matches; id->compatible; id++) {
                node = dtb_node_find_by_compatible(from,
                                                   (char *)id->compatible);
                if (node) {
                        if (match_out)
                                *match_out = id;
                        return node;
                }
        }
        return NULL;
}

void of_set_fdt(const void *fdt)
{
        of_fdt = fdt;
}

error_t of_read_reg(const struct dtb_device_node *node, int index, u64 *addr,
                    u64 *size)
{
        int parent_offset = -1;

        if (!node || !addr || index < 0 || !of_fdt)
                return -E_IN_PARAM;

        if (node->dev_node.node.parent) {
                struct dtb_device_node *parent =
                        container_of(node->dev_node.node.parent,
                                     struct dtb_device_node,
                                     dev_node.node);
                parent_offset = parent->fdt_offset;
        }

        return fdt_read_reg(of_fdt,
                            node->fdt_offset,
                            parent_offset,
                            index,
                            property_types,
                            addr,
                            size);
}
