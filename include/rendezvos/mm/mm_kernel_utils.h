#ifndef _RENDEZVOS_MM_KERNEL_UTILS_H_
#define _RENDEZVOS_MM_KERNEL_UTILS_H_

#include <common/stdbool.h>
#include <common/mm.h>
#include <common/types.h>
#include <rendezvos/error.h>

/**
 * @file mm_kernel_utils.h
 * @brief Kernel mapping helpers for non-zone physical ranges (firmware / MMIO).
 *
 * Sibling of @c mm_user_utils. Frames here were **not** obtained from any
 * MemZone allocator (@c pmm_alloc), so they must not go through @c leaf_bind /
 * rmap. Compose @c have_mapped / @c map / @c unmap only — no radix.
 *
 * Always install into @c &root_vspace with the **current CPU's**
 * @c &percpu(Map_Handler). Requires @c enable_percpu + @c virt_mm_init.
 * Callers do not pass @c VSpace or handler.
 *
 * Two install contracts — named by **policy**:
 *
 * | Function                       | Policy |
 * |--------------------------------|--------|
 * | @c ensure_kernel_identity_range | ENSURE reachable via @c KERNEL_PHY_TO_VIRT; identity skip; no unmap |
 * | @c map_kernel_mmio_range        | Allocate VA in @c KERNEL_MMIO_VA_*; map; tear-downable |
 *
 * Tear-down for MMIO: @c unmap_kernel_mmio_range. ENSURE / firmware ranges are
 * not unmapped by design.
 *
 * ## Why MMIO is not identity
 *
 * Early design used identity empty-install (@c map_kernel_identity_empty_range)
 * for driver windows. Multiple MMIO regions in one 4 KiB phys page cannot share
 * one identity VA safely, so empty-identity was **replaced** by a dedicated
 * MMIO VA range (@c region_alloc + first-fit) + non-identity map. Same phys
 * page may appear at distinct VAs.
 *
 * @c KERNEL_MMIO_VA_* (48-bit high half), disjoint from identity and @c map_pages:
 * @code
 *   0xffff8000_00000000  identity (KERNEL_VIRT_OFFSET + phy)
 *   0xfffffe00_00000000  KERNEL_MMIO_VA_BASE  ──┐
 *   0xfffffe01_00000000  +4 GiB                 ─┘
 *   0xfffffffe_000000    map_pages (2 MiB)
 * @endcode
 *
 * Call @c mm_kernel_mmio_range_init once after @c virt_mm_init (kallocator ready)
 * and before any @c map_kernel_mmio_range / @c device_prepare. Early UART stays
 * on boot maps.
 *
 * @par Concurrency
 * No extra range lock beyond what @c map / @c unmap take, except the MMIO VA
 * allocator's @c cas_lock. Callers must still serialize use of a given device
 * window (one driver owner).
 */

/** Start of the kernel MMIO VA range (inclusive, page-aligned). */
#define KERNEL_MMIO_VA_BASE ((vaddr)0xfffffe0000000000ull)

/** Byte length of @c KERNEL_MMIO_VA_* (4 GiB). */
#define KERNEL_MMIO_VA_SIZE (4ull << 30)

/**
 * @brief Seed the @c KERNEL_MMIO_VA_* allocator (first-fit, byte units).
 *
 * Boot-order contract: once after @c virt_mm_init, before platform / driver MMIO.
 * Allocator tracks byte addresses; callers only allocate page-aligned lengths.
 */
error_t mm_kernel_mmio_range_init(void);

/**
 * @brief ENSURE @p [phy, phy+len) is reachable via identity VA.
 *
 * Typical callers: ACPI / firmware tables, IOAPIC / LAPIC MMIO that stay
 * mapped for the life of the kernel. Installs into @c &root_vspace with
 * @c &percpu(Map_Handler) (requires @c enable_percpu + @c virt_mm_init).
 *
 * @return @c REND_SUCCESS; or negative on bad parameters, non-identity
 *         collision, @c have_mapped walk error, or @c map failure.
 */
error_t ensure_kernel_identity_range(paddr phy, size_t len,
                                     ENTRY_FLAGS_t eflags);

/**
 * @brief Map @p [phy, phy+len) into a fresh MMIO VA window (replaces empty-identity).
 *
 * Rounds to covering 4 KiB pages, allocates that byte length from
 * @c KERNEL_MMIO_VA_* via @c region_allocator (first-fit), maps each with
 * @p eflags. @p *out_vaddr is the VA of @p phy (page offset preserved).
 *
 * On failure: no live mapping left from this call; MMIO VA range restored.
 *
 * @param out_vaddr Receives byte-accurate kernel VA of @p phy; @c 0 if @p len==0.
 */
error_t map_kernel_mmio_range(paddr phy, size_t len, ENTRY_FLAGS_t eflags,
                              vaddr *out_vaddr);

/**
 * @brief Unmap a window from @c map_kernel_mmio_range; free that MMIO VA range.
 *
 * @p mmio_va / @p len must match the map call. Replaces
 * @c unmap_kernel_identity_range for driver MMIO teardown.
 */
error_t unmap_kernel_mmio_range(vaddr mmio_va, size_t len);

#endif /* _RENDEZVOS_MM_KERNEL_UTILS_H_ */
