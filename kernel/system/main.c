#include <common/string.h>
#include <modules/log/log.h>
#include <rendezvos/common.h>
#include <rendezvos/mm/mm_kernel_utils.h>
#include <rendezvos/mm/pmm.h>
#include <rendezvos/task/thread.h>
#include <rendezvos/task/initcall.h>
#include <rendezvos/system/panic.h>
#include <rendezvos/system/powerd.h>
#include <rendezvos/system/random.h>
extern int log_level;
extern char _bss_start, _bss_end;
extern char _end;

#define CMDLINE_STORAGE_SIZE 4096
char cmdline_storage[CMDLINE_STORAGE_SIZE];
char *cmdline_ptr = NULL;

void store_cmdline(const char *src)
{
        size_t n;

        if (!src) {
                cmdline_ptr = NULL;
                return;
        }
        n = strlen_s(src, CMDLINE_STORAGE_SIZE - 1);
        memcpy(cmdline_storage, src, n);
        cmdline_storage[n] = '\0';
        cmdline_ptr = cmdline_storage;
}

/**
 * @brief BSP-only kernel bootstrap entry (called from arch boot.S, not from C).
 *
 * @param arch_setup_info setup infomation filled by boot.S; must be non-NULL
 * ptr (NULL → kernel_panic). Layout is arch-specific (see `struct setup_info`
 * in include/arch/<isa>/boot/arch_setup.h).
 *
 * @note Early step failures (prepare_arch … init_proc) call kernel_panic.
 *       kernel_port_register / kernel_handle_msg failure: pr_error then
 *       rendezvos_request_poweroff; kernel_port_register failure does not
 *       stop start_smp, so the powerd thread poweroff might after the smp
 * start.
 *
 * @note AP path is start_secondary_cpu (SMP).
 * @note Success path does not return , it's in kernel_handle_msg's while loop.
 */
void cmain(struct setup_info *arch_setup_info)
{
        if (arch_setup_info == NULL)
                kernel_panic("cmain: setup_info is NULL");
        /*for mmio way, we map the uart after the rount up pos of end,for
         * x86,use io port*/
        uart_open((void *)ROUND_UP((vaddr)(&_end), MIDDLE_PAGE_SIZE));
        log_init(log_level);
#ifdef HELLO
        hello_world();
#endif
        if (prepare_arch(arch_setup_info)) {
                kernel_panic("[ERROR]cmain: prepare_arch failed");
        }
        if (phy_mm_init(arch_setup_info)) {
                kernel_panic("[ERROR]cmain: phy_mm_init failed");
        }
        if (arch_cpu_info(arch_setup_info)) {
                kernel_panic("[ERROR]cmain: arch_cpu_info failed");
        }
        enable_percpu(BSP_ID);
        if (virt_mm_init(arch_setup_info)) {
                kernel_panic("[ERROR]cmain: virt_mm_init failed");
        }
        if (mm_kernel_mmio_range_init()) {
                kernel_panic("[ERROR]cmain: mm_kernel_mmio_range_init failed");
        }
        if (arch_start_platform(arch_setup_info)) {
                kernel_panic("[ERROR]cmain: arch_start_platform failed");
        }
        if (arch_start_core()) {
                kernel_panic("[ERROR]cmain: arch_start_core failed");
        }
        random_cpu_init();
        init_core_id_system();
        if (global_port_init()) {
                kernel_panic("[ERROR]cmain: global_port_init failed");
        }

        percpu(core_tm) = init_proc();
        if (!percpu(core_tm)) {
                kernel_panic("cmain: init_proc failed");
        }

        do_init_call();
        if (kernel_port_register() != REND_SUCCESS) {
                pr_error("cmain: kernel_port_register failed\n");
                (void)rendezvos_request_poweroff();
        }
        start_smp(arch_setup_info);
#ifdef RENDEZVOS_TEST
        create_test_thread(true);
#endif
        pr_info("[ CPU%d ] boot done, enter boot IPC loop\n", BSP_ID);
        if (kernel_handle_msg() != REND_SUCCESS) {
                pr_error("cmain: kernel_handle_msg failed\n");
                (void)rendezvos_request_poweroff();
        }
}
