#ifndef _RENDEZVOS_TRAP_H_
#define _RENDEZVOS_TRAP_H_

/*
 * Trap: exception/IRQ entry, handler install, and line enable/disable.
 *
 * Who calls whom:
 *
 *              ┌─────────────────────────────────┐
 *              │ trap  (this module)             │
 *              └───────────────┬─────────────────┘
 *                              ▼
 *                     ┌────────────────┐
 *                     │ irq_space      │
 *                     └───────┬────────┘
 *                             ▼
 *                     ┌─────────────────────────┐
 *                     │ arch controllers        │
 *                     │ (IOAPIC / GIC SPI / …)  │
 *                     └─────────────────────────┘
 *
 * Two paths (do not conflate):
 *
 * Delivery — @c trap_handler: local id → local ISR, or claimed global →
 * @c irq_notify_isr → EOI. Does not program controllers.
 * @c register_irq_handler installs a local ISR only.
 *
 * Line control — @c irq_enable / @c irq_disable (local coordinates):
 *   alloc first, then enable (space->enable programs + unmask).
 *   disable only masks; free is separate (mask before free).
 *   Migrate: disable on old owner (mask +
 *   wait local pending) → free → alloc (record new owner) → enable from the
 *   old owner (no IPI to make the new owner enable).
 *
 * This header includes irq_space only — never arch controller headers.
 *
 * @c register_irq_handler needs a concrete @c cpu_id (@c CPU_ID_INVALID
 * forbidden) and a local id. Global path / enable / disable use
 * @c irq_global_find(local, cpu).
 *
 * Ownership window (we do not using per-entry refcount to manage the life of
 * entry): from line @c irq_enable until @c irq_global_free finishes, only the
 * owner CPU operates that entry (disable/free/delivery). Before
 * enable, other CPUs may update soft state (migrate: old owner alloc then
 * enable for the new affinity). Claimed global IRQs always deliver through
 * @c irq_notify_isr.
 */

/* === Migrate Problem !!! ===
 * This thing is a bit complex, emmm, let me tell you.
 * Do not change the following comments from the @note_start to @note_end.
 *
 * @note_start
 * 1.why the migrate must all be done by the old owner core?
 *
 * There's a race condition. Consider core A and core B, the core A owns the
 * interrupt I at the beginning.
 *
 * And then an I int happens, core A start running the handler function.
 * Then the core B try to change the mapping relationship and set the affinity
 * of I to core B. Fininally, a handler running on core A, and the I's affinity
 * is B. It's unsafe, for example, when the handler try's to irq_global_find in
 * a trap_handler function, it might cannot find the struct arch_global_irq with
 * the new mapping relationship.
 *
 * So, why all the migrate ops be done by the old owner can solve the problem?
 * The upper race condition is caused by the affinity is change by the non-owner
 * core. And if the change affinity and interrupt is all handled on one core
 * with the interrupt are enabled, it cannot do those two things at the same
 * time after the interrupt I is masked and cleaned. After we mask the interrupt
 * I(but all other ints are enabled), the new int from I will not come, and the
 * owner core now change the affinity of I is safe. It will alloc a local irq id
 * on core B, and map it and then unmask the I, but it's also safe when change
 * the mapping relationship of core B.
 *
 * So, how the upper layer using migrate? If the caller is on the owner core,
 * just disable, free, alloc another core's local irq id and map, and enable
 * it(irq_global_alloc allows lock another core's local irq id with CAS unused
 * attr). If not, the upper layer need to send a IPC to the boot thread on the
 * owner core(because all the message sent to the system should be sent to the
 * boot thread as we designed in IPC part. And we need the instruction stream
 * with the interrupt enabled, otherwise the interrupt I which happened before
 * we mask cannot be handled correctly). And the boot thread of the owner core
 * will disable, wait, free, alloc, and enable it.
 *
 * 2. why need to wait before we free, even we have masked the interrupt I.
 *
 * Soft migrate (old owner: disable → free → alloc → enable) is meant for
 * every irq_space, including a future MSI / MSI-X space. The problem happens at
 * where space->disable stops *new* deliveries.
 *
 * The order of a Pin-backed interrupt path is like that(IOAPIC RTE / GIC
 * SPI,without MSI/MSI-x case):
 *
 * Device → Pin → global irq distributor(like IOAPIC/GIC gicd, etc.) → core
 * local interrupt interface(like GIC gicc/LAPIC, etc.) → core
 *
 * Here mask only stops a new interrupt I on Pin → global irq distributor,
 * but an old pending irq might exist on the local interrupt interface. So
 * after we mask I, a pending I still have a chance to trigger (inflight).
 *
 * MSI / MSI-X (not wired yet): mask is typically at the device (PCI MSI /
 * MSI-X mask, or interrupt remapping), not a pin → distributor hop; in-flight
 * messages may still sit on the local interface (e.g. LAPIC IRR). So the rule
 * is the same: space->disable must stop new I, then drain local pending before
 * free.
 *
 * The way to solve this problem is just enable interrupt and wait this(might
 * exists) interrupt I be handled. Of course we assume that the current chips
 * only pending one irq.
 * @note_end
 */
#include <rendezvos/trap/irq_space.h>

#ifdef _AARCH64_
#include <arch/aarch64/trap/trap.h>
#elif defined _LOONGARCH_

#elif defined _RISCV64_

#elif defined _X86_64_
#include <arch/x86_64/trap/trap.h>
#else
#include <arch/x86_64/trap/trap.h>
#endif

/**
 * @brief Fixed-trap ISR type (page fault, breakpoint, …).
 * @param info Populated trap info from the fixed wrapper (@c info->tf = frame).
 */
typedef void (*fixed_trap_handler_t)(struct trap_info *info);

/**
 * @brief Register a fixed-trap handler for @p trap_class on every CPU.
 * @param trap_class Semantic class from @c enum trap_class.
 * @param handler    ISR to install (via @c register_irq_handler).
 * @param irq_attr   Soft attr bits (e.g. @c IRQ_NEED_EOI); OR'd with USED.
 */
void arch_register_fixed_trap(enum trap_class trap_class,
                              fixed_trap_handler_t handler, u64 irq_attr);

/**
 * @brief Save local IRQ flags and, for an inheriting sync trap, copy the enable
 * bit.
 *
 * Always returns the flags from @c arch_irq_local_save. Opens IRQs only when
 * the arch table row has @c inherit_irq_state and the frame had IRQs
 * enabled.Caller restores the returned flags before EOI.
 */
u64 arch_trap_inherit_irq(struct trap_frame *tf);

/**
 * @brief Install or clear a local ISR for @p local_irq_id on @p cpu_id.
 *
 * Local ids write that CPU's @c local_irq_vector slot. Caller may target
 * another CPU (fixed-trap bring-up). Global ids are rejected: claimed global
 * delivery is always @c irq_notify_isr.
 *
 * @param local_irq_id Local per-CPU id.
 * @param cpu_id       Concrete CPU; @c CPU_ID_INVALID is forbidden.
 * @param handler      ISR, or @c NULL to clear (e.g. before unload).
 * @param irq_attr     Soft bits such as @c IRQ_NEED_EOI; USED is set.
 */
void register_irq_handler(local_irq_id_t local_irq_id, cpu_id_t cpu_id,
                          void (*handler)(struct trap_frame *tf), u64 irq_attr);

/**
 * @brief Route a claimed irq and unmask it via @c entry->space->enable.
 *
 * Expects @c irq_global_alloc. @p local_irq_id
 * and @p cpu_id are the affinity pair from alloc (caller need not be that
 * CPU — migrate enables from the old owner).
 *
 * @param local_irq_id Delivery id on @p cpu_id.
 * @param cpu_id       Affinity CPU from alloc (concrete).
 * @param trigger      Edge or level.
 * @param polarity     Active high or low (backend may ignore).
 *
 * @return @c REND_SUCCESS on success.
 * @retval -E_IN_PARAM     Bad ids / trigger / polarity.
 * @retval -E_REND_NOFOUND Not claimed, or affinity unset.
 * @retval -E_RENDEZVOS    Entry has no space ops.
 * @return Else an error from @c space->enable.
 */
error_t irq_enable(local_irq_id_t local_irq_id, cpu_id_t cpu_id,
                   enum irq_trigger trigger, enum irq_polarity polarity);

/**
 * @brief Mask the line then drain local pending; keep the soft claim.
 *
 * Must run on the owning CPU with IRQs enabled (e.g. owner boot thread):
 * find by @p local_irq_id on this CPU → @c space->disable → wait while
 * @c arch_irq_local_pending. Use before @c irq_global_free / migrate.
 *
 * Mask-only (nosync) is not exported yet; split later if needed.
 *
 * @param local_irq_id Delivery id on the owning (current) CPU.
 *
 * @return @c REND_SUCCESS on success.
 * @retval -E_IN_PARAM     Bad id or caller is not the recorded owner.
 * @retval -E_REND_NOFOUND Entry not claimed or affinity/local unset.
 * @return Else an error from @c space->disable.
 */
error_t irq_disable(local_irq_id_t local_irq_id);

/**
 * @brief Whether @p local_irq_id may still run a handler on *this* CPU
 *        without unmasking the line again.
 *
 * After @c space->disable, @c irq_disable spins while this is true
 * (owner CPU, IRQs enabled).
 *
 * @param local_irq_id Delivery id from the global entry (arch-defined:
 *        the same id used for dispatch on this CPU after alloc/map).
 * @return true — keep waiting; false — safe to free/teardown on this CPU.
 */
bool arch_irq_local_pending(local_irq_id_t local_irq_id);

/**
 * @brief CPU-interface EOI after a handled IRQ (before optional space eoi).
 * @param trap_info Packed trap id / source fields from @c trap_frame.
 */
void arch_local_eoi(u64 trap_info);

/**
 * @brief Per-CPU interrupt bring-up.
 *
 * Calls @c arch_init_interrupt.
 */
void init_interrupt(void);

/**
 * @brief Common trap/IRQ entry after arch decoded @c tf->trap_info.
 *
 * Local ids run the registered ISR. Claimed global ids run @c irq_notify_isr.
 * Then optionally @c arch_local_eoi then
 * optional @c space->eoi, then may @c schedule if from user context.
 *
 * @param tf Trap frame (must have @c trap_info filled).
 */
void trap_handler(struct trap_frame *tf);

#endif
