#ifndef _RENDEZVOS_PORTABLE_SYS_CTRL_H_
#define _RENDEZVOS_PORTABLE_SYS_CTRL_H_

#ifdef _AARCH64_
#include <arch/aarch64/sys_ctrl.h>
#elif defined _LOONGARCH_
#include <arch/loongarch/sys_ctrl.h>
#elif defined _RISCV64_
#include <arch/riscv64/sys_ctrl.h>
#elif defined _X86_64_
#include <arch/x86_64/sys_ctrl.h>
#else
#include <arch/x86_64/sys_ctrl.h>
#endif

#endif
