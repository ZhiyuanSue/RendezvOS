#include <common/atomic.h>
#include <common/stdbool.h>
#include <rendezvos/smp/percpu.h>
#include <rendezvos/trap/irq_reentry_gate.h>
#include <rendezvos/trap/irq_deferred.h>

DEFINE_PER_CPU(atomic64_t, irq_reentry_depth);
DEFINE_PER_CPU(bool, irq_deferred_delivering);

void irq_reentry_enter(void)
{
        atomic64_inc(&percpu(irq_reentry_depth));
}

bool irq_reentry_busy(void)
{
        return atomic64_load(
                       (volatile const u64 *)&percpu(irq_reentry_depth).counter)
               != 0;
}

void irq_reentry_leave(void)
{
        i64 old = atomic64_fetch_sub(&percpu(irq_reentry_depth), 1);

        if (old == 1) {
                /* Nested leave from deliver's own kalloc must not recurse. */
                if (percpu(irq_deferred_delivering) == true)
                        return;
                percpu(irq_deferred_delivering) = true;
                irq_deliver_deferred();
                percpu(irq_deferred_delivering) = false;
                return;
        }
        if (old <= 0) {
                atomic64_store(
                        (volatile u64 *)&percpu(irq_reentry_depth).counter, 0);
        }
}
