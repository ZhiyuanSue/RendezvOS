#include <arch/aarch64/mm/page_table_def.h>
#include <arch/aarch64/sys_ctrl_def.h>
#include <arch/aarch64/sys_ctrl.h>
#include <arch/aarch64/mm/vmm.h>
#include <common/mm.h>
#include <common/bit.h>
#include <common/stdbool.h>
#include <rendezvos/mm/vmm.h>

inline void arch_set_L0_entry(paddr p, vaddr v, union L0_entry *pt_addr,
                              ARCH_PFLAGS_t flags)
{
        pt_addr[L0_INDEX(v)].entry = (p & PT_DESC_ADDR_MASK) | flags;
}
inline void arch_set_L1_entry(paddr p, vaddr v, union L1_entry *pt_addr,
                              ARCH_PFLAGS_t flags)
{
        pt_addr[L1_INDEX(v)].entry = (p & PT_DESC_ADDR_MASK) | flags;
}
inline void arch_set_L2_entry(paddr p, vaddr v, union L2_entry *pt_addr,
                              ARCH_PFLAGS_t flags)
{
        pt_addr[L2_INDEX(v)].entry = (p & PT_DESC_ADDR_MASK) | flags;
}
inline void arch_set_L3_entry(paddr p, vaddr v, union L3_entry *pt_addr,
                              ARCH_PFLAGS_t flags)
{
        pt_addr[L3_INDEX(v)].entry = (p & PT_DESC_ADDR_MASK) | flags;
}
void mair_init(void)
{
        /*we use the mair register to indicate the memory attr,so we need init
         * it*/
        u64 mair_reg_val = 0;
        u8 attr[8] = {MAIR_EL1_ATTR_0,
                      MAIR_EL1_ATTR_1,
                      MAIR_EL1_ATTR_2,
                      MAIR_EL1_ATTR_3,
                      MAIR_EL1_ATTR_4,
                      MAIR_EL1_ATTR_5,
                      MAIR_EL1_ATTR_6,
                      MAIR_EL1_ATTR_7};
        for (int index = 0; index < MAIR_EL1_NR; index++) {
                mair_reg_val = set_mask_u64(mair_reg_val,
                                            ((u64)attr[index]) << (index * 8));
        }
        msr("mair_el1", mair_reg_val);
}
ARCH_PFLAGS_t arch_decode_flags(int entry_level, ENTRY_FLAGS_t ENTRY_FLAGS)
{
        ARCH_PFLAGS_t ARCH_PFLAGS = 0;
        ENTRY_FLAGS = entry_flags_rm_sw_flags(ENTRY_FLAGS);
        static ENTRY_FLAGS_t arch_entry_flags_no_huge_bit[4] = {
                PT_DESC_BLOCK_OR_TABLE,
                PT_DESC_BLOCK_OR_TABLE,
                PT_DESC_BLOCK_OR_TABLE,
                PT_DESC_PAGE};
        if (is_final_level_pt(entry_level, ENTRY_FLAGS)) {
                ARCH_PFLAGS = set_mask_u64(ARCH_PFLAGS, PT_DESC_ATTR_LOWER_AF);
                if (ENTRY_FLAGS & PAGE_ENTRY_USER) {
                        ARCH_PFLAGS = set_mask_u64(ARCH_PFLAGS,
                                                   PT_DESC_ATTR_LOWER_AP_EL0);
                        ARCH_PFLAGS = set_mask_u64(ARCH_PFLAGS,
                                                   PT_DESC_ATTR_UPPER_PXN);
                        if (!(ENTRY_FLAGS & PAGE_ENTRY_EXEC)) {
                                ARCH_PFLAGS = set_mask_u64(
                                        ARCH_PFLAGS, PT_DESC_ATTR_UPPER_XN);
                        }

                } else {
                        ARCH_PFLAGS = set_mask_u64(ARCH_PFLAGS,
                                                   PT_DESC_ATTR_UPPER_XN);
                        if (!(ENTRY_FLAGS & PAGE_ENTRY_EXEC)) {
                                ARCH_PFLAGS = set_mask_u64(
                                        ARCH_PFLAGS, PT_DESC_ATTR_UPPER_PXN);
                        }
                }
        }

        if (ENTRY_FLAGS & PAGE_ENTRY_READ) {
                ARCH_PFLAGS = set_mask_u64(ARCH_PFLAGS, PT_DESC_V);
        }
        if (!(ENTRY_FLAGS & PAGE_ENTRY_WRITE)) {
                if (is_final_level_pt(entry_level, ENTRY_FLAGS))
                        ARCH_PFLAGS = set_mask_u64(ARCH_PFLAGS,
                                                   PT_DESC_ATTR_LOWER_AP_RO);
        }

        if (ENTRY_FLAGS & PAGE_ENTRY_UNCACHED) {
                ARCH_PFLAGS = set_mask_u64(ARCH_PFLAGS, MEM_ATTR_UNCACHED);
        } else if (ENTRY_FLAGS & PAGE_ENTRY_DEVICE) {
                ARCH_PFLAGS = set_mask_u64(ARCH_PFLAGS, MEM_ATTR_DEVICE);
        } else {
                ARCH_PFLAGS = set_mask_u64(ARCH_PFLAGS, MEM_ATTR_NORMAL);
        }
        if (!(ENTRY_FLAGS & PAGE_ENTRY_HUGE)) {
                ARCH_PFLAGS = set_mask_u64(
                        ARCH_PFLAGS, arch_entry_flags_no_huge_bit[entry_level]);
        }
        if (!(ENTRY_FLAGS & PAGE_ENTRY_GLOBAL)) {
                if (is_final_level_pt(entry_level, ENTRY_FLAGS))
                        ARCH_PFLAGS = set_mask_u64(ARCH_PFLAGS,
                                                   PT_DESC_ATTR_LOWER_NG);
        }
        return ARCH_PFLAGS;
}
ENTRY_FLAGS_t arch_encode_flags(int entry_level, ARCH_PFLAGS_t ARCH_PFLAGS)
{
        ENTRY_FLAGS_t ENTRY_FLAGS = 0;
        if (!(ARCH_PFLAGS & PT_DESC_V))
                return ENTRY_FLAGS;
        ENTRY_FLAGS = PAGE_ENTRY_READ | PAGE_ENTRY_VALID;
        if (ARCH_PFLAGS & PT_DESC_ATTR_LOWER_AF)
                ENTRY_FLAGS = set_mask_u64(ENTRY_FLAGS, PAGE_ENTRY_ACCESSED);
        if ((ARCH_PFLAGS & PT_DESC_ATTR_LOWER_AF)
            && (entry_level == 1 || entry_level == 2))
                ENTRY_FLAGS = set_mask_u64(ENTRY_FLAGS, PAGE_ENTRY_HUGE);
        if (!(ARCH_PFLAGS & PT_DESC_ATTR_LOWER_AP_RO))
                ENTRY_FLAGS = set_mask_u64(ENTRY_FLAGS, PAGE_ENTRY_WRITE);
        if (ARCH_PFLAGS & PT_DESC_ATTR_LOWER_AP_EL0) {
                ENTRY_FLAGS = set_mask_u64(ENTRY_FLAGS, PAGE_ENTRY_USER);
                if (!(ARCH_PFLAGS & PT_DESC_ATTR_UPPER_XN))
                        ENTRY_FLAGS =
                                set_mask_u64(ENTRY_FLAGS, PAGE_ENTRY_EXEC);
        } else if (!(ARCH_PFLAGS & PT_DESC_ATTR_UPPER_PXN))
                ENTRY_FLAGS = set_mask_u64(ENTRY_FLAGS, PAGE_ENTRY_EXEC);

        u64 mem_attr = ARCH_PFLAGS & PT_DESC_ATTR_LOWER_ATTRINDX_MASK;
        if (mem_attr == MEM_ATTR_DEVICE)
                ENTRY_FLAGS = set_mask_u64(ENTRY_FLAGS, PAGE_ENTRY_DEVICE);
        else if (mem_attr == MEM_ATTR_UNCACHED)
                ENTRY_FLAGS = set_mask_u64(ENTRY_FLAGS, PAGE_ENTRY_UNCACHED);

        if (((ENTRY_FLAGS & PAGE_ENTRY_HUGE) || entry_level == 3)
            && (ENTRY_FLAGS & PT_DESC_ATTR_LOWER_NG))
                ENTRY_FLAGS = set_mask_u64(ENTRY_FLAGS, PAGE_ENTRY_GLOBAL);
        return ENTRY_FLAGS;
}
void arch_entry_clear_accessed(ARCH_PFLAGS_t *raw_entry)
{
        /*
         * Plain read-modify-write clear of AF: a concurrent hardware AF update
         * (TCR_EL1.HA) can be lost — the page then looks cold once. Software
         * updaters are serialized by the caller's vspace_lock.
         */
        *raw_entry = clear_mask_u64(*raw_entry, PT_DESC_ATTR_LOWER_AF);
}