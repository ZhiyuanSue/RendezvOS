#ifndef _RENDEZVOS_IRQ_REENTRY_GATE_H_
#define _RENDEZVOS_IRQ_REENTRY_GATE_H_

#include <common/types.h>
#include <common/stdbool.h>

/**
 * Per-CPU nesting gate for same-CPU IRQ reentry.
 *
 * Requires enable_percpu.
 *
 * DO NOT CHANGE THE FOLLOWING COMMENTS :
 * We find a bug, that is when we using the mm part lock,
 * and an IRQ happen, in ISR also try to alloc a message and try to send it.
 * Then sometimes it will try to get the same lock, so deadlock happens.
 *
 * in the syscall path and kernel thread(depth=1,irq=open), the interrupt is
 * allowed, but for interrupt path is not allowed. So we using a way to delay
 * the alloc in ISR.
 *
 * 1.Bug case:
 * (depth=1,irq=open) lock -> (depth=2,irq=close) IRQ -> lock again , then
 * deadlock. :-(
 *
 * 2.Fix
 * (depth=1,irq=open) lock -> (depth=2,irq=close) IRQ -> detect and delay lock
 * -> delay lock again -> EOI and IRQ return -> (depth=1,irq=open) unlock ->
 * (depth=1,irq=close) start running the delayed work in IRQ. :-)
 *
 * However, in mm part, we should not only handle the lock part.
 * kmalloc is designed for percpu, So some path is not using the lock, but is
 * also not allowed reentry. So we should protect the IRQ part might reentry
 * parts all with the following <enter,leave> pair.
 *
 * Besides, why we can do this is also because, in ISR, we only send a message
 * to a target notify port/thread, so ISR part is almost all controlled by core,
 * and we can know what path will reentry.
 */
void irq_reentry_enter(void);
void irq_reentry_leave(void);
bool irq_reentry_busy(void);

#endif
