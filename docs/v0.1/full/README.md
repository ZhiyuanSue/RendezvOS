# v0.1 全量文档索引

对应 core v0.1 冻结代码。生成规则见 `core/docs/文档生成操作计划.md`。

下面列出 **47 篇正文**（不含本 README）。每篇标题前有两个方框，从左到右：

- 第一个 `[x]`：初稿已生成（撰写者 / AI 完成并自查后勾选）
- 第二个 `[x]`：Maintainer 审定通过

两个都是 `[x]`，该篇才算完成；仅第一个 `[x]` 表示待审定。每篇的「源码」是该篇负责讲清楚的文件。

**编号规则（2026-12-13）：** 文件名 = `{区号}-{区内序}-{标题}.md`。区号与分区目录一致（如 `02-内存管理/` → `02-…`）；**区内从 `00` 起按阅读序连续**。新篇只插入本区并顺延本区后续文件，不牵动其他分区。旧的全书全局连号（`00`–`43`）与尾号补篇（`44`/`45`）已废止。

**跨篇引用：** 正文互引须写 **全文件名**（如 `` `05-02-IRQ向量分配与处理.md` ``），禁止只写裸区内序或旧全局号。细则见 `core/docs/文档生成操作计划.md`。

示例：`### [x] [ ] 01-启动与初始化/01-02-平台启动-x86_64.md` — 已有初稿，等你审定。

---

## 目录树

```text
v0.1/full/
├── README.md                          ← 本文件
├── 00-总览/
│   ├── 00-00-架构与源码布局.md
│   └── 00-01-构建与链接.md
├── 01-启动与初始化/
│   ├── 01-00-启动流程总览.md
│   ├── 01-01-模块初始化与内核入口.md
│   ├── 01-02-平台启动-x86_64.md
│   └── 01-03-平台启动-aarch64.md
├── 02-内存管理/
│   ├── 02-00-物理内存与Buddy分配器.md
│   ├── 02-01-区间与region分配器.md
│   ├── 02-02-虚拟地址空间与页表.md
│   ├── 02-03-Radix树与用户映射.md
│   ├── 02-04-kmalloc与内核堆.md
│   ├── 02-05-page_slice稀疏页索引.md
│   ├── 02-06-TLB与缓存一致性.md
│   └── 02-07-ASID与地址空间标识.md
├── 03-任务与调度/
│   ├── 03-00-线程与Task_Manager.md
│   ├── 03-01-线程创建与ELF加载.md
│   ├── 03-02-VSpace所有权与调度切换.md
│   ├── 03-03-CPU亲和性-创建时绑核.md
│   └── 03-04-EBR与线程资源回收.md
├── 04-IPC/
│   ├── 04-00-支持IPC的无锁MSQ队列实现.md
│   ├── 04-01-Port与消息模型.md
│   ├── 04-02-阻塞与非阻塞收发.md
│   ├── 04-03-kmsg与TLV序列化.md
│   └── 04-04-Port-hook与准入.md
├── 05-陷阱与中断/
│   ├── 05-00-Trap抽象与分类.md
│   ├── 05-01-系统调用入口.md
│   ├── 05-02-IRQ向量分配与处理.md
│   ├── 05-03-平台中断-x86_64-APIC与PIC.md
│   ├── 05-04-平台中断-aarch64-GIC.md
│   └── 05-05-IRQ重入门控与延迟投递.md
├── 06-SMP与同步/
│   ├── 06-00-SMP启动与处理器拓扑.md
│   ├── 06-01-per-CPU数据与访问约定.md
│   ├── 06-02-软IPI机制.md
│   ├── 06-03-锁与内存屏障.md
│   └── 06-04-TLB_shootdown与跨核一致性.md
├── 07-时间与定时器/
│   └── 07-00-时间与定时器子系统.md
├── 08-日志与控制台/
│   └── 08-00-日志与UART控制台.md
├── 09-平台模块/
│   ├── 09-00-ACPI与MADT-x86_64.md
│   ├── 09-01-设备公共头与dev_res.md
│   ├── 09-02-DTB与设备树-aarch64.md
│   ├── 09-03-ELF加载辅助模块.md
│   ├── 09-04-PCI枚举与配置空间.md
│   └── 09-05-PSCI与处理器电源-aarch64.md
├── 10-基础设施/
│   ├── 10-00-错误码与panic.md
│   ├── 10-01-名称索引注册表.md
│   └── 10-02-公共基础库与数据结构.md
└── 11-测试/
    └── 11-00-内核测试框架与测试用例索引.md
```

共 11 分区、47 篇正文（区号-区内序）。

---

## 当前状态（2026-12-13）

- **编号**：已迁到 `{区号}-{区内序}-…`；`02-01` = region 分配器；`09-01` = 设备公共头（E17）。
- **初稿**：下列各篇第一格均为 `[x]`（含 `02-01`、`09-01`）；第二格以各条为准。
- **Maintainer 审定**：看各篇标题前第二格。已通过：`00-总览/00-00-架构与源码布局.md`、`00-总览/00-01-构建与链接.md`、`01-启动与初始化/01-00-启动流程总览.md`、`01-启动与初始化/01-01-模块初始化与内核入口.md`、`01-启动与初始化/01-02-平台启动-x86_64.md`、`01-启动与初始化/01-03-平台启动-aarch64.md`、`02-内存管理/02-00-物理内存与Buddy分配器.md`、`04-IPC/04-00-支持IPC的无锁MSQ队列实现.md`、`04-IPC/04-01-Port与消息模型.md`、`04-IPC/04-02-阻塞与非阻塞收发.md`、`04-IPC/04-03-kmsg与TLV序列化.md`、`06-SMP与同步/06-00-SMP启动与处理器拓扑.md`。
- **兼容层文档**：规划见 `v0.1/compat/README.md`；正文待 full 全部第二格通过后再写。
- **evolution**：远期项见 `v0.1/evolution/TODO.md`；`design/`、`archive/` 正文未建。

审定前自查（撰写侧已做一轮，Maintainer 可复验）：

- 无 `old/` 引用；无绑定具体兼容层实现目录或符号名（core 只描述注入点与契约）。
- core 测试用例命令为 `cd core && make ARCH=<isa> config && make all && make run`（非 `make build`）。
- 各篇 §10「限制与后续」中的远期工作应在 `evolution/TODO.md` 有对应条目或 design 占位。

---

## 00-总览

### [x] [x] 00-总览/00-00-架构与源码布局.md

职责：core 树分区、`include/` vs `kernel/` vs `arch/` vs `modules/` 关系；公开 API 边界；与兼容层的分层

源码：`include/rendezvos/`（目录级） · `include/common/` · `include/modules/modules.h` · `kernel/system/main.c` · `include/rendezvos/task/initcall.h`

说明：各子系统细节不在此展开，仅指向本目录树下对应篇章

---

### [x] [x] 00-总览/00-01-构建与链接.md

职责：`make config` / **`make all`** / `make run` 流程；standalone 与链接方 `make -C core all` + `EXTRA_OBJECTS` 两种目标；`configure.py` 与 `config_*.json`；`gen_makefile.py`；链接脚本段布局（含 `.init.call.*`）；`modules.h` 生成；与启动/initcall 的构建侧关系

源码：`Makefile` · `Makefile.env`（生成） · `script/config/configure.py` · `script/config/config_*.json` · `script/make/gen_makefile.py` · `script/make/build.mk` · `script/make/qemu.mk` · `script/link/*_linker.ld`

说明：链接方树顶 Makefile 不在 core 树内；core 只文档化 `EXTRA_OBJECTS`/`OVERRIDE_CFLAGS` 等挂接点。运行时 initcall 见 `01-启动与初始化/01-01-模块初始化与内核入口.md`

---

## 01-启动与初始化

### [x] [x] 01-启动与初始化/01-00-启动流程总览.md

职责：BSP 上 `cmain` 的调用顺序；以及链接→加载→早期页表→进入 `cmain` 的跨架构地图（§4.4）。某一 ISA 的表项见平台篇

源码：`kernel/system/main.c` · `arch/x86_64/boot/boot.S` · `arch/aarch64/boot/boot.S` · `arch/x86_64/boot/start_arch.c` · `arch/aarch64/boot/start_arch.c` · `include/arch/x86_64/boot/arch_setup.h` · `include/arch/aarch64/boot/arch_setup.h` · `include/arch/x86_64/boot/multiboot.h` · `include/arch/x86_64/boot/multiboot2.h`

---

### [x] [x] 01-启动与初始化/01-01-模块初始化与内核入口.md

职责：`DEFINE_INIT` / `do_init_call`；兼容层在启动顺序上如何挂进来；注册与真正被调度运行的差别。boot/idle 的切换见线程篇

源码：`include/rendezvos/task/initcall.h` · `kernel/task/thread_boot.c` · `kernel/task/task_manager.c` · `kernel/system/main.c` · `modules/helloworld/helloworld.c` · `include/modules/helloworld/helloworld.h`

---

### [x] [x] 01-启动与初始化/01-02-平台启动-x86_64.md

职责：x86 `boot.S` 到 `cmain`；只做一次的 `prepare_arch` / `arch_cpu_info` / `arch_start_platform`；每核 `arch_start_core`。AP 唤醒见 SMP 篇

源码：`arch/x86_64/boot/boot.S` · `arch/x86_64/boot/gdt.c` · `arch/x86_64/boot/start_arch.c` · `arch/x86_64/boot/smp.c` · `include/arch/x86_64/desc.h` · `include/arch/x86_64/boot/arch_setup.h`（ACPI 见 `09-00-ACPI与MADT-x86_64.md`）

---

### [x] [x] 01-启动与初始化/01-03-平台启动-aarch64.md

职责：aarch64 `boot.S` 到 `cmain`；只做一次的 `prepare_arch` / `arch_cpu_info` / `arch_start_platform`；每核 `arch_start_core`。AP 的 `cpu_on` 见 SMP 篇

源码：`arch/aarch64/boot/boot.S` · `arch/aarch64/boot/boot_map.c` · `arch/aarch64/boot/start_arch.c` · `arch/aarch64/boot/smp.c` · `arch/aarch64/psci/psci.c` · `arch/aarch64/psci/psci_call.S` · `include/arch/aarch64/psci/psci.h` · `include/arch/aarch64/psci/psci_error.h`

---

## 02-内存管理

章内未另开总览篇：**整章内存栈总图**（`figures/memory_system.png`）挂在 `02-00` 开篇；`02-02`–`02-04` 开篇回指该图。`02-00` 的第二格审定仍只覆盖物理页 / buddy 正文。

### [x] [x] 02-内存管理/02-00-物理内存与Buddy分配器.md

职责：zone、`phy_mm_init`、buddy 算法、reclaim hook、多 zone 骨架；开篇另承载 02 章栈总图（图本身属整章审定，不并入本篇 buddy 审定范围）

源码：`kernel/mm/pmm.c` · `kernel/mm/buddy_pmm.c` · `include/rendezvos/mm/pmm.h` · `include/rendezvos/mm/buddy_pmm.h` · `include/common/mm.h`（`struct region` 几何，供 `m_regions`） · `arch/x86_64/mm/pmm.c` · `arch/aarch64/mm/pmm.c` · `include/arch/x86_64/mm/pmm.h` · `include/arch/aarch64/mm/pmm.h` · `include/arch/riscv64/mm/pmm.h` · `include/arch/loongarch/mm/pmm.h`

---

### [x] [ ] 02-内存管理/02-01-区间与region分配器.md

职责：`struct region` 小原语；`region_allocator` 有序 free-list（first/next/best/worst-fit）；与 buddy / `MM_COMMON` / `m_regions` 的边界

源码：`kernel/mm/region_alloc.c` · `include/rendezvos/mm/region_alloc.h` · `include/common/mm.h`（`struct region`）

---

### [x] [ ] 02-内存管理/02-02-虚拟地址空间与页表.md

职责：`VSpace`、`Map_Handler`、`map()`、自映射、`mm_kernel_utils` 恒等区间、kernel/user 映射策略

源码：`kernel/mm/vmm.c` · `kernel/mm/map_handler.c` · `kernel/mm/mm_kernel_utils.c` · `kernel/mm/map_util_page.S` · `include/rendezvos/mm/vmm.h` · `include/rendezvos/mm/map_handler.h` · `include/rendezvos/mm/mm_kernel_utils.h` · `arch/x86_64/mm/vmm.c` · `arch/aarch64/mm/vmm.c` · `include/arch/x86_64/mm/vmm.h` · `include/arch/aarch64/mm/vmm.h` · `include/arch/x86_64/mm/page_table_def.h` · `include/arch/aarch64/mm/page_table_def.h` · `include/arch/x86_64/mm/mm.h` · `include/arch/aarch64/mm/mm.h`

---

### [x] [ ] 02-内存管理/02-03-Radix树与用户映射.md

职责：radix 真源、`mm_user_utils_*`、锁层级 L0/L2、`register_vspace`、page fault 协作

源码：`kernel/mm/vmm_radix_tree.c` · `kernel/mm/mm_user_utils.c` · `include/rendezvos/mm/vmm_radix_tree.h` · `include/rendezvos/mm/mm_user_utils.h`

说明：`register_vspace` 使用的 name 索引见 `10-基础设施/10-01-名称索引注册表.md`，本篇不展开

---

### [x] [ ] 02-内存管理/02-04-kmalloc与内核堆.md

职责：per-CPU `kallocator`、slab/页路径、`root_vspace` 关系

源码：`kernel/mm/kmalloc.c` · `kernel/mm/string.c` · `include/rendezvos/mm/kmalloc.h` · `include/rendezvos/mm/allocator.h` · `include/common/mm.h`（`page_chunk_node.reg`）

---

### [x] [ ] 02-内存管理/02-05-page_slice稀疏页索引.md

职责：pgoff→kva、与 VSpace 边界、copy 辅助

源码：`kernel/mm/page_slice.c` · `kernel/mm/page_slice_copy.c` · `include/rendezvos/mm/page_slice.h` · `include/rendezvos/mm/page_slice_copy.h`

---

### [x] [ ] 02-内存管理/02-06-TLB与缓存一致性.md

职责：`tlb_cpu_mask`、unmap/shootdown、arch flush 钩子

源码：`include/rendezvos/mm/tlb_cpu_mask.h` · `include/arch/x86_64/sync/tlb.h` · `include/arch/aarch64/sync/tlb.h` · `include/arch/x86_64/sync/cache.h` · `include/arch/aarch64/sync/cache.h` · `arch/x86_64/mm/arch_smp_tlb_flush.c`

---

### [x] [ ] 02-内存管理/02-07-ASID与地址空间标识.md

职责：ASID 分配/回收、与 schedule 切换关系

源码：`kernel/mm/asid.c` · `include/rendezvos/mm/asid.h` · `include/arch/x86_64/mm/asid.h` · `include/arch/aarch64/mm/asid.h`

---

## 03-任务与调度

### [x] [ ] 03-任务与调度/03-00-线程与Task_Manager.md

职责：`Thread_Base`、`Task_Manager`、状态机、`schedule`、run queue

源码：`kernel/task/thread.c` · `kernel/task/task_manager.c` · `include/rendezvos/task/thread.h` · `include/rendezvos/task/id.h` · `kernel/task/id.c`

---

### [x] [ ] 03-任务与调度/03-01-线程创建与ELF加载.md

职责：`create_thread` / `copy_thread` / `gen_thread_from_func` / `gen_thread_from_elf` / `run_elf_program` / user stack

源码：`kernel/task/thread_loader.c` · `include/rendezvos/task/thread_loader.h` · `modules/elf/elf.c` · `modules/elf/elf_print.c` · `include/modules/elf/elf.h` · `include/modules/elf/elf_common.h` · `include/modules/elf/elf_32.h` · `include/modules/elf/elf_64.h` · `include/modules/elf/elf_print.h` · `arch/x86_64/task/arch_thread.c` · `arch/aarch64/task/arch_thread.c` · `arch/x86_64/task/arch_switch.S` · `arch/aarch64/task/arch_switch.S` · `arch/x86_64/task/arch_run_thread.S` · `arch/aarch64/task/arch_run_thread.S` · `arch/x86_64/task/arch_user_switch.S` · `arch/aarch64/task/arch_user_switch.S` · `include/arch/x86_64/thread_arch.h` · `include/arch/aarch64/thread_arch.h`

---

### [x] [ ] 03-任务与调度/03-02-VSpace所有权与调度切换.md

职责：`thread->vs` refcount、schedule 时 HW AS 切换、teardown、boot 线程例外

源码：`kernel/task/thread.c`（schedule/teardown 相关） · `kernel/task/task_manager.c` · `include/rendezvos/task/thread.h` · `include/rendezvos/mm/vmm.h`

---

### [x] [ ] 03-任务与调度/03-03-CPU亲和性-创建时绑核.md

职责：`cpu_id_is_online` · `task_manager_for_cpu` · `thread_owner_cpu` · `add_thread_to_cpu`；**无**运行期迁移

源码：`kernel/task/thread.c`（affinity  helpers） · `include/rendezvos/task/thread.h` · `modules/test/thread_affinity_test.c` · `modules/test/smp_test.c` · `include/modules/test/test.h`

---

### [x] [ ] 03-任务与调度/03-04-EBR与线程资源回收.md

职责：EBR 在 IPC/线程路径的用法；`delete_thread` 与资源释放顺序

源码：`kernel/task/ebr.c` · `include/rendezvos/task/ebr.h` · `kernel/task/thread.c`（`thread_set_name_with_copy`、release）

---

## 04-IPC

**阅读顺序（与文件名一致）：**

1. `18` **§1** — 动机（§1.1–1.2）与 MSQ 约束（§1.3–1.8）：同构、混合内核和微内核、假出队、`Message_t`/`Msg_Data`、ABA、单状态、外置节点内存
2. `19` — Port / Message **对象**（两层模型、单队列、Msg 拆分）
3. `20` — **会合与投递行为**（推拉、`Ipc_Request`、transfer、system）
4. `21` / `22` — kmsg 与 hooks（横向）
5. `18` **§2 起** — MSQ / tagged ptr / EBR **算法与 API**（可与 19/20 交叉回看）

### [x] [x] 04-IPC/04-00-支持IPC的无锁MSQ队列实现.md

职责：**§1 = 动机 + MSQ 设计约束**（含 `figures/` 五图与 §1.8 外置内存）；§2+ = MS queue、tagged ptr、ABA、EBR 咬合与 API

源码：`include/common/dsa/ms_queue.h` · `include/common/taggedptr.h` · `kernel/task/ebr.c`（咬合）；IPC/message 契约见 `04-01-Port与消息模型.md` / `04-02-阻塞与非阻塞收发.md`

---

### [x] [x] 04-IPC/04-01-Port与消息模型.md

职责：两层模型（port rendezvous + per-thread 队列）；`Message_Port_t`；全局 port 注册表；**承接 `18` §1 推出的对象后果**

源码：`kernel/ipc/port.c` · `kernel/ipc/message.c` · `include/rendezvos/ipc/port.h` · `include/rendezvos/ipc/message.h` · `kernel/registry/name_index.c`

---

### [x] [x] 04-IPC/04-02-阻塞与非阻塞收发.md

职责：`send_msg` / `recv_msg` / try 变体；push vs pull；`Ipc_Request`；返回码；**承接假出队与推拉行为**

源码：`kernel/ipc/ipc.c` · `include/rendezvos/ipc/ipc.h`

---

### [x] [x] 04-IPC/04-03-kmsg与TLV序列化.md

职责：`kmsg_t`、TLV、`ipc_serial`、system 异步投递

源码：`kernel/ipc/kmsg.c` · `kernel/ipc/ipc_serial.c` · `include/rendezvos/ipc/kmsg.h` · `include/rendezvos/ipc/kmsg_system.h` · `include/rendezvos/ipc/ipc_serial.h`

---

### [x] [x] 04-IPC/04-04-Port-hook与准入.md

职责：`port_append_hooks_t` 注入、`append_hooks` / `append_port_info[]`、`ops_allow` 调用路径

源码：`kernel/ipc/port.c` · `include/rendezvos/ipc/port.h` · `modules/test/single_port_test.c`

---

## 05-陷阱与中断

### [x] [ ] 05-陷阱与中断/05-00-Trap抽象与分类.md

职责：`trap_class`、`arch_register_fixed_trap`、`trap_frame`、与 personality 弱符号边界

源码：`kernel/trap/trap.c` · `include/rendezvos/trap/trap.h` · `include/rendezvos/trap/trap_common.h` · `arch/x86_64/trap/trap_vec.S` · `arch/aarch64/trap/trap_vec.S` · `include/arch/aarch64/trap/trap_def.h`

---

### [x] [ ] 05-陷阱与中断/05-01-系统调用入口.md

职责：弱符号 `syscall`、`arch_syscall_*`、从 syscall 返回用户

源码：`kernel/system/syscall.c` · `arch/x86_64/trap/trap.c` · `arch/aarch64/trap/trap.c` · `arch/x86_64/trap/kernel_entry.S` · `arch/aarch64/trap/kernel_entry.S` · `arch/x86_64/trap/tss.c` · `include/arch/x86_64/trap/tss.h` · `include/arch/x86_64/trap/trap.h` · `include/arch/aarch64/trap/trap.h` · `include/arch/x86_64/trap/trap_def.h` · `include/arch/aarch64/trap/trap_def.h`

---

### [x] [ ] 05-陷阱与中断/05-02-IRQ向量分配与处理.md

职责：**irq_space**（两套软件编号、占有/释放/map）与分发衔接；对照硬件号；线控经 space ops，寄存器细节见 `05-03-平台中断-x86_64-APIC与PIC.md` / `05-04-平台中断-aarch64-GIC.md`

源码：`kernel/trap/irq_space.c` · `include/rendezvos/trap/irq_space.h` · `arch/*/trap/irq_space.*` · `kernel/trap/trap.c` · `include/rendezvos/trap/trap.h` · `kernel/time/time.c`

---

### [x] [ ] 05-陷阱与中断/05-03-平台中断-x86_64-APIC与PIC.md

职责：8259、Local APIC/x2APIC、PIT/HPET、timer IPI、**IOAPIC**（MADT + MMIO + GSI 表 + RTE/mask/`irq_enable`/EOI；ISO/MSI/设备未做，§9.6）

源码：`arch/x86_64/PIC/PIC.c` · `arch/x86_64/PIC/LocalAPIC.c` · `arch/x86_64/PIC/IOAPIC.c` · `arch/x86_64/PIC/IRQ.c` · `arch/x86_64/PIC/PIT.c` · `arch/x86_64/time/time.c` · `arch/x86_64/time/rtc.c` · `include/arch/x86_64/PIC/*.h` · `include/arch/x86_64/time.h` · `include/arch/x86_64/io.h` · `include/arch/x86_64/io_port.h` · `include/arch/x86_64/msr.h`

---

### [x] [ ] 05-陷阱与中断/05-04-平台中断-aarch64-GIC.md

职责：`gic_chip` + DT probe、GICv2 `enable_spi`/EOI/SGI（v3 匹配后失败）

源码：`include/arch/aarch64/gic/gic.h` · `arch/aarch64/gic/gic.c` · `arch/aarch64/gic/gic_v2.c` · `include/arch/aarch64/gic/gic_v2.h` · `arch/aarch64/gic/gic_v3.c` · `include/arch/aarch64/gic/gic_v3.h` · `arch/aarch64/time/generic_time.c` · `include/arch/aarch64/time.h`

---

### [x] [ ] 05-陷阱与中断/05-05-IRQ重入门控与延迟投递.md

职责：**IRQ 重入围栏**（每核 depth、围的是「不允许重入的区段」而非锁）、**延迟队列**（每核 pending 表 + 尾快照代做）、**统一 notify ISR**（已认领全局中断的唯一投递路径 + 合并 + 目标绑定）；对消费方的「一条 notify 代表 N 次中断，必须回读权威状态」约束。编号与占有规则仍在 `05-02-IRQ向量分配与处理.md`

源码：`kernel/trap/irq_reentry_gate.c` · `include/rendezvos/trap/irq_reentry_gate.h` · `kernel/trap/irq_deferred.c` · `include/rendezvos/trap/irq_deferred.h` · `kernel/trap/irq_notify.c` · `include/rendezvos/trap/irq_notify.h` · `include/rendezvos/trap/irq_space_common.h` · `include/rendezvos/device/device.h` · `kernel/time/time.c` · `kernel/mm/map_handler.c` · `arch/*/boot/start_arch.c`

---

## 06-SMP与同步

### [x] [x] 06-SMP与同步/06-00-SMP启动与处理器拓扑.md

职责：`start_smp` / `start_secondary_cpu`、NR_CPU、稠密 logical id + `cpu_hw_map`、INIT-SIPI 与 PSCI `cpu_on`、拓扑占位

源码：`kernel/smp/smp.c` · `include/rendezvos/smp/smp.h` · `include/rendezvos/smp/cpu_id.h` · `include/rendezvos/smp/cpu_topology.h` · `arch/x86_64/boot/smp.c` · `arch/x86_64/acpi/arch_madt.c` · `arch/aarch64/boot/smp.c` · `arch/aarch64/boot/start_arch.c` · `include/arch/x86_64/smp.h` · `include/arch/aarch64/smp.h`

---

### [x] [ ] 06-SMP与同步/06-01-per-CPU数据与访问约定.md

职责：`percpu()`、`core_tm`、`current_vspace`、MCS `me` 必须本 CPU

源码：`kernel/smp/percpu.c` · `include/rendezvos/smp/percpu.h` · `arch/x86_64/percpu.c` · `arch/aarch64/percpu.c`

---

### [x] [ ] 06-SMP与同步/06-02-软IPI机制.md

职责：`smp_ipi_register/send/init`、arch 门铃

源码：`kernel/smp/ipi.c` · `include/rendezvos/smp/ipi.h` · `arch/x86_64/smp/arch_smp_ipi.c` · `arch/aarch64/smp/arch_smp_ipi.c`

---

### [x] [ ] 06-SMP与同步/06-03-锁与内存屏障.md

职责：spinlock、CAS lock、barrier、与 IPC 的关系

源码：`include/rendezvos/sync/spin_lock.h` · `include/rendezvos/sync/cas_lock.h` · `include/rendezvos/sync/barrier.h` · `include/common/atomic.h` · `include/common/spin.h` · `include/arch/x86_64/sync/barrier.h` · `include/arch/aarch64/sync/barrier.h` · `include/arch/x86_64/sync/sync.h` · `arch/x86_64/atomic.c` · `arch/aarch64/atomic.c`

---

### [x] [ ] 06-SMP与同步/06-04-TLB_shootdown与跨核一致性.md

职责：跨核 TLB flush 路径、与 MM 的协作

源码：`arch/x86_64/mm/arch_smp_tlb_flush.c` · `include/arch/x86_64/sync/tlb.h` · `include/arch/aarch64/sync/tlb.h` · `kernel/smp/ipi.c`

---

## 07-时间与定时器

### [x] [ ] 07-时间与定时器/07-00-时间与定时器子系统.md

职责：`time.h` 抽象、per-CPU 事件树、arch timer 后端

源码：`kernel/time/time.c` · `include/rendezvos/time.h` · `arch/x86_64/time/time.c` · `arch/x86_64/time/rtc.c` · `arch/x86_64/PIC/PIT.c` · `arch/aarch64/time/generic_time.c` · `include/arch/x86_64/time.h` · `include/arch/aarch64/time.h`

---

## 08-日志与控制台

### [x] [ ] 08-日志与控制台/08-00-日志与UART控制台.md

职责：`pr_*` → UART、`uart_getc` 轮询、VGA console（x86）、v0.1 冻结现状

源码：`modules/log/log.c` · `include/modules/log/log.h` · `modules/driver/uart/uart.c` · `modules/driver/uart/uart_16550A.c` · `modules/driver/uart/uart_pl011.c` · `include/modules/driver/uart/uart.h` · `include/modules/driver/uart/uart_16550A.h` · `include/modules/driver/uart/uart_pl011.h` · `modules/driver/x86_char_console/char_console.c` · `include/modules/driver/x86_char_console/char_console.h` · `include/modules/driver/driver.h`

---

## 09-平台模块

### [x] [ ] 09-平台模块/09-00-ACPI与MADT-x86_64.md

职责：RSDP 探测辅助与 RSDT walk（module）；FADT/MADT 的 `arch_parser_*`（arch）；CPU 枚举

源码：`modules/acpi/acpi.c` · `modules/acpi/acpi_madt.c` · `include/modules/acpi/acpi.h` · `include/modules/acpi/acpi_madt.h` · `include/modules/acpi/acpi_arch_hooks.h` · `include/modules/acpi/acpi_table.h` · `include/modules/acpi/acpi_defs.h` · `include/modules/acpi/acpi_fadt.h` · `arch/x86_64/acpi/arch_fadt.c` · `arch/x86_64/acpi/arch_madt.c` · `include/arch/x86_64/acpi/arch_fadt.h` · `include/arch/x86_64/acpi/arch_madt.h`

---

### [x] [ ] 09-平台模块/09-01-设备公共头与dev_res.md

职责：`device_node` / `device_ops` / `dev_res`；`device_prepare` + `request_irq`；与 PCI/DTB 私有树的边界

源码：`include/rendezvos/device/device_types.h` · `include/rendezvos/device/device.h` · `include/common/irq_attr.h` · `kernel/device/device.c` · `modules/pci/pci_ops.c` · `modules/dtb/dtb_ops.c` · `arch/*/device/irq_route.c`

---

### [x] [ ] 09-平台模块/09-02-DTB与设备树-aarch64.md

职责：FDT 两阶段（raw / device_node）、查找 API；明确无 ACPI、无 aarch64 PCI 消费

源码：`modules/dtb/dtb.c` · `modules/dtb/dev_tree.c` · `modules/dtb/property.c` · `modules/dtb/print_property.c` · `include/modules/dtb/dtb.h` · `include/modules/dtb/dev_tree.h` · `include/modules/dtb/property.h` · `include/modules/dtb/fdt.h` · `include/modules/dtb/libfdt.h` · `include/modules/dtb/print_property.h` · `arch/aarch64/boot/start_arch.c` · `arch/aarch64/boot/boot_map.c`

---

### [x] [ ] 09-平台模块/09-03-ELF加载辅助模块.md

职责：与 §03 loader 的边界：纯 ELF 解析/打印

源码：`modules/elf/elf.c` · `modules/elf/elf_print.c` · `include/modules/elf/*.h`

---

### [x] [ ] 09-平台模块/09-04-PCI枚举与配置空间.md

职责：PCI 扫描、config 访问、设备树

源码：`modules/pci/pci_ops.c` · `modules/pci/dev_tree.c` · `include/modules/pci/pci.h` · `include/modules/pci/pci_ops.h` · `include/modules/pci/dev_tree.h`

---

### [x] [ ] 09-平台模块/09-05-PSCI与处理器电源-aarch64.md

职责：PSCI 调用约定、secondary boot 与 idle

源码：`arch/aarch64/psci/psci.c` · `arch/aarch64/psci/psci_call.S` · `include/arch/aarch64/psci/psci.h` · `include/arch/aarch64/psci/psci_error.h` · `include/arch/aarch64/power_ctrl.h` · `include/arch/x86_64/power_ctrl.h` · `kernel/system/powerd.c` · `include/rendezvos/system/powerd.h`

---

## 10-基础设施

### [x] [ ] 10-基础设施/10-00-错误码与panic.md

职责：`error_t`、panic、powerd

源码：`include/rendezvos/error.h` · `kernel/system/panic.c` · `include/rendezvos/system/panic.h` · `kernel/system/powerd.c` · `include/rendezvos/system/powerd.h` · `include/rendezvos/common.h` · `include/rendezvos/limits.h`

---

### [x] [ ] 10-基础设施/10-01-名称索引注册表.md

职责：全局 name → object 索引（port、vspace 等）

源码：`kernel/registry/name_index.c` · `include/rendezvos/registry/name_index.h`

---

### [x] [ ] 10-基础设施/10-02-公共基础库与数据结构.md

职责：`common/` 类型、refcount、rb_tree、list、bitmap、endian

源码：`include/common/types.h` · `include/common/refcount.h` · `include/common/string.h` · `include/common/dsa/rb_tree.h` · `include/common/dsa/list.h` · `include/common/dsa/bitmap.h` · `include/common/dsa/tree.h` · `include/common/endianness.h` · `include/common/bit.h` · `include/common/align.h` · `include/common/limits.h` · `include/common/stddef.h` · `include/common/stdbool.h` · `include/common/stdarg.h` · `include/common/rand.h` · `include/common/mm.h` · `include/common/assemble.h` · `include/arch/x86_64/sys_ctrl.h` · `include/arch/x86_64/sys_ctrl_def.h` · `include/arch/aarch64/sys_ctrl.h` · `include/arch/aarch64/sys_ctrl_def.h` · `include/arch/x86_64/cpuinfo.h` · `include/arch/aarch64/cpuinfo.h` · `include/arch/x86_64/arch_common.h` · `include/arch/aarch64/arch_common.h` · `include/arch/riscv64/arch_common.h` · `include/arch/loongarch/arch_common.h` · `arch/riscv64/kernel/sbi.c` · `arch/riscv64/kernel/sbi.h`

说明：riscv64 / loongarch 仅为占位；`sbi` 无完整 bring-up，正文注明即可

---

## 11-测试

### [x] [ ] 11-测试/11-00-内核测试框架与测试用例索引.md

职责：`BSP_test`/`AP_test`、`single_test`/`smp_test`、`check_result` 语义

源码：`modules/test/test.c` · `modules/test/single_test.c` · `modules/test/smp_test.c` · `include/modules/test/test.h` · `modules/test/single_*.c` · `modules/test/smp_*.c` · `modules/test/thread_affinity_test.c`

---

## 查漏

implementation 文件应各归一篇「源码」列表，头文件随对应 `.c` 计入同一篇，不重复展开。

- `script/`（config、make、link）→ `00-总览/00-01-构建与链接.md`
- `kernel/`（约 28 个文件）→ 02–07、10 各篇
- `modules/` 除 test（约 20）→ 01、03、08、09
- `modules/test/`（约 20）→ 11
- `arch/x86_64/`（约 25）→ 01、03、05–07
- `arch/aarch64/`（约 18）→ 01、03、05–07、09
- `arch/riscv64/` 仅 `sbi.c` / `sbi.h` → `10-基础设施/10-02-公共基础库与数据结构.md`（占位）

虚存现行契约见 `02-03-Radix树与用户映射.md`（`vmm_radix_tree` / `mm_user_utils`）。`tcb.h` 等若仍见历史名，以当前 `thread.h` 等为准，不单独开文。

---

## 建议审定顺序

初稿已全部完成。Maintainer 可按下列顺序审定（第二格 `[x]`）：

1. `00-总览/00-00-架构与源码布局.md`、`00-总览/00-01-构建与链接.md`（索引与交叉引用）
2. `01-启动与初始化/` → `02-内存管理/` → `03-任务与调度/`
3. `04-IPC/` → `05-陷阱与中断/` → `06-SMP与同步/`
4. `07-时间与定时器/` → `08-日志与控制台/` → `09-平台模块/`
5. `10-基础设施/` → `11-测试/`

单篇审定通过：勾该篇标题前**第二个** `[x]`。全部 `[x] [x]` 后再启动兼容层文档正文与 evolution `design/` 撰写。