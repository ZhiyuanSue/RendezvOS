#include <modules/dtb/dev_tree.h>
#include <modules/dtb/dtb.h>
#include <modules/dtb/property.h>
#include <modules/log/log.h>
#include <rendezvos/device/device.h>

void _print_dtb_device_tree(struct dtb_device_node *node, int depth)
{
        /*print the device tree below node*/
        /*print this node*/
        rep_print(depth, '\t');
        print("%s{\n", node->name);
        /*print this node's property*/
        struct property *prop = node->property;
        while (prop) {
                rep_print(depth + 1, '\t');
                print("%s\t:\t", prop->name);
                print_property_value(prop->name, prop->data, prop->len);
                print("\n");
                prop = prop->next;
        }

        struct dtb_device_node *child = NULL;
        if (node->dev_node.node.child)
                child = container_of(node->dev_node.node.child,
                                     struct dtb_device_node,
                                     dev_node.node);
        while (child) {
                _print_dtb_device_tree(child, depth + 1);
                if (!child->dev_node.node.sibling)
                        break;
                child = container_of(child->dev_node.node.sibling,
                                     struct dtb_device_node,
                                     dev_node.node);
        }
        rep_print(depth, '\t');
        print("}\n");
}
void print_dtb_device_tree(struct dtb_device_node *node)
{
        if (!node)
                node = device_to_dtb_node(dev_root);
        if (!node)
                return;
        _print_dtb_device_tree(node, 0);
}
struct dtb_device_node *dtb_tree_get_next(struct dtb_device_node *node)
{
        struct tree_node *next_dev_node =
                tree_node_get_next(&node->dev_node.node);
        struct dtb_device_node *next = NULL;
        if (next_dev_node)
                next = container_of(
                        next_dev_node, struct dtb_device_node, dev_node.node);
        return next;
}
struct dtb_device_node *dtb_node_get_first_child(struct dtb_device_node *node)
{
        if (!node || !node->dev_node.node.child)
                return NULL;
        return container_of(node->dev_node.node.child,
                            struct dtb_device_node,
                            dev_node.node);
}
struct dtb_device_node *dtb_node_get_sibling(struct dtb_device_node *node)
{
        if (!node || !node->dev_node.node.sibling)
                return NULL;
        return container_of(node->dev_node.node.sibling,
                            struct dtb_device_node,
                            dev_node.node);
}
/*after we find a node, we should read the property*/
struct property *dtb_node_find_property(const struct dtb_device_node *node,
                                        char *prop_name, int n)
{
        if (!node || !prop_name || !n) {
                return NULL;
        }
        struct property *search = node->property;
        while (search) {
                if (!strcmp_s(prop_name, search->name, n)) {
                        return search;
                }
                search = search->next;
        }
        return NULL;
}
/*when we get the property, we should read the property value*/
error_t property_read_string(const struct property *prop, char **str)
{
        if (!prop || !str)
                return -1;
        *str = prop->data;
        return 0;
}

error_t property_read_u8_arr(const struct property *prop, u8 *arr, int n)
{
        if (!prop || !arr || !n)
                return -1;
        if (n > prop->len)
                n = prop->len;
        memcpy(arr, prop->data, n);
        return 0;
}
error_t property_read_u16_arr(const struct property *prop, u16 *arr, int n)
{
        if (!prop || !arr || !n)
                return -1;
        if ((n * sizeof(u16)) > (size_t)(prop->len))
                n = prop->len / sizeof(u16);
        u16 *src_ptr = prop->data;
        for (int i = 0; i < n; i++) {
                arr[i] = SWAP_ENDIANNESS_16(src_ptr[i]);
        }
        return 0;
}
error_t property_read_u32_arr(const struct property *prop, u32 *arr, int n)
{
        if (!prop || !arr || !n)
                return -1;
        if ((n * sizeof(u32)) > (size_t)(prop->len))
                n = prop->len / sizeof(u32);
        u32 *src_ptr = prop->data;
        for (int i = 0; i < n; i++) {
                arr[i] = SWAP_ENDIANNESS_32(src_ptr[i]);
        }
        return 0;
}
error_t property_read_u64_arr(const struct property *prop, u64 *arr, int n)
{
        if (!prop || !arr || !n)
                return -1;
        if ((n * sizeof(u64)) > (size_t)(prop->len))
                n = prop->len / sizeof(u64);
        u64 *src_ptr = prop->data;
        for (int i = 0; i < n; i++) {
                arr[i] = SWAP_ENDIANNESS_64(src_ptr[i]);
        }
        return 0;
}

error_t property_read_u8(const struct property *prop, u8 *value)
{
        if (!prop || !value)
                return -1;
        *value = *((u8 *)(prop->data));
        return 0;
}
error_t property_read_u16(const struct property *prop, u16 *value)
{
        if (!prop || !value)
                return -1;
        *value = SWAP_ENDIANNESS_16(*((u16 *)(prop->data)));
        return 0;
}
error_t property_read_u32(const struct property *prop, u32 *value)
{
        if (!prop || !value)
                return -1;
        *value = SWAP_ENDIANNESS_32(*((u32 *)(prop->data)));
        return 0;
}
error_t property_read_u64(const struct property *prop, u64 *value)
{
        if (!prop || !value)
                return -1;
        *value = SWAP_ENDIANNESS_64(*((u64 *)(prop->data)));
        return 0;
}