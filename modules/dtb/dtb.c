/* SPDX-License-Identifier: BSD-2-Clause */
/*
 * FDT walk / check helpers (trimmed libfdt) plus RendezvOS helpers
 * (e.g. fdt_read_reg, raw_get_prop_from_dtb).
 *
 * libfdt portions derived from U-Boot scripts/dtc/libfdt/ (fdt.c, fdt_ro.c).
 * Upstream libfdt is dual-licensed GPL-2.0-or-later OR BSD-2-Clause;
 * RendezvOS redistributes under BSD-2-Clause.
 * See Licenses/bsd-2-clause.txt and docs/v0.1/evolution/PROVENANCE.md.
 *
 * Copyright (C) 2006 David Gibson, IBM Corporation.
 * Copyright (C) 2024-2026 RendezvOS contributors (adaptations and local APIs).
 */
#include <modules/dtb/dtb.h>
#include <modules/log/log.h>

/*
    I copied most of the following code from
   u-boot(https://github.com/u-boot/u-boot) and changed something to let it pass
   complie 2024/5/21
*/
static int check_off_(u32 hdrsize, u32 totalsize, u32 off)
{
        return (off >= hdrsize) && (off <= totalsize);
}
static int check_block_(u32 hdrsize, u32 totalsize, u32 base, u32 size)
{
        if (!check_off_(hdrsize, totalsize, base))
                return (0); /* block start out of bounds */
        if ((base + size) < base)
                return (0); /* overflow */
        if (!check_off_(hdrsize, totalsize, base + size))
                return (0); /* block end out of bounds */
        return (1);
}
size_t fdt_header_size(const void *fdt)
{
        int version;

        version = fdt_version(fdt);
        if (version <= 1)
                return (FDT_V1_SIZE);
        else if (version <= 2)
                return (FDT_V2_SIZE);
        else if (version <= 3)
                return (FDT_V3_SIZE);
        else if (version <= 16)
                return (FDT_V16_SIZE);
        else
                return (FDT_V17_SIZE);
}
int fdt_check_header(const void *fdt)
{
        size_t hdrsize;

        if (fdt_magic(fdt) != FDT_MAGIC)
                return (-FDT_ERR_BADMAGIC);
        if ((fdt_version(fdt) < FDT_FIRST_SUPPORTED_VERSION)
            || (fdt_last_comp_version(fdt) > FDT_LAST_SUPPORTED_VERSION))
                return (-FDT_ERR_BADVERSION);
        if (fdt_version(fdt) < fdt_last_comp_version(fdt))
                return (-FDT_ERR_BADVERSION);
        hdrsize = fdt_header_size(fdt);
        if ((fdt_totalsize(fdt) < hdrsize) || (fdt_totalsize(fdt) > INT_MAX))
                return (-FDT_ERR_TRUNCATED);
        /* Bounds check memrsv block */
        if (!check_off_(hdrsize, fdt_totalsize(fdt), fdt_off_mem_rsvmap(fdt)))
                return (-FDT_ERR_TRUNCATED);
        /* Bounds check structure block */
        if (fdt_version(fdt) < 17) {
                if (!check_off_(hdrsize,
                                fdt_totalsize(fdt),
                                fdt_off_dt_struct(fdt)))
                        return (-FDT_ERR_TRUNCATED);
        } else {
                if (!check_block_(hdrsize,
                                  fdt_totalsize(fdt),
                                  fdt_off_dt_struct(fdt),
                                  fdt_size_dt_struct(fdt)))
                        return (-FDT_ERR_TRUNCATED);
        }
        /* Bounds check strings block */
        if (!check_block_(hdrsize,
                          fdt_totalsize(fdt),
                          fdt_off_dt_strings(fdt),
                          fdt_size_dt_strings(fdt)))
                return (-FDT_ERR_TRUNCATED);
        return (0);
}

const void *fdt_offset_ptr(const void *fdt, int offset, unsigned int len)
{
        unsigned int uoffset;
        unsigned int absoffset;

        uoffset = offset;
        absoffset = offset + fdt_off_dt_struct(fdt);
        if (offset < 0)
                return (NULL);
        if ((absoffset < uoffset) || ((absoffset + len) < absoffset)
            || (absoffset + len) > fdt_totalsize(fdt))
                return (NULL);
        if (fdt_version(fdt) >= 0x11)
                if (((uoffset + len) < uoffset)
                    || ((offset + len) > fdt_size_dt_struct(fdt)))
                        return (NULL);
        return (fdt_offset_ptr_(fdt, offset));
}

__attribute__((optimize("no-jump-tables"))) u32
fdt_next_tag(const void *fdt, int startoffset, int *nextoffset)
{
        u32 tag;
        int offset;
        const char *p;

        const u32 *tagp, *lenp;
        offset = startoffset;
        *nextoffset = -FDT_ERR_TRUNCATED;
        tagp = fdt_offset_ptr(fdt, offset, FDT_TAGSIZE);
        if (!tagp)
                return (FDT_END); /* premature end */
        tag = SWAP_ENDIANNESS_32(*tagp);
        offset += FDT_TAGSIZE;
        *nextoffset = -FDT_ERR_BADSTRUCTURE;
        switch (tag) {
        case FDT_BEGIN_NODE:
                /* skip name */
                do {
                        p = fdt_offset_ptr(fdt, offset++, 1);
                } while (p && (*p != '\0'));
                if (!p)
                        return (FDT_END); /* premature end */
                break;
        case FDT_PROP:
                lenp = fdt_offset_ptr(fdt, offset, sizeof(*lenp));
                if (!lenp)
                        return (FDT_END); /* premature end */
                /* skip-name offset, length and value */
                offset += sizeof(struct fdt_property) - FDT_TAGSIZE
                          + SWAP_ENDIANNESS_32(*lenp);
                if (fdt_version(fdt) < 0x10 && SWAP_ENDIANNESS_32(*lenp) >= 8
                    && ((offset - SWAP_ENDIANNESS_32(*lenp)) % 8) != 0)
                        offset += 4;
                break;
        case FDT_END:
        case FDT_END_NODE:
        case FDT_NOP:
                break;
        default:
                return (FDT_END);
        }
        if (!fdt_offset_ptr(fdt, startoffset, offset - startoffset))
                return (FDT_END); /* premature end */
        *nextoffset = ROUND_UP(offset, FDT_TAGSIZE);
        return (tag);
}
int fdt_check_node_offset_(const void *fdt, int offset)
{
        if ((offset < 0) || (offset % FDT_TAGSIZE)
            || (fdt_next_tag(fdt, offset, &offset) != FDT_BEGIN_NODE))
                return (-FDT_ERR_BADOFFSET);
        return (offset);
}
int fdt_check_prop_offset_(const void *fdt, int offset)
{
        if ((offset < 0) || (offset % FDT_TAGSIZE)
            || (fdt_next_tag(fdt, offset, &offset) != FDT_PROP))
                return (-FDT_ERR_BADOFFSET);
        return (offset);
}

int fdt_next_node(const void *fdt, int offset, int *depth)
{
        int nextoffset;
        u32 tag;

        nextoffset = 0;
        if (offset >= 0)
                if ((nextoffset = fdt_check_node_offset_(fdt, offset)) < 0)
                        return (nextoffset);
        do {
                offset = nextoffset;
                tag = fdt_next_tag(fdt, offset, &nextoffset);
                switch (tag) {
                case FDT_PROP:
                case FDT_NOP:
                        break;
                case FDT_BEGIN_NODE:
                        if (depth)
                                (*depth)++;
                        break;
                case FDT_END_NODE:
                        if (depth && ((--(*depth)) < 0))
                                return (nextoffset);
                        break;
                case FDT_END:
                        if ((nextoffset >= 0)
                            || ((nextoffset == -FDT_ERR_TRUNCATED) && !depth))
                                return (-FDT_ERR_NOTFOUND);
                        else
                                return (nextoffset);
                }
        } while (tag != FDT_BEGIN_NODE);
        return (offset);
}

static int nextprop_(const void *fdt, int offset)
{
        u32 tag;
        int nextoffset;

        do {
                tag = fdt_next_tag(fdt, offset, &nextoffset);
                switch (tag) {
                case FDT_END:
                        if (nextoffset >= 0)
                                return (-FDT_ERR_BADSTRUCTURE);
                        else
                                return (nextoffset);
                case FDT_PROP:
                        return (offset);
                }
                offset = nextoffset;
        } while (tag == FDT_NOP);
        return (-FDT_ERR_NOTFOUND);
}

int fdt_first_subnode(const void *fdt, int offset)
{
        int depth;

        depth = 0;
        offset = fdt_next_node(fdt, offset, &depth);
        if (offset < 0 || depth != 1)
                return (-FDT_ERR_NOTFOUND);
        return (offset);
}

int fdt_next_subnode(const void *fdt, int offset)
{
        int depth;

        depth = 1;
        /*
         * With respect to the parent, the depth of the next subnode will be
         * the same as the last.
         */
        do {
                offset = fdt_next_node(fdt, offset, &depth);
                if (offset < 0 || depth < 1)
                        return (-FDT_ERR_NOTFOUND);
        } while (depth > 1);
        return (offset);
}

int fdt_first_property_offset(const void *fdt, int nodeoffset)
{
        int offset;

        if ((offset = fdt_check_node_offset_(fdt, nodeoffset)) < 0)
                return (offset);
        return (nextprop_(fdt, offset));
}

int fdt_next_property_offset(const void *fdt, int offset)
{
        if ((offset = fdt_check_prop_offset_(fdt, offset)) < 0)
                return (offset);
        return (nextprop_(fdt, offset));
}
const char *fdt_get_string(const void *fdt, int stroffset, int *lenp)
{
        const char *s;

        if (stroffset > (int)fdt_size_dt_strings(fdt))
                return (NULL);
        s = (const char *)fdt + fdt_off_dt_strings(fdt) + stroffset;
        if (lenp)
                *lenp = strlen(s);
        return (s);
}

const char *fdt_string(const void *fdt, int stroffset)
{
        return (fdt_get_string(fdt, stroffset, NULL));
}
#define DT_DEFAULT_ADDR_CELLS 2
#define DT_DEFAULT_SIZE_CELLS 1

struct fdt_property *fdt_get_property(const void *fdt, int offset,
                                      const char *name)
{
        int property;

        if (!fdt || !name || offset < 0)
                return NULL;

        fdt_for_each_property_offset(property, fdt, offset)
        {
                struct fdt_property *prop =
                        (struct fdt_property *)fdt_offset_ptr(
                                fdt, property, FDT_TAGSIZE);
                if (prop) {
                        const char *s = fdt_string(
                                fdt, SWAP_ENDIANNESS_32(prop->nameoff));
                        if (s && !strcmp(s, name))
                                return prop;
                }
        }
        return NULL;
}

static u32 fdt_read_addr_cells(const void *fdt, int parent_offset,
                               struct property_type *property_types_addr)
{
        u32 cells = DT_DEFAULT_ADDR_CELLS;

        if (parent_offset < 0 || !property_types_addr)
                return cells;
        struct fdt_property *prop = fdt_get_property(fdt,
                                parent_offset,
                                property_types_addr[PROPERTY_TYPE_ADDRESS_CELLS]
                                        .property_string);
        if (prop && SWAP_ENDIANNESS_32(prop->len) >= sizeof(u32))
                cells = SWAP_ENDIANNESS_32(*(u32 *)prop->data);
        return cells;
}

static u32 fdt_read_size_cells(const void *fdt, int parent_offset,
                               struct property_type *property_types_addr)
{
        u32 cells = DT_DEFAULT_SIZE_CELLS;

        if (parent_offset < 0 || !property_types_addr)
                return cells;
        struct fdt_property *prop = fdt_get_property(
                fdt,
                parent_offset,
                property_types_addr[PROPERTY_TYPE_SIZE_CELLS].property_string);
        if (prop && SWAP_ENDIANNESS_32(prop->len) >= sizeof(u32))
                cells = SWAP_ENDIANNESS_32(*(u32 *)prop->data);
        return cells;
}

static u64 fdt_read_number(const u32 *cell, u32 n)
{
        u64 r = 0;
        u32 i;

        for (i = 0; i < n; i++)
                r = (r << 32) | SWAP_ENDIANNESS_32(cell[i]);
        return r;
}
/*
 * Compose into u64: at most two u32 cells fit per field. Wider
 * bindings (e.g. PCI #address-cells = 3) need another API.
 */
error_t fdt_read_reg(const void *fdt, int offset, int parent_offset, int index,
                     struct property_type *property_types_addr, u64 *addr,
                     u64 *size)
{
        if (!fdt || !addr || !property_types_addr || offset < 0 || index < 0)
                return -E_IN_PARAM;

        struct fdt_property *prop = fdt_get_property(
                fdt,
                offset,
                property_types_addr[PROPERTY_TYPE_REG].property_string);
        if (!prop)
                return -E_RENDEZVOS;

        u32 addr_cells =
                fdt_read_addr_cells(fdt, parent_offset, property_types_addr);
        u32 size_cells =
                fdt_read_size_cells(fdt, parent_offset, property_types_addr);
        if (addr_cells == 0 || addr_cells > 2 || size_cells > 2)
                return -E_RENDEZVOS;

        u32 entry_cells = addr_cells + size_cells;
        if (entry_cells == 0 || entry_cells > 4)
                return -E_RENDEZVOS;

        int off = index * (int)entry_cells;
        u32 reg_len = SWAP_ENDIANNESS_32(prop->len);
        if (reg_len < (u32)(off + (int)entry_cells) * sizeof(u32))
                return -E_RENDEZVOS;

        const u32 *src = (const u32 *)prop->data + off;
        *addr = fdt_read_number(src, addr_cells);
        if (size)
                *size = size_cells ?
                                fdt_read_number(src + addr_cells, size_cells) :
                                0;
        return REND_SUCCESS;
}

struct fdt_property *
raw_get_prop_from_dtb(void *fdt, int offset, int parent_offset,
                      struct property_type *property_types_addr,
                      enum property_type_enum match_prop_type,
                      const char *cmp_str,
                      enum property_type_enum get_prop_type, u64 raw_get_mode,
                      raw_get_prop_from_dtb_callback_t f)
{
        struct fdt_property *prop;
        const char *property_name;
        const char *data;
        int property, node;

        if (!property_types_addr || !cmp_str
            || !property_type_valid(match_prop_type)
            || !property_type_valid(get_prop_type))
                return NULL;
        const char *match_prop_name =
                property_types_addr[match_prop_type].property_string;
        const char *get_prop_name =
                property_types_addr[get_prop_type].property_string;

        fdt_for_each_property_offset(property, fdt, offset)
        {
                prop = (struct fdt_property *)fdt_offset_ptr(
                        fdt, property, FDT_TAGSIZE);
                property_name =
                        fdt_string(fdt, SWAP_ENDIANNESS_32(prop->nameoff));
                data = (const char *)(prop->data);
                if (!strcmp(property_name, match_prop_name)
                    && !strcmp_s(data, cmp_str, strlen(cmp_str))) {
                        goto find_node;
                }
        }
        fdt_for_each_subnode(node, fdt, offset)
        {
                struct fdt_property *prop_ptr =
                        raw_get_prop_from_dtb(fdt,
                                              node,
                                              offset,
                                              property_types_addr,
                                              match_prop_type,
                                              cmp_str,
                                              get_prop_type,
                                              raw_get_mode,
                                              f);
                if (raw_get_mode == DTB_RAW_GET_PROP_MODE_SINGLE && prop_ptr)
                        return prop_ptr;
        }
        return NULL;
find_node:
        prop = fdt_get_property(fdt, offset, get_prop_name);
        if (!prop)
                return NULL;
        if (f)
                f(fdt, offset, parent_offset, property_types_addr);
        if (raw_get_mode == DTB_RAW_GET_PROP_MODE_SINGLE)
                return prop;
        return NULL;
}