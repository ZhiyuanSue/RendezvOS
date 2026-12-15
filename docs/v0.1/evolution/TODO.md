# TODO（evolution）

非 v0.1 现行契约；full 文档进度、代码远期项与 design 占位。

---

## full 文档状态

| 项 | 状态 |
|----|------|
| 44 篇正文初稿 | 已完成（`v0.1/full/README.md` 第一格 `[x]`） |
| Maintainer 审定 | 进行中（第二格 `[ ]`） |
| 兼容层文档正文 | 待 full 全部 `[x] [x]` 后从 full 抽出 |
| evolution `design/`、`archive/` | 规划见 `evolution/README.md`，正文未写 |

full 正文缺口：（当前无；新增篇目或整篇重写需求在此表格追加。）

---

## 代码与文档远期项

摘自各 full 篇 §10「限制与后续」；实现或专篇 design 完成前**不是** v0.1 API 承诺。

| ID | 主题 | 来源 full 篇 | 说明 |
|----|------|--------------|------|
| E1 | NUMA / 多 zone `VSpace::pmm` | `02-内存管理/02-03-Radix树与用户映射.md`、`03-任务与调度/03-02-VSpace所有权与调度切换.md` | 物理页路由与 shootdown 策略增强 |
| E2 | Port / MSQ 性能与 IPC 演进 | `04-IPC/04-01-Port与消息模型.md`、`04-IPC/04-02-阻塞与非阻塞收发.md`、`04-IPC/04-00-支持IPC的无锁MSQ队列实现.md` | 队列与 port 注册表扩展；背压窗口、批量绕开会合、广播、调度感知 IPC 见 `04-02` §10.1（均非 v0.1）；design 占位 `design/lockfree-IPC远期.md` |
| E3 | 运行期 CPU 迁移 / `affinity_mask` | `03-任务与调度/03-03-CPU亲和性-创建时绑核.md`、`03-任务与调度/03-00-线程与Task_Manager.md` | v0.1 仅创建时绑核；design 占位 `design/线程运行期迁移与affinity_mask.md` |
| E4 | 调度：优先级 / 迁移 / exit 协议 | `03-任务与调度/03-00-线程与Task_Manager.md`、`04-IPC/04-02-阻塞与非阻塞收发.md` | 默认 `round_robin_schedule`；`scheduler` 函数指针可换（兼容层可注入）；IPC 依赖 / 优先级翻转见 `04-02` §10.1 |
| E5 | x86 IOAPIC / MSI 路由 | `05-陷阱与中断/05-03-平台中断-x86_64-APIC与PIC.md`、`09-平台模块/09-00-ACPI与MADT-x86_64.md` | RTE/mask/`irq_enable`/定向 EOI 已接；**`madt_irq_route` 已接**（ISO/identity）；优先缺口：**设备侧 Line→route→alloc+enable 接线**；其后 MSI；`_PRT`（AML，替换 PCI 对 Line 的依赖；ISO 仍留 ISA）见 `09-00` §7.3.1 / `09-04` §4.3；design 占位 `design/IRQ亲和性与IOAPIC.md` |
| E6 | PCI enable / IRQ / BAR | `09-平台模块/09-04-PCI枚举与配置空间.md` | **资源与 IRQ 解耦**；PCI 只到 Pin/Line（pin0→line 0xff）；路由在 `madt_irq_route`；BAR 自分配、ECAM 仍未做 |
| E7 | UEFI / Secure Boot 引导 | `01-启动与初始化/01-00-启动流程总览.md` | 现行 Multiboot / Linux Image + DTB |
| E8 | aarch64 EL3/EL2 `drop_to_el1` | `01-启动与初始化/01-03-平台启动-aarch64.md` | QEMU virt 通常已在 EL1 |
| E9 | 日志异步 / console-server | `08-日志与控制台/08-00-日志与UART控制台.md` | 热路径同步 UART；design 占位 `design/日志与console-server.md` |
| E10 | riscv64 / loongarch 主线化 | `00-总览/00-00-架构与源码布局.md` | 启动与测例覆盖弱于 x86_64/aarch64 |
| E11 | EBR / MSQ slot 扩展 | `03-任务与调度/03-04-EBR与线程资源回收.md` | 更大 retire 表或 generational 方案 |
| E13 | ~~线程切换保存浮点 / 向量状态~~ | `03-任务与调度/03-00-线程与Task_Manager.md`、`01-启动与初始化/01-02-平台启动-x86_64.md`、`01-启动与初始化/01-03-平台启动-aarch64.md` | **已做（eager）**：x86 `arch_fp_cpu_init` + FXSAVE 或 XSAVE（CPU 支持则 **AVX**；**不开** AVX-512）；aarch64 Q0–Q31+FPCR/FPSR。**仅 user** `ctx->fp`；`arch_fp_state_size()` 运行时。AVX-512 / SVE 仍不做 |
| E14 | ~~硬件随机数 / `rand64`~~ | `10-基础设施/10-02-公共基础库与数据结构.md` §4.3–§4.4 | **已做（best-effort）**：`arch_get_random_long` + per-CPU / `random_cpu_init` / `rand64`·`rand32`；混洗唯一核 `splitmix64`。非 CSPRNG；强化池 / getrandom 归 compat |
| E15 | ~~配对成功后 transfer 失败丢唤醒~~ | `04-IPC/04-02-阻塞与非阻塞收发.md` | **已做（空醒，maintainer 审定）**：`THREAD_FLAG_IPC_EMPTY_WAKE`；`NO_MEM`/`NO_MSG` 等由配对成功方对 peer flag+ready；已被配对的一侧返回 `-E_REND_AGAIN`。不空醒：send `AGAIN`/`RENDEZVOS`。残余见 `04-02` §10（fill 失败丢消息） |
| E16 | ~~x86 sparse APIC id vs 稠密 `cpu_id` / `NR_CPU`~~ | `06-SMP与同步/06-00-SMP启动与处理器拓扑.md`、`03-任务与调度/03-03-CPU亲和性-创建时绑核.md` | **已做**：`cpu_hw_map`（`smp/cpu_topology.h`）；两架构均为稠密 logical `cpu_id`（BSP=0）；MADT/DT 填 map；IPI/SIPI/PSCI dest 经 `cpu_hw_id()`。失败唤醒保留 id、不重排 |
| E17 | 设备公共头 / `dev_res` | `09-平台模块/09-01-设备公共头与dev_res.md` | **进行中**：`device_find_matching` / `prepare` / `request_irq` / 单一 `ops->fill`+`match` 已接；`device_node.refcount` + `device_tree_lock` 已占位。真 get-put / 热插拔未做。不做整机合成拓扑 |

新增条目：在此表追加一行，并在对应 full 篇 §10 加一句回链本表 ID。

---

## 变更记录

- 2026-12-14：E17 状态——补 `device_find_matching` / `ops->match`（get-put / 热插拔仍开）。
- 2026-12-13：E1–E16「来源 full 篇」路径改为 `{区号}-{区内序}`；E17 为 `09-平台模块/09-01-设备公共头与dev_res.md`。
- 2026-12-13：E17——去掉 `device_res_drop`；prepare 回滚与正式拆卸共用 `device_unprepare`。
- 2026-12-12：E17——`44` 按代码重写；公开 API 收成 prepare/unprepare/request/release/get_mmio；ops 单一 `fill`；`DEV_MMIO_MAX`=16；prepare 失败走 teardown（现为 `device_unprepare`）。
- 2026-12-11：E17——去掉 kind；`device_ops` / `device_prepare`；身份 = ops 指针。
- 2026-12-10：E17——IRQ 暂存进 fill；接线仍归 trap / `device_request_irq`。
- 2026-12-09：E17——MMIO 路径落地；full 篇 `44` 占位后已由 12-12 重写。
- 2026-12-09：新增 **E17**——公共 `device_node` / `dev_root` / `dtb_device_node` 改名与嵌入；`dev_res` 类型就位。
- 2026-12-08：E6/E5 文档——PCI Pin/Line 边界、`madt_irq_route` 与 `_PRT`/ISO 分工（`38` §4.3、`35` §7.3.1）；去 hook；pin0→0xff。
- 2026-12-05：E5/E6 收窄——MADT ISO + `madt_irq_route`；PCI 曾经 hook 填 GSI（12-08 撤销）；残余 MSI/`_PRT`/驱动接线仍属 E5。
- 2026-12-04：E6 收窄——`pci_enable_resources` / enable 与 IRQ stub 解耦（不回滚 COMMAND）；真 IRQ 路由仍属 E5。
- 2026-11-24：关闭 **E16**——稠密 logical id + `cpu_hw_map`；回链 `28`。
- 2026-11-24：新增 **E16**（同日关闭）——原「APIC 当下标」缺口记录。
- 2026-11-22：关闭 **E15**——空醒 flag + claim 失败路径唤醒；回链 `20` §6.2–§6.4 / §10。
- 2026-11-22：新增 **E15**——配对成功后 transfer 失败时不唤醒已配对等待者（既有问题；should_block_hook 窗口外部审阅期间发现，回链写入 `20` §10）。
- 2026-11-21：E14 行措辞「熵」改「随机数」（全树同步，「熵」字易困惑）。
- 2026-11-21：E14 命名——混洗 `splitmix64`；内核取数 `rand64`/`rand32`；per-CPU + `random_cpu_init`。
- 2026-11-20：关闭 **E14**——硬件随机数入口；分界写入 `42` §4.3（后统一命名如上）。
- 2026-11-15：E13 x86 侧定稿形态——`arch_fp.c` 单文件：`fp_cfg`（路径+XCR0/RFBM）、ALLOWED/DENIED、`cpu_init` 内联 detect/enable；文档 §6.6 / 启动篇 04 对齐。
- 2026-11-14：E13 后续——`arch_fp_cpu_init`；x86 按 CPUID 开 AVX + XSAVE，`arch_fp_state_size()` 运行时。
- 2026-11-13：关闭 **E13**——eager FXSAVE（x86）/ FPSIMD（aarch64）挂入 `switch_to` + refresh / fork merge。
- 2026-10-05：新增 **E13**——线程切换保存浮点/向量（启动已开硬件，上下文未保存）。
- 2026-09-12：关闭 **E12**——已从 `common.h` 删除死声明 `interrupt_init`；现行路径仅为 `init_interrupt`。
- 2026-08-27：新增「构建与链接」专篇待办（Maintainer 审阅总览时提出）。
- 2026-08-27：`00-总览/01-构建与链接.md` 初稿完成，移除上表对应待办。
- 2026-08-27：full 44 篇初稿全部完成；本节改为「文档状态 + 远期项」；汇总 E1–E11。
- 2026-08-29：追加 E12（`interrupt_init` 死声明）；full 进入「按操作计划逐篇深读重做」（进度不在 evolution，见 `core/docs/生成进度.md`）。
