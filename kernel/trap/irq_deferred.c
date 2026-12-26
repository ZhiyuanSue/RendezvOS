#include <common/stddef.h>
#include <common/dsa/list.h>
#include <rendezvos/limits.h>
#include <rendezvos/smp/percpu.h>
#include <rendezvos/trap/irq_deferred.h>
#include <rendezvos/trap/irq_space.h>
#ifdef _AARCH64_
#include <arch/aarch64/sys_ctrl.h>
#elif defined(_X86_64_)
#include <arch/x86_64/sys_ctrl.h>
#else
#error "irq_deferred.c requires arch_irq_local_save/restore"
#endif

DEFINE_PER_CPU(struct list_entry, irq_pending_list);

void irq_deferred_cpu_init(void)
{
        INIT_LIST_HEAD(&percpu(irq_pending_list));
        for (local_irq_id_t local_irq_id = 0;
             local_irq_id < (local_irq_id_t)NR_ARCH_LOCAL_IRQ;
             local_irq_id++) {
                struct local_irq *entry =
                        irq_local_find(local_irq_id, percpu(cpu_number));

                if (entry)
                        INIT_LIST_HEAD(&entry->deferred.link);
        }
}

void irq_deferred_pend(struct irq_deferred *slot)
{
        if (!slot || !slot->deliver)
                return;
        if (!list_node_is_valid(&percpu(irq_pending_list)))
                return;
        if (list_node_is_detached(&slot->link))
                list_add_tail(&slot->link, &percpu(irq_pending_list));
}

error_t irq_register_deferred(local_irq_id_t local_irq_id, cpu_id_t cpu_id,
                              const struct irq_deferred *deferred)
{
        struct irq_deferred *slot = NULL;

        if (!deferred)
                return -E_IN_PARAM;
        if (cpu_id == CPU_ID_INVALID)
                cpu_id = percpu(cpu_number);
        if (irq_trap_is_local(local_irq_id)) {
                struct local_irq *entry = irq_local_find(local_irq_id, cpu_id);

                if (!entry)
                        return -E_IN_PARAM;
                slot = &entry->deferred;
        } else {
                struct arch_global_irq *entry = NULL;
                error_t e = irq_global_find(local_irq_id, cpu_id, &entry);
                if (e != REND_SUCCESS)
                        return e;
                slot = &entry->deferred;
        }
        if (slot->deliver == deferred->deliver && slot->ctx == deferred->ctx)
                return REND_SUCCESS;
        slot->deliver = deferred->deliver;
        slot->ctx = deferred->ctx;
        return REND_SUCCESS;
}

void irq_deliver_deferred(void)
{
        u64 flags = arch_irq_local_save();
        if (!list_node_is_valid(&percpu(irq_pending_list))
            || list_empty(&percpu(irq_pending_list))) {
                arch_irq_local_restore(flags);
                return;
        }

        struct list_entry *batch_tail = percpu(irq_pending_list).prev;
        for (;;) {
                struct irq_deferred *deferred =
                        list_entry(percpu(irq_pending_list).next,
                                   struct irq_deferred,
                                   link);
                list_del_init(&deferred->link);
                if (deferred->deliver && deferred->deliver(deferred->ctx)) {
                        list_add_tail(&deferred->link,
                                      &percpu(irq_pending_list));
                }
                if (&deferred->link == batch_tail)
                        break;
                arch_irq_local_restore(flags);
                flags = arch_irq_local_save();
                if (list_empty(&percpu(irq_pending_list))
                    || list_node_is_detached(batch_tail))
                        break;
        }
        arch_irq_local_restore(flags);
}
