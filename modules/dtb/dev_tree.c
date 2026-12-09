#include <modules/dtb/dev_tree.h>
#include <modules/dtb/dtb.h>
#include <modules/dtb/property.h>
#include <modules/log/log.h>
#include <rendezvos/error.h>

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
/*device node part: search a node*/
struct dtb_device_node *_dtb_node_find(struct dtb_device_node *node,
                                       char *search_string,
                                       enum dtb_node_find_way way)
{
        if (!node || !search_string)
                return NULL;
        switch (way) {
        case _dtb_node_find_by_name: {
                if (!strcmp(node->name, search_string))
                        return node;
                break;
        }
        case _dtb_node_find_by_type: {
                struct property *prop = dtb_node_find_property(
                        node,
                        property_types[PROPERTY_TYPE_DEVICE_TYPE]
                                .property_string,
                        12);
                if (prop && !strcmp(prop->data, search_string))
                        return node;
                break;
        }
        case _dtb_node_find_by_compatible: {
                struct property *prop = dtb_node_find_property(
                        node,
                        property_types[PROPERTY_TYPE_COMPATIBLE].property_string,
                        11);
                /*
                        here compatible data is a string list
                        which means we have to compare more then once
                        and the point is the two string conjuncted with ','
                        is one compatible string
                        two compatible string is seperated by '\0'
                */
                if (prop) {
                        char *src_ch = search_string;
                        char *dst_ch = prop->data;
                        char *dst_ch_end = prop->data + prop->len;
                        while (dst_ch < dst_ch_end) {
                                if (*src_ch != *dst_ch) {
                                        src_ch = search_string;
                                        while (*dst_ch)
                                                dst_ch++;
                                        dst_ch++;
                                        continue;
                                } else if (!*src_ch) {
                                        return node;
                                }
                                src_ch++;
                                dst_ch++;
                        }
                }
                break;
        }
        default:
                pr_error("[ ERROR ] invalide dev node find way\n");
                return NULL;
        }

        struct dtb_device_node *res = NULL;
        /*first search childs,if have*/
        struct dtb_device_node *search = dtb_tree_get_next(node);

        if (search) {
                res = _dtb_node_find(search, search_string, way);
                if (res)
                        goto final;
        }
        /*finally we think cannot find one*/
final:
        return res;
}
struct dtb_device_node *dtb_node_find_by_name(struct dtb_device_node *node,
                                              char *dev_node_name)
{
        if (!node) {
                node = device_to_dtb_node(dev_root);
        }
        return _dtb_node_find(node, dev_node_name, _dtb_node_find_by_name);
}
struct dtb_device_node *dtb_node_find_by_type(struct dtb_device_node *node,
                                              char *type_name)
{
        if (!node) {
                node = device_to_dtb_node(dev_root);
        }
        return _dtb_node_find(node, type_name, _dtb_node_find_by_type);
}
struct dtb_device_node *
dtb_node_find_by_compatible(struct dtb_device_node *node, char *compatible_name)
{
        if (!node) {
                node = device_to_dtb_node(dev_root);
        }
        return _dtb_node_find(
                node, compatible_name, _dtb_node_find_by_compatible);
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
                return -E_IN_PARAM;
        *str = prop->data;
        return 0;
}

error_t property_read_u8_arr(const struct property *prop, u8 *arr, int n)
{
        if (!prop || !arr || !n)
                return -E_IN_PARAM;
        if (n > prop->len)
                n = prop->len;
        memcpy(arr, prop->data, n);
        return 0;
}
error_t property_read_u16_arr(const struct property *prop, u16 *arr, int n)
{
        if (!prop || !arr || !n)
                return -E_IN_PARAM;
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
                return -E_IN_PARAM;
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
                return -E_IN_PARAM;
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
                return -E_IN_PARAM;
        *value = *((u8 *)(prop->data));
        return 0;
}
error_t property_read_u16(const struct property *prop, u16 *value)
{
        if (!prop || !value)
                return -E_IN_PARAM;
        *value = SWAP_ENDIANNESS_16(*((u16 *)(prop->data)));
        return 0;
}
error_t property_read_u32(const struct property *prop, u32 *value)
{
        if (!prop || !value)
                return -E_IN_PARAM;
        *value = SWAP_ENDIANNESS_32(*((u32 *)(prop->data)));
        return 0;
}
error_t property_read_u64(const struct property *prop, u64 *value)
{
        if (!prop || !value)
                return -E_IN_PARAM;
        *value = SWAP_ENDIANNESS_64(*((u64 *)(prop->data)));
        return 0;
}