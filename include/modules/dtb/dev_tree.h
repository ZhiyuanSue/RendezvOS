/*
    here we must read the data from dtb
    and build a device node tree like linux
    and use that to manage the device tree
    I think this doc seems helpful
    https://developer.aliyun.com/article/1437597
    I don't want to change too much
    because the format of dtb is all the same
*/
#ifndef _RENDEZVOS_DTB_DEV_TREE_H_
#define _RENDEZVOS_DTB_DEV_TREE_H_

#include <common/types.h>
#include <rendezvos/device/device_types.h>

extern const struct device_ops dtb_device_ops;

struct dtb_device_node {
        struct device_node dev_node;
        char *name;
        struct property *property;
        int fdt_offset;
};

static inline struct dtb_device_node *device_to_dtb_node(struct device_node *dev)
{
        if (!dev || dev->ops != &dtb_device_ops)
                return NULL;
        return container_of(dev, struct dtb_device_node, dev_node);
}

struct property {
        char *name;
        void *data;
        int len;
        struct property *next;
} __attribute__((packed));

void print_dtb_device_tree(struct dtb_device_node *node);

/*device node part: search a node*/
enum dtb_node_find_way {
        _dtb_node_find_by_name = 1,
        _dtb_node_find_by_type = 2,
        _dtb_node_find_by_compatible = 3,
};
/**
 * @brief DFS find by node name. @p node NULL → DTB side of @c dev_root.
 */
struct dtb_device_node *dtb_node_find_by_name(struct dtb_device_node *node,
                                              char *dev_node_name);
/**
 * @brief Find by device_type property string. NULL node → DTB @c dev_root.
 */
struct dtb_device_node *dtb_node_find_by_type(struct dtb_device_node *node,
                                              char *type_name);
/**
 * @brief Find by compatible: exact match per NUL-separated list entry.
 *
 * Succeeds only when the search string equals one full list entry (both end
 * at `\0`). Prefix-style matches do not hit.
 */
struct dtb_device_node *
dtb_node_find_by_compatible(struct dtb_device_node *node,
                            char *compatible_name);
struct dtb_device_node *dtb_node_get_first_child(struct dtb_device_node *node);
struct dtb_device_node *dtb_node_get_sibling(struct dtb_device_node *node);
/**
 * @brief Depth-first next for walking the whole tree.
 */
struct dtb_device_node *dtb_tree_get_next(struct dtb_device_node *node);
/**
 * @brief Linear search property list by name (length @p n ).
 */
struct property *dtb_node_find_property(const struct dtb_device_node *node,
                                        char *prop_name, int n);
/**
 * @brief out property as different type.
 */
error_t property_read_string(const struct property *prop, char **str);

error_t property_read_u8_arr(const struct property *prop, u8 *arr, int n);
error_t property_read_u16_arr(const struct property *prop, u16 *arr, int n);
error_t property_read_u32_arr(const struct property *prop, u32 *arr, int n);
error_t property_read_u64_arr(const struct property *prop, u64 *arr, int n);

error_t property_read_u8(const struct property *prop, u8 *value);
error_t property_read_u16(const struct property *prop, u16 *value);
error_t property_read_u32(const struct property *prop, u32 *value);
error_t property_read_u64(const struct property *prop, u64 *value);

#endif