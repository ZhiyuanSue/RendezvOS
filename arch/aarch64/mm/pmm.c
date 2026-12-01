#include <arch/aarch64/mm/page_table_def.h>
#include <arch/aarch64/mm/pmm.h>
#include <arch/aarch64/mm/vmm.h>
#include <arch/aarch64/power_ctrl.h>
#include <common/endianness.h>
#include <modules/dtb/dtb.h>
#include <modules/dtb/property.h>
#include <rendezvos/limits.h>
#include <rendezvos/mm/pmm.h>
#include <rendezvos/mm/vmm.h>
#include <rendezvos/smp/percpu.h>
#include <rendezvos/system/panic.h>

extern u64 L2_table, L1_table;
extern struct memory_regions m_regions;

static void
get_mem_prop_and_insert_regions(const void *fdt, int node, int parent,
                                struct property_type *property_types_addr)
{
        u64 addr, mem_len;

        for (int index = 0; fdt_read_reg(fdt,
                                         node,
                                         parent,
                                         index,
                                         property_types_addr,
                                         &addr,
                                         &mem_len)
                            == REND_SUCCESS;
             index++) {
                print("[ Phy_Mem\t@\t< 0x%lx , 0x%lx >]\n",
                      addr,
                      addr + mem_len);
                if (m_regions.memory_regions_insert(addr, mem_len)
                    != REND_SUCCESS) {
                        print("insert memory region [%lx %lx] fail\n",
                              addr,
                              mem_len);
                }
        }
}
static void arch_get_memory_regions(void *fdt)
{
        const char *memory_str = "memory\0";

        m_regions.memory_regions_init(&m_regions);
        raw_get_prop_from_dtb(fdt,
                              0,
                              -1,
                              property_types,
                              PROPERTY_TYPE_DEVICE_TYPE,
                              memory_str,
                              PROPERTY_TYPE_REG,
                              DTB_RAW_GET_PROP_MODE_MUL,
                              get_mem_prop_and_insert_regions);
}
void arch_init_pmm(struct setup_info *arch_setup_info,
                   vaddr *next_region_phy_start)
{
        struct fdt_header *dtb_header_ptr;
        struct fdt_reserve_entry *entry;

        dtb_header_ptr =
                (struct fdt_header *)(arch_setup_info
                                              ->boot_dtb_header_base_addr);

        arch_get_memory_regions(dtb_header_ptr);

        if (!m_regions.region_count)
                goto arch_init_pmm_error;

        print("[ DTB_DATA\t@\t< 0x%lx , 0x%lx >]\n",
              ROUND_DOWN((vaddr)dtb_header_ptr, MIDDLE_PAGE_SIZE),
              ROUND_UP((vaddr)dtb_header_ptr + MIDDLE_PAGE_SIZE,
                       MIDDLE_PAGE_SIZE));
        for (u64 off = SWAP_ENDIANNESS_32(dtb_header_ptr->off_mem_rsvmap);
             off < SWAP_ENDIANNESS_32(dtb_header_ptr->off_dt_struct);
             off += sizeof(struct fdt_reserve_entry)) {
                entry = (struct fdt_reserve_entry *)((u64)dtb_header_ptr + off);
                paddr rsv_addr = (paddr)SWAP_ENDIANNESS_64(entry->address);
                paddr rsv_size = SWAP_ENDIANNESS_64(entry->size);
                if (!rsv_addr && !rsv_size)
                        break;
                if (!rsv_size)
                        continue;
                u64 rsv_end = rsv_addr + (paddr)rsv_size;
                print("reserve_entry: address 0x%lx size: 0x%lx\n",
                      rsv_addr,
                      rsv_size);
                m_regions.memory_regions_reserve_region(rsv_addr, rsv_end);
        }
        *next_region_phy_start =
                KERNEL_VIRT_TO_PHY(arch_setup_info->map_end_virt_addr);
        return;
arch_init_pmm_error:
        kernel_halt();
}
