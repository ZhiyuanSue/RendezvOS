# 平台中断：x86_64 APIC 与 PIC

v0.1 · 2026-09-27

本篇覆盖：`arch/x86_64/PIC/PIC.c`、`LocalAPIC.c`、`IOAPIC.c`、`PIT.c`、`IRQ.c`、`include/arch/x86_64/PIC/*.h`，以及与 `arch_start_core` / timer / IPI 的衔接。

软件 id / `register_irq_handler` 见 IRQ 篇（`25-IRQ向量分配与处理.md`）；IDT / `trap_handler` 见 Trap 篇（`23-Trap抽象与分类.md`）；软 IPI 协议见软 IPI 篇（`30-软IPI机制.md`）；MADT 枚举见 ACPI 篇（`35-ACPI与MADT-x86_64.md`）；timer 校准语义见时间子系统篇（`33-时间与定时器子系统.md`）。

**官方手册：** Intel SDM Vol.3 — *Interrupt and Exception Handling*、*Advanced Programmable Interrupt Controller (APIC)*、*8259A* 兼容说明；PC 平台惯例见 ACPI MADT。本篇用手册概念对照本仓库**实际访问**的寄存器与时序。

**纠正：** `IRQ.c` **不**「连接硬件 IRQ 号与 `local_irq_id`」——只做控制器选型。8254 PIT 实现在 `arch/x86_64/PIC/PIT.c`（校准 / 可选时钟源）；若另有 `modules/driver/timer/8254`，以链接实际为准，勿假定「无 PIT.c」。

---

## 1. 概述：硬件拓扑与 OS 依赖

PC 上外设不会直接进入内核入口。CPU 侧永远是：

```text
外设线 / 定时器 / IPI
  → 中断控制器（8259 或 Local APIC [+ I/O APIC RTE/mask/EOI 已接；ISO→GSI 查询已接；设备 alloc/enable / MSI 未接]）
  → 选出一个 IDT 向量号
  → CPU 查 IDT → trap_vec → trap_handler(trap_info=向量)
```

本篇讲中间那一层：**向量如何从硬件控制器产生**，以及 OS 必须怎样编程控制器，才能和 IRQ 篇的软件 id / handler 对齐。

### 1.1 三选一（不是 PIC+APIC 同时路由）

| 模式 | 何时 | 设备怎么进 CPU |
|------|------|----------------|
| **8259 PIC** | 无 APIC（罕见现代机） | 主 / 从 8259 → CPU `INTR` 脚 → IDT（主片基址编程为 `0x20`） |
| **xAPIC** | CPUID 有 APIC、无 / 不用 x2APIC | 每核 Local APIC，MMIO **`0xFEE00000`**；timer / IPI / spurious 走 LVT / ICR / SVR |
| **x2APIC** | CPUID 支持且启用 | 同一语义，寄存器改走 **MSR**（基址 `0x800` + 寄存器索引） |

运行时 `arch_irq_type`（`PIC_IRQ` / `xAPIC_IRQ` / `x2APIC_IRQ`）决定 `arch_local_eoi` 与 IPI 后端。选 APIC 时只是 **`disable_PIC`（全 mask）**，不是 ExtINT 与 PIC 并存。

### 1.2 Local APIC vs I/O APIC（OS 必须分清）

| 部件 | 角色 | 本仓库 |
|------|------|--------|
| **Local APIC（LAPIC）** | **每核一个**；接收投递给本核的中断；自带 timer、LINT、IPI、spurious | **已实现**（`LocalAPIC.c`） |
| **I/O APIC** | 板级 / 芯片组；把 PCI / ISA 线编成「发到某个 LAPIC 的某个向量」 | **发现 + RTE/mask/EOI 已接**（MADT → MMIO ensure → Version → mask 全脚 → GSI 表；`ioapic_configure_rte` / `change_mask` / `ioapic_eoi`；trap `irq_enable`/`disable` / EOI 反查）；**MADT ISO→GSI 查询已接**（`madt_irq_route`；PCI 只提供 Line）；**MSI / 驱动侧 alloc+enable 接线未做** |

软件侧 GSI 表 + RTE 编程 / mask / 定向 EOI 已接；驱动路径为读 PCI Line → `madt_irq_route` → `irq_global_alloc` → `register_irq_handler` → `irq_enable`。ISO/identity 查询已接；MSI 与具体设备 handler 接线仍未做——timer / IPI 仍走 LAPIC。

### 1.3 OS 对硬件的硬依赖（读代码前先对齐）

1. **IDT 必须先装好**（`lidt`），向量 gate 指向 `trap_N`；否则开中断即崩溃。
2. **写进 LVT / SVR / ICR / PIC ICW2 的向量号**，必须已在软件侧挂好 handler（timer / IPI：`register_irq_handler(id, this_cpu, …)`，见 `25-IRQ向量分配与处理.md`），或可进 unknown。
3. **处理完设备 / timer / IPI 类中断后要 EOI**（带 `IRQ_NEED_EOI` 时 `APIC_EOI` 写 0，或 `PIC_EOI`）；漏 EOI 会卡住同级 / level 线。
4. **用 APIC 就必须 mask 掉 8259**，否则双路径乱投递。
5. **xAPIC 须把 `0xFEE00000` 映成 UNCACHED**（`map_LAPIC`）；缓存一致性错误会读到脏寄存器镜像。

### 1.4 边沿触发与电平触发（后面读 TMR / EOI 会用到）

硬件认两种「这条线什么时候算来了一枪」：

- **边沿（edge）**：电平一变就记一次。ISR 执行完成后，线即使还停在新电平上，也不会再要一次，除非再翻一次边沿。
- **电平（level）**：只要线还维持在有效电平，控制器就认为中断还在。漏 EOI、或 ISR 里没把设备状态清除，同一条线会反复打进来。

8259 初始化走边沿；Local APIC 用 **TMR** 记住每个向量当时是边沿还是电平。电平向量在写 EOI 时，硬件还可能向 I/O APIC 广播一次（见 §5.6）。本仓库 `arch_local_eoi` 在 `APIC_EOI` 后由 `trap_handler` 经已找到的 `arch_global_irq::ioapic` 再调 `space->eoi` → `ioapic_eoi`（init 要求 Version≥0x20）。SVR bit 12 尚未特意关闭广播。

---

## 2. 目标与边界

**提供：** QEMU / 常见 PC 可启动的最小中断树——8259 或 LAPIC（含 x2APIC 模式切换）、LVT timer、ICR IPI、EOI、PIT 校准源。

**不做（当前）：** MSI；ACPI `_PRT`；HPET 校准源；Linux IRQ domain；关掉 LAPIC EOI 广播后的纯定向 EOI 策略调优。

**INTx 分层（现状）：** PCI 只保留 Pin/Line（`38` §4.3）→ `madt_irq_route`（`35` §7.3.1：ISO/identity）→ 本篇 IOAPIC RTE / `irq_enable`。长期：PCI 主路径可改 `_PRT`；ISO 仍服务 ISA。MADT ISO 细节见 `35`；RTE/mask/`irq_enable` 见 §9.6.8；硬件背景见 §9.6。

---

## 3. 分层与调用方

**BSP 平台一次** — ACPI 经 `arch_parser_madt()` 枚举 MADT 里的 Local APIC 并填 `NR_CPU`；**不**在此 `init_irq`。

**每核** — 时序见 §8.1（向量绑定表见 §6.1）。Timer / IPI 注册在 IRQ 篇与软 IPI 篇；本篇提供 LVT / ICR / SVR 原语。

**设备** — v0.1 勿假定 IOAPIC 自动路由。

---

## 4. 硬件深度：8259 PIC

### 4.1 芯片角色（Intel 8259A 兼容）

PC-AT 级联两片：

```text
              ┌─────────────────────────┐
              │        CPU INTR          │
              └────────────▲────────────┘
                           │ 中断向量号（ICW2 基址 + 线号）
              ┌────────────┴────────────┐
              │      主片 8259 (Master)   │
              │  端口 0x20/0x21           │
              │  ICW2 基址 = 0x20         │
              │  IRQ0..7 → 向量 0x20..0x27│
              └──▲──▲──▲──▲──▲──▲──▲──▲─┘
                 │  │  │  │  │  │  │  │
                IRQ0 IRQ1 ...        IRQ2(cascade)
                 │  │              │
              定时器 键盘            │ 接从片 INT 输出
                                      │
              ┌───────────────────────┴────────────┐
              │      从片 8259 (Slave)               │
              │  端口 0xA0/0xA1                      │
              │  ICW2 基址 = 0x28                    │
              │  IRQ8..15 → 向量 0x28..0x2F          │
              │  ICW3 = 2（告诉从片自己挂在主片 IRQ2）│
              └──────────────────────────────────────┘
```

- **主片**：IRQ0–7；IRQ2 接从片 cascade。
- **从片**：IRQ8–15。

CPU 只有一根 INTR；8259 用中断向量号告诉 CPU「查 IDT 哪一项」。我们在 ICW2 把主片基址设为 **`0x20`**、从片 **`0x28`**，于是：

| 8259 线 | 向量 | 典型用途（PC 惯例） |
|---------|------|---------------------|
| IRQ0 | `0x20` | PIT 定时器 |
| IRQ1 | `0x21` | 键盘 |
| IRQ2 | — | cascade，不单独作设备 |
| … | … | … |
| IRQ8–15 | `0x28`–`0x2F` | RTC、鼠标、IDE… |

这与 `ARCH_IRQ_ID_TIMER`（`0x20`）**故意对齐**：PIC 模式下 IRQ0 就是系统 tick。

### 4.2 初始化序列（`init_PIC` ↔ ICW1–4）

端口：主片命令/数据 `0x20` / `0x21`，从片 `0xA0` / `0xA1`（`io_port.h`）。写顺序固定：**依次写 ICW1、ICW2、ICW3、ICW4**；ICW1 必须写到偶地址（命令口），后面几个写到奇地址（数据口）。漏一步或顺序反了，向量基址和级联关系都会错。

| ICW | 本实现要点 | 再多记一点 |
|-----|------------|------------|
| ICW1 | 需要 ICW4、边沿触发、级联（非单片） | bit0=1 表示后面还有 ICW4；单片系统才会清 cascade |
| ICW2 | 向量基址高 5 位：主 `0x20`、从 `0x28` | 低 3 位由线号填进，所以主片 IRQ0→`0x20`、IRQ7→`0x27` |
| ICW3 | 主：bit2=1（从片挂 IRQ2）；从：写 index=2 | 主片与从片必须说的是「同一根 cascade 线」 |
| ICW4 | 8086 模式（`uPM`）；**手动 EOI**（非 AEOI） | AEOI 会在进 ISR 时自动结束，嵌套和调试都更难；我们刻意不用 |

随后用 **OCW1** 写 IMR（中断屏蔽寄存器）：主片初值 **`0xFB`**（放开 cascade IRQ2，其余 mask）、从片 **`0xFF`** 全 mask。设备要用时再 `enable_PIC_IRQ`（清 IMR 对应位）。

另外，可以找到一些 8259A 入门：例如[CSDN：8259A 介绍](https://blog.csdn.net/weixin_46716100/article/details/122205489)。用来建立 ICW1–4 / OCW 的顺序印象可以，**不是** datasheet，也不是 `init_PIC` 的对照。端口、基址、`0xFB`/`0xFF` 以本篇和 `PIC.c` 为准。

8259 内部还有和 APIC 同名但不同片的概念，读端口时别混：

| 名字 | 在 8259 里 | OS 日常 |
|------|------------|---------|
| **IMR** | 哪些线被软件挡住 | OCW1；`enable/disable_PIC_IRQ` |
| **IRR** | 哪些线正在请求 | 调试时可经 OCW3 读；启动路径不访问 |
| **ISR** | 哪条线正在被服务 | 同上；写 EOI 会清这里 |

### 4.3 EOI（OCW2）与「先从后主」

`PIC_EOI(irq_num)`：向对应片写 OCW2 的 EOI。8259 常见两种：

- **非特定 EOI**：清 ISR 里当前最高优先级那一位（本仓库宏走这类）。
- **特定 EOI**：显式点名清哪一条——多级嵌套时偶尔需要，当前代码没用。

从片上的中断（IRQ8–15）在硬件上会先拉高主片的 **IRQ2（cascade）**。经典做法是：**先给从片 EOI，再给主片 EOI**，否则主片 ISR 里 cascade 位无法清除，整条从片链路可能无法再进入。

`PIC_EOI` 对从片向量按该顺序写两片（非特定 EOI）；主片向量只 EOI 主片。

### 4.4 OS 依赖小结（PIC）

- 必须先 `lidt`，IDT[`0x20`…] 有效。
- 向量基址改了就必须同步改 `ARCH_IRQ_ID_*`——当前固定为 `0x20`/`0x28`。
- 手动 EOI：handler 经 `arch_local_eoi` 调到 `PIC_EOI`。
- `enable_PIC_IRQ` 的参数是 **IDT 向量**（如 `0x21`），不是「线号 1」；实现里会减基址再算 IMR 位。

---

## 5. 硬件深度：Local APIC

Local APIC 是**每核一份**的控制器：管本核的 timer / LINT / IPI 接收，也管「向量已经到了本核之后」的排队与 EOI。板级外设线由 I/O APIC 编路由（RTE/mask 见 §9.6）；下面仍主要讲 **CPU 脚边这一块**。

手册入口：SDM Vol.3 第 10 章。寄存器占一个 4 KiB 窗口，复位物理基址 **`0xFEE00000`**。xAPIC 必须映成 **strong uncacheable（UC）**（SDM 11.3）；访问 32 位以上的寄存器要对齐（手册要求 128-bit align）。可选把窗口迁到别处（10.4.5），本仓库**不迁**：有 MADT 时要求表内地址与 `0xFEE00000` **完全一致**；无 MADT 则直接按默认基址 map。

常用 MMIO 偏移（相对基址；x2APIC 用「索引 = 偏移/0x10」进 MSR `0x800+index`）：

| 偏移 | 寄存器 | 本仓库 |
|------|--------|--------|
| `0x020` | APIC ID | 当 CPU 身份 |
| `0x030` | VERSION | 几乎不读 |
| `0x080` | TPR | `reset` 写 0 |
| `0x0B0` | EOI | `APIC_EOI` 写 0 |
| `0x0E0` | DFR | 仅 xAPIC；`reset_xAPIC_LDR` |
| `0x0D0` | LDR | 同上 |
| `0x0F0` | SVR | `software_enable_APIC` |
| `0x300` / `0x310` | ICR_LOW / HIGH | `APIC_send_IPI` |
| `0x320` | LVT Timer | timer 路径 |
| `0x350` / `0x360` | LVT LINT0 / LINT1 | `reset_APIC` |
| `0x340` | LVT PERF | 投递为 NMI |
| `0x380` / `0x390` / `0x3E0` | INIT_CNT / CURR_CNT / DCR | timer 计数 |

复位时各 LVT 的 **Mask 位为 1**（默认全挡住），软件必须显式放开要听的源。

### 5.1 启用、寻址、以及「这颗核叫什么」

MSR **`IA32_APIC_BASE`**（SDM 10.4.3）：

| 位 | 含义 |
|----|------|
| bit 8 | 本核是不是 BSP |
| bit 10 | 开 x2APIC |
| bit 11 | APIC 全局使能 |
| bit 12–MAXPHYADDR | MMIO 基址（xAPIC） |

组合：`11-TLB与缓存一致性.md`=x2APIC，`10-page_slice稀疏页索引.md`=仅 xAPIC，`00-架构与源码布局.md`=关掉，`01-构建与链接.md` 非法。探测：CPUID.01H EDX bit 9 = 有 Local APIC；ECX bit 21 = 有 x2APIC。

| 模式 | 怎么访问 | 基址 |
|------|----------|------|
| xAPIC | MMIO，寄存器间距 0x10 | 物理 **`0xFEE00000`** |
| x2APIC | `RDMSR`/`WRMSR`，索引 `0x800 + 寄存器号` | 不再走那块 MMIO |

#### x2APIC MSR 映射（SDM 10.12）

x2APIC 把 xAPIC 的 4 KiB MMIO 窗口整体搬到 MSR 空间，索引 = `0x800 + (MMIO 偏移 / 0x10)`：

```text
  xAPIC MMIO 偏移        x2APIC MSR 索引        寄存器
  ─────────────────    ──────────────────    ──────────
  0x020                 0x802                  APIC ID
  0x030                 0x803                  VERSION
  0x080                 0x808                  TPR
  0x0B0                 0x80B                  EOI
  0x0D0                 0x80D                  LDR
  0x0E0                 (不存在)               DFR（x2APIC 取消）
  0x0F0                 0x80F                  SVR
  0x300 / 0x310         0x830                  ICR（合并为 64-bit）
  0x320                 0x832                  LVT Timer
  0x340                 0x834                  LVT PERF
  0x350 / 0x360         0x835 / 0x836          LVT LINT0 / LINT1
  0x380 / 0x390         0x838 / 0x839          INIT_CNT / CURR_CNT
  0x3E0                 0x83E                  DCR
  —                    0x83F                  Self IPI（x2APIC 新增，只写向量）
```

主要差异：ICR 合并为单个 64-bit MSR（不再分 HIGH/LOW、不再有 Delivery Status）；DFR 取消；新增 Self IPI 寄存器（等价于「IPI 打给自己」，只写 8-bit 向量即可）。LDR 扩成 32 位（高 16 cluster、低 16 logical ID）。

`enable_xAPIC` 置 bit 11；`enable_x2APIC` 再置 bit 10（全局使能保持）。`map_LAPIC` **只在 xAPIC**：映成 **UNCACHED | GLOBAL | RW**。缓存页会让 EOI / 读-改-写看到过期镜像。关于 fence：xAPIC 模式下从 LVT MMIO 写切到 `IA32_TSC_DEADLINE` 的 WRMSR 需要 MFENCE（SDM 10.5.4.1）；x2APIC 模式下处理器保证 WRMSR 间的顺序，不需要额外 fence。

**APIC ID**（xAPIC MMIO `FEE0 0020H`；x2APIC 为 MSR `802H`，整 32 位都是 ID）：多核里我们把它当 CPU 身份。启动决定的 ID 还能从 `CPUID（EAX=1）` 的 EBX[31:24] 读到；**即使软件改了 APIC ID 寄存器，这条 CPUID 仍返回启动时的值**。x2APIC 下 8 位不够：若 `CPUID（EAX=0）` 报告的最大功能号 ≥ `0x0B`，且 `EAX=0x0B、ECX=0` 时 EBX ≠ 0，用 `CPUID（EAX=0x0B）` 的 EDX 获取 32 位 ID（低 8 位与 EAX=1 那条一致）。

**VERSION**（SDM 10.4）：[7:0] 版本（`0FH` 为 82489DX，`10H–15H` 为集成 APIC）；[23:16] 最大 LVT 项；bit 24 表示能否通过 SVR bit 12 **关掉 EOI 广播**。本仓库几乎不读这个寄存器，但解释 TMR/EOI 广播时会用到。

**ESR（Error Status）**：若干出错原因位。当前路径不作为启动依赖。

### 5.2 SVR — 软件使能与 Spurious（SDM：Spurious-Interrupt Vector Register）

**SVR**（寄存器索引 `0xF`）：

- **bit8 `SW_ENABLE`**：Local APIC 软件使能（soft-enable）。关着时大量投递被吞或行为异常。
- **低 8 位**：spurious 向量——硬件无法交付「真」中断时可能投这个向量。

其余位：Focus Processor Checking（bit 9）；**bit 12** 控制写 EOI 时要不要向 I/O APIC **广播**（电平触发、且 VERSION 允许禁用时才有意义）。默认允许广播；本仓库另对设备向量写 IOAPIC EOI 寄存器（若存在），bit 12 尚未特意关掉。

本仓库：`software_enable_APIC()` **先**对本核挂空 ISR（`ARCH_IRQ_ID_SPURIOUS` / `0x27`，`IRQ_NO_ATTR`，不写 EOI），再置 SVR enable 并把 spurious 写成该向量。落在本核表内固定槽，**不**另开 irq_space（对比 aarch64 IAR 1020–1023 的 extra space）。

**时序陷阱：** SVR 软件使能 **不在** `init_irq` 末尾，而在 **`arch_init_timer` 路径**上才调用。开中断（`sti`）与真正「APIC 开始工作」之间可能有窗口——读启动日志时不要假设 `init_irq` 完就能收 timer。

**Spurious：** 正常不应频繁。软件抬高 TPR、把刚到的中断 mask 掉时，硬件就可能改投这条向量——和 GIC 读 IAR 得到 1023 是同一类「来了但此刻不该进 ISR」的出口；空 ISR 吃掉即可。

### 5.3 LVT — 本地向量表（SDM：Local Vector Table）

每项描述「本核本地源对应哪个向量、什么投递模式、是否 mask」。常见项：Timer、Thermal、PERF、LINT0、LINT1、Error、CMCI（较新的 CPU 才有）。

| LVT | 本实现 | 含义 |
|-----|--------|------|
| **Timer** | 校准后写向量=`arch_get_timer_irq_num`（0x20）、模式 periodic / one-shot / TSC-deadline | 系统 tick 源 |
| **LINT0** | `reset_APIC` 里 **MASKED** | 常接 ExtINT / 8259；我们用 APIC 时 mask 掉 |
| **LINT1** | `reset_APIC` 里 **MASKED** | 常接 NMI；用 APIC 时 mask 掉 |
| **PERF** | 投递模式 **NMI** | 性能计数溢出投 NMI（进 IRQ class，见 Trap 篇） |
| Thermal / Error / CMCI | 未重点用 | — |

每一项大致共用同一套字段（Timer / LINT 略有加减，见图 10-8）：

| 位域 | 含义 |
|------|------|
| **[7:0] Vector** | 投进 IDT 的向量。APIC 合法范围是 **16–255**；写 **0–15** 且 Delivery=Fixed 时可能置 ESR「非法向量」，**不一定**真投递。软件侧 timer/IPI 使用的 `ARCH_IRQ_ID_*` 都已避开 0–31 里的异常槽。 |
| **[10:8] Delivery Mode** | Fixed / SMI / NMI / ExtINT / INIT…。SMI/INIT 时向量域习惯写 0。ExtINT 表示「去问外面的 8259 要向量」——和我们 mask LINT0 的动机一致。 |
| **[12] Delivery Status** | 只读：1 = 还在往核里送。 |
| **[13] Polarity** | LINT：0 高有效 / 1 低有效（仅 Fixed 时有意义）。 |
| **[14] Remote IRR** | 电平 + Fixed 时用；表示远端还认为这条线 active。 |
| **[15] Trigger** | LINT：0 边沿 / 1 电平（仅 Fixed）。NMI/SMI/INIT 一律当边沿；ExtINT 一律当电平；**Timer / Error 恒为边沿**。 |
| **[16] Mask** | 1 = 不接收。复位默认 1；PERF 溢出处理完硬件常会**自动再 mask**，要继续听得软件清。 |
| **[18:17] Timer Mode** | 仅 LVT Timer：`00-架构与源码布局.md` one-shot，`01-构建与链接.md` periodic，`10-page_slice稀疏页索引.md` TSC-deadline，`11-TLB与缓存一致性.md` 保留。 |

**OS 依赖：** 改 LVT 向量前，软件 `register_irq_handler` 必须已挂好；否则第一次 tick 就 panic。向量不要写进 0–15。

### 5.4 定时器计数器（与 LVT Timer 配套）

| 寄存器 | 作用 |
|--------|------|
| **DCR（Divide Configuration）** | 把 APIC bus 时钟再分频。常用编码：÷2 / ÷4 / ÷8 / ÷16 / ÷32 / ÷64 / ÷128 / ÷1。本实现校准 / 运行多用 **`DIV_16`**。 |
| **INIT_CNT** | 写入初始计数；开始倒数。写它会重装计数器。 |
| **CURR_CNT** | 当前剩余（只读）。到 0 时依 LVT Timer 模式：one-shot 停；periodic 从 INIT_CNT 再装一轮。 |

时钟源：APIC timer 的计数时钟来自 **CPU bus / APIC timer clock**（具体倍频因平台而异），**不是** TSC。所以换机器必须校准。`APIC_timer_calibration` 用 **8254 PIT** 作时间基准（`PIT_mdelay`），测「APIC 计数走过多少 ≈ 真实多少时间」；TSC-deadline 路径另用 `TSC_timer_calibration`。HPET 未接入。

**ARAT（Always Running APIC Timer，CPUID.06H:EAX bit 2）：** 部分 CPU 在深 C-state 时仍让 APIC timer 运行；无 ARAT 时 bus-clock timer 可能随核睡眠停止，唤醒后校准值不可靠。代码有 `ARAT_support()` 探测，**当前校准 / 选型路径未据此分支**——文档记能力位；真正选型仍看 TSC-Deadline / ONE_SHOT（见 `33-时间与定时器子系统.md`）。

TSC-deadline 模式：计数走 CPU 时钟而不是 APIC bus，一般更稳。步骤是：确认 CPUID.01H ECX.TSC_Deadline 后，把 LVT Timer 选成 TSC 模式，再写 MSR **`IA32_TSC_DEADLINE`（`6E0H`）**；到期仍经 LVT Timer 向量进 IDT，下次再写 deadline。不走 INIT_CNT / CURR_CNT。写 deadline 之前若模式还没切到 TSC，行为未定义——代码路径里要先改 LVT 再写 MSR。

#### 8254 PIT 定时原理（校准源）

8254 PIT 内含 3 个独立 16-bit 递减计数器，三个 counter 共享同一 1.19318 MHz 输入时钟；PC-AT 上 Counter 0 接 PIC IRQ0（系统定时器），Counter 2 接 PC speaker。本仓库用作 APIC timer 校准的时间基准：

```text
  输入时钟 PIT_TICK_RATE = 1193181 Hz（≈ 838 ns 周期）
       │
       ▼
  ┌─────────────┐    控制字（写 0x43）：
  │ Counter 0/1/2│      [7:6] 选计数器
  │  16-bit 递减 │      [5:4] 读写顺序（lob/hib/lh）
  │  → 0 触发   │      [3:1] 模式（0..5）
  └──────▲──────┘      [0]   BCD=0
         │
    重装值（写 0x40/41/42）
```

`PIT_mdelay(ms)` 用 **mode 0**（`init_8254_one_shot`）忙等：写入 `ms` 对应的 tick 数后，发锁存命令字（`init_8254_read`：选中 counter 0 + RW=`00-架构与源码布局.md` 即 latch），读回计数值并按**有符号 16 位**解释判停——8254 在 mode 0 到 0 之后仍会继续往下倒数（回卷到 `0xFFFF` 区），读回值落进 i16 负区间即表示到点。计数值只有 16 位、初始值又必须落在正半区（<32768，约 27 ms），所以单次调用实际封顶 **~25 ms**（代码注释亦注明），更长的延时由调用方多次累加。mode 2（rate generator）的编程只在 `init_8254_cyclical` 里出现，**不在** `PIT_mdelay` / 校准路径上。校准逻辑：在 `PIT_mdelay(已知 ms)` 期间读 APIC CURR_CNT 前后差值，反推 APIC timer 实际频率。

#### HPET 定时原理（未接入，仅背景）

HPET（High Precision Event Timer）是较新的平台定时器，至少 1 个 64-bit 主计数器 + 3 个比较器：

```text
  输入时钟 spec 要求 ≥ 10 MHz（period ≤ 100 ns），常见实现为 14.31818 MHz（femto-clock，远高于 PIT）
       │
       ▼
  ┌──────────────────┐
  │ 64-bit 主计数器   │  单调递增，复位从 0 起
  │  (up-counter)    │
  └──▲──▲──▲──▲─────┘
     │  │  │  │
     C0 C1 C2 C3   比较器：写定值 → 主计数器追上时触发 IRQ
     │  │  │  │
     └──┴──┴──┴─ 向量经 IOAPIC（或 legacy 8259 IRQ0/8）进 CPU
```

HPET 可作 PIT 的替代时钟源，也可作周期性中断源。本仓库 v0.1 **未接入 HPET**——校准与周期 tick 都走 8254 PIT + LAPIC Timer，HPET 仅作为后续可选项记录。

### 5.5 TPR / PPR：谁会被送给 CPU

接收侧先过一张「现在还接不接得住」的门槛（SDM 流程图 10-17）：

- **NMI / SMI / INIT / ExtINT** 一类：不跟普通向量比优先级，可以直接 accept。
- 其余 **Fixed** 向量：要过 **TPR（Task-Priority Register）**。

APIC 给每个向量一个优先级，就拆在向量号自己身上：

- **优先级 class** = 向量 `[7:4]`（0–15）
- **sub-class** = 向量 `[3:0]`

TPR 同样拆成 class / sub-class。规则大意是：只有 **class 高于** 当前 TPR class 的才会送给 CPU（同 class 时再看 sub-class 的细节以 SDM 为准）。64 位下写 **CR8** 只动 TPR 的 class 那半（CR8[3:0] 写入 TPR[7:4]），写完后的重仲裁会在下一条指令边界生效。

**PPR（Processor-Priority Register）** 只读，表示「CPU 正在执行的那档」：PPR[7:4] = max(TPR[7:4], ISRV[7:4])；若 TPR class 更大则 PPR[3:0]=TPR[3:0]，否则为 0。ISRV 是 ISR 里当前最高那一位对应的向量优先级。

和 GIC 对比：GIC 用 `IPRIORITYR` **单独**给每条 INTID 打分；x86 APIC **没有**那张表——换向量号就等于换优先级。这也是为什么软 IPI 选 `0x30`、timer 选 `0x20`：既要避开 0–31 异常区，又要落在「足够高、彼此可区分」的 class 上。

本仓库 `reset_APIC` 把 **TPR=0**：门槛放到底，尽量都收。调试 API（`lapic_get_vec` / `lapic_set_vec` / `lapic_clear_vec`）覆盖 ISR / IRR / TMR 的 **0–255** 位；对只读寄存器做 set/clear 可能无效。

### 5.6 IRR / ISR / TMR / EOI（一条中断怎么进 CPU、怎么结束）

可以按时间顺序读这四组：

1. 中断被本核 **accept** 后，置 **IRR**（Interrupt Request）里对应向量位：已经收下、还没交给 CPU。
2. CPU 准备处理下一条时，清 IRR 里当前最高优先级那一位，同时在 **ISR**（In-Service）同一位置位：正在服务。
3. ISR 执行完成、`iret` 之前写 **EOI**（32 位寄存器，手册没规定「写哪个向量」，惯例写 **0**），从而清 ISR 里最高优先级位，同级后续才能再来。
4. **TMR（Trigger Mode）** 与向量一一对应：1 = 当时按电平收下，0 = 边沿。写 EOI 时若 TMR=1，硬件可能向所有 I/O APIC 发一次 EOI 广播；可用 SVR bit 12 关掉（还要看 VERSION 那一位允不允许关）。

IRR 和 ISR 都是 **256 位**，向量 0–15 保留（CPU 异常，不是 APIC 投递的有效向量）。同一向量可以 **IRR 与 ISR 同时置位**：一个正在服务，另一个在排队——也就是同一向量最多缓存两枪。更高优先级、且 CPU 没关中断时，**不必先 EOI** 就能打断当前 ISR，形成嵌套。

本仓库：`APIC_EOI()` 即 `APIC_WR_REG(EOI, …, 0)`；由 `arch_local_eoi` 在 `IRQ_NEED_EOI` 时调用。**不要**在 ISR 里提前 EOI 再做长任务（除非明确理解电平触发会立刻重入）。

换核 / 拆线时，`irq_disable` 在 IOAPIC mask 之后用 `arch_irq_local_pending` 读本核该向量的 **IRR|ISR**（经 `lapic_get_vec`），确认不会再进 handler 才返回（见 `25-IRQ向量分配与处理.md` §1.7）。

### 5.7 ICR — 核间中断（SDM：Interrupt Command Register）

IPI / AP 启动（INIT-SIPI）都走 ICR：

| 字段 | 本代码宏 | 用途 |
|------|----------|------|
| Vector | 低 8 位 | 软 IPI 用 **`0x30`** |
| Delivery mode | FIXED / INIT / STARTUP / NMI / … | 启核用 INIT + STARTUP；运行时软 IPI 用 FIXED |
| Dest mode | physical / logical | |
| Level / Trigger | assert + edge 等 | INIT 序列需要 |
| Destination shorthand | self / all / all-ex-self / no shorthand | |
| Dest field | xAPIC 在 ICR_HIGH[63:56]；x2APIC 在 64-bit ICR | 目标 APIC ID |

**xAPIC 发送顺序（硬件要求，代码已遵守）：**

1. 等 ICR **Delivery Status** 清零（上一次送完）；
2. **先写 ICR_HIGH**（目的地），**再写 ICR_LOW**（触发发送）。

**x2APIC：** 单次 `wrmsr` 64-bit ICR；无 Delivery Status 轮询。注释提醒：部分路径 `edx` 强制 0 时定向目的地可疑——已知缺口。

**OS 依赖：** `0x30` 必须已 register；软 IPI 协议（generation / pending）见软 IPI 篇（`30-软IPI机制.md`）——本篇只提供「将向量发送到目标核」的门铃。

除 ICR 外，逻辑目的地还看 **LDR（Local Destination）** 和 **DFR（Destination Format）**（仅 xAPIC 有完整可编程语义）：

- **物理 dest**：目标就是 APIC ID。
- **逻辑 dest**：8-bit MDA。LDR 高 8 位是 logical APIC ID。DFR 高 4 位：全 1 = **flat**（MDA 与 LDR 做 AND，非 0 就收）；全 0 = **cluster**（更复杂，本仓库未使用此模式）。shorthand 为 self / all / all-ex-self 时 **不用** LDR/DFR。
- **Lowest Priority**：会在候选核中依次比较，最终由优先级最低的那个接收——还要看 **APR**。本仓库软 IPI 走物理 + shorthand，不依赖这套。

写 ICR **低 32 位**的那一下，IPI 才上系统总线。SIPI（Delivery Mode `0b110`）失败**不会**自动重发，其它消息会。

**启核（INIT–SIPI）和运行时软 IPI 不是同一回事：** AP 起来时通常先发 INIT（让目标进 wait-for-SIPI），再发一两次 STARTUP/SIPI（向量字段里带的是启动页框号，不是普通 IDT 向量）。运行期门铃则是 Delivery=Fixed、向量=`0x30`。两者都走 ICR，但字段组合完全不同——SMP 启核细节见 SMP 篇（`28-SMP启动与处理器拓扑.md`），本篇不展开时序。

### 5.8 DFR / LDR 与 x2APIC 的差异

`reset_xAPIC_LDR`：DFR=全 1（flat），LDR 低位置 bit0。x2APIC：**没有 DFR**（`80EH` 不存在）；ICR 合成一个 64 位 MSR，**去掉 Delivery Status**（手册说从此不必再读 ICR 等发送完成）；另有 **Self IPI**（只写向量，等价于 ICR「打给自己」）。LDR 扩成 32 位（高 16 cluster、低 16 logical ID）。必须先进入 x2APIC 模式才能用 MSR 访问这组寄存器，否则会出错。

**MSI（Message Signaled Interrupt）** 不走引脚：软件把一对「message address / message data」写进设备配置空间的 MSI capability，设备要发中断时直接**向那个地址发起一次内存写**——落在总线上的就是一发 APIC 写，相当于「设备自己组装并投递一条 LAPIC 中断消息」，向量、目标、触发方式都编码在这两个 32 位字里（xAPIC 形态下 message address 形如 `0xFEExxxxx`，与 LAPIC 所在区间同段）。软件侧的 irq_space 模型与扩展点预留见 `25-IRQ向量分配与处理.md` §1.9；PCI 配置空间编程属于 PCI，不在本篇，本仓库也尚未接入这条路径。

---

## 6. 数据结构与不变量（软件侧）

### 6.1 向量与硬件绑定

| 向量 | 用途 | 硬件写出者 |
|------|------|------------|
| `0x20` | Timer | PIC：IRQ0 基址；APIC：LVT Timer |
| `0x27` | Spurious | SVR |
| `0x30` | IPI | ICR FIXED |

### 6.2 `arch_irq_type`

决定 EOI 与 IPI 后端；`init_irq` 一次选型，之后只读。

---

## 7. 代码对应

| 路径 | 职责 |
|------|------|
| `PIC/IRQ.c` | **选型** PIC vs xAPIC vs x2APIC；`init_irq` |
| `PIC/APIC.h` | 伞头：include `IOAPIC.h` + `LocalAPIC.h` |
| `PIC/PIC.c` | 8259 init / mask / EOI |
| `PIC/LocalAPIC.c` | MMIO / MSR、reset、SVR、LVT、ICR、EOI、校准 |
| `PIC/PIT.c` | 8254 编程 / `PIT_mdelay` |
| `PIC/IOAPIC.h` / `IOAPIC.c` | `@c gsi_id_t`（ACPI GSI；与 x86 `global_irq_id` 同号）；`ioapic_init`（MMIO ensure、Version、**mask 全脚**）；`ioapic_configure_rte` / `change_mask` / `ioapic_eoi`（定点写 `+0x40`）；ISO 查询在 `arch_madt`（非本文件） |
| `arch/.../trap/irq_space_ioapic.c` | IOAPIC `irq_space`：dense `priv[]`（下标≡GSI）；entry 缓存 `ioapic *` 供 EOI；enable/disable 由下标反推 GSI |
| `arch/.../trap/trap.c` | `arch_local_eoi`：PIC→`PIC_EOI`；APIC→`APIC_EOI`；源侧 EOI 由 `trap_handler` 调 `space->eoi` |
| `arch/.../time/time.c` | 校准 + 调 LVT；`software_enable_APIC` |
| `arch/.../time/rtc.c` | **墙钟 CMOS 读**——不是 IRQ 路径 |

---

## 8. 流程

### 8.1 每核时序

```text
init_interrupt()          // 装 IDT（须已 irq_space_register，见 25）
init_irq()                // 三选一；APIC 路径 disable_PIC + enable + reset_APIC
smp_ipi_init()            // register 0x30
arch_smp_flush_tlb_init() // 经 smp_ipi_register 挂 shootdown handler（PIC 路径 no-op）
… init_syscall …
arch_irq_local_enable()         // sti
rendezvos_time_init()
  └ arch_init_timer()     // 校准 + LVT timer + software_enable_APIC()
```

### 8.2 `init_irq` 决策

| 条件 | 动作 |
|------|------|
| CPUID APIC + x2APIC | `x2APIC_IRQ`：先 `disable_PIC`，再 `enable_x2APIC`，然后 `reset_APIC` |
| 仅 APIC | 先置 `arch_irq_type=xAPIC_IRQ`；核对 MADT 基址（有表则须 **`== 0xFEE00000`**）并 `map_LAPIC`；成功后再 `disable_PIC`，再 enable、LDR、`reset_APIC` |
| 无 APIC | `PIC_IRQ`：`init_PIC()` |

有 MADT 且地址非 FEE00000，或 `map_LAPIC` 失败：把 type 收回 `NO_IRQ` 后 return——**尚未** `disable_PIC`。**不**跟 override 重映射。

### 8.3 一条 timer 中断的端到端

```text
LAPIC 计数到 0（或 TSC deadline）
  → LVT Timer 向量 0x20
  → IDT[0x20] → trap_entry → trap_handler
  → timer ISR（IRQ_NEED_EOI）
  → arch_local_eoi → APIC_EOI
  → 若用户来源 → schedule
```

EOI 分支差异（实现细节）：PIC 路径 `PIC_EOI(向量号)` 区分主/从片；从片路径 **先从后主** 各写一次 OCW2。APIC 路径只向 EOI 寄存器写 0，\1
---

## 9. 公开 API

接口分布在：x86_64 中断控制器原语——`init_irq` / `arch_irq_type`、8259（`PIC.h`）、Local APIC（`LocalAPIC.h`：SVR / EOI / ICR / LVT timer 后端）、I/O APIC 发现（`IOAPIC.h`）、8254 PIT（`PIT.h`）。说明改写自上述头文件 Doxygen（已与 `.c` 核对）。

**本篇不涉及：** `irq_global_*` / `register_irq_handler` / `trap_handler`（见 `25-IRQ向量分配与处理.md`）；`arch_local_eoi` 声明与分发约定（见 `25-IRQ向量分配与处理.md`；实现调本篇 `PIC_EOI` / `APIC_EOI`）；可移植 `rendezvos_time_*`（见 `33-时间与定时器子系统.md`）；软 IPI 协议（见 `30-软IPI机制.md`）；MADT 枚举（见 `35-ACPI与MADT-x86_64.md`）。

上层设备应走 `25-IRQ向量分配与处理.md` 的 alloc+register，**勿**假定 IOAPIC 路由。

### 9.1 编排顺序（调用方须遵守）

| 场景 | 顺序 |
|------|------|
| 每核 | `init_interrupt`（装 IDT）之后 **`init_irq`**，再 `smp_ipi_init`，……然后 `sti`，APIC 路径上再经 **`rendezvos_time_init` 调到 `software_enable_APIC`** |
| APIC 选型 | 见 `init_irq`：x2APIC / xAPIC（基址须 `== 0xFEE00000`）/ PIC |
| Timer ISR 就绪 | 先 `register_irq_handler(ARCH_IRQ_ID_TIMER, this_cpu, …)`，再写 LVT Timer / 开 SVR |
| IPI | 先 register `0x30`，再 `APIC_send_IPI`（协议见 `30-软IPI机制.md`） |
| EOI | 由 `trap_handler` 经 `arch_local_eoi` 调本篇；ISR 内勿自写 |

### 9.2 选型

```c
enum IRQ_type { NO_IRQ, PIC_IRQ, xAPIC_IRQ, x2APIC_IRQ };
extern enum IRQ_type arch_irq_type;
void init_irq(void);
```

| 接口 | 说明 |
|------|------|
| `init_irq` | 一次选型 + 使能/reset。**不**调 `software_enable_APIC`。xAPIC：先置 type，再核对/map；成功才 `disable_PIC`；失败收回 type=`NO_IRQ`。 |
| `arch_irq_type` | 之后只读；驱动 `APIC_RD/WR_REG` 与 EOI 分支。 |

### 9.3 8259 PIC

```c
void init_PIC(void);
void disable_PIC(void);
error_t enable_PIC_IRQ(int irq_num);
error_t disable_PIC_IRQ(int irq_num);
error_t PIC_EOI(int irq_num);
```

| 接口 | 说明 |
|------|------|
| `init_PIC` | ICW1–4；主基址 `0x20`、从 `0x28`；手动 EOI；主 IMR=`0xFB`、从=`0xFF`。 |
| `disable_PIC` | 全 mask；切 APIC 时调用。 |
| `enable/disable_PIC_IRQ` | 参数是 **IDT 向量**（`0x20`…），不是「线号 0–15」。从片 `enable` **不**额外放开主片 IRQ2（init 时主 IMR=`0xFB` 已放开 cascade）。 |
| `PIC_EOI` | 向对应片写 OCW2。从片向量：**先从后主**（清 cascade IRQ2）。 |

### 9.4 Local APIC

```c
bool map_LAPIC(void);
void enable_xAPIC(void) / enable_x2APIC(void);
void reset_APIC(void); void reset_xAPIC_LDR(void);
void software_enable_APIC(void);
void APIC_EOI(void);
void APIC_send_IPI(u8 dest, u32 dest_sh, u32 trig, u32 level,
                   u32 dest_mode, u32 del_mode, u32 vector);
```

| 接口 | 说明 |
|------|------|
| `map_LAPIC` | 仅 xAPIC：把 `0xFEE00000` 映成 UNCACHED 内核映射。 |
| `reset_APIC` | mask Timer/LINT0/LINT1，PERF 投递为 NMI，TPR=0。 |
| `software_enable_APIC` | 本核挂空 spurious ISR，再 SVR：`SW_ENABLE` + spurious=`0x27`。在 **timer init** 路径调用。 |
| `APIC_EOI` | EOI 寄存器写 0（不带向量）。 |
| `APIC_send_IPI` | xAPIC：**先 HIGH 后 LOW**；x2APIC：一次 MSR。软 IPI 向量=`0x30`。`dest` 参数为 **u8**（ICR[63:56]）；x2APIC 32-bit dest 的 [55:32] 保持 0。 |

Timer 后端（`APIC_timer_calibration` / `init` / `read` / `reset` / `hz`、`TSC_timer_calibration`）：供 `arch_init_timer` 使用；可移植语义见 `33-时间与定时器子系统.md`。校准用 `PIT_mdelay`。

### 9.5 8254 PIT

```c
void PIT_mdelay(int ms);          /* 校准忙等；单次约 ≤25ms */
void PIT_update_timer(u16 step);  /* PIC 时钟路径 */
u64 PIT_timer_read(void);
u64 PIT_get_hz(void);             /* PIT_TICK_RATE = 1193181 */
```

### 9.6 IOAPIC（硬件参考 + 启动发现）

**实现状态：** MADT Type=1 发现、`ioapic_init`（MMIO ensure → Version/`nr_pins` → **mask 全 RTE**）已接；`arch_irq_spaces_register`（space注册）→ `irq_space_ioapic_register`（dense 表 + 每槽缓存 `ioapic *`）；运行时走 trap `irq_enable`/`irq_disable` / `space->eoi`（PIC 层仍导出 `configure_rte`/`change_mask` 给 space 后端）。**无 IOAPIC 也合法**。MADT ISO→GSI（`madt_irq_route`）已接；PCI 模块只到 Interrupt Line。**仍未做：** MSI、具体设备 alloc+handler 接线、SVR 关 EOI 广播。下文含 82093AA 硬件背景；启动步骤见 §9.6.8。

#### 9.6.1 为什么需要 IOAPIC

单核时代常用 8259A PIC：只能把中断投递给单一 CPU，级联后也大约只有 15 路输入。多核下若仍把所有硬件中断绑在 BSP，其它核无法分担外设负载。

IOAPIC（I/O Advanced Programmable Interrupt Controller）把硬件引脚上的请求**路由**到多个 Local APIC（或一组 LAPIC）。高端机可有多颗 IOAPIC。它**不是** 8259 的简单升级，也**不**亲自「打断 CPU」——按软件写好的规则把消息发到目标核的 Local APIC；真正注入 CPU 的是 LAPIC（与 §1.2、§5 对照）。Intel 芯片组上的经典实现是 **82093AA**，后续实现多以其规格为基准。

#### 9.6.2 寄存器模型：间接寻址 + MMIO 窗口

**两套地址不要混用：**

1. **MMIO 字节偏移**（相对 IOAPIC 物理基址，CPU 直接访问）
2. **内部索引**（先写入 IOREGSEL，再经 IOWIN 读写）

**MMIO 窗口：**

| 偏移 | 寄存器 | 说明 |
|------|--------|------|
| `0x00` | **IOREGSEL** | 写入要访问的**内部寄存器索引** |
| `0x10` | **IOWIN** | 读写该索引对应的数据 |
| `0x20` / `0x30` | （未用） | 公开规格中一般无功能寄存器 |
| `0x40` | **EOI** | **直接写**向量号（不经 IOREGSEL）；仅 Version[7:0] ≥ `0x20` 的芯片有 |

读/写任一**内部**寄存器都是两步：先写 IOREGSEL，再访问 IOWIN。基址由固件决定，OS 经 **ACPI MADT** 获得。

**内部索引：**

| 索引 | 名称 | 要点 |
|------|------|------|
| `0x00` | IOAPIC ID | bits 27:24 为 APIC ID |
| `0x01` | Version | bits 23:16 = MaxRTE（引脚数 − 1）；bits 7:0 = **版本号**（见下） |
| `0x02` | Arbitration ID | 旧式；现少用 |
| `0x10`–… | **IOREDTBL** | 引脚 *n* → `0x10+2n`（低）/ `0x11+2n`（高） |

**Version[7:0] 与 EOI 能力（本仓库策略）：**

| 版本 | 典型 | MMIO `+0x40` EOI | 本仓库 |
|------|------|------------------|--------|
| `< 0x11` | 极旧 | 无 | **拒绝**（`ioapic_init` 失败） |
| `0x11` | 82093AA 类 | 无（靠 LAPIC EOI 广播） | **拒绝** |
| `0x12`–`0x1F` | 实践中未见 | — | **拒绝** |
| `≥ 0x20` | ICH 及以后 / 现代仿真 | **有**定向 EOI | **要求**；`ioapic_eoi` 可用 |

门槛宏：`IOAPIC_VERSION_VALUE_LEGAL`（`0x20`）。probe 读出版本后若 `< 0x20` 则报错返回，不继续 bring-up。

#### 9.6.3 RTE（Redirection Table Entry）字段

每条 RTE 决定：该引脚来请求时，IOAPIC 做什么。

**低 32 位（偶索引，如 `0x10`）：**

| 位 | 字段 | 说明 |
|----|------|------|
| 7:0 | Vector | 投递给 CPU 的 IDT 向量；常用 `0x20`–`0xFF`（`0x00`–`0x1F` 留给异常） |
| 10:8 | Delivery Mode | `000` Fixed；`001` Lowest Priority；`010` SMI；`100` NMI；`101` INIT；`111` ExtINT |
| 11 | Destination Mode | `0` 物理（Destination = APIC ID）；`1` 逻辑（Destination = 逻辑掩码） |
| 12 | Delivery Status | **只读**。`0` 空闲；`1` 已发出、尚未被接受 |
| 13 | Polarity | `0` Active High；`1` Active Low（ISA 常高有效，PCI 常低有效） |
| 14 | Remote IRR | **只读**；对**电平**触发有意义：`1` 表示已接受、尚未收到 EOI |
| 15 | Trigger Mode | `0` 边沿；`1` 电平 |
| 16 | Mask | `1` 屏蔽；`0` 使能 |
| 31:17 | 保留 | 写 0 |

**高 32 位（奇索引，如 `0x11`）：**

| 位 | 字段 | 说明 |
|----|------|------|
| 7:0 | Destination | 物理模式：Local APIC ID；逻辑模式：逻辑目标掩码 |
| 31:8 | 保留 | 写 0 |

**编程示意（IRQ0 / 引脚 0 → BSP）：** 向量 `0x20`、Fixed、物理模式、APIC ID 0、边沿、Active High、写后保持屏蔽：

```text
rte_low  = 0x20 | (0<<8) | (0<<11) | (0<<13) | (0<<15) | (1<<16);  // Mask=1
rte_high = 0x00;   // Destination = APIC ID 0
```

本仓库的实际写入（`ioapic_configure_rte`）有两个值得留意的细节：写序为 **先 `0x11` 高半、再 `0x10` 低半**——低半带向量与 Mask 等「生效语义」，若先写低半，引脚可能瞬间按旧 RTE 投递出去；且 **vector `< 16` 直接拒绝**（`-E_IN_PARAM`，异常预留区不对外投递）。写完 **Mask 仍保持 1**，要等上层 alloc + register 之后由 `irq_enable` → `ioapic_change_mask(gsi, false)` 真正放开（trigger / polarity 也在那时传进来写入 RTE）。

编程入口：`ioapic_configure_rte` / `ioapic_change_mask`（见 §9.6.8）。

#### 9.6.4 边沿触发 vs 电平触发

与 §1.4 一致，落到 IOAPIC 上时：

- **边沿（edge）**：「激发即遗忘」。采样到跳变后转发，不再盯着线。边沿过密可能丢第二次。典型：键盘、定时器。Linux `/proc/interrupts` 常标 `IO-APIC-edge`。
- **电平（level）**：线保持有效直到设备侧在处理后撤销。Remote IRR：投递给 CPU 后置 1，收到 EOI 后清 0，再重新评估引脚。典型：PCI 设备。共享 IRQ 时电平更稳妥——边沿在多设备叠线上易丢。Linux 常标 `IO-APIC-level`。

LAPIC 的 **TMR** 会记住该向量当时是边沿还是电平；电平向量写 EOI 时可能向 I/O APIC **广播 EOI**（§5.6）。本仓库在 `trap_handler` 里对设备向量经 `space->eoi` 对 entry 缓存的 chip 调用定点 `ioapic_eoi`（init 要求 Version ≥ `0x20`）。

#### 9.6.4.1 已知硬件问题：电平被当成边沿投递、Remote IRR 粘住（文档记录；本仓库不实现 Linux workaround）

**现象：** 在某些特定条件下，一个**电平触发**的中断会被 IOAPIC **错误地当作边沿触发**来投递；与此同时，IOAPIC 内部对应的 **IRR（中断请求 / Remote IRR 一侧）位却被错误地置位**。后果是：IOAPIC 认为自己已经投递了一个电平中断、正在等待 CPU 发回 **EOI** 来清除 IRR，但这个 EOI **永远不会按电平路径到来**（CPU 侧可能按边沿处理，或未发出能清 IRR 的正确 EOI）。于是该中断源被**永久阻塞**，后续中断全部丢失。

**触发条件（苛刻）：** 通常发生在「来自**同一中断源**的两个连续中断请求被投递到**同一个 CPU**，并且该中断源在此期间被**临时禁用（mask）**」时。

**Linux 软件变通（`ack_ioapic_quirk_irq`，背景说明）：**

1. 在中断的 ACK 阶段（CPU 准备处理该中断时），内核读 Local APIC 的 **TMR**，看 CPU 侧把该向量记成边沿还是电平。
2. 若 CPU 侧是**边沿**，但软件知道该线在 IOAPIC 上配置的是**电平**（TMR 与 RTE 触发模式不匹配），则触发 workaround。
3. 核心做法：在**短暂屏蔽**该中断源的前提下，**手动模拟**一次能让 IOAPIC 清 IRR 的 EOI 效果——具体是把对应 RTE 的触发模式**暂时改成边沿，再改回电平**，以此「欺骗」IOAPIC，使其认为已收到 EOI 并清掉被错误置位的 IRR。
4. 该操作是对 IOAPIC 寄存器的读-改-写序列；Linux 用 **`ioapic_lock`** 自旋锁保护，避免并发把 RTE 写乱。

**与本仓库的关系：**

- 上述 quirk 与「无定向 EOI、只靠广播 / 旧 82093AA 类行为」强相关；本仓库 **要求** IOAPIC Version ≥ `0x20`（有 MMIO `+0x40` EOI），初始化直接拒绝更旧芯片，**不**移植 `ack_ioapic_quirk_irq`。
- 若将来在 ≥ `0x20` 平台上仍复现 TMR/RTE 不匹配，再考虑是否引入同类 workaround；当前实现路径是：`APIC_EOI` + irq_space 反查 + `ioapic_eoi(ioapic, vector)`。

#### 9.6.5 从引脚到 handler 的投递链

1. **引脚采样** — IOAPIC 轮询输入脚（82093AA：24）。**不做**按向量的优先级排序；轮到的第一个待处理请求先发（与 LAPIC 按向量优先级仲裁不同）。
2. **查 RTE / Mask** — 引脚 *n* → 索引 `0x10+2n`。Mask=1 则丢弃。
3. **组消息** — Vector、Delivery/Destination Mode、Destination、Trigger、Polarity。
4. **APIC 总线发出** — 只有匹配的 Local APIC 接受。
5. **LAPIC** — 入 IRR，按向量优先级与 ISR 比较，决定是否打断 CPU（§5）。
6. **CPU** — 查 IDT → `trap_handler`（Trap 篇 / `25-IRQ向量分配与处理.md`）。
7. **EOI** — 边沿：对 LAPIC EOI 即可。电平：CPU→LAPIC EOI →（常）广播到 IOAPIC → 清 Remote IRR → 再采样；线仍有效则可能再次投递（共享 IRQ 场景）。

#### 9.6.6 OS 如何发现 IOAPIC：MADT Type=1

ACPI **MADT** 中 Type=1 描述一颗 IOAPIC（字段见 `35-ACPI与MADT-x86_64.md` §4.2 表；本仓库 **已消费**）：

| 字段 | 说明 |
|------|------|
| I/O APIC ID | 该实例 APIC ID |
| I/O APIC Address | MMIO 基址（32-bit 物理）；`ioapic_init` 对其做恒等 `ensure` 后读 Version |
| Global System Interrupt Base | 本实例引脚 0 对应的 **GSI** 起点 |

**GSI（Global System Interrupt）：** 把「第几颗 IOAPIC 的第几脚」编成全局编号。例如 GSI Base=0、24 脚 → GSI 0..23；下一颗 Base 可能是 24。本仓库 IOAPIC space：`global_irq_id == GSI`（base 0），dense `priv[i]` 的下标即 GSI；`entry_init` 只缓存所属 `ioapic *`（EOI 热路径），**不**存 pin——pin/GSI 编程由下标反推后走 `ioapic_*` GSI API。RTE 由 `irq_enable` → `space->enable` 写入（Fixed + physical）。

旧式 **MP Table**（Entry Type `0x01`）也可描述 IOAPIC；现代路径优先 MADT。Linux 等还可在 MP 表损坏时用 `pirq=` 等手工路由（本仓库不涉及）。

#### 9.6.7 与 Linux 对照（背景，非本仓库）

Linux 在 `arch/x86/kernel/apic/io_apic.c` 用 `ioapics[]` 记每颗实例的引脚数、挂起时保存的 RTE、GSI 区间、`irq_domain` 等；`/proc/interrupts` 上 `IO-APIC-edge` / `IO-APIC-level` / 少量 `XT-PIC` 可粗判路由是否走 IOAPIC。本仓库有轻量 `ioapics[]` + GSI 软件表，**无** `irq_domain` / RTE 保存恢复。

#### 9.6.8 对本仓库接入的含义

启动路径（已接）：

1. `arch_parser_madt` 两轮：数 Type=1 → 分配 `ioapics[]` → 填 `ioapic_id` / 物理 MMIO / `gsi_base`。
2. `arch_start_platform` → **`ioapic_init()`**：
   - 对每颗实例 `ensure_kernel_identity_range` 映射 MMIO；
   - 读 Version → `nr_pins` / `version`；**若 `version < 0x20` 则失败返回**（无 EOI 寄存器，本仓库不支持）；此错误会经 `arch_start_platform` 原样上抛——**不回落 PIC**，启动直接失败；
   - 若 MADT 里根本没有 Type=1：`ioapic_init` 视为成功、静默返回（只靠 LAPIC timer / IPI 的无 IOAPIC 形态是合法配置）；
   - **mask 全部 RTE**；随后平台调用 `arch_irq_spaces_register` → `irq_space_ioapic_register`（dense 表 + 每槽 `ioapic *`）。
3. 设备开线：`irq_global_alloc` → `register_irq_handler(..., IRQ_NEED_EOI)` → `irq_enable(local, cpu, trigger, polarity)`。
4. EOI：`arch_local_eoi` → `APIC_EOI`；`trap_handler` 再经 `space->eoi` 对已缓存的 chip 写 `ioapic_eoi`（`+0x40`）。

仍未做：MSI、设备驱动 alloc+enable 接线；**不**实现 Linux `ack_ioapic_quirk_irq`（见 §9.6.4.1）。timer / IPI 仍可只靠 LAPIC。

---

## 10. 多架构

仅 x86_64。aarch64 见 GIC 篇。

---

## 11. 测试

间接：timer tick、SMP 启核、软 IPI。

---

## 12. 限制与后续 / 已知缺口

- **IOAPIC RTE/mask/EOI 与 `irq_enable` 已接**；ISO→GSI（`madt_irq_route`）已接；仍无 MSI / 驱动侧完整接线，故尚无现成 PCI 设备 ISR 路径（§9.6 / §9.6.8）。
- **要求 Version ≥ `0x20`**（有定向 EOI）；`0x11` 等旧片 `ioapic_init` 直接失败。电平/边沿 IRR quirk 仅文档记录，无 `ack_ioapic_quirk_irq`（§9.6.4.1）。
- **x2APIC ICR** 定向目的地仍仅 `u8`（写入 [63:56]；[55:32] 恒 0）。
- ISR / IRR 调试 API 对 RO 寄存器做 set/clear 可能无效。
- HPET 校准未接入。

---

## 13. 变更记录

- 2026-12-08：§2 补 INTx 分层与 `_PRT`/ISO 关系；PCI 去 hook；`madt_irq_route(line)`；回链 `38` §4.3 / `35` §7.3.1。
- 2026-12-05：ISO→GSI（`madt_irq_route`）已接；§1/§2/§4/§9.6/§12 缺口收窄为 MSI/设备接线；回链 E5 / `35` / `38`。
- 2026-11-19：底子首评跟进——§3「每核」回指由误写的 §6.1（向量表）改为 §8.1（每核时序）。同日首评：篇首缩号；§5.7 软 IPI 误指「SMP 篇」改为软 IPI 篇（`30-软IPI机制.md`）；§9 opener。
- 2026-11-15：可读性通读。§5.1 VERSION 残字 `0xH`→`0FH`（82489DX 版本号）；§5.7 启核时序指向由误写的「启动 / PSCI 对照的 x86 篇」改正为 SMP 篇（`28-SMP启动与处理器拓扑.md`）；§8.3 末段与 `---` 间补空行（避免整段被渲染成标题）；§9.6「无 IOAPIC 合法」补顺为「无 IOAPIC 也合法」。事实层沿用 11-14 核验，未再改动。
- 2026-11-14：全文对照代码精读（`PIC.c` / `LocalAPIC.c` / `IOAPIC.c` / `IRQ.c` / `PIT.c` / `trap.c` / `start_arch.c` / `time.c`）——§1.4、§4、§5.2、§5.6、§5.7、§8.2、§9.6.8 与实现核对一致；§5.4 修正 `PIT_mdelay` 模式与判停方式（mode 0 单次，到 0 后回卷继续倒数，以读回计数值的 i16 负值判停，单次 ≤ ~25 ms；mode 2 仅存在于 `init_8254_cyclical`）；§9.6.3 补 `ioapic_configure_rte` 拒绝 vector <16、先高半后低半写序、写后保持 Mask=1；§9.6.8 补 MADT 无 Type=1 时静默成功、Version 门槛失败经 `arch_start_platform` 上抛为启动失败（无 PIC 回退）；§5.8 MSI 段扩写为「设备发起内存写」模型并指向 `25-IRQ向量分配与处理.md` §1.9；§5.5 / §12 补 `lapic_set_vec` / `lapic_clear_vec` 仅允许 0–127 位；§8.1 补 `arch_smp_flush_tlb_init` 位置；本节重新按日期严格倒序排列。
- 2026-11-13：正文 `entries[]` → `priv[]`；其余见同日条目。
- 2026-11-13：删 `PIC/gsi.h`，`gsi_id_t` 并入 `IOAPIC.h`；`arch_global_irq` 去掉 `pin`（GSI=dense 下标反推；保留 `ioapic *` 供 EOI）；§7 / §9.6 与 `irq_space_ioapic_register` 对齐；正文 `arch_eoi_irq` → `arch_local_eoi`。
- 2026-11-07：§5.6 补 `arch_irq_local_pending`（IRR|ISR）与 `irq_disable` 排空的关系（见 `25-IRQ向量分配与处理.md` §1.7）。
- 2026-11-01：`ioapic_eoi(ioapic, vector)` 定点写；`arch_global_irq` 存 `ioapic *`（非 id），`arch_eoi_irq` 经 irq_space 直接 EOI（无按 id 扫描）。正文去掉 Job (B) 措辞。
- 2026-10-31：§9.6.4.1 记录电平误投递/IRR 粘住 quirk 与 Linux `ack_ioapic_quirk_irq`（本仓库不实现）；`ioapic_init` **拒绝** Version `< 0x20`；补 MMIO `+0x40` EOI 与版本表。
- 2026-10-31：RTE/`ioapic_configure`·mask·unmask·EOI；trap `irq_enable`/`disable`；`arch_eoi_irq` 定向 EOI；init mask 全脚；`irq_global_free` 保留 pin 拓扑。缺口收窄为 ISO/MSI/设备接线。
- 2026-10-29：对齐 bring-up——MMIO 恒等 ensure、GSI 表、`irq_global_vector_alloc`；明确缺口仍是 RTE/ISO/mask/设备路由；修正「解析为空操作 / 空壳」表述；交叉引用 ppn0/`ensure`（`06-物理内存与Buddy分配器.md`/`07-虚拟地址空间与页表.md`）。
- 2026-10-28：允许无 IOAPIC（MADT / `ioapic_init` / `init_interrupt` / `alloc(0)`）。
- 2026-10-27：`gsi_id_t`（`PIC/gsi.h`）；irq_space 侧 `local_irq_id_t` / `global_irq_id_t`。收敛层级——平台只调 `ioapic_init`。
- 2026-10-26：IOAPIC 启动接入——MADT 两轮 + `ioapic_probe_all` / `ioapic_nr_gsi` / `ioapic_setup_global_irq`；§9.6.8 改为 ensure + 已实现步骤。
- 2026-10-24：§9.6 扩为 IOAPIC 技术参考（间接寻址、RTE、边沿/电平、投递链、MADT GSI、接入顺序）；标明实现仍为空壳。
- 2026-10-22：与两 id 模型对齐——去掉「reserve+lidt / irq_vector_*」表述；init 注释改为装 IDT + 已申请 `global_irq_vector`。
- 2026-10-05：§4.2 补 early 笔记里的 8259A 入门链接（非正式；以 `PIC.c` 为准）。
- 2026-10-05：硬件事实核对（对照 Intel SDM / 8259A datasheet / HPET spec / 8254 datasheet）——修正 fence 方向（xAPIC 在 LVT→TSC_DEADLINE 切换需 MFENCE，x2APIC 不需要；原文方向相反）；修正 PIT Counter 2 角色（接 PC speaker，非系统时钟；Counter 0 才接 IRQ0）；HPET 时钟下限改为 spec 的 ≥10 MHz（14.31818 MHz 为常见实现值）。PIT_TICK_RATE 保留代码值 1193181（精确值 1193181.818 Hz 的截断，与 Linux 上游 1193182 仅差 0.0001 Hz，校准无影响）。
- 2026-10-05：修复 `reset_APIC` LINT1 复制粘贴错误（`LocalAPIC.c` 第 74 行 `LVT_LINT_0`→`LVT_LINT_1`）；§5.3 表与 §9.4、§12 同步更新，移除"LINT1 未写"缺口。
- 2026-10-05：任务 1/3/5 精读——口语词修正（真实触碰→实际访问、敲内核入口→进入内核入口、长出来→产生、即飞→即崩溃、接不上→无法接入、跑完→执行完成（2 处）、广播一声→广播一次、写 0 就完事→写 0 即可、不碰→不访问、清不掉→无法清除、再也进不来→无法再进入、拿 32 位 ID→获取 32 位 ID、能不能靠→能否通过、timer 跑→timer 运行、停走→停止、干活→工作、别假设→不要假设、第一声 tick→第一次 tick、拉核→启动、砸到→发送到、更绕→更复杂、未走这条→未使用此模式、转一圈→依次比较、那个接→那个接收、不是同一条故事→不是同一回事）。
- 2026-10-05：最终词句顺畅。
- 2026-10-04：补 8259 级联拓扑图（主从片端口/ICW2 基址/cascade IRQ2）；补 x2APIC MSR 映射表（MMIO 偏移 → MSR 索引，含 ICR 合并、DFR 取消、Self IPI 新增）；补 8254 PIT 定时原理图与 HPET 定时原理图（均作校准/时钟源背景）；「本篇拥有」改「本篇涉及的接口分布在」。
- 2026-10-02：§5.4 补 ARAT（CPUID.06H）说明；注明探测函数存在但选型未分支。
- 2026-10-01：`PIC_EOI` 从片路径改为先从后主；去掉「不连带主片」缺口表述。
- 2026-10-01：再补 PIC ICW/OCW/IMR·IRR·ISR、「先从后主」EOI；LAPIC MMIO 速查表、LVT 位域、向量 0–15 非法、DCR/校准与 TSC-deadline 顺序、TPR 与向量号优先级的关系、INIT–SIPI 与软 IPI 的区分。
- 2026-10-01：对照 `docs/old/interrupt.md` 扩写 Local APIC 寄存器组——APIC ID / VERSION、TPR·PPR 与接收门槛、IRR/ISR 双缓冲与嵌套、TMR 与 EOI 广播、SVR spurious 成因、ICR 逻辑目的地 / SIPI、x2APIC 与 xAPIC 的寄存器差异；补边沿/电平与 PIC/APIC 的衔接。
- 2026-09-27：中文措辞整理——「软件使能 (soft-enable)」对照；bring-up→启核；弱化「真源 / 契约」等生硬堆砌用语；IOAPIC 空操作标 (no-op)。
- 2026-09-26：对照 `IRQ.h` / `IRQ.c`——写清 xAPIC MADT/map 失败时 **type 已是 xAPIC、PIC 已 disable、无回退**；从片 `enable_PIC_IRQ` 不补 unmask 主 IRQ2。
- 2026-09-26：§9 全文审阅——补 IRQ/PIC/LocalAPIC/PIT Doxygen；写清 init_irq→SVR 时序、ICR 先高后低、从片 EOI 缺口；划清 vs `25-IRQ向量分配与处理.md`/`30-软IPI机制.md`/`33-时间与定时器子系统.md`；IOAPIC 明确无 API。
- 2026-09-25：对照源码补遗漏——`APIC.h` 伞头、`rtc.c` 非 IRQ、`arch_eoi_irq` PIC/APIC 差异；大幅扩写 8259/LAPIC 硬件与 OS 依赖。
- 2026-08-29：整篇重做——三选一；init 时序；IOAPIC 空壳；缺口表。
- 2026-08-27：初稿（偏浅）。
