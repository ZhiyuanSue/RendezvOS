#ifndef _RENDEZVOS_COMMON_MM_H_
#define _RENDEZVOS_COMMON_MM_H_
#include <common/stdbool.h>
#include <common/types.h>
#include <common/align.h>
#include <common/bit.h>
#define PAGE_SIZE        0x1000ULL
#define PAGE_MASK        (~(PAGE_SIZE - 1))
#define MIDDLE_PAGE_SIZE 0x200000ULL
#define MIDDLE_PAGES     0x200ULL
#define GIGAN_PAGE_SIZE  0x40000000ULL
#define HUGE_PAGE_SIZE   0x8000000000ULL

#define KiloBytes 0x400ULL
#define MegaBytes 0x100000ULL
#define GigaBytes 0x40000000ULL

#define mask_9_bit     0x1ffULL
#define L0_INDEX(addr) (((u64)(addr) >> 39) & mask_9_bit)
#define L1_INDEX(addr) (((u64)(addr) >> 30) & mask_9_bit)
#define L2_INDEX(addr) (((u64)(addr) >> 21) & mask_9_bit)
#define L3_INDEX(addr) (((u64)(addr) >> 12) & mask_9_bit)

#define L0_entry_addr(entry)      (((u64)(entry.paddr)) << 12)
#define L1_entry_huge_addr(entry) (((u64)(entry.paddr)) << 30)
#define L1_entry_addr(entry)      (((u64)(entry.paddr)) << 12)
#define L2_entry_huge_addr(entry) (((u64)(entry.paddr)) << 21)
#define L2_entry_addr(entry)      (((u64)(entry.paddr)) << 12)
#define L3_entry_addr(entry)      (((u64)(entry.paddr)) << 12)

typedef i64 ppn_t;
#define invalid_ppn(ppn) ((ppn_t)(ppn) < 0)
typedef u64 vpn_t;
#define PPN(p_addr) ((paddr)(p_addr) >> 12)
#define VPN(v_addr) ((vaddr)(v_addr) >> 12)
#define PADDR(ppn)  ((paddr)((ppn_t)(ppn) << 12))
#define VADDR(vpn)  ((vaddr)((vpn_t)(vpn) << 12))

enum ENTRY_FLAGS {
        PAGE_ENTRY_NONE = (1ULL << 0),
        PAGE_ENTRY_VALID = (1ULL << 1),
        PAGE_ENTRY_WRITE = (1ULL << 2),
        PAGE_ENTRY_READ = (1ULL << 3),
        PAGE_ENTRY_EXEC = (1ULL << 4),
        PAGE_ENTRY_USER = (1ULL << 5),
        PAGE_ENTRY_DEVICE = (1ULL << 6),
        PAGE_ENTRY_UNCACHED = (1ULL << 7),
        PAGE_ENTRY_GLOBAL = (1ULL << 8),
        PAGE_ENTRY_HUGE = (1ULL << 9),
        /* The followings are software flags.
         * Must be cleared before arch_decode_flags().
         */
        /*
         * Hardware-managed access bit.
         */
        PAGE_ENTRY_ACCESSED = (1ULL << 60),
        /*
         * Radix shadow state (software-only): the VA leaf slot exists
         * in the radix metadata tree (insert_range) but no leaf PTE has been
         * committed yet; leaf_bind clears this after map().
         */
        PAGE_ENTRY_LAZY = (1ULL << 61),
        PAGE_ENTRY_COW = (1ULL << 62),
        /*
         * Map option (software-only): allow replacing an existing leaf mapping
         * with a different physical page (remap semantics).
         */
        PAGE_ENTRY_REMAP = (1ULL << 63),

};
typedef u64 ENTRY_FLAGS_t;
typedef u64 ARCH_PFLAGS_t;
static inline ENTRY_FLAGS_t entry_flags_rm_sw_flags(ENTRY_FLAGS_t f)
{
        return clear_mask_u64(f,
                              PAGE_ENTRY_REMAP | PAGE_ENTRY_LAZY
                                      | PAGE_ENTRY_COW | PAGE_ENTRY_ACCESSED);
}
struct region {
        u64 addr;
        u64 len;
};

static inline void region_set(struct region *r, u64 addr, u64 len)
{
        r->addr = addr;
        r->len = len;
}

/** caller ensures @p hi >= @p lo. */
static inline struct region region_from_bounds(u64 lo, u64 hi)
{
        struct region r;
        region_set(&r, lo, hi - lo);
        return r;
}

static inline u64 region_end(const struct region *r)
{
        return r->addr + r->len;
}

static inline bool region_is_zero(const struct region *r)
{
        return r->addr == 0 && r->len == 0;
}

static inline bool region_overflow(const struct region *r)
{
        return r->len && region_end(r) < r->addr;
}

static inline bool region_equal(const struct region *a, const struct region *b)
{
        return a->addr == b->addr && a->len == b->len;
}

static inline bool region_overlap(const struct region *a,
                                  const struct region *b)
{
        return a->addr < region_end(b) && b->addr < region_end(a);
}

static inline bool region_contains(const struct region *a,
                                   const struct region *b)
{
        return b->addr >= a->addr && region_end(b) <= region_end(a);
}

static inline bool region_left_adjacent(const struct region *a,
                                        const struct region *b)
{
        return region_end(a) == b->addr;
}
/*
    here we call the common flags entry flags
    and the flags in arch as page flags(pflags)
*/
static inline bool is_final_level_pt(int entry_level, ENTRY_FLAGS_t ENTRY_FLAGS)
{
        return ((ENTRY_FLAGS & PAGE_ENTRY_HUGE)
                && (entry_level == 1 || entry_level == 2))
               || (entry_level == 3);
}
static inline u32 log2_of_next_power_of_two(u32 n)
{
        if (n == 0)
                return 0;
        n--;
        u32 exponent = 0;
        if (n >> 16) {
                exponent += 16;
                n >>= 16;
        }
        if (n >> 8) {
                exponent += 8;
                n >>= 8;
        }
        if (n >> 4) {
                exponent += 4;
                n >>= 4;
        }
        if (n >> 2) {
                exponent += 2;
                n >>= 2;
        }
        if (n >> 1) {
                exponent += 1;
                n >>= 1;
        }
        return exponent + n;
}
#endif