# 平台中断：aarch64 GIC

v0.1 · 2026-10-02

本篇覆盖：`include/arch/aarch64/gic/gic.h`、`gic.c`（`struct gic_chip` / `gic_probe`）、`gic_v2.*`（绑定实现）、`gic_v3.*`（匹配后失败）、以及与 `arch_start_platform` / `arch_start_core`、timer、IPI 的衔接。

DTB 节点见 DTB 篇（`09-02-DTB与设备树-aarch64.md`）；`local_irq_id = intid + 64` 与两套 id 分配见 IRQ 篇（`05-02-IRQ向量分配与处理.md`）；VBAR / `get_curr_el_trap_info` 见 Trap 篇（`05-00-Trap抽象与分类.md`）；软 IPI 见软 IPI 篇（`06-02-软IPI机制.md`）；PSCI 启动核见 PSCI 篇（`09-05-PSCI与处理器电源-aarch64.md`）（本篇不展开）。

**官方手册：**

- **ARM Generic Interrupt Controller Architecture Specification（GICv2，文档号 IHI0048）** — Distributor / CPU Interface、INTID、IAR / EOIR、SGIR、优先级。
- **ARM Architecture Reference Manual（ARM ARM）** — VBAR_EL1、异常入口时 DAIF 置位、`eret`；CPU **不**内建「按 INTID 分槽的向量表」。

本篇硬件叙述以 **GICv2** 为准。软件面是版本无关的 `gic_chip`；v0.1 仅绑定 v2。`arm,gic-v3` 可被 `gic_probe` 认出并 **失败返回**（无 Redistributor/IROUTER 驱动）。

---

## 1. 概述：没有 IDT，只有「IRQ 入口 + GIC 应答」

ARM 应用核（EL1）被中断时：

1. 硬件屏蔽 DAIF 中的 I（及通常更多位），保存 SPSR / ELR，跳到 **VBAR_EL1** 上对应的 **IRQ** 槽（Current EL 或 Lower EL）；
2. **不**携带「这是第几号外设」——要自己询问 GIC；
3. 读 **GICC_IAR** 得到 **INTID**（及 SGI 时的 CPUID）；
4. 软件用 INTID 分发；需要 EOI 时写 **GICC_EOIR**（SGI 还要写回这次 IAR 的 CPUID；1020–1023 不写）。GICv2 驱动把 IAR 拆进软件 `union irq_source`，EOI 再按 EOIR 布局拼回去。

core 把 INTID 映成 `local_irq_id = intid + 64`。槽位分三段：**[0,64)** 留给 ESR.EC 固定陷阱；**[64,96)** 是 SGI/PPI（64+0–15、64+16–31），由每核 `init_cpu_interface` 结构性打开；**≥96** 才是全局投递段。分界线即 `NR_ARCH_LOCAL_IRQ = 96`：以下查每核 `local_irq_vector` 本地分发，以上走 irq_space（SPI；以及 IAR **1020–1023** 的 extra space，`IRQ_NO_ATTR`、不写 EOIR）。两路之别见 `05-02-IRQ向量分配与处理.md`。宏名仍带 `TRAP_ID`：`AARCH64_IRQ_TO_TRAP_ID` / `AARCH64_TRAP_ID_TO_IRQ`。

GICv2 两块：**GICD（Distributor，全局一份）** 负责 SPI 配置 / 路由 / 发 SGI；**GICC（CPU Interface，每核一份）** 负责读 IAR、写 EOIR。拓扑与角色表见 §4；INTID 分段与软件映射见 §6.1；四态与 EOI 模式见 §5.2。

### 1.1 OS 对硬件的硬依赖

1. **先 `set_vbar_el1`**，IRQ 槽指向 `el*_trap_entry`；否则开中断即崩溃。
2. **进 IRQ 入口后必须读 IAR**（`gic.read_irq_num`）才能知道 INTID——只靠 VBAR 偏移不够。
3. 软件侧 `local_irq_id` 必须 = `intid+64`。本核表内编号须已 `register_irq_handler`；设备 SPI 走 `device_request_irq`（内部 `irq_global_alloc` + 装 `ack` + `irq_enable`），投递一律 `irq_notify_isr`，见 `05-02-IRQ向量分配与处理.md`。
4. **处理完必须 EOI**（`GICC_EOIR`）；漏 EOI 则同 INTID 可能卡在 active。
5. **GIC 寄存器必须 DEVICE 属性映射**（`gic_v2_bind` 内 map）——普通缓存页会导致 MMIO 乱序 / 丢失。
6. **SPI 默认全 mask**；SGI+PPI 在 CPU IF init 时全 unmask——timer / IPI 才能响；外设 SPI 经 `irq_enable` → `enable_spi` 打开。

---

## 2. 目标与边界

**提供：** virt 可启动的 GICv2 最小驱动——`gic_probe` / map、dist / CPU IF、`enable_spi` / `disable_spi` / `set_priority`、EOI、SGI；公共 `gic_chip` 面。

**不做：** Linux irqchip 层级；ITS / LPI / MSI；GICv3 / v4 真驱动；GICH 虚拟化。

---

## 3. 分层与调用方

**平台一次** — DTB 就绪后 `gic_probe()`（按 compatible 表绑定驱动），再 `gic.init_distributor`（只配 SPI）。同阶段有 `psci_init`——电源归 PSCI 篇（`09-05-PSCI与处理器电源-aarch64.md`）。

**每核** — `init_interrupt`（VBAR + **立刻 enable IRQ**）之后 `gic.init_cpu_interface`，再注册 IPI / timer。

**驱动** — `device_request_irq`（内部 `irq_enable` → `gic.enable_spi`）；勿把手写 EC 当设备号。不要对 SPI 调 `register_irq_handler`。

---

## 4. 硬件深度：Distributor（GICD）

GICD 是**全局一份**的配置面：哪条 INTID 开着、优先级多少、SPI 打给哪些核、SGI 发往哪些核。它**不**应答中断——ack / EOI 在每核的 GICC。手册把同一套使能/pending/active 寄存器做成 **bank**：SGI/PPI 每个 CPU interface 各有一份副本，SPI 才是真正的共享配置。读「同一个 INTID」时，要想清楚看的是哪份 bank。

| 块 | 角色 | 本仓库 |
|----|------|--------|
| **GICD（Distributor）** | **全局一份**：SPI 配置、发 SGI、priority / target / enable、类型（边沿 / 电平） | GICv2 私有 `gicd_v2`，DTB `reg` 第一段 |
| **GICC（CPU Interface）** | **每核一份**：`IAR` 应答、`EOIR` 结束、`PMR` / `BPR` / `CTLR` | GICv2 私有 `gicc_v2`，DTB `reg` 第二段 |

（还有 GICH 等虚拟化扩展——头文件有结构、**无驱动**。）

#### GICv2 拓扑与中断流向

```text
  外设线 ─┐                                          ┌─ CPU0 (EL1)
          │                                          │   ┌──────────┐
  SPI 32..1019 ─┐                                    ├──►│ GICC CPU0 │──► VBAR IRQ ──► 读 IAR ──► ISR
                │   ┌──────────────────────────┐     │   └──────────┘
  PPI 16..31 ────┤  │      GICD (Distributor)    │     │
                │  │  全局一份：                │     │   ┌──────────┐
  SGI 0..15 ─────┤  │  - ITARGETSR（SPI 路由）   │────►├──►│ GICC CPU1 │──► VBAR IRQ ──► 读 IAR ──► ISR
                │  │  - IPRIORITYR（优先级）    │     │   └──────────┘
                │  │  - ISENABLER（使能）        │     │
                │  │  - ICFGR（边沿/电平）       │     │   ┌──────────┐
                │  │  - SGIR（注入 SGI）         │────►├──►│ GICC CPU2 │──► VBAR IRQ ──► 读 IAR ──► ISR
                │  └──────────────────────────┘     │   └──────────┘
                │                                    │
                └─ PPI/SGI 是 banked：每核 GICD       │   ┌──────────┐
                   各有一份私有副本，不参与路由  ─────►├──►│ GICC CPU3 │──► VBAR IRQ ──► 读 IAR ──► ISR
                                                     │   └──────────┘
                                                     └─ CPU3 (EL1)
```

关键：SPI 由 GICD 的 ITARGETSR 决定投递到哪些 CPU interface；PPI 天然只到本核；SGI 由 SGIR 的 filter/list 决定目标。CPU interface 收到后，CPU 还要先读 IAR 才能 ack。

Group0 / Group1（`GICD_IGROUPR`）在有 Security 的实现里对应 Secure / Non-secure；无 Security 的 virt 上常常退化为「是否启用」——见 §5.4。本仓库 dist init 开的是 Group0 那一位。

### 4.1 寄存器组：先认功能，再对号入座

按「OS 实际会遇到的问题」分组，而不是按 MMIO 偏移罗列。

**开关与容量**

| 寄存器 | 干什么 |
|--------|--------|
| **GICD_CTLR** | 整块 Distributor 的转发总闸。改使能位之前应先关掉转发，配完再开。本仓库 init 先写 0，最后开 Group0。 |
| **GICD_TYPER** | `ITLinesNumber` 等：能推出「有多少个 ISENABLER 字」、SPI 上界（还要和 INTID 1019 取小）。probe/init 用来决定循环扫到哪。 |

探测「哪些 INTID 真的存在」的手册套路：先关 CTLR，对 ISENABLER 写 `0xffffffff` 再读回（不支持的位 RAZ/WI，支持的常表现为 RAO/WI），再用 ICENABLER 看哪些位被永久占用，最后开 CTLR。本仓库未采用这套探测，而是信 TYPER + 固定 INTID 分段。

**使能（enable ≠ pending）**

ISENABLER / ICENABLER / ISPENDR / … 都是 **每 32 个 INTID 占一个 32 位字**：字 `n` 管 INTID `32*n … 32*n+31`。第一个字里 bit0–15 是 SGI，bit16–31 是 PPI；SPI 从第二个字起。

| 寄存器 | 干什么 |
|--------|--------|
| **GICD_ISENABLER** | 位置 1 = 允许这条 INTID 从 Distributor 转出去。 |
| **GICD_ICENABLER** | 对应位清使能。 |

改这两个**不会**把已经 pending 的请求抹掉：mask 之后该请求可能仍处于 pending，unmask 时会再次触发。参数永远是 **INTID**，不是 `local_irq_id`。

有 Security 时，SGI **0–7** 常留给 Non-secure，**8–15** 留给 Secure（实现相关）。本仓库 IPI 用 **SGI 0**，落在 Non-secure 常用区。

**Pending / Active（软件改状态）**

| 寄存器 | 干什么 |
|--------|--------|
| **GICD_ISPENDR / ICPENDR** | 置 / 清 pending。边沿：写 ISPENDR 等于软件插一枪；电平：线还有效时清 ICPENDR 往往马上被硬件再置回来，写 ISPENDR 也不一定能「代替」那根线。 |
| **GICD_ISACTIVER / ICACTIVER** | 看 / 改 active。同一 INTID 若既 pending 又 active，则 pending 与 active 位都会亮。 |
| **GICD_SPENDSGIR / CPENDSGIR** | SGI 专用的 pending 位图（按源 CPU 展开）。 |

对 **SGI** 写普通的 ISPENDR/ICPENDR **没有生成效果**（读还能看见状态）；要发 SGI 得写 **SGIR**，或改 SPENDSGIR/CPENDSGIR。

**优先级、路由、边沿**

| 寄存器 | 干什么 |
|--------|--------|
| **GICD_IPRIORITYR** | 每 INTID **一字节**（一个 32 位字管 4 条）。越小越优先。实现最少 16 级、最多 256 级；用不满 8 bit 时低位 **RAZ/WI**（写了再读回来，低位会变 0——可用来探测实际宽度）。平台也可以把某些 INTID 做成只读优先级。本仓库 init 写 `irq/8`，实现是**读-改-写**（先清掉本 8 位字段再写入新值），写 0 能真清零；真正的隐患是**四条 INTID 共用一个 32 位字**且读-改-写无锁——两个 CPU 同时改同一字里两条 INTID 的优先级，结果可能互相覆盖。 |
| **GICD_ITARGETSR** | SPI 目标 CPU **位图**，每 INTID 一字节（一个字管 4 条）。bit0 = CPU0，bit1 = CPU1，… GICv2 常见实现最多 8 核，高位可能 RAZ。**仅 SPI 可写**；SGI/PPI 的目标字节是只读镜像。多 bit 置位 = 这份 SPI 可以打到多个 CPU interface（再叠加 1-N / N-N）。 |
| **GICD_ICFGR** | 每 INTID **2 bit**（一个字管 16 条）。对 SPI/PPI：常见编码是 bit[1]=1 表示边沿、=0 表示电平（bit[0] 架构上为 RES0，部分实现读为 1——本仓库 SPI 写成 edge + 1-N）。**SGI 的配置位只读**，硬件规定为边沿。 |
| **GICD_IGROUPR** | 每 INTID 一 bit：进 Group0 还是 Group1。 |
| **GICD_SGIR** | 写即发 SGI，字段大意： |

```text
GICD_SGIR（写）：
  [3:0]   SGIINTID     要发的 SGI 号 0–15
  [15]    NSATT        Secure 相关（virt 常可忽略）
  [23:16] CPUTargetList 目标位图（TargetList filter = 0b00 时才用；bit0=CPU0…bit7=CPU7）
  [25:24] TargetListFilter
          0b00 = 用上面的 list
          0b01 = 除自己外所有
          0b10 = 仅自己
          0b11 = 保留
```

SGI 的 pending 要用「INTID + 源 CPU + 目标 CPU」才能说清楚：两个核可以同时向第三核发送**同一个** SGI 号，GIC 仍能分别记录；**同一个 CPU 不能**对同一 INTID 叠加两次还没被 ack 的相同源。读 IAR 时会带回源 CPUID（IAR[12:10]，GICv2 常见 3 bit，最多区分 8 个源），EOIR 必须写回去——这就是 trap_info 里保存源 CPU 的硬件来由。每个目标核上，同一 SGI 号还可以有**不同**的优先级字节。

### 4.2 `init_distributor` 在做什么

```text
GICD_CTLR = 0
读 TYPER → irq_num / cpu_num
对每个 SPI:
  set_type(edge | 1-N)
  // affinity left at reset until enable_spi(cpu_id)
  set_priority(irq/8)
  mask_irq
GICD_CTLR = Group0 enable
```

**不**在 dist init 里动 SGI/PPI——那些在每核 `init_cpu_interface`。

**绑核**留给运行时 `gic.enable_spi(intid, cpu_id, …)`（GICv2：按 `cpu_id` 写 ITARGETSR，替换目标字节；`cpu_id` ≥ 8 拒绝）。

### 4.3 SGIR 与 IPI

写 **GICD_SGIR**（字段见 §4.1）即注入一发 SGI。和 x86 写 ICR 不同：这里**没有** Delivery Status 轮询——写完就当发出去了；目标侧能不能立刻 ack，取决于对方 CPU interface 的 PMR / running priority / DAIF。

本仓库软 IPI / SMP 门铃用 **SGI 0**，对应 `local_irq_id` **64**（即 `ARCH_IRQ_ID_IPI`）。协议（pending 位、generation）见软 IPI 篇（`06-02-软IPI机制.md`）；本篇只提供「硬件将 SGI 发送到目标 CPU interface」。发端细节：`arch_smp_ipi_send` 对**自己**用 TARGET_SELF，对别的核用 SPECIFIED + 目标位图；64 落在本地区间（< `NR_ARCH_LOCAL_IRQ`），注册直接走 `register_irq_handler` 的本地分支，不需要 `irq_global_alloc`。

同一目标核上，若上一发同号同源还没 EOI，再写 SGIR **不会**再叠一发 pending（见 §4.1 SGI pending 语义）——软 IPI 协议因此必须自己做 generation / pending 位，不能假设「写多少次 SGIR 就进多少次 ISR」。

### 4.4 Affinity 限制（硬件）

- **SPI**：可写 ITARGETSR，决定哪些 CPU 能收到。
- **SGI / PPI**：**不能**通过 ITARGETSR 绑核（对 PPI/SGI 那些字节是 RO）。PPI 天然「只投递到本核」；SGI 的目标由 SGIR 的 filter/list 决定。

因此，「给 timer 设 affinity」在 GICv2 上对 PPI **无意义**——每核自己的那条 PPI 只进本核 GICC。

对 SPI：init 不强制亲和；首次路由在 `enable_spi`。

---

## 5. 硬件深度：CPU Interface（GICC）

GICC 是**每核一份**的「取号窗口」：Distributor 把中断转到某个 CPU interface 之后，由这颗核自己读 IAR、比优先级、写 EOI。寄存器组也是 banked 的——每个核看到的是自己那一份 PMR / IAR / running priority。

手册还提到：若 CPU interface 的 IRQ/FIQ 信号被关掉，legacy 的 IRQ/FIQ 脚可能**旁路**直达 CPU（`GICC_CTLR` 上有一组 BypDis 位用来关旁路）。QEMU virt + 本仓库不使用这条路，读手册时不要和「读 IAR」混在一起。

### 5.1 优先级门槛：PMR、BPR、能不能嵌套

先回答「这条 pending 会不会真的投递到 CPU」：

- **GICC_PMR（Priority Mask）**：阈值。只有优先级**数值更小（更紧急）**、严格优于这个阈值的才会被考虑。比较时**不看**优先级分组。复位常为 0，等于什么都不收。本仓库写成 **`0xff`**：门槛放到最低，尽量全收。
- **GICC_BPR（Binary Point）**：把 8-bit 优先级切成 **group priority | subpriority**。抢占只看 group：同一 group 里即使 subpriority 不同，也视为同一档 **preemption level**，这一档最多一个 active。要嵌套，必须同时满足：新中断优于 PMR，且 **group 优先级高于**当前 CPU interface 的 running priority。
- GICv2 可以有两套 BPR（Secure / Non-secure），由 `GICC_CTLR.CBPR` 决定用哪套。本仓库只写 **BPR = 3**，没有按 Security 切换。

**BPR = 3 粗读：** binary point 指出「从哪一位开始算 subpriority」。取值越大，group 占用的高位越少、可区分的抢占档越粗。BPR=3 是本仓库的固定选择，不是「魔法最优」——换平台若要更细嵌套，才需要重算。读 IHI0048 表 3-2 可以对着具体实现核对切分。

还有只读的 **GICC_RPR（Running Priority）**：当前 CPU interface 认为自己正在跑的那档优先级。嵌套比较的是 **group**，对抗的是 running priority，而不是把整个 8-bit 优先级当整数硬比。

**GICC_HPPIR**：只读，当前这个 CPU interface 上「最高优先级、已经 pending 的」INTID，**读它不会 ack**。和 IAR 的差别就在「查看」还是「取走」。本仓库 ISR 路径不读 HPPIR。

和 x86 APIC 对照：APIC 用向量号自己的 `[7:4]` 当天生 class；GIC 用独立的 `IPRIORITYR` 字节 + BPR 切 group。所以 GIC 上「改优先级」是写 Distributor，不是换 INTID。

#### 优先级比较与抢占门槛（IHI0048 §3.3）

```text
  8-bit 优先级（数值越小越紧急）
   0 ──────────────────────────────────────── 255
   ▲ 最紧急                                  ▲ 最不紧急

  BPR 切分（本仓库 BPR=3，假设 8-bit 全实现）：
   ┌──────── group priority ────────┬──── subpriority ────┐
   │  bit[7:4]   （抢占比较只看这段） │  bit[3:0]           │
   └────────────────────────────────┴─────────────────────┘

  接收门槛链：

   INTID 到达 GICC
       │
       ├─ IPRIORITYR[intid] < PMR ?     ─► 否 → 丢弃（pending 等 PMR 放低）
       │
       ├─ group_priority(IPRIORITYR) < running_priority(RPR) ?
       │                                  ─► 否 → 排队（IRR），不抢占当前 ISR
       │
       └─ 是 → 抢占当前 ISR，嵌套进入新 ISR
```

`BPR=3` 把 `[7:4]` 当 group priority，意味着 16 个抢占档（0–15）。同 group 内即使 subpriority 不同也不抢占——这是 GIC 与 x86 APIC「向量号即优先级 class」的关键差异。本仓库 PMR=`0xff`（即 x86 TPR 在 GIC 上的对应寄存器）全开，所以实际抢占只受 running priority 限制。

### 5.2 应答与结束：IAR、EOIR、DIR、CTLR

#### 四种状态（读 IAR / EOIR 都站在这张图上）

一条 INTID 在 GIC 里不是「来了 / 没来」两态，而是：

```text
inactive  ──到达──►  pending  ──读 IAR──►  active
                         ▲                    │
                         │                    │ 处理中又来一枪
                         │                    ▼
                         │            active and pending
                         │                    │
                         └──── 写 EOIR / 优先级被丢弃 ────┘
```

- **inactive**：没有活着的请求，或已经处理完。
- **pending**：已记录，还没交给 CPU。
- **active**：本核已经 ack（读过 IAR），ISR 还在运行。
- **active and pending**：正在服务，同号又来了一枪。

「结束」其实是两步，容易混：

1. **优先级下降（priority drop）**：告诉接口「当前这档 running priority 可以放下了」。
2. **deactivate**：真正把这条 INTID 从 active 移除。

`GICC_CTLR.EOImode` 决定两步是否合并到一次写 EOIR 里。本仓库走**合并路径**，只写 EOIR，不用 DIR。分离模式下：写 EOIR 只做 drop，还要按与读 IAR **相反的顺序**写 `GICC_DIR`。

#### EOI 两种模式对比（IHI0048 §3.4）

```text
  合并模式（EOImode=0，本仓库默认）：

   读 IAR ─► active + running priority 抬高
       │
       ISR 执行
       │
       写 EOIR ─► ① priority drop（running priority 放下）
                ② deactivate（INTID 从 active 拿掉）
                ─► 同 INTID 可再来

  分离模式（EOImode=1，本仓库未用）：

   读 IAR ─► active + running priority 抬高
       │
       ISR 执行（期间可被更高优先级抢占）
       │
       写 EOIR ─► ① priority drop（running priority 放下）
                ─► 但 INTID 仍 active（可继续被抢占比较）
       │
       ... 后续处理 ...
       │
       写 DIR ─► ② deactivate（INTID 从 active 拿掉）
                ─► 同 INTID 才可再来
```

分离模式让驱动把「让出优先级」与「真正结束」拆开，便于在 driver 末尾或线程上下文才 deactivate。本仓库走合并模式简化路径：ISR 末尾一次 `gic.eoi` 即同时 drop + deactivate。注意分离模式下 DIR 必须按 IAR 的**逆序**写（栈式），否则会错位。

按一次 IRQ 的时间顺序：

1. 读 **GICC_IAR**：ack。返回值布局（GICv2）大致是：
   ```text
   [9:0]  InterruptID   （0–1019；1023=spurious）
   [12:10] CPUID        （仅 SGI 有意义：哪个核发来的）
   ```
   状态从 pending 变成 active（或 active and pending）。`union irq_source` 是软件载荷（INTID + 源 CPU）；GICv2 驱动在读 IAR / 写 EOIR 时按上表映射。`trap_info` 作为 `u64` 写回，aarch64 局部把 `.id` 写成 INTID+64、`.cpu` 写成源 CPU。
2. **电平触发**时：设备没把线拉下来，pending 会马上再立起来——ISR 里通常还要处理设备寄存器，不能指望「只读一次 IAR」就让线安静。边沿则一枪一次，除非再来边沿。
3. 读 IAR 也可能得到 **1020–1022（特殊）** 或 **1023（spurious）**：都不算设备 SPI，**不必写 EOIR**。平台 `arch_irq_spaces_register` 把这段 INTID 挂进 extra irq_space（每核副本、认领但不绑 dest、`IRQ_NO_ATTR`），`irq_notify_isr` 只返回，`trap_handler` 因 attr 不写 EOIR。
4. ISR 结束写 **GICC_EOIR**：应写回与 IAR **相同**的 INTID（SGI 还要同一 CPUID）。合并 EOI 模式下这一下同时做 priority drop 和 deactivate。
5. **GICC_DIR**：仅分离模式。写 DIR 的顺序必须与读 IAR **相反**（栈式），才能对上「最近一次 ack 的那条」。本实现 **不用 DIR**。

**GICC_CTLR** 里和结束/分组相关的位：

- **EnableGrp0 / EnableGrp1**：开哪一组。本仓库 CPU IF 写的是 Group1 enable 宏（与 dist 的 Group0 命名不一致，见 §5.4）。
- **EOImode**：drop 与 deactivate 是否拆开。
- **AckCtl**：为 0 时 Group0 / Group1 各有一套应答寄存器（IAR/EOIR/HPPIR vs AIAR/AEOIR/AHPPIR）。ARM 建议置 0。本仓库只使用 IAR/EOIR。
- **FIQEn** 以及一组 **IRQ/FIQ BypDis**：和旁路、FIQ 路由有关，查 IHI0048 表 2-2 / 2-3；本仓库未按 Secure 世界去配。

**GICC_APR**：保存 active priority 位图，和电源管理 / 嵌套深度有关。当前驱动不碰。

本仓库链路：

```text
VBAR IRQ → get_curr_el_trap_info
  source = gic.read_irq_num()          // 读 IAR
  局部 union：.id = intid + 64，.cpu = CPUID，写回 tf->trap_info
→ trap_handler → ISR
→ NEED_EOI → arch_local_eoi
  source.value = trap_info；.id 改回 INTID → gic.eoi  // 写 EOIR
```

`tf->trap_info` 对外是 `u64`。aarch64 在 `get_curr_el_trap_info` / `arch_local_eoi` 里赋给局部 `union irq_source`，再读写 `.id` / `.cpu`。GIC ack 的 `.id` 是 INTID，trap 侧写回的 id 是 INTID+64。`arch_local_eoi` 收这个 `u64`，写入 `source.value` 后改 `.id` 再交给 `gic.eoi`。GICv2 驱动读写 IAR/EOIR 时映射硬件的 10+3。原来的 EL 留在 `tf->SPSR`。

### 5.3 `init_cpu_interface` 在做什么

```text
SGI/PPI: set_priority, unmask, set_type (SGI edge / PPI level)
GICC_BPR = 3
GICC_PMR = 0xff
GICC_CTLR = ENABLE_GROUP1
```

于是 **timer 所用 PPI、IPI SGI0 在硬件上已能到达本核**；软件还须 `register_irq_handler` 才不会 panic——IPI 在 `smp_ipi_init` 注册，timer 在通用层 `rendezvos_time_init` 里注册（内部经 `arch_get_timer_irq_num` 拿 PPI）。注意 SGI/PPI **没有** `irq_enable` / `irq_disable` 路径：它们在这里被结构性 unmask，完全不走 irq_space。unmask 与注册之间的窗口无害——timer 源（CNTP_CTL）要等注册之后才启动，`smp_ipi_init` 之前也没有核会向本核发 IPI。

### 5.4 Group0 / Group1 与 Security

GICD 开 **Group0**、GICC 开 **「Group1」** 宏位——在**无 Security 扩展**的 GICv2（QEMU virt 常见）上，这些 bit 的语义常退化为单一 Enable。**virt 上可能仍工作**；不要解读成「已正确区分 Secure / Non-secure Group」。真 Secure 世界要用另一套编程（两套 IAR/EOIR、两套 BPR、SGI 0–7 vs 8–15 的约定），本仓库未做。

读手册时若看到 **GICC_AIAR / AEOIR / AHPPIR**，那是 Group1 的并行应答口；我们全程只用非 A 前缀那一套。

---

### 5.5 和 x86 Local APIC 的一张对照（帮助记）

| 问题 | x86 Local APIC | GICv2 |
|------|----------------|-------|
| 板级外设怎么进核 | IOAPIC → LAPIC（本仓库 RTE/`irq_enable`/定向 EOI 已接；ISO/MSI/设备接线未做） | GICD 配 SPI + ITARGETSR，再投到各核 GICC |
| 核间门铃 | ICR（向量号） | GICD_SGIR（SGI 号 + filter） |
| 应答 | 向量已在 IDT 投递里；软件写 EOI=0 | **必须读 IAR** 才知道 INTID |
| 结束 | EOI 清最高 ISR | EOIR 写回 INTID[+CPUID] |
| 优先级 | 长在向量号 `[7:4]` | `IPRIORITYR` 字节 + BPR 切 group |
| 门槛寄存器 | TPR / CR8 | PMR |
| Spurious | SVR 里编程的向量（本仓库 `0x27`） | IAR = 1023 |

---

## 6. 数据结构与不变量（软件侧）

### 6.1 INTID ↔ trap（必记）

| 范围 | 名称 | 含义 | OS 含义 |
|------|------|------|---------|
| 0–15 | **SGI** | Software Generated Interrupt | 核间门铃（本仓库 IPI = **SGI 0**） |
| 16–31 | **PPI** | Private Peripheral Interrupt | **每核私有**（timer 使用某条 PPI，**不**硬编码；见 `arch_get_timer_irq_num`） |
| 32–1019 | **SPI** | Shared Peripheral Interrupt | 板级 / 外设共享线；可配目标核（ITARGETSR affinity） |

**纠正：** Timer 是 **PPI**，不是 SPI。QEMU virt 上常见 INTID **30**（ns-phys），但软件以 DTB `arm,armv8-timer` 的 **第 2 组** interrupts 为准——勿写死宏。

1020–1022 为特殊 INTID（Group 标识等）；**1023** 是 spurious（读 IAR 得到它表示「此刻没有可交给你的有效中断」）。SGI 是边沿触发；PPI/SPI 可配边沿或电平。手册还把投递分成 **1-N**（多核都看见 pending，但只有一个 CPU 真正 ack，其余再读 IAR 会获取到 1023）和 **N-N**（多个 CPU 都可以各自处理）。本仓库 SPI 初始化写成 edge + 1-N。

GICv2 最多按 8 个 core 来理解 SGI 的 CPUID 字段；同一 SGI 号可以同时有多对「源核到目标核」pending，依赖 **INTID + 源 CPUID** 区分，而不是再开一套 INTID。

| 用途 | INTID | `local_irq_id`（= INTID + 64） |
|------|-------|---------|
| IPI | SGI **0** | **64**（本地区间） |
| Timer | DTB ns-phys PPI（virt 常 **30**） | `arch_get_timer_irq_num`（常 **94**，本地区间） |
| 设备 SPI | SPI 32–1019 | 96 起（本核表外；公式进 SPI space `priv[]`，见 `05-02-IRQ向量分配与处理.md`） |

注意 64 与 94 都低于 `NR_ARCH_LOCAL_IRQ`（= 96）：中断到达任意核时，`trap_handler` 直接用该核 `local_irq_vector` 里的槽分发，不经过 `irq_global_find`，也不存在 `irq_global_alloc`；表尾那条「公式进 SPI space」只对 ≥96 生效——`arch_irq_entry_from_local` 只认 INTID 32–1019，SGI/PPI 的编号永远不该去 SPI space 里找。

### 6.2 全局 `gic`（`struct gic_chip`）

版本无关 ops（`enable_spi` / `disable_spi` / EOI / `intid_is_pending` / …）。各版本用 **静态完整 chip 表**（如 `gic_v2_chip`）在 `bind` 成功时整表装入 `gic`；`gic_probe` 只认 bind 成败，不再维护 ops checklist。MMIO 指针留在各版本驱动私有状态。映射属性：**DEVICE**。

### 6.3 `compatible`（`gic_probe` 表）

`gic.c` 按表依次 `device_find_matching`（`DEVICE_MATCH_DT_COMPAT`）：**先**常见 GICv2（`arm,cortex-a15-gic` / `a7` / `a9` / `gic-400` / `arm11mp-gic`），**再** `arm,gic-v3`（识别但 `gic_v3_bind` 返回失败——v0.1 无真驱动）。**bind 失败则清 `gic` 并继续下一表项**；全部失败 → `-E_REND_NOFOUND`。`arch_start_platform` 检查返回值。

---

## 7. 代码对应

| 路径 | 职责 |
|------|------|
| `gic.h` / `gic.c` | `struct gic_chip`、DT compatible 表、`gic_probe` |
| `gic_v2.c` / `.h` | MMIO、`gic_v2_bind`、dist / CPU IF、`enable_spi`（ITARGETSR） |
| `gic_v3.c` / `.h` | 未实现：匹配后返回失败 |
| `arch/.../trap/trap.c` | IAR → `local_irq_id`；`arch_local_eoi`；`arch_irq_local_pending` → `gic.intid_is_pending` |
| `arch/.../trap/irq_space.c` | INTID 范围表；`arch_irq_spaces_register` / `arch_irq_entry_from_local` |
| `arch/.../trap/irq_space_gic_spi.c` | SPI space；`enable`/`disable` → `gic.enable_spi`/`disable_spi` |
| `arch/.../trap/irq_space_gic_extra.c` | IAR 1020–1023 extra space |
| `generic_time.c` | arch timer（CNTP_*）+ 消费 PPI 线 |
| `arch_smp_ipi` | SGI0 |
| `start_arch.c` | 平台一次：`gic_probe` → `init_distributor` → `arch_irq_spaces_register`；每核编排见 §8.2 |

---

## 8. 流程

### 8.1 Probe / map

1. DTB `compatible` 匹配后找节点。
2. 读 `reg` 四元组：`[gicd_phys, len, gicc_phys, len]`，做 DEVICE 映射，再用 `KERNEL_PHY_TO_VIRT`。

### 8.2 每核时序（与 x86 相反，必写）

```text
init_interrupt()
  └ set_vbar + arch_irq_local_enable()   // 已启用 IRQ！
gic.init_cpu_interface()           // 然后才配 GICC / unmask SGI+PPI
smp_ipi_init()                     // SGI0 → local_irq_id 64
rendezvos_time_init()              // arch_get_timer_irq_num → register
```

x86 是先配控制器再 `sti`；aarch64 **先开 IRQ 再配 GICC**——启动窗口可疑，文档诚实写出。不过逐源排查，当前窗口内并无可用中断源：SPI 在 dist init 后全 mask；timer 还没启动（CNTP_CTL 要等 `rendezvos_time_init` 注册完才使能）；`smp_ipi_init` 之前也没有核会向本核发 IPI。因此实际安全依赖的是「窗口内无中断源」这一隐含前提，而非顺序本身正确——将来若在注册前接线设备，就会踩中。

### 8.3 一条 IRQ 的端到端

```text
外设/PPI/SGI 到达 GIC → 目标 CPU 的 IRQ 线拉高
  → VBAR IRQ 入口（DAIF.I 已屏蔽）
  → 读 GICC_IAR → INTID[+CPUID]
  → 局部 union：.id = INTID+64，.cpu = CPUID，写回 tf->trap_info   // SGI EOI 需要 CPUID
  → trap_handler → ISR
  → 若 attr 含 NEED_EOI：arch_local_eoi → 还原后写 GICC_EOIR
  → 用户来源则 schedule → eret
```

FIQ 分支解码为空（Trap 篇，`05-00-Trap抽象与分类.md`）——勿指望 FIQ 路径。

### 8.4 与 arch timer 的接线

Generic timer 在 EL1 编程 **CNTP_***（non-secure physical）；到期拉高 DTB 约定的那条 PPI。软件侧：`arch_get_timer_irq_num` 在 BSP 上读 `arm,armv8-timer` 的 **ns-phys** 组，缓存 `local_irq_id`；AP 复用缓存。同节点常见顺序是 secure phys、ns-phys、virt、hyp——**只取第 2 组**。QEMU virt 上 ns-phys 多为 INTID 30（`local_irq_id` 94），换板以 DTB 为准。

---

## 9. 公开 API

接口分布在：`gic.h` 的 `struct gic_chip gic` + `gic_probe`；GICv2 经 `gic_v2_bind` 绑定。trap 不 include `gic_v2.h`。`gic_v3` 仅 DT 识别 + 失败。

**本篇不涉及：** `irq_global_*` / `register_irq_handler` / `trap_handler`（见 `05-02-IRQ向量分配与处理.md`）；`arch_local_eoi` / `get_curr_el_trap_info` 约定（见 `05-02-IRQ向量分配与处理.md`/`05-00-Trap抽象与分类.md`）；软 IPI 协议（见 `06-02-软IPI机制.md`）；DTB 解析（见 `09-02-DTB与设备树-aarch64.md`）；可移植 timer（见 `07-00-时间与定时器子系统.md`）。

上层设备：按 `05-02-IRQ向量分配与处理.md` 完成 alloc + register 后走 **`irq_enable` → SPI `space->enable` → `gic.enable_spi`**。

### 9.1 编排顺序（调用方须遵守）

| 场景 | 顺序 |
|------|------|
| BSP 平台一次 | DTB 就绪后 **`gic_probe()`**，再 **`gic.init_distributor`**（另有 `psci_init`，见 `09-05-PSCI与处理器电源-aarch64.md`） |
| 每核 | **`init_interrupt`**（VBAR + **已 enable IRQ**）之后 **`gic.init_cpu_interface`**，再 `smp_ipi_init`、`rendezvos_time_init` |
| 设备 SPI | `device_request_irq`（内部 `irq_global_alloc` → 装 `ack` → **`irq_enable`** → `gic.enable_spi`）；要有人收消息再 `irq_notify_global_bind` |
| IRQ 运行时 | VBAR 入口读 `read_irq_num`(IAR)，得 `local_irq_id=intid+64`，调 handler；attr 含 `NEED_EOI` 时 **`eoi`(EOIR)** |

与 x86 相反：本平台 **先开 IRQ 再配 GICC**（启动窗口，见 §8.2）。

### 9.2 INTID 与全局对象

```c
#define GIC_SGI_START/END   /* 0–15 */
#define GIC_PPI_START/END   /* 16–31；timer INTID 由 DTB ns-phys 决定 */
#define GIC_SPI_START/END   /* 32–1019；本核表外编号从 96 起，见 05-02-IRQ向量分配与处理.md */
bool gic_is_sgi/ppi/spi(u32 irq_num);

extern struct gic_chip gic;  /* filled by gic_probe → gic_v2_bind */
error_t gic_probe(void);
```

| 符号 | 说明 |
|------|------|
| `gic_probe` | DT compatible 表；成功则 `gic.version` + 完整 ops；失败则平台启动返回错误。此后热路径直接调 `gic.*`，不再逐次探测。 |
| MMIO | `gic_v2_bind` 用 `PAGE_ENTRY_DEVICE` 映射；指针不在 `gic_chip` 上。 |

### 9.3 `gic` ops（版本无关）

```c
gic_probe();
gic.init_distributor();
gic.init_cpu_interface();
gic.enable_spi(u32 intid, cpu_id_t cpu_id, enum irq_trigger);
gic.disable_spi(u32 intid);
gic.set_priority(u32 intid, u32 prio);
gic.unmask_irq / mask_irq(u32 intid);
gic.send_sgi(u32 sgi, u32 target_mode, u32 target_list);
union irq_source gic.read_irq_num(void);
gic.eoi(union irq_source);
gic.pending_clr(u32 intid);
u32 gic.nr_spi(void);
bool gic.intid_is_pending(u32 intid);
```

| 接口 | 说明 |
|------|------|
| `gic_probe` | 见 §6.3；bind 成功即整表可用。 |
| `init_distributor` | 只配 **SPI**：edge、`set_priority`、**全 mask**；开 GICD Group0（不再空转 affinity(0)）。 |
| `init_cpu_interface` | **unmask 全部 SGI+PPI**；`set_priority`；PMR=`0xff`、BPR=`0x3`；写 `GICC_CTLR=Group1 enable`（其余位含 `EOImodeNS` 为 0 → 合并 EOI）。 |
| `enable_spi` | 收便携 `enum irq_trigger`（`trap_common.h`）；驱动内译成 ICFGR 位（`GIC_V2_GICD_*_TRIGGER`）+ 按 `cpu_id` 写 ITARGETSR + unmask。`cpu_id`≥8 或越界 → `-E_IN_PARAM`。 |
| `disable_spi` | mask SPI（写 ICENABLER + isb；反向的 unmask 写 ISENABLER **不带** isb——掩码有屏障、解除没有，两处不对称是现状）。 |
| `set_priority` | 写 INTID 优先级（数值越小越高）；与 enable 正交。读-改-写只动本条的 8 位字段，但**无锁**：同字 4 条并发修改可能互相覆盖（见 §4.1）。 |
| `send_sgi` | GICv2 写 SGIR；参数仍为 v2 字段（软 IPI 用 SGI **0**，见 `06-02-软IPI机制.md`）。 |
| `read_irq_num` / `eoi` | 软件 `union irq_source`（INTID + 源 CPU）。GICv2 驱动负责与 IAR/EOIR 的 10+3 互转。 |
| `intid_is_pending` | 供 `arch_irq_local_pending`：mask 后是否仍可能进 handler。GICv2：Active；仍 enable 时才看 Pending（已 mask 的 ISPENDR 不空转）。见 `05-02-IRQ向量分配与处理.md` §1.7。 |
| `nr_spi` | 返回 `init_distributor` 按 **TYPER** 算出的 SPI 数（上限 `GIC_NR_SPI_DEFAULT`）；SPI space 按此长度申请。须在 `init_distributor` 之后调用。 |

### 9.4 驱动 checklist（SPI）

1. `device_prepare()`，确认 `dev->res->irq.hwirq` 是 SPI INTID。
2. `device_request_irq(dev, ack, ack_ctx, IRQ_NEED_EOI, &local_irq_id)`（内部 alloc + 装 `ack` + `irq_enable` → `gic.enable_spi`）。
3. 需要有人收消息时：`irq_notify_global_bind(cpu_id, local_irq_id, &bind)`。
4. EOI 交给 `trap_handler`；勿在 `ack` 内自行 `gic.eoi`，除非明确绕过 `IRQ_NEED_EOI`。不要对 SPI 调 `register_irq_handler`。

---

## 10. 多架构

仅 aarch64。x86 见 APIC / PIC 篇（`05-03-平台中断-x86_64-APIC与PIC.md`）。

---

## 11. 测试

间接：timer、SMP IPI、virt 启动。

---

## 12. 限制与后续 / 已知缺口

- GICv3 / ITS / MSI 无（DT 能认出 `arm,gic-v3` 并失败返回）。将来 aarch64 的 MSI 要走 ITS → LPI（又一段独立的 INTID 区间），届时「先 mask、再排空本地 pending 才 free」的规则同样适用（见 `trap.h` migrate 保护注释与 `05-02-IRQ向量分配与处理.md`）。
- 开中断早于 CPU IF（当前窗口内无中断源，属侥幸而非设计，见 §8.2）。
- LPI / ESPI 的 space 仍等 GICv3 驱动。GICv2 最多 8 个 CPU interface。
- Timer INTID：**不**写死；`arch_get_timer_irq_num` 读 DTB ns-phys（virt 上常为 30）。
- SPI 默认全 mask；priority 已改为读-改-写（写 0 有效），但同字 4 条共用、无锁，跨核并发修改会互相覆盖（见 §4.1 / §9.3）。
- Group0 / Group1 命名在无 Security 时退化。
- `send_sgi` 的 `target_mode` / `target_list` 按绑定驱动编码；当前为 GICv2 SGIR 字段（软 IPI 用 SGI0）。

---

## 13. 变更记录

- 2027-01-01：软件载荷改回 `union irq_source`，定义在 `gic.h`。布局仍是 `.value` + `.id` / `.cpu`。`trap_def.h` 不再放这个 C 类型。
- 2027-01-01：`union id_cpu` 放进 `include/arch/aarch64/trap/trap_def.h`。`gic.h` 包含该头。
- 2027-01-01：`trap_frame.trap_info` 保持 `u64`。aarch64 在函数局部用该 union 拆这个字；`arch_local_eoi` 同样写入 `.value` 后改 `.id` 再 `gic.eoi`。正文里不再写成 `trap_info.id` / `trap_info.cpu`。
- 2027-01-01：`trap_info` 与 GIC ack 共用这一套 id+cpu 布局。去掉 `union irq_source`。
- 2027-01-01：`trap_info` 与 `irq_source` 改为 `value` + `u32`/`u32` overlay。去掉 `TRAP_SET_CPU` 与 width/mask 宏。
- 2027-01-01：去掉 `trap_info` 的 SRC_EL。trap id `[31:0]`，CPU `[63:32]`。`irq_source` 跟 32 位 id 与 32 位 CPU。原来的 EL 读 `tf->SPSR`。
- 2027-01-01：`trap_info` 改为 trap id `[27:0]`、SRC_EL `[31:28]`、CPU `[63:32]`。`irq_source` 跟 28 位 id 与 32 位 CPU，仍无 EL 字段。
- 2027-01-01：`AARCH64_TRAP_ID_WIDTH` 改为 32。trap id `[31:0]`，CPU `[47:32]`，SRC_EL 仍 `[59:56]`。
- 2027-01-01：`union irq_source` 的 `irq_id` / `cpu_id` 改用 `AARCH64_TRAP_ID_WIDTH` / `AARCH64_TRAP_CPU_WIDTH`。`irq_id` 仍存 INTID。
- 2027-01-01：`trap_info` CPU 扩到 16 位；`union irq_source` 改为软件 INTID + CPU，GICv2 驱动映射 IAR/EOIR 的 10+3。此前同日掩码改由 width 宏推出。
- 2026-12-31：`trap_info` trap id 扩到 25 位，CPUID 上移到 `[27:25]`，覆盖 GICv3 IAR 24 位 INTID 加 64 偏移。`irq_source` 仍保持 GICv2 布局。
- 2026-12-27：设备 SPI 改为 `device_request_irq` / `irq_notify_isr`；GIC extra 改为认领但不绑 dest，不再写空 ISR。
- 2026-12-14：§6.3 `gic_probe` 发现改 `device_find_matching`（不再 `dtb_node_find_by_compatible`）。
- 2026-12-13：§5.5 表后字面量 `\1\n---\n\n\2` 恢复为分隔线与 `## 6. 数据结构与不变量（软件侧）`。
- 2026-12-13：跨篇引用改为新区号全文件名。SPI checklist 的 `global_irq_id` 记为 INTID，与 `irq_space_gic_spi.c` 一致（`global_irq_id_base = GIC_SPI_START`）。`NR_ARCH_LOCAL_IRQ` 仍是 `AARCH64_IRQ_TO_TRAP_ID(GIC_SPI_START)`，即 96。
- 2026-11-30：`gic_probe` bind 失败改 `continue`；`nr_spi` 对齐 TYPER；`GICC_CTLR` 只写 Group1 enable（注释说明 EOImodeNS 随之为 0）。
- 2026-11-29：IAR 1020–1023 走 extra irq_space（`IRQ_NO_ATTR`）；平台 `arch_irq_spaces_register`。
- 2026-11-19：底子首评批次——篇首缩号；§9 opener；修复 §9.4/§10 之间损坏的 `\1\n## 10` 行。事实沿用 11-14/11-15 核验（`intid+64` / SGI0 对照 `AARCH64_IRQ_OFFSET`）。
- 2026-11-15：Maintainer 复审前可读性通读。引言「软 IPI 见 SMP 篇」改正为软 IPI 篇（`06-02-软IPI机制.md`）（与本篇 §4.3/§9 一致）；§5.1 「TPR 类似门槛全开」电报体易误读成往 TPR 写值，改写为「PMR=`0xff`（即 x86 TPR 在 GIC 上的对应寄存器）全开」；§6 前补 `---` 分隔、§9/§10 间双空行归一。事实层沿用 11-14 核验（PMR/BPR/nr_spi=988/`cpu_id`≥8 拒绝均对照 `gic_v2.c` 复核），未再改动。
- 2026-11-14：对照代码逐条修正与补充——§4.1 / §9.3 / §12 `set_priority` 澄清为无锁读-改-写（旧「`|=`、写 0 no-op」说法已过时）；§1 / §6.1 补本地槽布局（[0,64) EC、[64,96) SGI/PPI、`NR_ARCH_LOCAL_IRQ`=96，IPI/timer 走本地分发、无需 alloc）；§5.2 / §12 IAR=1023 后果精确化（进全局查找 → `arch_irq_entry_from_local` NULL → `Unhandled trap` panic）；§9.3 / §12 补 `nr_spi` 固定 988 与 TYPER 不符、EOImode 依赖复位默认、unmask 无 isb / mask 有 isb；§8.2 补启动窗口无害论证；§4.3 补自目标（SGI）发送与 SGI pending 互引（修正失效的 §1.2 引用）；§13 变更记录归位。
- 2026-11-13：对齐 irq_space——`arch_local_eoi`；线控经 SPI space ops；`intid_is_pending`；SPI entry 不缓存 intid；`gic_spi_space` 为投递旁路非 ref（见 `05-02-IRQ向量分配与处理.md` §1.8）。
- 2026-11-07：`gic_v2_chip` 静态整表；删 `gic_ops_complete`；新增 `line_pending_on_cpu`（sync `irq_disable` / `arch_irq_local_pending`）。
- 2026-11-02：驱动绑定改名 `gic_v2_bind` / `gic_v3_bind`（原 setup）；与 `gic_probe`、`init_*` 三层对齐。
- 2026-11-02：`set_priority` 回到 `gic_chip`；删公开 `gic_ready`（probe 失败即停，热路径直接调 ops）。
- 2026-11-01：删 `enum gic_irq_trigger`；`enable_spi` 直接收 `enum irq_trigger`（`trap_common.h`）；仅在 `gic_v2` 内译成 `GIC_V2_GICD_*_TRIGGER`。
- 2026-11-01：`gic.h`/`gic.c` 公共 `gic_chip` + DT compatible 表；trap/`start_arch` 只认 `gic.h`；`enable_spi(cpu_id)` 收 ITARGETSR；`gic_v3_bind` 匹配后失败；去掉 INTID 别名与「new code」措辞；与 `05-02-IRQ向量分配与处理.md`/`09-02-DTB与设备树-aarch64.md` 交叉对齐。
- 2026-10-22：与两 id 模型对齐——全文「trap id / pool / 软 claim」改为 `local_irq_id` / `irq_global_alloc`；SPI 表与宏注释跟 `05-02-IRQ向量分配与处理.md` 一致。
- 2026-10-07：§1 概述瘦身——GICD/GICC 表与拓扑迁入 §4；INTID 分段迁入 §6.1；四态与 EOI 模式迁入 §5.2 并与应答叙述合并；§1 只留入口因果与硬依赖清单。
- 2026-10-05：任务 1/3/5 精读——口语词修正（拉核→启动核、打到→投递到（多处）、走某条 PPI→使用某条 PPI、拿到 1023→获取到 1023、靠...区分→依赖...区分、丢掉→丢弃、记下→记录、拿掉→移除、捆在→合并到、即飞→即崩溃、往哪发→发往哪些核、塌成「开没开」→退化为「是否启用」、背表→罗列、没走→未采用、那一枪可能还挂着→该请求可能仍处于 pending、再打过来→再次触发、向第三核打→向第三核发送、分开记→分别记录、叠两发→叠加两次、砸到→发送到、靠 ITARGETSR→通过 ITARGETSR、不靠这条路→不使用这条路、别和→不要和、看一眼/领走→查看/取走、PMR 抬上去了→PMR 已抬高、别的核已经领走→其他核已取走、拿 1023 去当→将 1023 当作、只走 IAR/EOIR→只使用 IAR/EOIR、打进 trap_info→写入 trap_info、塌成单一 Enable→退化为单一 Enable、对不上→不匹配、往下走→继续向下分发、塌缩→退化）。
- 2026-10-05：最终词句顺畅。
- 2026-10-05：硬件事实核对（对照 ARM GICv2 IHI0048 / DDI0601）——修正 GICD_SGIR.CPUTargetList 字段位置 `[15:8]`→`[23:16]`、补 NSATT bit[15]（与 gic_v2.h 实际宏定义对齐）；ICFGR bit[0] 措辞修正为「架构上 RES0」；1020–1022 改为「特殊 INTID（Group 标识）」。
- 2026-10-05：修复 `AARCH64_TRAP_ID_MASK` 位布局——`trap_def.h` trap id 扩到 11 位（`0x2FF`→`0x7FF`），CPUID 上移（`0x1C00`/shift 10 → `0x3800`/shift 11），`SRC_MASK` 同步（`0x1FFF`→`0x3FFF`）；`union irq_source` 硬件布局不变。§12 同步标记已修复。
- 2026-10-04：补 GICv2 拓扑与中断流向图（GICD/GICC、SPI 路由 vs PPI/SGI banked）；补 EOI 两种模式对比图（合并 vs 分离，priority drop vs deactivate）；补优先级比较与抢占门槛图（BPR 切分、PMR/RPR 门槛链）；「塞进/碰到/本篇拥有」改地道中文（放入/遇到/本篇涉及的接口分布在）。
- 2026-10-02：对齐现行代码——timer 改为 DTB ns-phys 探测（不再写死 PPI30）；§8.3 端到端补上 `TRAP_SET_CPU` / EOIR 还原。
- 2026-10-01：再补 GICD 字布局 / SGI 0–7 vs 8–15、ICFGR·ITARGETSR·SGIR 字段、SGIR 不叠 pending 与软 IPI 的关系、BPR=3 / RPR、IAR 位域与未处理 1023 缺口、GIC↔APIC 对照表。
- 2026-10-01：对照 `docs/old/interrupt.md` 扩写 GICD/GICC——四种状态与 EOI 两阶段、1-N/spurious、bank、使能/pending/active/SGIR、优先级与 PMR/BPR 抢占、IAR 电平语义、CTLR.EOImode/AckCtl/旁路；保留原有 init 与 trap_info CPUID 打包说明。
- 2026-10-01：补上 IAR.CPUID → `trap_info[12:10]` 打包与 `arch_eoi_irq` 还原；关闭 SGI EOI 缺口（实现此前漏接已有 `AARCH64_TRAP_CPU_*` 设计）。
- 2026-09-27：中文措辞整理——affinity 句通顺化；统一「空操作 (no-op)」；弱化「真源 / 契约」等生硬堆砌用语。
- 2026-09-26：对照 Doxygen / `gicd_v2_set_affinity`——纠正「affinity(0) 打到 core0」；写清 `|=0` 为空操作 (no-op)、不强制 CPU0；§4.2 / §9.3 / §12 同步。
- 2026-09-26：§9 全文审阅——`gic_v2` ops / `irq_source` Doxygen；写清 probe→dist→（每核）CPU IF 与「先开 IRQ」窗口；SPI checklist；划清 vs `05-02-IRQ向量分配与处理.md`/`06-02-软IPI机制.md`/`07-00-时间与定时器子系统.md`；`gic_v3` 占位说明。
- 2026-09-25：大幅扩写硬件——GICD/GICC 寄存器、IAR/EOIR 协议、INTID 分段、SGIR、affinity 限制、OS 依赖清单与端到端链；手册入口 IHI0048 / ARM ARM。
- 2026-08-29：整篇重做——intid+64；PPI30≠SPI；开中断时序；EOI/CPUID；缺口表。
- 2026-08-27：初稿（偏浅）。
