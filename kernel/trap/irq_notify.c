#include <common/atomic.h>
#include <common/refcount.h>
#include <common/stddef.h>
#include <common/dsa/list.h>
#include <modules/log/log.h>
#include <rendezvos/error.h>
#include <rendezvos/ipc/ipc.h>
#include <rendezvos/ipc/kmsg.h>
#include <rendezvos/ipc/message.h>
#include <rendezvos/smp/ipi.h>
#include <rendezvos/smp/percpu.h>
#include <rendezvos/smp/smp.h>
#include <rendezvos/trap/irq_reentry_gate.h>
#include <rendezvos/trap/irq_deferred.h>
#include <rendezvos/trap/irq_notify.h>
#include <rendezvos/trap/trap.h>
#ifdef _AARCH64_
#include <arch/aarch64/sys_ctrl.h>
#include <arch/aarch64/sync/barrier.h>
#else
#include <arch/x86_64/sys_ctrl.h>
#include <arch/x86_64/sync/barrier.h>
#endif

/*
 * One bind at a time per owner CPU. Payload lives here; the soft IPI is only
 * a doorbell. Same shape as x86 TLB shootdown: busy / request_gen / done_gen.
 * Busy and done waits are unbounded, like that shootdown: if the owner never
 * takes the IPI, hanging is the bug, not a timeout that leaves busy set.
 */
struct irq_notify_bind_msg {
        atomic64_t request_gen;
        atomic64_t done_gen;
        atomic64_t busy;
        cpu_id_t cpu_id;
        local_irq_id_t local_irq_id;
        struct irq_notify_bind bind;
        error_t result;
};

DEFINE_PER_CPU(struct irq_notify_bind_msg, irq_notify_bind_message);

static ipi_id_t irq_notify_bind_ipi_id = IPI_ID_INVALID;

bool irq_notify_deliver_deferred(void *ctx)
{
        struct irq_notify_bind *notify = ctx;

        if (!notify || !ipc_dest_ok(&notify->dest))
                return false;
        if (!ipc_dest_get(&notify->dest))
                return true;

        Msg_Data_t *data = kmsg_create(notify->module, notify->opcode, "q", notify->token);
        if (!data)
                goto out_put_dest;
        Message_t *msg = create_message_with_msg(data);
        ref_put(&data->refcount, free_msgdata_ref_default);
        if (!msg)
                goto out_put_dest;

        error_t e = ipc_system_send(&notify->dest, msg, true);
        if (e == REND_SUCCESS) {
                ipc_dest_put(&notify->dest);
				/*if send success, deferred is not needed, so return false. */
                return false;
        }
        if (e == -E_IN_PARAM || e == -E_REND_RC_UNEQUAL
            || e == -E_REND_IPC_BUSY)
                ref_put(&msg->ms_queue_node.refcount, free_message_ref);
out_put_dest:
        ipc_dest_put(&notify->dest);
        return true;
}

void irq_notify_isr(struct trap_frame *tf)
{
        local_irq_id_t local_irq_id;
        struct arch_global_irq *entry = NULL;

        if (!tf)
                return;
        local_irq_id = (local_irq_id_t)TRAP_ID((tf->trap_info));
        if (irq_global_find(local_irq_id, CPU_ID_INVALID, &entry)
                    != REND_SUCCESS)
                return;
        if (entry->ack.fn)
                entry->ack.fn(entry->ack.ctx);
        /* Unbound: ack only. There is no dest to notify. */
        if (!ipc_dest_ok(&entry->notify.dest))
                return;
		/*this irq have deferred, no need to add a pending node again.*/
        if (!list_node_is_detached(&entry->deferred.link))
                return;
        if (irq_reentry_busy()) {
                irq_deferred_pend(&entry->deferred);
                return;
        }
		/*this round deferred have failed, must deferred agein. */
        if (irq_notify_deliver_deferred(&entry->notify))
                irq_deferred_pend(&entry->deferred);
}

/* === bind notify === */

static error_t irq_notify_bind_on_owner(cpu_id_t cpu_id,
                                        local_irq_id_t local_irq_id,
                                        const struct irq_notify_bind *bind)
{
        struct arch_global_irq *entry = NULL;
        struct ipc_dest old;

        if (!bind)
                return -E_IN_PARAM;
        error_t e = irq_global_find(local_irq_id, cpu_id, &entry);
        if (e != REND_SUCCESS)
                return e;
        if (entry->cpu_id != cpu_id)
                return -E_IN_PARAM;

        u64 flags = arch_irq_local_save();
        if (!bind->dest.thread && !bind->dest.port) {
                old = entry->notify.dest;
                entry->notify = (struct irq_notify_bind){0};
                ipc_dest_put(&old);
                e = REND_SUCCESS;
        } else if (!ipc_dest_ok(&bind->dest)) {
                e = -E_IN_PARAM;
        } else if (!ipc_dest_get(&bind->dest)) {
                e = -E_REND_RC_UNEQUAL;
        } else {
                old = entry->notify.dest;
                entry->notify = *bind;
                ipc_dest_put(&old);
                e = REND_SUCCESS;
        }
        arch_irq_local_restore(flags);
        return e;
}

static error_t irq_notify_bind_remote(cpu_id_t cpu_id,
                                      local_irq_id_t local_irq_id,
                                      const struct irq_notify_bind *bind)
{
        struct irq_notify_bind_msg *msg =
                &per_cpu(irq_notify_bind_message, cpu_id);

        if (!cpu_is_online(cpu_id))
                return -E_IN_PARAM;

        while (atomic64_exchange((volatile u64 *)&msg->busy.counter, 1) != 0)
                arch_cpu_relax();

        msg->cpu_id = cpu_id;
        msg->local_irq_id = local_irq_id;
        msg->bind = *bind;
        msg->result = -E_REND_AGAIN;
        i64 expect_gen = atomic64_fetch_inc(&msg->request_gen) + 1;

        error_t e = smp_ipi_send(cpu_id, irq_notify_bind_ipi_id);
        if (e != REND_SUCCESS) {
                atomic64_store((volatile u64 *)&msg->busy.counter, 0);
                return e;
        }

        while (atomic64_load((volatile const u64 *)&msg->done_gen.counter)
               != (u64)expect_gen)
                arch_cpu_relax();
        return msg->result;
}

static void irq_notify_bind_ipi_fn(void)
{
        struct irq_notify_bind_msg *msg = &percpu(irq_notify_bind_message);

        i64 cur_gen = (i64)atomic64_load(
                (volatile const u64 *)&msg->request_gen.counter);
        msg->result = irq_notify_bind_on_owner(
                msg->cpu_id, msg->local_irq_id, &msg->bind);
        atomic64_store((volatile u64 *)&msg->done_gen.counter, (u64)cur_gen);
        atomic64_store((volatile u64 *)&msg->busy.counter, 0);
}

void irq_notify_bind_ipi_init(void)
{
        struct irq_notify_bind_msg *msg = &percpu(irq_notify_bind_message);

        atomic64_init(&msg->request_gen, 0);
        atomic64_init(&msg->done_gen, 0);
        atomic64_init(&msg->busy, 0);
        msg->cpu_id = CPU_ID_INVALID;
        msg->local_irq_id = IRQ_LOCAL_ID_INVALID;
        msg->result = REND_SUCCESS;

        if (percpu(cpu_number) != BSP_ID
            || irq_notify_bind_ipi_id != IPI_ID_INVALID)
                return;
        if (smp_ipi_register(&irq_notify_bind_ipi_id, irq_notify_bind_ipi_fn)
            != REND_SUCCESS)
                pr_error("[irq_notify] bind IPI register failed\n");
}

error_t irq_notify_global_bind(cpu_id_t cpu_id, local_irq_id_t local_irq_id,
                               const struct irq_notify_bind *bind)
{
        struct arch_global_irq *entry = NULL;
        error_t e;

        if (!bind)
                return -E_IN_PARAM;
        e = irq_global_find(local_irq_id, cpu_id, &entry);
        if (e != REND_SUCCESS)
                return e;
        if (entry->cpu_id != cpu_id)
                return -E_IN_PARAM;
        if ((bind->dest.thread || bind->dest.port) && !ipc_dest_ok(&bind->dest))
                return -E_IN_PARAM;

        if (percpu(cpu_number) == cpu_id)
                return irq_notify_bind_on_owner(cpu_id, local_irq_id, bind);
        return irq_notify_bind_remote(cpu_id, local_irq_id, bind);
}
