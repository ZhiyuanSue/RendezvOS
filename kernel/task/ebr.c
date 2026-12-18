#include <rendezvos/task/ebr.h>
#include <rendezvos/smp/percpu.h>
#include <common/atomic.h>
#include <common/stdbool.h>
#include <rendezvos/error.h>
#include <modules/log/log.h>
#ifdef _AARCH64_
#include <arch/aarch64/sys_ctrl.h>
#elif defined(_X86_64_)
#include <arch/x86_64/sys_ctrl.h>
#else
#error "ebr.c requires arch_irq_local_save/restore"
#endif

extern int NR_CPU;

typedef struct {
        ref_count_t* ref;
        error_t (*free_func)(ref_count_t*);
        u64 retire_epoch;
        volatile bool used;
} ebr_retired_rec_t;

/* Cross-CPU: owner publishes, other CPUs sample in safe-epoch. */
DEFINE_PER_CPU(atomic64_t, ebr_active_flag);
DEFINE_PER_CPU(atomic64_t, ebr_local_epoch);
/* Owner CPU only; enter/exit serialize with local IRQ save. */
DEFINE_PER_CPU(i64, ebr_nesting_depth);
DEFINE_PER_CPU(ebr_retired_rec_t[EBR_RETIRE_SLOTS], ebr_retired_recs);
/* Per-CPU stats / reclaim hint. Stale remote reads are acceptable. */
DEFINE_PER_CPU(u64, ebr_retired_count);
DEFINE_PER_CPU(u64, ebr_retired_peak);
DEFINE_PER_CPU(u64, ebr_retire_ops);
DEFINE_PER_CPU(u64, ebr_reclaim_ops);
DEFINE_PER_CPU(u64, ebr_overflow_ops);
DEFINE_PER_CPU(u64, ebr_wm_cross_mask);

static atomic64_t ebr_global_epoch;
static atomic64_t ebr_inited;
static atomic64_t ebr_overflow_log_cnt;
static atomic64_t ebr_bad_free_func_log_cnt;

#if EBR_ENABLE_WATERMARK
static const u32 ebr_wm_levels[] = {
        1,  2,   4,   8,   12,  16,  24,   32,   48,   64,
        96, 128, 192, 256, 384, 512, 1024, 2048, 4096, 8192,
};
static const u32 ebr_wm_level_count =
        sizeof(ebr_wm_levels) / sizeof(ebr_wm_levels[0]);
#endif

static inline void ebr_ensure_init(void)
{
        /*
         * 0 = uninitialized, 1 = initializing, 2 = ready.
         * Readers must not observe ready before global fields are published.
         */
        u64 st = atomic64_load((volatile const u64*)&ebr_inited.counter);
        if (st == 2)
                return;

        if (st == 0
            && atomic64_cas((volatile u64*)&ebr_inited.counter, 0, 1) == 0) {
                atomic64_init(&ebr_global_epoch, 1);
                atomic64_init(&ebr_overflow_log_cnt, 0);
                atomic64_init(&ebr_bad_free_func_log_cnt, 0);
                atomic64_store((volatile u64*)&ebr_inited.counter, 2);
                return;
        }

        while (atomic64_load((volatile const u64*)&ebr_inited.counter) != 2) {
        }
}

static inline void ebr_update_watermark(u32 live)
{
#if EBR_ENABLE_WATERMARK
        if (percpu(ebr_retired_peak) < (u64)live)
                percpu(ebr_retired_peak) = (u64)live;

#if EBR_ENABLE_WATERMARK_LOG
        u64 mask = percpu(ebr_wm_cross_mask);
        for (u32 i = 0; i < ebr_wm_level_count; i++) {
                if (ebr_wm_levels[i] > EBR_RETIRE_SLOTS)
                        continue;
                u64 bit = 1ULL << i;
                if ((mask & bit) || live < ebr_wm_levels[i])
                        continue;
                percpu(ebr_wm_cross_mask) = mask | bit;
                pr_info("[ebr] cpu=%u retire watermark crossed: %u (live=%u)\n",
                        (u32)percpu(cpu_number),
                        ebr_wm_levels[i],
                        live);
                mask |= bit;
        }
#endif
#else
        (void)live;
#endif
}

static inline void ebr_slot_clear(ebr_retired_rec_t* rec)
{
        rec->ref = NULL;
        rec->free_func = NULL;
        rec->retire_epoch = 0;
        rec->used = false;
}

void ebr_enter(void)
{
        u64 irq_flags;

        ebr_ensure_init();
        /*
         * Publish local_epoch/active before a same-CPU IRQ can nest enter.
         * A nested enter that sees depth>0 skips publish.
         */
        irq_flags = arch_irq_local_save();
        if (percpu(ebr_nesting_depth) == 0) {
                u64 ge = atomic64_load(
                        (volatile const u64*)&ebr_global_epoch.counter);
                atomic64_store((volatile u64*)&percpu(ebr_local_epoch).counter,
                               ge);
                atomic64_store((volatile u64*)&percpu(ebr_active_flag).counter,
                               1);
        }
        percpu(ebr_nesting_depth)++;
        arch_irq_local_restore(irq_flags);
}

void ebr_exit(void)
{
        u64 irq_flags;
        bool do_reclaim = false;

        /*
         * Drop active before IRQs can nest a new enter. Reclaim runs after
         * restore; it has its own per-slot IRQ sections.
         */
        irq_flags = arch_irq_local_save();
        percpu(ebr_nesting_depth)--;
        if (percpu(ebr_nesting_depth) == 0) {
                atomic64_store((volatile u64*)&percpu(ebr_active_flag).counter,
                               0);
                atomic64_inc(&ebr_global_epoch);
                do_reclaim = true;
        }
        arch_irq_local_restore(irq_flags);
        if (do_reclaim)
                ebr_try_reclaim();
}

static u64 ebr_compute_safe_epoch(void)
{
        u64 safe =
                atomic64_load((volatile const u64*)&ebr_global_epoch.counter);
        int ncpu = NR_CPU;
        if (ncpu <= 0)
                ncpu = 1;
        for (int i = 0; i < ncpu; i++) {
                if (atomic64_load(
                            (volatile const u64*)&per_cpu(ebr_active_flag, i)
                                    .counter)
                    == 0)
                        continue;
                u64 le = atomic64_load(
                        (volatile const u64*)&per_cpu(ebr_local_epoch, i)
                                .counter);
                if (le < safe)
                        safe = le;
        }
        return safe;
}

/*
 * Scan IRQ-on; recheck and publish one slot IRQ-off.
 * Fill ref/free_func/epoch before setting used.
 */
static bool ebr_try_occupy_slot(ebr_retired_rec_t* recs, ref_count_t* ref,
                                error_t (*free_func)(ref_count_t*),
                                u64 retire_epoch)
{
        for (u32 i = 0; i < EBR_RETIRE_SLOTS; i++) {
                u64 irq_flags;

                if (recs[i].used)
                        continue;
                irq_flags = arch_irq_local_save();
                if (recs[i].used) {
                        arch_irq_local_restore(irq_flags);
                        continue;
                }
                recs[i].ref = ref;
                recs[i].free_func = free_func;
                recs[i].retire_epoch = retire_epoch;
                recs[i].used = true;
                percpu(ebr_retired_count)++;
                percpu(ebr_retire_ops)++;
                arch_irq_local_restore(irq_flags);
                return true;
        }
        return false;
}

void ebr_try_reclaim(void)
{
        ebr_retired_rec_t* recs = percpu(ebr_retired_recs);
        if (percpu(ebr_retired_count) == 0)
                return;

        for (u32 i = 0; i < EBR_RETIRE_SLOTS; i++) {
                ref_count_t* ref;
                error_t (*free_func)(ref_count_t*);
                u64 irq_flags;
                u64 safe_epoch;

                if (!recs[i].used)
                        continue;

                irq_flags = arch_irq_local_save();
                if (!recs[i].used) {
                        arch_irq_local_restore(irq_flags);
                        continue;
                }
                /* Fresh safe epoch: another CPU may have entered since scan. */
                safe_epoch = ebr_compute_safe_epoch();
                if (recs[i].retire_epoch >= safe_epoch) {
                        arch_irq_local_restore(irq_flags);
                        continue;
                }

                ref = recs[i].ref;
                free_func = recs[i].free_func;
                if (ref && free_func && ((u64)(uintptr_t)free_func) < 0x1000) {
                        if (atomic64_fetch_inc(&ebr_bad_free_func_log_cnt)
                            < 5) {
                                pr_error(
                                        "[ebr] bad free_func ptr slot=%lx cpu=%lx ref_hi=%lx ref_lo=%lx fn_hi=%lx fn_lo=%lx\n",
                                        i,
                                        (u32)percpu(cpu_number),
                                        (u32)(((u64)(uintptr_t)ref >> 32)
                                              & 0xffffffff),
                                        (u32)((u64)(uintptr_t)ref & 0xffffffff),
                                        (u32)(((u64)(uintptr_t)free_func >> 32)
                                              & 0xffffffff),
                                        (u32)((u64)(uintptr_t)free_func
                                              & 0xffffffff));
                        }
                }

                ebr_slot_clear(&recs[i]);
                percpu(ebr_retired_count)--;
                if (ref && free_func)
                        (void)free_func(ref);
                percpu(ebr_reclaim_ops)++;
                arch_irq_local_restore(irq_flags);
        }
}

error_t ebr_retire_ref(ref_count_t* ref, error_t (*free_func)(ref_count_t*))
{
        u64 retire_epoch;
        ebr_retired_rec_t* recs;

        if (!ref || !free_func)
                return -E_IN_PARAM;
        ebr_ensure_init();

        retire_epoch =
                atomic64_load((volatile const u64*)&ebr_global_epoch.counter);
        recs = percpu(ebr_retired_recs);

        ebr_try_reclaim();
        if (ebr_try_occupy_slot(recs, ref, free_func, retire_epoch)) {
                ebr_update_watermark((u32)percpu(ebr_retired_count));
                ebr_try_reclaim();
                return REND_SUCCESS;
        }

        ebr_try_reclaim();
        if (ebr_try_occupy_slot(recs, ref, free_func, retire_epoch)) {
                ebr_update_watermark((u32)percpu(ebr_retired_count));
                ebr_try_reclaim();
                return REND_SUCCESS;
        }

        /* Full table: leak rather than free under a possible reader. */
        percpu(ebr_overflow_ops)++;
        if (atomic64_fetch_inc(&ebr_overflow_log_cnt) < 8) {
                pr_error(
                        "[ebr] retire overflow cpu=%u retired_live=%x leaking one node "
                        "(raise EBR_RETIRE_SLOTS or fix churn)\n",
                        (u32)percpu(cpu_number),
                        (u32)(percpu(ebr_retired_count) & 0xffffffff));
        }
        ebr_try_reclaim();
        return REND_SUCCESS;
}

void ebr_dump_stats(void)
{
        ebr_ensure_init();
        cpu_id_t ncpu = NR_CPU;
        if (ncpu <= 0)
                ncpu = 1;
        pr_info("[ebr] ===== stats begin ===== slots=%u =====\n",
                (u32)EBR_RETIRE_SLOTS);
        for (cpu_id_t i = 0; i < ncpu; i++) {
                pr_info("[ebr] cpu=%u live=%lx peak=%lx retire=%lx reclaim=%lx overflow=%lx\n",
                        i,
                        per_cpu(ebr_retired_count, i),
                        per_cpu(ebr_retired_peak, i),
                        per_cpu(ebr_retire_ops, i),
                        per_cpu(ebr_reclaim_ops, i),
                        per_cpu(ebr_overflow_ops, i));
        }
        pr_info("[ebr] ===== stats end =====\n");
}
