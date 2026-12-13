#include <common/align.h>
#include <common/mm.h>
#include <modules/log/log.h>
#include <rendezvos/error.h>
#include <rendezvos/mm/allocator.h>
#include <rendezvos/mm/map_handler.h>
#include <rendezvos/mm/mm_kernel_utils.h>
#include <rendezvos/mm/region_alloc.h>
#include <rendezvos/mm/vmm.h>
#include <rendezvos/smp/percpu.h>
#include <rendezvos/sync/cas_lock.h>

static bool identity_mapped_ppn_legal(ppn_t ppn, int entry_level,
                                      paddr page_phy)
{
        if (invalid_ppn(ppn))
                return false;
        if (entry_level == 3)
                return ppn == (ppn_t)PPN(page_phy);
        if (entry_level == 2)
                return ppn
                       == (ppn_t)PPN(ROUND_DOWN(page_phy, MIDDLE_PAGE_SIZE));
        return false;
}

error_t ensure_kernel_identity_range(paddr phy, size_t len,
                                     ENTRY_FLAGS_t eflags)
{
        struct VSpace *vs = &root_vspace;
        struct map_handler *handler = &percpu(Map_Handler);
        ENTRY_FLAGS_t leaf_eflags;
        paddr end, page_start, page_end, page_iter;
        error_t map_error;

        if (len == 0)
                return REND_SUCCESS;
        end = phy + len;
        if (end < phy)
                return -E_IN_PARAM;
        page_start = ROUND_DOWN(phy, PAGE_SIZE);
        page_end = ROUND_UP(end, PAGE_SIZE);

        leaf_eflags = entry_flags_rm_sw_flags(eflags);
        if (!(leaf_eflags & PAGE_ENTRY_VALID))
                return -E_IN_PARAM;

        for (page_iter = page_start; page_iter < page_end;
             page_iter += PAGE_SIZE) {
                int entry_level = 0;
                ppn_t ppn = have_mapped(vs,
                                        VPN(KERNEL_PHY_TO_VIRT(page_iter)),
                                        NULL,
                                        &entry_level,
                                        false,
                                        handler);

                if (!invalid_ppn(ppn)) {
                        if (!identity_mapped_ppn_legal(
                                    ppn, entry_level, page_iter)) {
                                pr_error(
                                        "[ KMAP ] ERROR: non-identity at phy=0x%lx\n",
                                        (u64)page_iter);
                                return -E_RENDEZVOS;
                        }
                        continue;
                }
                if (ppn != -E_REND_NOFOUND)
                        return (error_t)ppn;

                map_error = map(vs,
                                PPN(page_iter),
                                VPN(KERNEL_PHY_TO_VIRT(page_iter)),
                                3,
                                leaf_eflags,
                                handler);
                if (map_error != REND_SUCCESS) {
                        pr_error("[ KMAP ] ERROR: map fail phy=0x%lx e=%d\n",
                                 (u64)page_iter,
                                 map_error);
                        /* No rollback: caller fails the subsystem / boot. */
                        return map_error;
                }
        }
        return REND_SUCCESS;
}

/* --- MMIO VA ops --- */

static cas_lock_t mmio_va_lock;
static struct region_allocator mmio_va_allocator;

static struct region_node *mmio_region_node_alloc(void)
{
        struct allocator *cpu_kallocator = percpu(kallocator);

        if (!cpu_kallocator || !cpu_kallocator->m_alloc)
                return NULL;
        return cpu_kallocator->m_alloc(cpu_kallocator,
                                       sizeof(struct region_node));
}

static void mmio_region_node_free(struct region_node *node)
{
        struct allocator *cpu_kallocator = percpu(kallocator);

        if (cpu_kallocator && cpu_kallocator->m_free)
                cpu_kallocator->m_free(cpu_kallocator, node);
}

error_t mm_kernel_mmio_range_init(void)
{
        return region_allocator_init(&mmio_va_allocator,
                                     region_alloc_first_fit,
                                     (u64)KERNEL_MMIO_VA_BASE,
                                     (size_t)KERNEL_MMIO_VA_SIZE,
                                     mmio_region_node_alloc,
                                     mmio_region_node_free);
}

error_t map_kernel_mmio_range(paddr phy, size_t len, ENTRY_FLAGS_t eflags,
                              vaddr *out_vaddr)
{
        u64 va_base = 0;
        error_t err = REND_SUCCESS;
        size_t i;

        if (!out_vaddr)
                return -E_IN_PARAM;
        *out_vaddr = 0;
        if (len == 0)
                return REND_SUCCESS;
        u64 phys_end = (u64)phy + len;
        if (phys_end < (u64)phy)
                return -E_IN_PARAM;

        ENTRY_FLAGS_t leaf_eflags = entry_flags_rm_sw_flags(eflags);
        if (!(leaf_eflags & PAGE_ENTRY_VALID))
                return -E_IN_PARAM;

        u64 phys_base = ROUND_DOWN((u64)phy, PAGE_SIZE);
        u64 n_pages = ROUND_UP(phys_end, PAGE_SIZE) - phys_base;
        size_t page_off = (size_t)((u64)phy - phys_base);

        lock_cas(&mmio_va_lock);
        err = region_allocator_alloc(&mmio_va_allocator, n_pages, &va_base);
        unlock_cas(&mmio_va_lock);
        if (err != REND_SUCCESS)
                return err;

        for (i = 0; i < (size_t)(n_pages / PAGE_SIZE); i++) {
                err = map(&root_vspace,
                          PPN(phys_base + i * PAGE_SIZE),
                          VPN(va_base + i * PAGE_SIZE),
                          3,
                          leaf_eflags,
                          &percpu(Map_Handler));
                if (err != REND_SUCCESS)
                        goto fail_unmap;
        }

        *out_vaddr = (vaddr)(va_base + page_off);
        return REND_SUCCESS;

fail_unmap:
        pr_error("[ KMAP ] MMIO map fail phy=0x%lx va=0x%lx e=%d\n",
                 phys_base + i * PAGE_SIZE,
                 va_base + i * PAGE_SIZE,
                 (int)err);
        while (i > 0) {
                i--;
                (void)unmap(&root_vspace,
                            VPN(va_base + i * PAGE_SIZE),
                            0,
                            &percpu(Map_Handler));
        }
        lock_cas(&mmio_va_lock);
        (void)region_allocator_free(&mmio_va_allocator, va_base, n_pages);
        unlock_cas(&mmio_va_lock);
        return err;
}

error_t unmap_kernel_mmio_range(vaddr mmio_va, size_t len)
{
        u64 va_base, range_end;
        error_t err = REND_SUCCESS;

        if (len == 0)
                return REND_SUCCESS;
        range_end = (u64)mmio_va + len;
        if (range_end < (u64)mmio_va)
                return -E_IN_PARAM;

        va_base = ROUND_DOWN((u64)mmio_va, PAGE_SIZE);
        size_t n_pages = ROUND_UP(range_end, PAGE_SIZE) - va_base;
        if (va_base < (u64)KERNEL_MMIO_VA_BASE || va_base + n_pages < va_base
            || va_base + n_pages
                       > (u64)KERNEL_MMIO_VA_BASE + KERNEL_MMIO_VA_SIZE)
                return -E_IN_PARAM;

        for (size_t i = 0; i < (size_t)(n_pages / PAGE_SIZE); i++) {
                ppn_t ppn = unmap(&root_vspace,
                                  VPN(va_base + i * PAGE_SIZE),
                                  0,
                                  &percpu(Map_Handler));

                if (invalid_ppn(ppn) && ppn != (ppn_t)-E_REND_NOFOUND) {
                        pr_error("[ KMAP ] MMIO unmap fail va=0x%lx e=%d\n",
                                 va_base + i * PAGE_SIZE,
                                 (int)ppn);
                        err = (error_t)ppn;
                }
        }

        /*
         * Free the VA range only after every page unmap succeeded (or was
         * already absent). On partial failure, leave it reserved so a later
         * alloc cannot reuse a VA that may still have live PTEs.
         */
        if (err != REND_SUCCESS)
                return err;

        lock_cas(&mmio_va_lock);
        err = region_allocator_free(&mmio_va_allocator, va_base, n_pages);
        unlock_cas(&mmio_va_lock);
        return err;
}
