#include <common/string.h>
#include <modules/log/log.h>
#include <rendezvos/smp/percpu.h>
#include <rendezvos/error.h>
#include <rendezvos/mm/map_handler.h>
#include <rendezvos/mm/vmm.h>
#include <rendezvos/trap/irq_reentry_gate.h>
extern u64 L0_table[512];
extern u64 *MAP_L1_table, *MAP_L2_table, *MAP_L3_table;
error_t sys_init_map(struct pmm *pmm)
{
        ARCH_PFLAGS_t flags;

        if (!pmm)
                return -E_IN_PARAM;

        paddr vspace_root_addr = arch_get_current_kernel_vspace_root();
        flags = arch_decode_flags(0,
                                  PAGE_ENTRY_GLOBAL | PAGE_ENTRY_READ
                                          | PAGE_ENTRY_VALID
                                          | PAGE_ENTRY_WRITE);
        /*set map handler page table*/
        arch_set_L0_entry(
                KERNEL_VIRT_TO_PHY((vaddr)&MAP_L1_table),
                map_pages,
                (union L0_entry *)KERNEL_PHY_TO_VIRT(vspace_root_addr),
                flags);
        flags = arch_decode_flags(1,
                                  PAGE_ENTRY_GLOBAL | PAGE_ENTRY_READ
                                          | PAGE_ENTRY_VALID
                                          | PAGE_ENTRY_WRITE);
        arch_set_L1_entry(KERNEL_VIRT_TO_PHY((vaddr)&MAP_L2_table),
                          map_pages,
                          (union L1_entry *)&MAP_L1_table,
                          flags);
        flags = arch_decode_flags(2,
                                  PAGE_ENTRY_GLOBAL | PAGE_ENTRY_READ
                                          | PAGE_ENTRY_VALID
                                          | PAGE_ENTRY_WRITE);
        arch_set_L2_entry(KERNEL_VIRT_TO_PHY((vaddr)&MAP_L3_table),
                          map_pages,
                          (union L2_entry *)&MAP_L2_table,
                          flags);
        /*set kernel L1 tables, it must be BSP alloc and no other AP is alive.
         * No need to lock*/
        flags = arch_decode_flags(0,
                                  PAGE_ENTRY_GLOBAL | PAGE_ENTRY_READ
                                          | PAGE_ENTRY_VALID | PAGE_ENTRY_WRITE
                                          | PAGE_ENTRY_EXEC);
        for (int index = 256; index < 512; index++) {
                union L0_entry *L0_E =
                        ((union L0_entry *)KERNEL_PHY_TO_VIRT(vspace_root_addr))
                        + index;
                if (L0_E->entry != 0)
                        continue;
                size_t alloced_page_number;
                ppn_t ppn = pmm->pmm_alloc(pmm, 1, &alloced_page_number);
                if (alloced_page_number != 1 || invalid_ppn(ppn)) {
                        pr_error(
                                "[VMM] sys_init_map: L0[%d] L1 page alloc failed\n",
                                index);
                        return -E_RENDEZVOS;
                }
                arch_set_L0_entry(
                        PADDR(ppn),
                        KERNEL_VIRT_OFFSET
                                + (vaddr)(index - 256) * HUGE_PAGE_SIZE,
                        (union L0_entry *)KERNEL_PHY_TO_VIRT(vspace_root_addr),
                        flags);
        }
        return REND_SUCCESS;
}
error_t init_map(struct pmm *pmm)
{
        struct map_handler *handler = &percpu(Map_Handler);
        cpu_id_t cpu_id = percpu(cpu_number);
        size_t alloced_page_number;

        if (!pmm)
                return -E_IN_PARAM;
        handler->cpu_id = cpu_id;
        handler->pmm = pmm;
        vaddr map_vaddr = map_pages + (vaddr)cpu_id * PAGE_SIZE * 4;
        for (int i = 0; i < 4; i++) {
                handler->map_vaddr[i] = map_vaddr;
                handler->ppn_cache[i] =
                        pmm->pmm_alloc(pmm, 1, &alloced_page_number);
                handler->mapped_ppn[i] = -E_REND_NOFOUND;
                handler->slot_hold[i] = 0;
                if (invalid_ppn(handler->ppn_cache[i])
                    || alloced_page_number != 1) {
                        pr_error("[ERROR] init map no ppn can alloc\n");
                        /* Rollback: free already allocated pages */
                        for (int j = 0; j < i; j++) {
                                if (!invalid_ppn(handler->ppn_cache[j])) {
                                        pmm->pmm_free(
                                                pmm, handler->ppn_cache[j], 1);
                                        handler->ppn_cache[j] = -E_RENDEZVOS;
                                }
                        }
                        return -E_RENDEZVOS;
                }
                map_vaddr += PAGE_SIZE;
        }
        return REND_SUCCESS;
}
static void util_map(paddr p, struct map_handler *handler, int slot_id)
/*This function try to map one phy page to virtual page at the MAP_L3_table as a
 * tool to change data*/
{
        if ((ppn_t)PPN(p) == handler->mapped_ppn[slot_id])
                return;
        ARCH_PFLAGS_t flags;
        flags = arch_decode_flags(3,
                                  PAGE_ENTRY_GLOBAL | PAGE_ENTRY_READ
                                          | PAGE_ENTRY_VALID
                                          | PAGE_ENTRY_WRITE);
        arch_set_L3_entry(p,
                          handler->map_vaddr[slot_id],
                          (union L3_entry *)&MAP_L3_table,
                          flags);
        arch_tlb_invalidate_kernel_page(handler->map_vaddr[slot_id]);
        handler->mapped_ppn[slot_id] = PPN(p);
}

vaddr map_handler_map_slot(struct map_handler *handler, int slot_id, ppn_t ppn)
{
        irq_reentry_enter();
        if (!handler || slot_id < 0 || slot_id >= 4
            || (PADDR(ppn) & (PAGE_SIZE - 1)) != 0) {
                irq_reentry_leave();
                return 0;
        }
        vaddr v = handler->map_vaddr[slot_id];
        if (!v) {
                irq_reentry_leave();
                return 0;
        }
        util_map(PADDR(ppn), handler, slot_id);
        if (handler->slot_hold[slot_id]) {
                /* Remap of a slot the caller already holds. */
                irq_reentry_leave();
                return v;
        }
        handler->slot_hold[slot_id] = 1;
        /* Keep the gate until unmap_slot: the caller still uses this window. */
        return v;
}

void map_handler_unmap_slot(struct map_handler *handler, int slot_id)
{
        irq_reentry_enter();
        if (!handler || slot_id < 0 || slot_id >= 4) {
                irq_reentry_leave();
                return;
        }
        vaddr v = handler->map_vaddr[slot_id];
        bool held = handler->slot_hold[slot_id] != 0;
        if (v) {
                arch_set_L3_entry(
                        0, v, (union L3_entry *)&MAP_L3_table, PAGE_ENTRY_NONE);
                arch_tlb_invalidate_kernel_page(v);
                handler->mapped_ppn[slot_id] = -E_REND_NOFOUND;
        }
        handler->slot_hold[slot_id] = 0;
        irq_reentry_leave();
        if (held)
                irq_reentry_leave();
}

error_t map_handler_zero_page(struct map_handler *handler, ppn_t ppn)
{
        vaddr kva;

        if (!handler || invalid_ppn(ppn))
                return -E_IN_PARAM;
        if ((PADDR(ppn) & (PAGE_SIZE - 1)) != 0)
                return -E_IN_PARAM;

        kva = map_handler_map_slot(handler, 0, ppn);
        if (!kva)
                return -E_RENDEZVOS;
        memset((void *)kva, 0, PAGE_SIZE);
        map_handler_unmap_slot(handler, 0);
        return REND_SUCCESS;
}

error_t map_handler_copy_data_range(struct map_handler *handler,
                                    paddr dst_paddr, paddr src_paddr, u64 len)
{
        if (!handler || len == 0)
                return -E_IN_PARAM;

        /*
         * Copy potentially unaligned ranges by mapping each involved physical
         * page into a mapping-window slot.
         */
        while (len) {
                const paddr src_page = ROUND_DOWN(src_paddr, PAGE_SIZE);
                const paddr dst_page = ROUND_DOWN(dst_paddr, PAGE_SIZE);
                const u64 src_off = (u64)(src_paddr - src_page);
                const u64 dst_off = (u64)(dst_paddr - dst_page);

                /* Copy until either src or dst page boundary. */
                u64 chunk = PAGE_SIZE - src_off;
                u64 dst_room = PAGE_SIZE - dst_off;
                if (dst_room < chunk)
                        chunk = dst_room;
                if (chunk > len)
                        chunk = len;

                /* we must promise the copy must be right and if not, it must
                 * crash quickly, so there's a problem, if the calculate is
                 * wrong, and the memcpy cross the page boundary and we use slot
                 * 0 and 1, it will overwrite the slot 1's data so we use 0 and
                 * 2 slot, not 0 and 1 for those two pages are adjacent， It's
                 * defensive programming
                 */
                vaddr dst_kva = map_handler_map_slot(handler, 0, PPN(dst_page));
                vaddr src_kva = map_handler_map_slot(handler, 2, PPN(src_page));
                if (!dst_kva || !src_kva) {
                        map_handler_unmap_slot(handler, 2);
                        map_handler_unmap_slot(handler, 0);
                        return -E_RENDEZVOS;
                }

                memcpy((void *)(dst_kva + dst_off),
                       (const void *)(src_kva + src_off),
                       chunk);

                /* Keep window clean to avoid leaking stale mappings. */
                map_handler_unmap_slot(handler, 2);
                map_handler_unmap_slot(handler, 0);

                src_paddr += chunk;
                dst_paddr += chunk;
                len -= chunk;
        }

        return REND_SUCCESS;
}
/*
 * User VA <-> kernel buffer via have_mapped(pin) + copy_data_range + pmm_free.
 */
error_t map_handler_user_kernel_copy(VSpace *vs, u64 user_va, void *kbuf,
                                     size_t len, bool to_user)
{
        struct map_handler *handler = &percpu(Map_Handler);
        size_t done = 0;

        if (len == 0) {
                return REND_SUCCESS;
        }
        if (!vs || vs == &root_vspace || !vs->pmm || !vs->vspace_root_addr
            || !vs->root_radix) {
                return -E_IN_PARAM;
        }
        if (!kbuf) {
                return -E_IN_PARAM;
        }

        while (done < len) {
                vaddr uva = (vaddr)user_va + (vaddr)done;
                vaddr page_base = ROUND_DOWN(uva, PAGE_SIZE);
                size_t page_off = (size_t)(uva - page_base);
                size_t chunk = PAGE_SIZE - page_off;
                ENTRY_FLAGS_t pte_flags = 0;
                int level = 0;
                ppn_t uppn;
                paddr user_p;
                paddr kern_p;
                error_t e;

                if (chunk > len - done) {
                        chunk = len - done;
                }

                uppn = have_mapped(
                        vs, VPN(page_base), &pte_flags, &level, true, handler);
                if (invalid_ppn(uppn) || !(pte_flags & PAGE_ENTRY_VALID)
                    || level != 3) {
                        return -E_RENDEZVOS;
                }

                user_p = PADDR(uppn) + (paddr)page_off;
                kern_p = KERNEL_VIRT_TO_PHY((vaddr)kbuf + (vaddr)done);

                if (to_user) {
                        e = map_handler_copy_data_range(
                                handler, user_p, kern_p, (u64)chunk);
                } else {
                        e = map_handler_copy_data_range(
                                handler, kern_p, user_p, (u64)chunk);
                }
                /* Unpin even on copy failure (ownership share from pin). */
                (void)vs->pmm->pmm_free(vs->pmm, uppn, 1);
                if (e != REND_SUCCESS) {
                        return e;
                }
                done += chunk;
        }
        return REND_SUCCESS;
}
error_t map(VSpace *vs, ppn_t ppn, vpn_t vpn, int level, ENTRY_FLAGS_t eflags,
            struct map_handler *handler)
{
        ARCH_PFLAGS_t flags = 0;
        ENTRY_FLAGS_t entry_flags = 0;
        const ENTRY_FLAGS_t nonfinal_must_flags =
                PAGE_ENTRY_VALID | PAGE_ENTRY_READ | PAGE_ENTRY_WRITE
                | PAGE_ENTRY_USER | PAGE_ENTRY_EXEC;
        paddr p = PADDR(ppn);
        vaddr v = VADDR(vpn);
        paddr next_level_paddr = 0;
        i64 pmm_res = 0;
        error_t res = REND_SUCCESS;
        size_t alloced_page_number;
        const bool allow_remap = (eflags & PAGE_ENTRY_REMAP) != 0;
        eflags = entry_flags_rm_sw_flags(eflags);
        /*for a new alloced page, we must memset to all 0, use this flag to
         * decide whether memset*/

        irq_reentry_enter();
        if (!vs || !handler || !handler->pmm) {
                irq_reentry_leave();
                return -E_IN_PARAM;
        }
        /*=== === === L0 table === === ===*/
        /*some check*/
        if (level != 2 && level != 3) {
                pr_error("[ ERROR ] we only support 2M/4K mapping\n");
                res = -E_IN_PARAM;
                goto map_fail;
        }
        if (invalid_ppn(ppn) || !vpn || !handler) {
                pr_error("[ ERROR ] input arguments error\n");
                res = -E_IN_PARAM;
                goto map_fail;
        }

        /*for the buddy can only alloc 2M at most*/
        /*
                        if no root page
                        the function was tried to allocator new one with the pmm
           allocator but I change the logic, we directly think it's illegal and
           it must use new_vs_root function to generate a new one
                */
        if (!(vs->vspace_root_addr)) {
                pr_error("[ ERROR ] No vs root\n");
                res = -E_RENDEZVOS;
                goto map_fail;
        } else if (ROUND_DOWN(vs->vspace_root_addr, PAGE_SIZE)
                   != vs->vspace_root_addr) {
                pr_error(
                        "[ ERROR ] wrong vspace root paddr in mapping, please check\n");
                res = -E_RENDEZVOS;
                goto map_fail;
        }
        /*map the L0 table to one L3 table entry*/
        util_map(vs->vspace_root_addr, handler, 0);
        /*use map util table to change the L0 table*/

        lock_mcs(&vs->vspace_lock, &handler->vspace_lock_node);
        /*
                Do not try to add a small lock between l2 and l3 table
                for it might memset to clean it
                so actually all the code need to be locked
        */
        union L0_entry *L0_E =
                &((union L0_entry *)(handler->map_vaddr[0]))[L0_INDEX(v)];
        entry_flags = arch_encode_flags(0, (ARCH_PFLAGS_t)L0_E->entry);
        next_level_paddr = L0_entry_addr((*L0_E));
        if (!(entry_flags & PAGE_ENTRY_VALID)) {
                /*
                   no next level page, need alloc one
                   but this alloc might a bit complex under
                   kernel ，consider one thing: if the vs1 kernel add a new
                   entry at level 0 but the vs0 didn't add and now a vs change
                   happen,the kernel might find it miss something so we just
                   sync it with the init level 0 table . besides, we need to add
                   a logic like that: if a pagetable fault happened under kernel
                   we must check whether that is caused by
                   sync first and then call the page fault handler provide by
                   upper kernel module
                   FIX:it's impossible to boardcast, so we have to alloc all the
                   256 L1 tables first, see sys_init_map
                */
                if (invalid_ppn(handler->ppn_cache[1])) {
                        pr_error("[ ERROR ] L1 try alloc ppn fail\n");
                        res = -E_RENDEZVOS;
                        goto map_unlock;
                }
                next_level_paddr = PADDR(handler->ppn_cache[1]);
                handler->ppn_cache[1] = -E_RENDEZVOS;
                flags = arch_decode_flags(0, nonfinal_must_flags);
                /* Zero before linking — HW walkers ignore vspace_lock. */
                util_map(next_level_paddr, handler, 1);
                memset((char *)(handler->map_vaddr[1]), 0, PAGE_SIZE);
                arch_set_L0_entry(next_level_paddr,
                                  v,
                                  (union L0_entry *)(handler->map_vaddr[0]),
                                  flags);
        } else {
                util_map(next_level_paddr, handler, 1);
        }
        /*=== === === L1 table === === ===*/
        /*use map util table to change the L1 table*/
        union L1_entry *L1_E =
                &((union L1_entry *)(handler->map_vaddr[1]))[L1_INDEX(v)];
        entry_flags = arch_encode_flags(1, (ARCH_PFLAGS_t)L1_E->entry);
        next_level_paddr = L1_entry_addr((*L1_E));
        if (!(entry_flags & PAGE_ENTRY_VALID)) {
                /*no next level page, need alloc one*/
                if (invalid_ppn(handler->ppn_cache[2])) {
                        pr_error("[ ERROR ] L2 try alloc ppn fail\n");
                        res = -E_RENDEZVOS;
                        goto map_unlock;
                }
                next_level_paddr = PADDR(handler->ppn_cache[2]);
                handler->ppn_cache[2] = -E_RENDEZVOS;
                flags = arch_decode_flags(1, nonfinal_must_flags);
                util_map(next_level_paddr, handler, 2);
                memset((char *)(handler->map_vaddr[2]), 0, PAGE_SIZE);
                arch_set_L1_entry(next_level_paddr,
                                  v,
                                  (union L1_entry *)(handler->map_vaddr[1]),
                                  flags);
        } else {
                util_map(next_level_paddr, handler, 2);
        }
        /*=== === === L2 table === === ===*/
        /*use map util table to change the L2 table*/
        if (level == 2) {
                /*ppn and vpn must be 2M aligned*/
                if (ROUND_DOWN(v, MIDDLE_PAGE_SIZE) != v
                    || ROUND_DOWN(p, MIDDLE_PAGE_SIZE) != p) {
                        pr_error(
                                "[ ERROR ] the ppn and vpn must be 2M aligned p %lx v%lx\n",
                                p,
                                v);
                        res = -E_IN_PARAM;
                        goto map_unlock;
                }
                flags = arch_decode_flags(2, PAGE_ENTRY_HUGE | eflags);
                union L2_entry *L2_E = &(
                        (union L2_entry *)(handler->map_vaddr[2]))[L2_INDEX(v)];
                entry_flags = arch_encode_flags(2, (ARCH_PFLAGS_t)L2_E->entry);
                next_level_paddr = L2_entry_addr((*L2_E));
                if (!(entry_flags & PAGE_ENTRY_VALID)) {
                        /*we must let the ppn and vpn all 2M aligned*/
                        if ((vpn & mask_9_bit) || (ppn & mask_9_bit)) {
                                pr_error(
                                        "the vpn and ppn must all 2M aligned\n");
                                res = -E_RENDEZVOS;
                                goto map_unlock;
                        }
                        arch_set_L2_entry(
                                p,
                                v,
                                (union L2_entry *)(handler->map_vaddr[2]),
                                flags);
                        goto map_succ;
                }
                if (next_level_paddr != p) {
                        /*
                           there might have one special case: if I map a 4K page
                           and then unmap it, the 2M page entry still there, and
                           then if I try to map it to a 2M page it will cause an
                           error, but the 4K page is unmapped, so it must be
                           right logically

                           to avoid this problem, here we need to check the
                           valid and whether is the end page table of this entry
                           and map the level 3 page table to the next entry(if
                           it's valid), and then check all the entry in the
                           level 3 page table

                           1/if it's not valid and not the final page table but
                           still have value, we do not let the page table swap
                           out to the disk, it must be an error

                           2/if it's not valid but have value and is final, it
                           means the 2M page is swap out, a remap happend

                           3/if it's valid and not the final page table, we need
                           to map and check all the entry's

                           4/if it's valid(must have value) and the final page
                           table, we also have a remap event
                        */
                        if ((entry_flags & PAGE_ENTRY_VALID)
                            && !is_final_level_pt(2, entry_flags)) {
                                /* Case 3: Valid L3 page table (4K mappings
                                 * exist) */
                                vaddr l3_scan_vaddr = handler->map_vaddr[3];
                                util_map(next_level_paddr, handler, 3);

                                /* Scan L3 table to check if any 4K entries are
                                 * in use */
                                bool have_filled_entry = false;
                                for (vaddr vaddr_iter = l3_scan_vaddr;
                                     vaddr_iter < l3_scan_vaddr + PAGE_SIZE;
                                     vaddr_iter += sizeof(union L3_entry)) {
                                        if (((union L3_entry *)vaddr_iter)
                                                    ->entry) {
                                                have_filled_entry = true;
                                                break;
                                        }
                                }

                                if (have_filled_entry) {
                                        /* L3 page table has active 4K mappings
                                         * - cannot upgrade to 2M */
                                        pr_error(
                                                "[ MAP ] cannot map 2M page: L3 page table has active 4K entries (old: 0x%lx, new: 0x%lx)\n",
                                                next_level_paddr,
                                                p);
                                        res = -E_RENDEZVOS;
                                        goto map_unlock;
                                }

                                /* L3 page table is completely empty - safe to
                                 * free and upgrade to 2M */
                                struct pmm *pmm_ptr = handler->pmm;
                                pmm_res = pmm_ptr->pmm_free(
                                        pmm_ptr, (i64)PPN(next_level_paddr), 1);
                                if (pmm_res) {
                                        pr_error(
                                                "[ MAP ] failed to free empty L3 page table (ppn: 0x%lx)\n",
                                                PPN(next_level_paddr));
                                        res = -E_RENDEZVOS;
                                        goto map_unlock;
                                }
                                pr_debug(
                                        "[ MAP ] upgraded empty L3 page table to 2M mapping\n");

                                /* Establish the new 2M mapping */
                                arch_set_L2_entry(
                                        p,
                                        v,
                                        (union L2_entry
                                                 *)(handler->map_vaddr[2]),
                                        flags);
                                goto map_succ;

                        } else if (entry_flags & PAGE_ENTRY_VALID) {
                                /* Case 4: Valid L2 entry mapping another 2M
                                 * page */
                                pr_error(
                                        "[ MAP ] cannot map 2M page: different physical page already mapped (old: 0x%lx, new: 0x%lx)\n",
                                        next_level_paddr,
                                        p);
                                res = -E_RENDEZVOS;
                                goto map_unlock;

                        } else {
                                /* Case 1 & 2: Invalid entry with non-zero
                                 * physical address */
                                /* This indicates data corruption or an
                                 * uninitialized page table entry */
                                if (next_level_paddr != 0) {
                                        pr_error(
                                                "[ MAP ] invalid entry with non-zero physical address 0x%lx (possible data corruption)\n",
                                                next_level_paddr);
                                        res = -E_RENDEZVOS;
                                        goto map_unlock;
                                }
                                /* next_level_paddr == 0: truly empty entry,
                                 * should not reach here */
                                pr_error(
                                        "[ MAP ] unexpected empty entry in != branch\n");
                                res = -E_RENDEZVOS;
                                goto map_unlock;
                        }
                }

                /*
                 * Remap same physical page: update flags (mprotect scenario).
                 * Entry is already known VALID from the empty check above.
                 */
                pr_debug(
                        "[ MAP ] remapping same 2M physical page with updated flags (addr: 0x%lx, old_flags: 0x%lx, new_flags: 0x%lx)\n",
                        v,
                        entry_flags,
                        flags);
                arch_set_L2_entry(
                        p, v, (union L2_entry *)(handler->map_vaddr[2]), flags);
                goto map_succ;
        } else {
                union L2_entry *L2_E = &(
                        (union L2_entry *)(handler->map_vaddr[2]))[L2_INDEX(v)];
                entry_flags = arch_encode_flags(2, (ARCH_PFLAGS_t)L2_E->entry);
                next_level_paddr = L2_entry_addr((*L2_E));
                if (!(entry_flags & PAGE_ENTRY_VALID)) {
                        /*no next level page, need alloc one*/
                        if (invalid_ppn(handler->ppn_cache[3])) {
                                pr_error("[ ERROR ] L3 try alloc ppn fail\n");
                                res = -E_RENDEZVOS;
                                goto map_unlock;
                        }
                        next_level_paddr = PADDR(handler->ppn_cache[3]);
                        handler->ppn_cache[3] = -E_RENDEZVOS;
                        flags = arch_decode_flags(2, nonfinal_must_flags);
                        util_map(next_level_paddr, handler, 3);
                        memset((char *)(handler->map_vaddr[3]), 0, PAGE_SIZE);
                        arch_set_L2_entry(
                                next_level_paddr,
                                v,
                                (union L2_entry *)(handler->map_vaddr[2]),
                                flags);
                } else {
                        util_map(next_level_paddr, handler, 3);
                }
        }
        /*=== === === L3 table === === ===*/
        /*map the L2 table to one L3 table entry*/
        if (entry_flags & PAGE_ENTRY_HUGE) {
                pr_error(
                        "[ MAP ] try to map a level 3 page but a level 2 page have mapped here\n");
                res = -E_RENDEZVOS;
                goto map_unlock;
        }
        util_map(next_level_paddr, handler, 3);
        /*use map util table to change the L3 table*/
        union L3_entry *L3_E =
                &((union L3_entry *)(handler->map_vaddr[3]))[L3_INDEX(v)];
        entry_flags = arch_encode_flags(3, (ARCH_PFLAGS_t)L3_E->entry);
        next_level_paddr = L3_entry_addr((*L3_E));
        if (!(entry_flags & PAGE_ENTRY_VALID)) { /*seems more likely*/
                /*we give the ppn, and no need to alloc another page*/
                flags = arch_decode_flags(3, eflags);
                arch_set_L3_entry(
                        p, v, (union L3_entry *)(handler->map_vaddr[3]), flags);
                goto map_succ;
        }

        flags = arch_decode_flags(3, eflags);
        if (next_level_paddr != p && !allow_remap) {
                /* Different physical page and not allowed 4K remap */
                pr_error(
                        "[ MAP ] cannot map 4K page: different physical page already mapped (old: 0x%lx, new: 0x%lx, vaddr: 0x%lx)\n",
                        next_level_paddr,
                        p,
                        v);
                res = -E_RENDEZVOS;
                goto map_unlock;
        } else {
                // pr_debug(
                //         "[ MAP ] remapping same 4K physical page with updated
                //         flags (vaddr: 0x%lx, old_flags: 0x%lx, new_flags:
                //         0x%lx)\n", v, entry_flags, flags);
        }
        arch_set_L3_entry(
                p, v, (union L3_entry *)(handler->map_vaddr[3]), flags);
map_succ:
        if (v >= KERNEL_VIRT_OFFSET)
                arch_tlb_invalidate_kernel_page_all_core(v);
        else
                arch_tlb_invalidate_page_all_core(
                        vs->asid, v, &vs->tlb_cpu_mask);
map_unlock:
        unlock_mcs(&vs->vspace_lock, &handler->vspace_lock_node);
map_fail:
        /*
         * Replenish ppn_cache[] slots consumed during this map attempt. We do
         * not roll back already-installed page-table pages here: kernel page
         * table growth is bounded by design and parameters; user page tables
         * are torn down on process exit. Unbounded growth would indicate
         * leakage or misuse above this layer, not something to fix by rollback.
         */
        struct pmm *pmm_ptr = handler->pmm;
        for (int i = 0; i < 4; i++) {
                if (handler->ppn_cache[i] == -E_RENDEZVOS) {
                        handler->ppn_cache[i] = pmm_ptr->pmm_alloc(
                                pmm_ptr, 1, &alloced_page_number);
                }
        }
        irq_reentry_leave();
        return res;
}

ppn_t unmap(VSpace *vs, vpn_t vpn, u64 new_entry_addr,
            struct map_handler *handler)
{
        irq_reentry_enter();
        if (!vs || !handler) {
                irq_reentry_leave();
                return -E_IN_PARAM;
        }
        lock_mcs(&vs->vspace_lock, &handler->vspace_lock_node);
        vaddr v = VADDR(vpn);
        paddr next_level_paddr = 0;
        ENTRY_FLAGS_t entry_flags = 0;
        union L0_entry *L0_E;
        union L1_entry *L1_E;
        union L2_entry *L2_E;
        union L3_entry *L3_E;
        ppn_t ppn = -E_REND_NOFOUND;
        if (!vs->vspace_root_addr || !vpn) {
                pr_error("[ ERROR ] unmap input is not right\n");
                ppn = -E_IN_PARAM;
                goto unmap_fail;
        } else if (ROUND_DOWN(vs->vspace_root_addr, PAGE_SIZE)
                   != vs->vspace_root_addr) {
                pr_error(
                        "[ ERROR ] wrong vspace root paddr 0x%lx in mapping, please check\n",
                        vs->vspace_root_addr);
                ppn = -E_IN_PARAM;
                goto unmap_fail;
        }
        /*=== === === L0 table === === ===*/
        util_map(vs->vspace_root_addr, handler, 0);
        L0_E = &((union L0_entry *)(handler->map_vaddr[0]))[L0_INDEX(v)];
        entry_flags = arch_encode_flags(0, (ARCH_PFLAGS_t)L0_E->entry);
        next_level_paddr = L0_entry_addr((*L0_E));
        if (!(entry_flags & PAGE_ENTRY_VALID)) /*we will not swap out the l0
                                                  page*/
        {
                pr_error(
                        "[ ERROR ] L0 entry not mapped, entry is 0x%lx, unmap error\n",
                        L0_E->entry);
                ppn = -E_RENDEZVOS;
                goto unmap_fail;
        }

        /*=== === === L1 table === === ===*/
        util_map(next_level_paddr, handler, 1);
        L1_E = &((union L1_entry *)(handler->map_vaddr[1]))[L1_INDEX(v)];
        entry_flags = arch_encode_flags(1, (ARCH_PFLAGS_t)L1_E->entry);
        next_level_paddr = L1_entry_addr((*L1_E));
        if (!(entry_flags & PAGE_ENTRY_VALID)) /*we will
                                                                       not swap
                                                                       out the
                                                                       l1 page*/
        {
                pr_error("[ ERROR ] L1 entry not mapped, unmap error\n");
                ppn = -E_RENDEZVOS;
                goto unmap_fail;
        } else if (is_final_level_pt(1, entry_flags)) {
                pr_error("[ ERROR ] we do not use 1G huge page, unmap error\n");
                ppn = -E_RENDEZVOS;
                goto unmap_fail;
        }

        /*=== === === L2 table === === ===*/
        util_map(next_level_paddr, handler, 2);
        L2_E = &((union L2_entry *)(handler->map_vaddr[2]))[L2_INDEX(v)];
        entry_flags = arch_encode_flags(2, (ARCH_PFLAGS_t)L2_E->entry);
        next_level_paddr = L2_entry_addr((*L2_E));
        if (!(entry_flags & PAGE_ENTRY_VALID)) /*we will not swap out the l2
                                                  page*/
        {
                pr_error("[ ERROR ] L2 entry %lx not mapped, unmap error\n",
                         L2_E->entry);
                ppn = -E_RENDEZVOS;
                goto unmap_fail;
        } else if (is_final_level_pt(2, entry_flags)) {
                /*check the vpn 2M aligned*/
                if (vpn & mask_9_bit) {
                        pr_error(
                                "[ ERROR ] try to unmap a 2M entry %lx %lx %lx %d, but vpn is not 2M  aligned\n",
                                L2_E->entry,
                                entry_flags,
                                v,
                                per_cpu(cpu_number, handler->cpu_id));
                        ppn = -E_RENDEZVOS;
                        goto unmap_fail;
                }
                ppn = PPN(next_level_paddr);
                L2_E->entry = 0;
                L2_E->paddr = new_entry_addr;
                goto unmap_succ;
        }

        /*=== === === L3 table === === ===*/
        util_map(next_level_paddr, handler, 3);
        L3_E = &((union L3_entry *)(handler->map_vaddr[3]))[L3_INDEX(v)];
        entry_flags = arch_encode_flags(3, (ARCH_PFLAGS_t)L3_E->entry);
        next_level_paddr = L3_entry_addr((*L3_E));
        if (entry_flags & PAGE_ENTRY_VALID)
                ppn = PPN(next_level_paddr);
        L3_E->entry = 0;
        L3_E->paddr = new_entry_addr;
unmap_succ:
        if (v >= KERNEL_VIRT_OFFSET)
                arch_tlb_invalidate_kernel_page_all_core(v);
        else
                arch_tlb_invalidate_page_all_core(
                        vs->asid, v, &vs->tlb_cpu_mask);
unmap_fail:
        unlock_mcs(&vs->vspace_lock, &handler->vspace_lock_node);
        irq_reentry_leave();
        return ppn;
}
ppn_t have_mapped(VSpace *vs, vpn_t vpn, ENTRY_FLAGS_t *entry_flags_out,
                  int *entry_level_out, bool pin, struct map_handler *handler)
{
        vaddr v = VADDR(vpn);
        ppn_t ppn = -E_REND_NOFOUND;
        ENTRY_FLAGS_t entry_flags = 0;
        ENTRY_FLAGS_t entry_mask = 0;
        int entry_level = 0;
        union L0_entry *L0_E;
        union L1_entry *L1_E;
        union L2_entry *L2_E;
        union L3_entry *L3_E;
        irq_reentry_enter();
        if (entry_flags_out) {
                entry_mask = *entry_flags_out;
                *entry_flags_out = 0;
        }
        if (entry_level_out)
                *entry_level_out = 0;
        if (!vs || !vs->vspace_root_addr || !vpn || !handler) {
                pr_error("[ ERROR ] check input is not right\n");
                ppn = -E_IN_PARAM;
                goto have_mapped_fail;
        } else if (ROUND_DOWN(vs->vspace_root_addr, PAGE_SIZE)
                   != vs->vspace_root_addr) {
                pr_error(
                        "[ ERROR ] wrong vspace root paddr 0x%lx in mapping, please check\n",
                        vs->vspace_root_addr);
                ppn = -E_RENDEZVOS;
                goto have_mapped_fail;
        }
        lock_mcs(&vs->vspace_lock, &handler->vspace_lock_node);
        /*=== === === L0 table === === ===*/
        util_map(vs->vspace_root_addr, handler, 0);
        L0_E = &((union L0_entry *)(handler->map_vaddr[0]))[L0_INDEX(v)];
        entry_flags = arch_encode_flags(0, (ARCH_PFLAGS_t)L0_E->entry);
        if (!(entry_flags & PAGE_ENTRY_VALID))
                goto have_mapped_unlock;
        ppn = (ppn_t)L0_E->paddr;

        /*=== === === L1 table === === ===*/
        util_map(PADDR(ppn), handler, 1);
        L1_E = &((union L1_entry *)(handler->map_vaddr[1]))[L1_INDEX(v)];
        entry_flags = arch_encode_flags(1, (ARCH_PFLAGS_t)L1_E->entry);
        if (!(entry_flags & PAGE_ENTRY_VALID)) {
                ppn = -E_REND_NOFOUND;
                goto have_mapped_unlock;
        }
        if (is_final_level_pt(1, entry_flags)) {
                pr_error("[ ERROR ] we do not use 1G huge page, check error\n");
                ppn = -E_RENDEZVOS;
                goto have_mapped_unlock;
        }
        ppn = (ppn_t)L1_E->paddr;

        /*=== === === L2 table === === ===*/
        util_map(PADDR(ppn), handler, 2);
        L2_E = &((union L2_entry *)(handler->map_vaddr[2]))[L2_INDEX(v)];
        entry_flags = arch_encode_flags(2, (ARCH_PFLAGS_t)L2_E->entry);
        if (!(entry_flags & PAGE_ENTRY_VALID)) {
                ppn = -E_REND_NOFOUND;
                goto have_mapped_unlock;
        }
        ppn = (ppn_t)L2_E->paddr;
        if (is_final_level_pt(2, entry_flags)) {
                if (entry_mask & PAGE_ENTRY_ACCESSED)
                        arch_entry_clear_accessed(&L2_E->entry);
                entry_level = 2;
                goto have_mapped_succ;
        }

        /*=== === === L3 table === === ===*/
        util_map(PADDR(ppn), handler, 3);
        L3_E = &((union L3_entry *)(handler->map_vaddr[3]))[L3_INDEX(v)];
        entry_flags = arch_encode_flags(3, (ARCH_PFLAGS_t)L3_E->entry);
        if (!(entry_flags & PAGE_ENTRY_VALID)) {
                /*
                 * when VALID=0 but paddr field is non-zero,
                 * it can store some info, used for some where like swap.
                 */
                if (L3_entry_addr((*L3_E)) != 0) {
                        /* just return the -paddr , not ppn. */
                        ppn = -L3_entry_addr((*L3_E));
                } else {
                        ppn = -E_REND_NOFOUND;
                }
                goto have_mapped_unlock;
        }
        entry_level = 3;
        if (entry_mask & PAGE_ENTRY_ACCESSED)
                arch_entry_clear_accessed(&L3_E->entry);
        ppn = (ppn_t)L3_E->paddr;
have_mapped_succ:
        if (pin) {
                /*
                 * Still holding vspace_lock so unmap cannot finish; get under
                 * pmm lock (nested like map()). Drop pin later with pmm_free.
                 */
                if (!vs->pmm
                    || pmm_change_pages_ref(vs->pmm, ppn, 1, true)
                               != REND_SUCCESS) {
                        ppn = -E_RENDEZVOS;
                        goto have_mapped_unlock;
                }
        }
        if (entry_flags_out)
                *entry_flags_out = entry_flags;
        if (entry_level_out)
                *entry_level_out = entry_level;
have_mapped_unlock:
        unlock_mcs(&vs->vspace_lock, &handler->vspace_lock_node);
have_mapped_fail:
        irq_reentry_leave();
        return ppn;
}
paddr new_vs_root(paddr old_vs_root_paddr, struct map_handler *handler)
{
        /*no need to lock here*/
        paddr vs_root = 0;
        size_t alloced_page_number;
        irq_reentry_enter();
        if (!handler || !handler->pmm || invalid_ppn(handler->ppn_cache[0])) {
                pr_error("[ ERROR ] L0 try alloc vspace root ppn fail\n");
                goto new_vs_root_fail;
        }
        vs_root = PADDR(handler->ppn_cache[0]);
        handler->ppn_cache[0] = -E_RENDEZVOS;
        util_map(vs_root, handler, 0);

        /*
                memcpy the kernel part, which copy from the root vs kernel part
        */

        memcpy((void *)(handler->map_vaddr[0] + PAGE_SIZE / 2),
               (void *)((vaddr)(&L0_table) + PAGE_SIZE / 2),
               PAGE_SIZE / 2);

        /*
         * Here we only provide an interface for copy user part L0 entry from
         * old_vs_root_paddr, but COW might use a deep(I mean build a new page
         * table tree, and only share L3 pte) In that case this interface should
         * not use.
         */
        if (old_vs_root_paddr) {
                util_map(old_vs_root_paddr, handler, 1);
                memcpy((void *)(handler->map_vaddr[0]),
                       (void *)(handler->map_vaddr[1]),
                       PAGE_SIZE / 2);
        } else {
                memset((void *)(handler->map_vaddr[0]), 0, PAGE_SIZE / 2);
        }

        if (handler->ppn_cache[0] == -E_RENDEZVOS) {
                struct pmm *pmm_ptr = handler->pmm;
                handler->ppn_cache[0] =
                        pmm_ptr->pmm_alloc(pmm_ptr, 1, &alloced_page_number);
        }
new_vs_root_fail:
        irq_reentry_leave();
        return vs_root;
}

error_t vspace_free_user_pt(VSpace *vs, struct map_handler *handler)
{
        irq_reentry_enter();
        if (!handler || !handler->pmm || !vs->vspace_root_addr) {
                irq_reentry_leave();
                return -E_IN_PARAM;
        }

        const u32 pt_entries_per_table = (u32)(PAGE_SIZE / PTE_SIZE);

        util_map(vs->vspace_root_addr, handler, 0);
        union L0_entry *l0_table = (union L0_entry *)handler->map_vaddr[0];

        bool root_nonempty = false;

        /* User canonical space: L0 scans only the lower half. */
        for (u32 l0_index = 0; l0_index < pt_entries_per_table / 2;
             l0_index++) {
                ENTRY_FLAGS_t l0_flags = arch_encode_flags(
                        0, (ARCH_PFLAGS_t)l0_table[l0_index].entry);
                if (!(l0_flags & PAGE_ENTRY_VALID))
                        continue;

                paddr l1_table_paddr = L0_entry_addr(l0_table[l0_index]);
                util_map(l1_table_paddr, handler, 1);
                union L1_entry *l1_table =
                        (union L1_entry *)handler->map_vaddr[1];

                bool l1_nonempty = false;

                for (u32 l1_index = 0; l1_index < pt_entries_per_table;
                     l1_index++) {
                        ENTRY_FLAGS_t l1_flags = arch_encode_flags(
                                1, (ARCH_PFLAGS_t)l1_table[l1_index].entry);
                        if (!(l1_flags & PAGE_ENTRY_VALID))
                                continue;

                        /* Unsupported huge/final-level: keep this path. */
                        if (is_final_level_pt(1, l1_flags)) {
                                root_nonempty = true;
                                l1_nonempty = true;
                                continue;
                        }

                        paddr l2_table_paddr =
                                L1_entry_addr(l1_table[l1_index]);
                        util_map(l2_table_paddr, handler, 2);
                        union L2_entry *l2_table =
                                (union L2_entry *)handler->map_vaddr[2];

                        bool l2_nonempty = false;

                        for (u32 l2_index = 0; l2_index < pt_entries_per_table;
                             l2_index++) {
                                ENTRY_FLAGS_t l2_flags = arch_encode_flags(
                                        2,
                                        (ARCH_PFLAGS_t)l2_table[l2_index].entry);
                                if (!(l2_flags & PAGE_ENTRY_VALID))
                                        continue;

                                /* Unsupported huge/final-level: keep this path.
                                 */
                                if (is_final_level_pt(2, l2_flags)) {
                                        root_nonempty = true;
                                        l2_nonempty = true;
                                        continue;
                                }

                                paddr l3_table_paddr =
                                        L2_entry_addr(l2_table[l2_index]);
                                util_map(l3_table_paddr, handler, 3);
                                union L3_entry *l3_table =
                                        (union L3_entry *)handler->map_vaddr[3];

                                bool l3_nonempty = false;
                                for (u32 l3_index = 0;
                                     l3_index < pt_entries_per_table;
                                     l3_index++) {
                                        ENTRY_FLAGS_t l3_flags =
                                                arch_encode_flags(
                                                        3,
                                                        (ARCH_PFLAGS_t)
                                                                l3_table[l3_index]
                                                                        .entry);
                                        if (l3_flags & PAGE_ENTRY_VALID) {
                                                l3_nonempty = true;
                                                break;
                                        }
                                        /*no need to clean the va, for all the
                                         * page must be unmapped and cleaned
                                         * tlb*/
                                }

                                if (l3_nonempty) {
                                        root_nonempty = true;
                                        l2_nonempty = true;
                                } else {
                                        /* Empty L3 => free it, clear parent
                                         * entry. */
                                        (void)handler->pmm->pmm_free(
                                                handler->pmm,
                                                l2_table[l2_index].paddr,
                                                1);
                                        l2_table[l2_index].entry = 0;
                                        l2_table[l2_index].paddr = 0;
                                }
                        }

                        if (!l2_nonempty) {
                                /* All child L3 were empty => free L2. */
                                (void)handler->pmm->pmm_free(
                                        handler->pmm,
                                        l1_table[l1_index].paddr,
                                        1);
                                l1_table[l1_index].entry = 0;
                                l1_table[l1_index].paddr = 0;
                        } else {
                                l1_nonempty = true;
                        }
                }

                if (!l1_nonempty) {
                        /* All child L2 were empty => free L1. */
                        (void)handler->pmm->pmm_free(
                                handler->pmm, l0_table[l0_index].paddr, 1);
                        l0_table[l0_index].entry = 0;
                        l0_table[l0_index].paddr = 0;
                }
        }

        arch_tlb_invalidate_vspace_page_all_core(
                vs->asid, 0, &vs->tlb_cpu_mask);
        error_t res = root_nonempty ? -E_RENDEZVOS : REND_SUCCESS;
        irq_reentry_leave();
        return res;
}

error_t vspace_free_root_page(VSpace *vs, struct map_handler *handler)
{
        if (!handler || !handler->pmm || !vs->vspace_root_addr)
                return -E_IN_PARAM;
        (void)handler->pmm->pmm_free(
                handler->pmm, PPN(vs->vspace_root_addr), 1);
        vs->vspace_root_addr = 0;
        return REND_SUCCESS;
}
