#ifndef _RENDEZVOS_LOG_H_
#define _RENDEZVOS_LOG_H_
#include <common/stdarg.h>
#include <common/types.h>
#include <rendezvos/sync/spin_lock.h>
#include <rendezvos/smp/percpu.h>
#include <rendezvos/trap/sys_ctrl.h>
#include <modules/driver/uart/uart.h>
#include <modules/driver/x86_char_console/char_console.h>

enum log_level {
        LOG_OFF,
        LOG_EMERG,
        LOG_ALERT,
        LOG_CRIT,
        LOG_ERROR,
        LOG_WARNING,
        LOG_NOTICE,
        LOG_INFO,
        LOG_DEBUG
};

/**
 * @brief Runtime filter: printk emits only when msg_level <= log_level.
 */
extern int log_level;

/**
 * @brief Set @c log_level and print a single newline for test.
 */
void log_init(u64 msg_level);
/**
 * @brief Format according @p format if @p msg_level <= log_level; else no-op.
 *
 * Do not take the log MCS lock and do not save IRQs.
 * Prefer pr_* macros (COLOR_SET saves IRQs, then holds MCS under SMP).
 */
void printk(const char *format, u64 msg_level, ...);
/**
 * @brief put one byte to the UART console without lock.
 */
void log_put_byte(char ch);
/**
 * @brief Write @p len bytes with local IRQs saved; SMP also holds the log MCS.
 * does not change ANSI/VGA color.
 * Covers @c sys_write and any other caller of this function.
 */
void log_put_locked(const u8 *buf, u64 len);

/**
 * @brief log Per-CPU MCS waiter node.
 */
extern struct spin_lock_t log_spin_lock;
/**
 * @brief Global log MCS queue head (shared across CPUs).
 */
extern struct spin_lock_t *log_spin_lock_ptr;

/*
 * Save local IRQs before the log MCS. The waiter node is per-CPU, so a
 * same-CPU ISR that calls pr_* while this CPU already holds the lock
 * would reenter that node. Restore after COLOR_CLR drops the lock.
 * COLOR_SET / COLOR_CLR must stay inside one brace block so the saved
 * flags stay in scope. print() stays unlocked for early boot.
 */
#ifdef SMP
#define COLOR_SET(dis_mod, forward_color, backword_color)     \
        u64 log_irq_flags = arch_irq_local_save();            \
        lock_mcs(&log_spin_lock_ptr, &percpu(log_spin_lock)); \
        uart_set_color(dis_mod, forward_color);               \
        SET_CONSOLE_COLOR(&X86_CHAR_CONSOLE,                  \
                          map_color(forward_color, backword_color));

#define COLOR_CLR()                                              \
        SET_CONSOLE_COLOR(&X86_CHAR_CONSOLE, map_color(30, 40)); \
        uart_set_color(0, 0);                                    \
        unlock_mcs(&log_spin_lock_ptr, &percpu(log_spin_lock));  \
        arch_irq_local_restore(log_irq_flags);
#else
#define COLOR_SET(dis_mod, forward_color, backword_color) \
        u64 log_irq_flags = arch_irq_local_save();        \
        uart_set_color(dis_mod, forward_color);           \
        SET_CONSOLE_COLOR(&X86_CHAR_CONSOLE,              \
                          map_color(forward_color, backword_color));

#define COLOR_CLR()                                              \
        SET_CONSOLE_COLOR(&X86_CHAR_CONSOLE, map_color(30, 40)); \
        uart_set_color(0, 0);                                    \
        arch_irq_local_restore(log_irq_flags);
#endif

#define pr_debug(format, ...)                             \
        {                                                 \
                COLOR_SET(0, 34, 40)                      \
                printk(format, LOG_DEBUG, ##__VA_ARGS__); \
                COLOR_CLR()                               \
        }

#define pr_info(format, ...)                             \
        {                                                \
                COLOR_SET(0, 32, 40)                     \
                printk(format, LOG_INFO, ##__VA_ARGS__); \
                COLOR_CLR()                              \
        }
#define pr_notice(format, ...)                             \
        {                                                  \
                COLOR_SET(0, 33, 40)                       \
                printk(format, LOG_NOTICE, ##__VA_ARGS__); \
                COLOR_CLR()                                \
        }
#define pr_warn(format, ...)                                \
        {                                                   \
                COLOR_SET(0, 33, 40)                        \
                printk(format, LOG_WARNING, ##__VA_ARGS__); \
                COLOR_CLR()                                 \
        }
#define pr_error(format, ...)                             \
        {                                                 \
                COLOR_SET(0, 31, 40)                      \
                printk(format, LOG_ERROR, ##__VA_ARGS__); \
                COLOR_CLR()                               \
        }
#define pr_crit(format, ...)                             \
        {                                                \
                COLOR_SET(0, 35, 40)                     \
                printk(format, LOG_CRIT, ##__VA_ARGS__); \
                COLOR_CLR()                              \
        }
#define pr_alert(format, ...)                             \
        {                                                 \
                COLOR_SET(0, 35, 40)                      \
                printk(format, LOG_ALERT, ##__VA_ARGS__); \
                COLOR_CLR()                               \
        }
#define pr_emer(format, ...)                              \
        {                                                 \
                COLOR_SET(0, 35, 40)                      \
                printk(format, LOG_EMERG, ##__VA_ARGS__); \
                COLOR_CLR()                               \
        }
#define pr_off(format, ...) \
        {                   \
                ;           \
        }
/**
 * @brief printk with LOG_OFF，no MCS for early print.
 */
#define print(format, ...) printk(format, LOG_OFF, ##__VA_ARGS__)

#define rep_print(n, ch)            \
        for (int i = 0; i < n; i++) \
        print("%c", ch)
#endif