#include <common/atomic.h>
#include <rendezvos/task/thread.h>
#include <rendezvos/smp/percpu.h>
#include <rendezvos/sync/cas_lock.h>
#include <modules/log/log.h>
#include <rendezvos/mm/allocator.h>
#include <rendezvos/mm/kmalloc.h>
#include <rendezvos/task/ebr.h>
extern Thread_Base* boot_thread_ptr;
extern Thread_Base* idle_thread_ptr;
DEFINE_PER_CPU(Task_Manager*, core_tm);
volatile bool is_print_sche_info;
Thread_Base* round_robin_schedule(Task_Manager* tm)
{
        if (!tm || !tm->current_thread)
                return NULL;
        struct list_entry* next = tm->current_thread->sched_thread_list.next;
        while (next == &(tm->sched_thread_list)
               || container_of(next, Thread_Base, sched_thread_list)->status
                          != thread_status_ready) {
                next = next->next;
        }
        return container_of(next, Thread_Base, sched_thread_list);
}
Task_Manager* new_task_manager(void)
{
        struct allocator* cpu_kallocator = percpu(kallocator);
        Task_Manager* tm = (Task_Manager*)(cpu_kallocator->m_alloc(
                cpu_kallocator, sizeof(Task_Manager)));
        if (!tm)
                return NULL;
        choose_schedule(tm);
        lock_init_cas(&tm->sched_lock);
        INIT_LIST_HEAD(&(tm->sched_thread_list));
        tm->owner_cpu = percpu(cpu_number);
        return tm;
}
void del_task_manager_structure(Task_Manager* tm)
{
        /*only delete the structure, the upper code should make sure the tm have
         * no resources*/
        if (!tm)
                return;
        percpu(kallocator)->m_free(percpu(kallocator), tm);
}
void choose_schedule(Task_Manager* tm)
{
        if (!tm)
                return;
        tm->scheduler = round_robin_schedule;
        is_print_sche_info = false;
}

char thread_status_list[8][20] = {
        "error",
        "init",
        "running",
        "ready",
        "zombie",
        "block_on_send",
        "block_on_receive",
        "exit",
};

void print_sche_info(Thread_Base* old, Thread_Base* new)
{
        if (!old || !new)
                return;
        if (!is_print_sche_info)
                return;
        if (old->name) {
                if (new->name) {
                        pr_info("[CPU %d SCHED INFO] old %s(status:%s) new %s\n",
                                percpu(cpu_number),
                                old->name,
                                thread_status_list[old->status + 1],
                                new->name);
                } else {
                        pr_info("[CPU %d SCHED INFO] old %s(status:%s) new %lx\n",
                                percpu(cpu_number),
                                old->name,
                                thread_status_list[old->status + 1],
                                new);
                }

        } else {
                if (new->name) {
                        pr_info("[CPU %d SCHED INFO] old %lx(status:%s) new %s\n",
                                percpu(cpu_number),
                                old,
                                thread_status_list[old->status + 1],
                                new->name);
                } else {
                        pr_info("[CPU %d SCHED INFO] old %lx(status:%s) new %lx\n",
                                percpu(cpu_number),
                                old,
                                thread_status_list[old->status + 1],
                                new);
                }
        }
}
/*
 * DO NOT CHANGE THE FOLLOWING COMMENTS:
 * For most operating systems, the schedule function is typically invoked while
 * interrupts are disabled. Its core purpose is to prevent the following
 * scenario: during schedule, an interrupt occurs, causing the process to enter
 * another interrupt, and then schedule being called again in that nested
 * interrupt. Our OS does not disable interrupts around schedule because it's
 * unnecessary.
 *
 * More specifically, a user entering kernel mode happens in two ways: active
 * syscall and passive interrupt (though this may not constitute a complete
 * classification, merely distinguishing active and passive is sufficient). For
 * interrupt-based entry into kernel, although schedule is called upon exiting,
 * at that point interrupts are disabled, so no further nesting into another
 * interrupt occurs. For syscall-based entry, interrupts may recur, but our
 * interrupt framework is designed so that auto-schedule at trap exit only if
 * the interrupted context was user; therefore, even if interrupted and nested,
 * the issue remains manageable.
 *
 * The real problem lies in trap handlers: when an interrupt is raised and an
 * attempt is made to perform blocking I/O via IPC or similar mechanisms, this
 * triggers nested schedule. So we must agree that within interrupt handlers,
 * messages must be sent non-blocking, and schedule operations must not be
 * permitted. It should also not try to get the sched_lock to avoid deadlock.
 */
void schedule(Task_Manager* tm)
{
        if (!tm)
                return;
        /*
         * Cross-CPU kfree queues are per-CPU: remote frees land on the owner
         * allocator’s MSQs. kalloc/kfree entry also drains, but a CPU that
         * rarely malloc/free (e.g. idle-heavy) would not process inbound work
         * without another hook—schedule runs on every context switch.
         */
        kalloc_process_cross_cpu_frees();
        ebr_try_reclaim();
        lock_cas(&tm->sched_lock);
        Thread_Base* curr = tm->current_thread;
        thread_set_status_with_expect(
                curr, thread_status_running, thread_status_ready);
        if (tm->scheduler)
                tm->current_thread = tm->scheduler(tm);
        if (!tm->current_thread || curr == tm->current_thread) {
                goto use_old_thread;
        }
        print_sche_info(curr, tm->current_thread);

        if ((tm->current_thread->flags) & THREAD_FLAG_USER) {
                /*
                if target thread is not a kernel thread,
                try to change the vspace
                */
                VSpace* new_vs = tm->current_thread->vs;
                if (!new_vs || new_vs == &root_vspace) {
                        pr_error("[ Error ] unexpect thread config\n");
                        goto use_old_thread;
                }
                VSpace* old_vs = percpu(current_vspace);
                if (old_vs != new_vs) {
                        if (!ref_get_not_zero(&new_vs->refcount)) {
                                pr_error(
                                        "[ Error ] ref_get_not_zero failed: new_vs=%p\n",
                                        (void*)new_vs);
                                goto use_old_thread;
                        }

                        /* Mask the new vs's cpu mask*/
                        lock_cas(&new_vs->tlb_cpu_mask_lock);
                        vs_tlb_cpu_mask_set(new_vs, percpu(cpu_number));
                        unlock_cas(&new_vs->tlb_cpu_mask_lock);

                        /* Switch to new vspace first. */
                        arch_set_current_user_vspace_root_asid(
                                new_vs->vspace_root_addr, new_vs->asid);
                        percpu(current_vspace) = new_vs;
                        /*If necessary, clean the old vs*/
                        if (old_vs != &root_vspace) {
                                arch_tlb_invalidate_vspace_page(old_vs->asid,
                                                                0);

                                lock_cas(&old_vs->tlb_cpu_mask_lock);
                                vs_tlb_cpu_mask_clear(old_vs,
                                                      percpu(cpu_number));
                                unlock_cas(&old_vs->tlb_cpu_mask_lock);
                                ref_put(&old_vs->refcount, free_vspace_ref);
                        }
                }
        }
        if ((curr->flags & THREAD_FLAG_EXIT_REQUESTED)
            && thread_get_status(curr) == thread_status_ready) {
                /* Owner CPU proves switch-away; safe to reap. */
                thread_set_status_with_expect(
                        curr, thread_status_ready, thread_status_zombie);
        }
        thread_set_status(tm->current_thread, thread_status_running);
        unlock_cas(&tm->sched_lock);
        switch_to(&(curr->ctx), &(tm->current_thread->ctx));
        return;
use_old_thread:
        tm->current_thread = curr;
        thread_set_status_with_expect(
                curr, thread_status_ready, thread_status_running);
        unlock_cas(&tm->sched_lock);
        return;
}
