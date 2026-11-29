#ifndef _RENDEZVOS_DTB_H_
#define _RENDEZVOS_DTB_H_
#include "fdt.h"
#include "libfdt.h"
#include "print_property.h"
#include "property.h"
#include "dev_tree.h"
#include <common/endianness.h>
#include <common/limits.h>
#include <common/string.h>
#include <common/align.h>
#include <common/stddef.h>
#include <rendezvos/error.h>

int fdt_check_header(const void *fdt);
const void *fdt_offset_ptr(const void *fdt, int offset, unsigned int len);
u32 fdt_next_tag(const void *fdt, int startoffset, int *nextoffset);
int fdt_next_node(const void *fdt, int offset, int *depth);
int fdt_first_subnode(const void *fdt, int offset);
int fdt_next_subnode(const void *fdt, int offset);
int fdt_first_property_offset(const void *fdt, int nodeoffset);
int fdt_next_property_offset(const void *fdt, int offset);
const char *fdt_string(const void *fdt, int stroffset);

/**
 * @brief Look up a named property on a known node.
 */
struct fdt_property *fdt_get_property(const void *fdt, int nodeoffset,
                                      const char *name);

/**
 * @brief Read @c reg [ @p index ] into @p addr / optional @p size.
 *
 * Property names (@c reg, @c #address-cells, @c #size-cells) come from
 * @p property_types_addr (pass a paddr table before MMU). Parent cell counts
 * use @p parent_offset (-1 → Spec defaults 2/1). At most two cells per field
 * fold into a @c u64.
 *
 * @return @c REND_SUCCESS, or a negative error
 */
error_t fdt_read_reg(const void *fdt, int nodeoffset, int parent_offset,
                     int index, struct property_type *property_types_addr,
                     u64 *addr, u64 *size);

/**
 * @brief Per-hit visitor for @c raw_get_prop_from_dtb (after @p get_prop_type
 * exists).
 *
 * @p property_types_addr is the same table passed to @c raw_get_prop_from_dtb
 * (paddr before MMU). @p parent is -1 at the search root.
 */
typedef void (*raw_get_prop_from_dtb_callback_t)(
        const void *fdt, int node, int parent,
        struct property_type *property_types_addr);

/**
 * @brief DFS: match @p match_prop_type 's string == @p cmp_str, then take 
 * @p get_prop_type 's prop value.
 *
 * @param fdt                   FDT blob (may be a paddr before MMU)
 * @param offset                node to start from (0 = root)
 * @param parent_offset         parent of @p offset (-1 if unknown / root
 * search)
 * @param property_types_addr   type→name table (paddr copy when MMU is off)
 * @param match_prop_type       identifying property (e.g. compatible)
 * @param cmp_str               expected value of that property
 * @param get_prop_type         property to fetch on hit (e.g. reg)
 * @param raw_get_mode          @c DTB_RAW_GET_PROP_MODE_SINGLE or
 *                              @c DTB_RAW_GET_PROP_MODE_MUL
 * @param f                     optional; called as (fdt, node, parent) on hit
 *
 * @return @p get_prop_type property on SINGLE; always @c NULL on MUL
 */
struct fdt_property *
raw_get_prop_from_dtb(void *fdt, int offset, int parent_offset,
                      struct property_type *property_types_addr,
                      enum property_type_enum match_prop_type,
                      const char *cmp_str,
                      enum property_type_enum get_prop_type, u64 raw_get_mode,
                      raw_get_prop_from_dtb_callback_t f);

#define DTB_RAW_GET_PROP_MODE_SINGLE 0 /* first hit only */
#define DTB_RAW_GET_PROP_MODE_MUL    1 /* every hit; use @c f */
#endif