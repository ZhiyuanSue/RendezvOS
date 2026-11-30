#ifndef _RENDEZVOS_AARCH64_POWER_CTRL_H_
#define _RENDEZVOS_AARCH64_POWER_CTRL_H_
#include <arch/aarch64/psci/psci.h>

/**
 * @brief Platform power-off entry: using psci_func.system_off().
 *
 * No-op if @c psci_init failed or psci_func.system_off unbound.
 */
static inline void arch_shutdown(void)
{
        if (!psci_func.enable || !psci_func.system_off)
                return;
        psci_func.system_off();
}

/**
 * @brief no reboot here, we don't realise it now
 */
static inline void arch_reset(void)
{
}

#endif