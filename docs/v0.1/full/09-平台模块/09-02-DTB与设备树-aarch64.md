# DTB 与设备树（aarch64）

v0.1 · 2026-09-27

本篇覆盖：`modules/dtb/*`（裁剪 libfdt、`dev_tree`、`property`、`print_property`、`dtb_ops`）、以及 **`build_device_tree` / `arch_enumerate_cpus` 的真实落点** `arch/aarch64/boot/start_arch.c`；MMU-off raw 在 `boot_map.c`，MMU 后 raw memmap 在 aarch64 `pmm`；树路径消费点还在 `psci.c`、`gic.c`、`time/generic_time.c`（`boot/smp.c` 只做 PSCI 唤醒，不再读 DT）。

Early map / DTB（Device Tree Blob，设备树二进制块）拷贝时序见平台启动篇（`01-03-平台启动-aarch64.md`）；memmap 的 `memory`+`reg` 见物理内存篇（`02-00-物理内存与Buddy分配器.md`）；GIC（Generic Interrupt Controller，通用中断控制器）/ PSCI（Power State Coordination Interface，电源状态协调接口）/ UART / SMP 消费者见对应专篇。本篇**不**假设 aarch64 有 PCI ECAM（Enhanced Configuration Access Mechanism，增强型配置访问机制）扫描器。

**规范对照：** Devicetree Specification（FDT 二进制：magic `0xd00dfeed`、struct/strings、大端属性）；[arm64 booting](https://docs.kernel.org/arch/arm64/booting.html)（DTB 对齐与传递约定）。节点 binding（`arm,pl011`、`arm,psci*`、GIC、`cpu`）以 DT 源与本仓库查找字符串为准。

---

## 1. 概述

aarch64 **不用** ACPI 枚举板级资源；**Flattened Device Tree（FDT）** 是板级硬件描述的权威来源。固件 / QEMU 按 arm64 booting 约定把 DTB 物理地址放进 `x0` 寄存器（详见 §4.1.4），内核入口将其存入 `setup_info`，再分两层消费：

| 层 | 何时 | 工具 | 用途 |
|----|------|------|------|
| **MMU-off raw FDT** | `boot_map`（`init_mmu` 前） | `raw_get_prop_from_dtb` + `fdt_read_reg`（指针用 **paddr**） | PL011 `reg` |
| **MMU 后 raw FDT** | `arch_init_pmm`（`phy_mm_init`） | 同上 API（可用高半 VA / 链接址 `property_types`） | `device_type=memory` → `m_regions` |
| **`dtb_device_node` 树** | `arch_start_platform`（已有 `kallocator`） | `build_device_tree` + `device_find_matching` / `dtb_ops`（`match`、`dtb_read_reg`） | PSCI、GIC、`chosen/bootargs`、`cpu` 枚举、arch_timer |

先 raw 应急（还没有堆、不能建树），后建树供驱动 / 平台 probe。三阶段**不要混用指针**：MMU-off 用物理址上的 blob；pmm / 平台阶段用 map 后的 `boot_dtb_header_base_addr` 与堆上的 `device_root`。

### 1.1 `build_device_tree` 在哪

实现写在 **`arch/aarch64/boot/start_arch.c`**，**不**在 `modules/dtb`。modules 提供 walk / 查找 / 属性类型；arch 负责「用 BSP allocator 从 FDT 递归构建 C 树」。旧名 `dev_tree_build` 不存在。

---

## 2. 目标与边界

**提供：** `fdt_check_header`；`fdt_get_property` / `fdt_read_reg`（按父节点 `#address-cells`/`#size-cells` 解 `reg`，名字取自 `property_types[]`）；递归建树；`dtb_set_fdt` / `dtb_read_reg`（树侧薄封装，decode 仍走 `fdt_read_reg`）；单节点 `ops->match`（COMPAT/NAME/TYPE）；驱动侧走树发现一律统一入口 `device_find_matching`（见 `09-01`）。`dtb_node_find_property` / `property_read_{string,u8,u16,u32,u64}` 及数组版按固定宽度读取并逐细胞换端。注意：**`property_read_*` 完全不查类型表**——只是把 `data` 按声明宽度解析、每细胞 `SWAP_ENDIANNESS_*`；类型表还服务于建树过滤、调试打印，以及 **early / `fdt_read_reg` 取属性名字符串**（见 §6.2、§7.2）。

**不做：** 本模块自带 DFS `find_by_*`（已删）；OF overlay、运行期改树、完整上游 libfdt；不对齐 Linux `of_*` 命名——树侧操作在 `dtb_ops`（对标 `pci_ops`）。
**不做：** 规定 PCI 来源——aarch64 **无** `modules/pci` 消费路径；DT 里即便有 `pci-host-ecam-generic` 也**无人解析**。不要写「与 ECAM 并存须防冲突」这类并不存在的问题。

---

## 3. 分层与调用方

| 消费者 | 查找方式 | 关键串与读法 |
|--------|----------|--------------|
| early UART | raw compatible + 回调 | `arm,pl011`；`raw_get_prop_from_dtb`（SINGLE）命中后回调里 `fdt_read_reg`（父节点 cells）；raw 只比对 compatible **第一条**串（见 §4.3）；MMU-off 指针纪律见 §6.2 |
| pmm | raw `device_type` + 回调 | `device_type=memory`；MUL 模式，每命中一节点回调 `get_mem_prop_and_insert_regions`，内按 index 循环 `fdt_read_reg` 插入 `m_regions`（MMU 已开） |
| PSCI | 树 + `device_find_matching` | `DEVICE_MATCH_DT_COMPAT`：`arm,psci`（list 常另含 `arm,psci-0.2`；树匹配为逐条全等，见 §4.3）；`method` 用 `strcmp` 全等定 SMC/HVC，再按 `migrate` / `cpu_on` / `cpu_off` / `cpu_suspend` 属性名装指针——任一门失败统一 `[ PSCI ] init failed` + `enable=false`（见 PSCI 篇） |
| GIC | 树 + `device_find_matching` | `gic_probe` 表项 → `DEVICE_MATCH_DT_COMPAT`：`arm,cortex-a15/a7/a9-gic`、`arm,gic-400`、`arm,arm11mp-gic`；`arm,gic-v3` bind 失败则继续下一表项（见 `05-04`）；v2 bind 用 **`dtb_read_reg`** 取 GICD/GICC |
| arch_timer | 树 + `device_find_matching` | `arm,armv8-timer`；读 `interrupts` 属性第 **4** 个 tuple（非安全物理中断 CNTP，偏移 3×3 cell），要求 type=PPI；BSP 解析一次缓存进 `timer_irq_num`，解析失败或非 BSP 无缓存 → `kernel_panic` |
| CPU 枚举 | 树 + `device_find_matching` | `DEVICE_MATCH_DT_TYPE`：`cpu`；再 **`dtb_read_reg`** 读 `reg` + `enable-method`（`strcmp_s(…, "psci", 5)`）；填 `cpu_hw_map` / `NR_CPU`（在 `start_arch.c`，**非** `smp.c`） |
| cmdline | 树 + `device_find_matching` | `DEVICE_MATCH_DT_NAME`：`chosen`；命中后**手写遍历属性链表**找 `bootargs`（未走 `dtb_node_find_property`） |

典型形态：`device_find_matching(NULL, matches, NULL)`（`NULL` 从 `dev_root` 起；再查用上一命中作 `from`），`container_of` / `device_to_dtb_node` 后 `dtb_node_find_property(node, name, n)`，再读 `reg` / `method`。`n` 是内部 `strcmp_s` 的比对上限（最多比 `n` 个字符、遇 `str1` 的 `\0` 提前停）：调用点惯例传 `strlen+1`（含终止符，等价全等），如 `"method"` 配 7、`"cpu_on"` 配 7。

---

## 4. 数据结构与不变量

### 4.1 FDT blob（硬件 / 规范）

`fdt.h`：

```c
struct fdt_header {
        u32 magic; /* FDT_MAGIC = 0xd00dfeed */
        u32 totalsize;
        u32 off_dt_struct;
        u32 off_dt_strings;
        u32 off_mem_rsvmap;
        u32 version; /* 规范现行多为 17 */
        u32 last_comp_version;
        u32 boot_cpuid_phys;
        u32 size_dt_strings;
        u32 size_dt_struct;
};
```

结构块标签：`FDT_BEGIN_NODE` / `END_NODE` / `PROP` / `NOP` / `END`。属性与多字节细胞大端——读 `len`/`reg` 须 `SWAP_ENDIANNESS_32`（或 property 层封装）。

#### 4.1.1 FDT 整体布局

FDT（Flattened Device Tree）是设备树的二进制序列化格式，整个 blob 在内存里按下列顺序排布，所有偏移字段均相对 blob 起始、大端：

```text
   ┌────────────────────────────┐  ← off = 0
   │  fdt_header  (40 字节固定)   │
   │   magic 0xd00dfeed           │
   │   totalsize / off_dt_struct  │
   │   off_dt_strings / off_mem_rsv│
   │   version / last_comp_version│
   │   boot_cpuid_phys / size_dt_  │
   │   size_dt_strings            │
   ├────────────────────────────┤  ← off_mem_rsvmap
   │  memory reservation block    │  {address(u64), size(u64)}[]
   │  以全 0 的 16 字节条目结尾     │
   ├────────────────────────────┤  ← off_dt_struct (4字节对齐)
   │  structure block             │  节点/属性序列化（见 4.1.3）
   ├────────────────────────────┤  ← off_dt_strings
   │  strings block                │  属性名以 \0 分隔去重存放
   └────────────────────────────┘  ← totalsize
```

magic `0xd00dfeed`（读作 "d00d feed" / "dude feed"）是 FDT 唯一标识，`fdt_check_header` 第一步就比它。`version` 字段表示 blob 版本，`last_comp_version` 是能兼容读的最低版本。本仓库只读不写，接受版本区间 `0x02`–`0x11`（`FDT_FIRST_SUPPORTED_VERSION` / `FDT_LAST_SUPPORTED_VERSION`，即 v2–v17；QEMU 生成的多为现行 v17）；header 自身长度按版本在 `FDT_V1/V2/V3/V16/V17_SIZE` 间选取。`fdt_check_header` 的完整顺序：magic → `version` 落在支持区间 → `version >= last_comp_version` → `totalsize ∈ [header 长度, INT_MAX]` → reservation block 不越界 → （v≥17 时）structure block 不越界 → strings block 不越界。`dtb.c` 头部注释注明代码移植自 u-boot（2024-05）；`fdt_next_tag` 挂 `optimize("no-jump-tables")`，规避早期无跳表重定位环境。

#### 4.1.2 memory reservation block

`off_mem_rsvmap` 指向一组 `{u64 address; u64 size}` 条目，描述「固件保留、OS 不可分配」的物理区（如 secure 世界内存、firmware runtime）。条目以全 0 的 16 字节结尾。`arch_init_pmm` 在插入 `memory` 区之后，对每条非空项做 endian 转换并 `memory_regions_reserve_region`，从可用区抠掉。

#### 4.1.3 structure block 编码

structure block 是一串 32 位大端 token，token 取值：

| token | 值 | 含义 |
|-------|----|----|
| `FDT_BEGIN_NODE` | 1 | 节点开始，后跟 NUL 结尾节点名（按 4 字节对齐补 0） |
| `FDT_END_NODE` | 2 | 节点结束 |
| `FDT_PROP` | 3 | 属性：后跟 `len(u32)`、`nameoff(u32)`、`len` 字节数据（4 字节对齐） |
| `FDT_NOP` | 4 | 占位，跳过 |
| `FDT_END` | 9 | 整个 structure block 结束 |

`nameoff` 是属性名在 strings block 里的字节偏移；strings block 把所有属性名以 `\0` 分隔、去重存放，多个节点共用同一属性名时只存一份。属性值（prop values）按 DT binding 解释：常见形态有 `<u32>`（1 cell）、`<u64>`（2 cell）、`<u32 addr; u32 size>`（reg pair，cell 数由父节点 `#address-cells`/`#size-cells` 决定）、string、string list（`\0` 分隔）。注意 `#address-cells`/`#size-cells` **不沿树继承**——每个有子节点的节点都须显式声明；缺省时规范取 `#address-cells=2`、`#size-cells=1`（QEMU virt 常用 `2/2`，是平台约定而非规范缺省）。`device_type` 在规范中已 deprecated，仅 `cpu`/`memory` 节点为 IEEE 1275 兼容保留——本仓库 pmm/SMP 仍依赖它。标准节点除 `/cpus`、`/memory`、`/chosen` 外，还有 `/aliases`（别名表）、`/reserved-memory`（保留区，与 reservation block 互补）。

```text
   structure block 流（简化）：
   BEGIN_NODE "/"           ← 根节点
     PROP "compatible" = "arm,vexpress"
     BEGIN_NODE "cpus"
       PROP "#address-cells" = <1>
       PROP "#size-cells"    = <0>
       BEGIN_NODE "cpu@0"
         PROP "device_type"  = "cpu"
         PROP "reg"          = <0>
         PROP "enable-method"= "psci"
       END_NODE
     END_NODE
   END_NODE                 ← 根节点也必须 END_NODE
   END
```

#### 4.1.4 aarch64 启动时 DTB 指针约定

按 [arm64 booting](https://docs.kernel.org/arch/arm64/booting.html) 约定，bootloader 把内核镜像加载到主内存后，必须满足：

- **x0 寄存器**保存 DTB 的物理地址（64 位、8 字节对齐、位于低 128 MiB RAM 内）；
- DTB 不得被解压或内核镜像覆盖；
- 内核入口时 MMU 关闭、内核镜像地址范围须 clean 到 PoC（D-cache 可开可关但不得有 stale 项）、所有中断屏蔽。

本仓库的早期入口从 `x0` 取出该物理地址，写入 `setup_info`，后续 `boot_map` / `prepare_arch` 据此 map 与校验。QEMU `-machine virt` 默认遵守此约定。

协议本身**无** DTB 大小上限——见上，只约束对齐与「位于低 128 MiB RAM 内」。本仓库 early 路径用 2 MiB block 映射（aarch64 L2 block on 4K granule = 2 MiB），故 DTB 实际应 < 2 MiB 才能被一个 block 整个覆盖；细节见平台启动篇（`01-03-平台启动-aarch64.md`）。

### 4.2 软件树：为什么要再解析成 C 对象

§4.1 是固件传来的扁平二进制。bootloader 传递用扁平格式合适；内核里若反复按名查找、深度优先走树，则解析成「节点 + 属性链表」更方便。`build_device_tree` 之后，各节点 `dev_node.ops = &dtb_device_ops`，把 OF 根发布到全局 **`dev_root`**（`&dtb_root->dev_node`）。公共资源路径：匹配/probe 时 `device_prepare(dev, irq_index)`（见 `09-01-设备公共头与dev_res.md`）。

```c
/* rendezvos/device/device.h — PCI / DTB 公共头 */
struct device_node {
        struct tree_node node;
        const struct device_ops *ops; /* &dtb_device_ops / &pci_device_ops */
        struct dev_res *res; /* 懒填充；建树时为 NULL */
};
extern struct device_node *dev_root;

struct dtb_device_node {
        struct device_node dev_node; /* 第一字段 */
        char *name;
        struct property *property;
        int fdt_offset; /* structure block 内本节点偏移；dtb_read_reg 用 */
};

struct property {
        char *name;
        void *data;
        int len;
        struct property *next;
} __attribute__((packed));
```

| 字段 | 为什么要有 |
|------|-----------|
| `dev_node` / `dev_node.node` | 公共设备头 + 孩子/兄弟二叉表示（`dtb_tree_get_next`）。 |
| `name` | 节点名（如 `cpu@0`）；`DEVICE_MATCH_DT_NAME` / `ops->match` 比对用。 |
| `property` | 该节点属性单链表头。 |
| `fdt_offset` | FDT structure 内本节点偏移；`dtb_read_reg` 借此回 blob 调 `fdt_read_reg`（父节点同理）。 |
| `property.name` / `data` / `len` | 属性名、值指针、字节长度。**名和值的数据常常仍指向 map 后的 FDT blob，不复制**——blob 映射必须活着。 |
| `property.next` | 同一节点上的下一条属性。 |

`compatible` 是 NUL 分隔的字符串列表，匹配逻辑见 §4.3。注意 `struct property` **没有类型字段**——属性名到类型的映射（`get_property_type`）在建树过滤、调试打印、以及 early/`fdt_read_reg` 取属性名串时按需查询；未识别名称的属性照常保留（回退值 `PROPERTY_TYPE_OTHER` 非零，过得了 `if (p_type)`），只是打印时按空值解码（见 §6.3）。

#### 4.2.1 `device_node` 树结构

`build_device_tree` 把扁平的 structure block 递归展开成 C 树，节点之间用「孩子 / 兄弟」二叉链表表示（左孩子右兄弟法），便于深度优先遍历：

```text
  device_root ("/")
        │ child
        ▼
      cpus
        │
        ├─ sibling → gic
        │              │ child
        │              ▼
        │            （gic 子节点…）
        │
        ├─ sibling → chosen（无 child）
        │
        └─ child
             ▼
          cpu@0
             │
             ├─ sibling → cpu@1 → …
             │
             └─ 属性: device_type=cpu, reg, enable-method, …
```

节点与属性对象本身分配在 BSP `kallocator` 上，但属性**名**与**值**的数据指针仍指向 map 后的 FDT blob——不复制。这意味着只要 `device_root` 在用，`boot_dtb_header_base_addr` 指向的 blob 必须保持 mapped；early raw blob 与平台阶段 blob 是两段不同映射，勿混指针域。

#### 4.2.2 phandle 引用

DT 允许节点用 `phandle`（property handle，属性句柄；或别名 `linux,phandle`）属性给自己分配一个 u32 句柄，其它节点再用 `clocks`、`interrupt-parent`、`gpios` 等属性以 `<u32 phandle>` 形式引用它，构成跨节点引用。例如 GIC 的 distributor/control 接口常由 `interrupt-parent = <&gic>` 风格引用 GIC 节点的 phandle。

本仓库**不**做通用 phandle 解析——树侧只按字符串 / 属性匹配（`device_find_matching` → `ops->match`），不解析 `<>` 引用；GIC / PSCI 消费者各自按 compatible 表项找节点再读 `reg`，因此即便 DT 里写了 phandle 引用链，本仓库也不走那条路径。

### 4.3 compatible 匹配：raw 与树两条路径语义不同

**树路径**（`dtb_device_ops.match` · `DEVICE_MATCH_DT_COMPAT`）：在 property 的 `[data, data+len)` 上走 NUL 分隔 string list。每条 entry 先用 **`strlen_s(p, remaining)`** 量有界长度（无 `\0` 则停，避免畸形 blob 上无界 `strlen`）；有终止符再用 `strcmp` 与目标串全等。因此查找 `arm,psci` **不会**命中单条的 `arm,psci-0.2`；常见 DT 会在 list 里同时列出 `arm,psci-0.2` 与 `arm,psci`，从而仍可命中。GIC 由 `gic_probe` 依次尝试多条 compatible（含 `arm,gic-400`），见 `05-04-平台中断-aarch64-GIC.md` §6.3。

**raw 路径**（`raw_get_prop_from_dtb`）：对属性值整体做 `strcmp_s(data, cmp_str, strlen(cmp_str))`——只与列表的**第一条**串全等，第一条不匹配就放弃，**不会**像树路径那样走到 `\0` 继续扫第二条。也就是说：`arm,pl011` 必须恰好是 compatible 列表的第一项，early UART 才能找到；pmm 的 `device_type` 值通常是单串，不受影响。QEMU virt 的 DT 恰好满足「第一项即规范名」，换厂商 DT 时值得先检查列表次序（限制记入 §10）。

---

## 5. 代码对应

| 路径 | 职责 |
|------|------|
| `modules/dtb/dtb.c` + `fdt.h` / `libfdt.h` / `dtb.h` | 裁剪 fdt walk、`fdt_check_header`、`fdt_get_property`、`fdt_read_reg`、`raw_get_prop_from_dtb`（walk 自 u-boot 移植） |
| `modules/dtb/dtb_ops.c` + `dtb_ops.h` | `dtb_device_ops`（含 `match`）；`dtb_set_fdt` / `dtb_read_reg`（树节点 → `fdt_read_reg`） |
| `dev_tree.c` / `dev_tree.h` | `dtb_device_node` / `dtb_node_find_property` / `property_read_*`；`device_node.fdt_offset`（**无** DFS find） |
| `property.c` / `property.h` | 类型表（建树过滤 / 打印 / early 属性名）、`property_type_valid`、`property_read_*`（不查表） |
| `print_property.c` | 调试打印；`parse_print_dtb` 直接走 raw blob，注释自述「仅作解析示例」 |
| `arch/.../boot/boot_map.c` | MMU-off：`raw_get` + PHY 回调/`property_types` + `fdt_read_reg` 读 pl011；DTB 拷到 2 MiB 窗 |
| `arch/.../boot/start_arch.c` | `map_dtb`、`build_device_tree`（`dtb_set_fdt`）、cmdline、`psci_init`、**`arch_enumerate_cpus`**（`dtb_read_reg`）、GIC/SPI |
| `arch/.../boot/smp.c` | 仅 PSCI `cpu_on` 唤醒（不读 DT） |
| `arch/.../mm/pmm.c` | MMU 后 raw MUL：`device_type=memory`，回调内循环 `fdt_read_reg` 插 `m_regions` |
| `arch/.../time/generic_time.c` | 树 + `device_find_matching`：arch_timer 的 `interrupts` PPI |

---

## 6. 流程

### 6.1 时间轴

```text
boot_map（MMU 前，全程物理地址）:
  boot_get_uart_info: raw SINGLE(arm,pl011) + PHY 回调内 fdt_read_reg → 映 UART MMIO
  把 DTB 从 x0 原址整体拷贝到 ROUND_UP(kernel 尾 + UART, 2MiB) 处
  （拷贝量固定 2MiB；源/目的有重叠，按地址大小选前向/后向逐字节搬移）
  更新 setup_info->dtb_ptr 为拷贝目的址
prepare_arch:
  map_dtb: paddr ROUND_DOWN(dtb_ptr,2MiB) → 一条 L2 block（GLOBAL|HUGE|READ|VALID）
  boot_dtb_header_base_addr = dtb_ptr + blob 内偏移
  fdt_check_header；失败 → 返回错，cmain 处 kernel_panic
arch_init_pmm（见物理内存篇）:
  raw MUL(device_type=memory) → 回调按 index 循环 fdt_read_reg 插 m_regions；再打印 reservation block
arch_start_platform:
  device_root = build_device_tree(…); 根上 dtb_set_fdt(fdt)
  找 chosen + 手写属性链表遍历取 bootargs → cmdline_ptr（直指 blob，不复制）
  psci_init()
  arch_enumerate_cpus()（DT cpu → dtb_read_reg / enable-method → cpu_hw_map / NR_CPU）
  gic_probe()（失败 → 直接返回错误；v2 bind 用 dtb_read_reg）
  gic.init_distributor()
  return arch_irq_spaces_register()
arch_start_smp（稍后，smp.c）:
  对已枚举的 cpu_disable 槽：psci_func.cpu_on(cpu_hw_id, …) + 约十秒超时（不读 DT）
```

### 6.2 Early raw：MMU-off 与 `arm,pl011`

此时没有虚存堆，不能 `build_device_tree`。内核镜像按高位 VA 链接、early 却在**物理地址**上执行（`-mcmodel=large` 会把部分符号做成绝对 VA 常量），因此：

- **`property_types` 表**须以 **paddr** 传入（`KERNEL_VIRT_TO_PHY`）：属性名字符串（`compatible` / `reg` / `#address-cells` / `#size-cells` 等）都从表的 `property_string[]` 取，**不要**在 early 路径依赖 `.rodata` 里的 C 字符串字面量 VA。
- **回调函数指针**、以及回调写入的**静态结果变量取址**，同样要先 `KERNEL_VIRT_TO_PHY` 再 `blr` / 解引用；直接 `bl`（PC 相对）不受影响。
- `cmp_str`（如 `"arm,pl011"`）放在**栈上逐字节赋值**，与旧纪律一致。

`boot_get_uart_info`：`raw_get_prop_from_dtb`（SINGLE，`match=COMPATIBLE`，`get=REG`，回调为 PHY 后的 `boot_uart_read_callback`）→ 回调内 `fdt_read_reg(..., property_types_paddr, ...)` 按**父节点** cells 解第 0 对 `reg`；失败或 `len==0` / `len > MIDDLE_PAGE_SIZE` 则 `boot_Error()`。长度检查发生在回调写完静态结果之后（见现行 `boot_map.c`）。

### 6.2.1 `fdt_read_reg`（early 与树共用）

`fdt_read_reg(fdt, node, parent, index, property_types_addr, addr, size)`：用表取出 `reg` / `#address-cells` / `#size-cells` 名字符串；父 offset 为 `-1` 时用 Spec 缺省 **2/1**；每字段最多折合两个 u32 cell 进 `u64`（更宽 binding 需另 API）。early UART / pmm 与树侧 `dtb_read_reg` **同一套 decode**。

### 6.3 建树

`build_device_tree`：从 struct 偏移递归——节点名、属性（经 strings 块解析名）、子节点；每个 `device_node` 记下 **`fdt_offset`**（供 `dtb_read_reg`）；根节点创建时 **`dtb_set_fdt(fdt)`** 记住 blob。节点与属性对象来自 **BSP `kallocator`**。保留哪个属性由 `get_property_type(name)` 查类型表后按 `if (p_type)` 决定：表的回退值是 `PROPERTY_TYPE_OTHER`（非零），所以实际**只有名字为空的属性被丢弃**，未识别的名字一律以 OTHER 保留（见 §4.2）。节点 / 属性 `m_alloc` 失败则整树返回 NULL；`arch_start_platform` 据此交回错误。

### 6.4 与硬件中断 / 电源的接点

- **GIC：** `gic_probe` 按表匹配多 compatible；v2 bind 用 **`dtb_read_reg`** 取 GICD/GICC 基址（细节见 `05-04-平台中断-aarch64-GIC.md`）。
- **PSCI：** 从 DT 读 method（SMC/HVC）与功能 ID（PSCI 篇）。
- **UART：** 运行期 `uart_open` 用 early 映好的高半窗；不再二次查找 DT。
- **CPU 枚举：** `arch_enumerate_cpus` 用 **`dtb_read_reg`** 读 MPIDR 类 `reg`（唤醒在 `smp.c`，不读 DT）。

---

## 7. 公开 API

接口分布在：`fdt_*` / `raw_get_prop_from_dtb` / `fdt_read_reg`（`dtb.h`）、`dtb_ops`（`dtb_ops.h`）、`build_device_tree` + `dtb_node_find_property` / `property_read_*`（`dev_tree.h`；建树在 `start_arch.c`）、走树发现 `device_find_matching`（`device.h`，见 `09-01`）。以头文件注释为准。

**本篇不涉及：** `map_dtb` / `prepare_arch` / `arch_start_platform` 编排（见 `01-03-平台启动-aarch64.md`）；early UART map（见 `01-03-平台启动-aarch64.md`/`08-00-日志与UART控制台.md`）；memmap `memory` 消费（见 `02-00-物理内存与Buddy分配器.md`）；GIC / PSCI / SMP 对查找结果的使用（见 `05-04-平台中断-aarch64-GIC.md`/`09-05-PSCI与处理器电源-aarch64.md`/`06-00-SMP启动与处理器拓扑.md`）。

### 7.1 编排顺序（调用方须遵守）

| 阶段 | 工具 | 说明 |
|------|------|------|
| MMU-off / early | **`raw_get_prop_from_dtb`** + **`fdt_read_reg`** | 无堆；blob / `property_types` / 回调与结果指针用 **paddr**（§6.2） |
| `prepare_arch` | **`fdt_check_header`** | 已 map 的 `boot_dtb_header_base_addr` |
| `arch_start_platform` | **`build_device_tree`**（内调 `dtb_set_fdt`） | 须已有 BSP `kallocator` |
| 驱动 / 平台 probe | `device_find_matching` → `dtb_read_reg` / `dtb_node_find_property` / `property_read_*` | `from==NULL` 从 `dev_root` 起；勿再调已删的 `find_by_*` |

**勿混** early blob 指针与树节点指针。

### 7.2 Raw FDT 与 `reg`（`dtb.h`）

```c
int fdt_check_header(const void *fdt);
struct fdt_property *fdt_get_property(const void *fdt, int nodeoffset,
                                      const char *name);
error_t fdt_read_reg(const void *fdt, int nodeoffset, int parent_offset,
                     int index, struct property_type *property_types_addr,
                     u64 *addr, u64 *size);

typedef void (*raw_get_prop_from_dtb_callback_t)(
        const void *fdt, int node, int parent,
        struct property_type *property_types_addr);
struct fdt_property *raw_get_prop_from_dtb(
        void *fdt, int offset, int parent_offset,
        struct property_type *property_types_addr,
        enum property_type_enum match_prop_type, const char *cmp_str,
        enum property_type_enum get_prop_type, u64 raw_get_mode,
        raw_get_prop_from_dtb_callback_t f);
#define DTB_RAW_GET_PROP_MODE_SINGLE 0 /* 首次命中即停 */
#define DTB_RAW_GET_PROP_MODE_MUL    1 /* 每个命中调 f */
```

| 接口 | 说明 |
|------|------|
| `fdt_check_header` | 完整校验顺序见 §4.1.1；失败则 `prepare_arch` 返回错，`cmain` 随之 panic。 |
| `fdt_get_property` | 已知节点上按名取属性（无 DFS）。 |
| `fdt_read_reg` | 按父 `#address-cells`/`#size-cells` 解 `reg[index]`；名字一律来自 `property_types_addr`。 |
| `raw_get_prop_from_dtb` | DFS：`match_prop_type` 的值等于 `cmp_str` 则取 `get_prop_type`；可选 `f(fdt,node,parent,property_types_addr)`。SINGLE 返回该属性指针；MUL 只靠回调、返回 NULL。`parent_offset` 为当前 `offset` 的父（根搜传 `-1`）。消费者：early UART（SINGLE + 回调里 `fdt_read_reg`）、pmm（MUL + 回调内循环 `fdt_read_reg`）。 |

### 7.3 建树、查找与 `dtb_*` ops

```c
struct dtb_device_node *build_device_tree(…);  /* start_arch.c；设 fdt_offset，根上 dtb_set_fdt */
extern struct device_node *dev_root; /* 发布 &dtb_root->dev_node */
/* dtb_node_find_property / property_read_* — 见 dev_tree.h */
/* device_find_matching — 见 device.h / 09-01 */

void dtb_set_fdt(const void *fdt);
error_t dtb_read_reg(const struct dtb_device_node *node, int index,
                    u64 *addr, u64 *size);
```

| 接口 | 说明 |
|------|------|
| `build_device_tree` | 实现在 **`start_arch.c`**；名字/属性数据仍指向 FDT blob。 |
| `dtb_read_reg` | 用 `dtb_set_fdt` 保存的 blob + `node->fdt_offset` + 父节点 offset，调 `fdt_read_reg(..., property_types, ...)`。消费者：GIC v2 bind、`arch_enumerate_cpus` 的 cpu `reg`。 |
| `dtb_node_find_property` | 本节点属性链表线性搜；`n` = `strcmp_s` 上限（惯例 `strlen+1`）。 |
| 发现 | **勿**再用本模块 DFS find；一律 `device_find_matching`（`09-01`）。`dtb_device_ops.match` 只做单节点 COMPAT/NAME/TYPE（COMPAT 见 §4.3）。 |

调试：`print_dtb_device_tree` / `parse_print_dtb`（非常用路径，约定从略）。

---

## 8. 多架构

仅 aarch64 主线消费。本区上一篇是设备公共头 `09-01-设备公共头与dev_res.md`。x86 用 ACPI / MADT 枚举板级资源，见 `09-00-ACPI与MADT-x86_64.md`。riscv 若将来接 FDT，可复用 `modules/dtb`，但当前无对等平台编排。

---

## 9. 测试

`modules/test` 里没有 DTB / FDT 测例，覆盖全靠 QEMU `virt` 启动链上能经眼的串口输出：early 找不到 PL011 → `boot_Error()`；`fdt_check_header` 失败打 `check fdt header fail`、`cmain` 随之 panic；`arch_start_platform` 打 `cmdline:%s`（或 `no input cmdline`）；`psci_init` 打 `[ PSCI ] use smc call` / `use hvc call`，失败打统一的 `[ PSCI ] init failed`；SMP 侧非 psci 的 `enable-method` 打 `[ SMP ] we only support psci smp setup method now`；arch_timer 解析失败直接 `kernel_panic`。树建得对不对、查找结果对不对，最终落在 SMP 拉起与 GIC / timer 初始化能否跑通上。失败路径基本碰不到：`fdt_check_header` 的六步校验（版本区间、`totalsize`、三个块越界）都得自造 blob 才触发。`print_dtb_device_tree` / `parse_print_dtb` 在 `start_arch.c` 里是注释掉的示例调用，不算覆盖。

---

## 10. 限制与后续

- compatible 匹配两条路径语义不同：**树路径**对 string list **逐条全等**（非前缀；entry 长度用 `strlen_s` 有界），过短搜索串不会「吃掉」长串；**raw 路径**只与列表**第一条**串全等（§4.3），`arm,pl011` 必须排第一。
- 走树发现只认 `device_find_matching`；本模块无 `find_by_*` / `dtb_find_matching_node`。
- GIC：由 `gic_probe` 表匹配（v2 多串；v3 匹配后失败）；细节见 `05-04-平台中断-aarch64-GIC.md`。
- PCI host 节点未接入。
- early raw 与 `device_root` 两阶段指针域不同，勿混；MMU-off 路径还须对 `property_types` / 回调 / 静态结果取址用 **paddr**（§6.2）。
- `fdt_read_reg` / `dtb_read_reg`：按父节点 cells 解 `reg[index]`，每字段最多折合 **两个** u32 cell 进 `u64`；更宽 binding、以及 `ranges` 总线地址翻译**未做**（§6.2.1）。
- early UART 只取 `reg` **第 0 对**；多对时其余忽略。长度在回调写完后校验 `0 < len ≤ MIDDLE_PAGE_SIZE`。
- 不消费 memory reservation block（见 §4.1.2）；保留区与 `memory` 节点重叠时未做优先 reserve。
- 不做通用 phandle 解析（见 §4.2.2）；跨节点引用链不走本仓库路径。
- boot 阶段 DTB 拷贝固定 `MIDDLE_PAGE_SIZE`（2 MiB）字节，不参照 `totalsize`：超限 blob 会被截短、不足则连带复制 blob 外的字节；`fdt_check_header` 要到 `prepare_arch` 才对拷贝后的副本执行（§6.1，记档）。
- （已关）`gic_probe` bind 失败不试下一表项——现已 `continue`。
- arch_timer 解析 `interrupts` 失败、或非 BSP 核无缓存中断号，直接 `kernel_panic`（§3）。

---

## 11. 变更记录
- 2026-12-14：正文扫尾——§1/§3/§4.2–§4.3/§5/§7 去掉残留 `find_by_*` / `dtb_node_matches_compatible`；COMPAT 树路径记 `strlen_s` 有界量长。
- 2026-12-14：删 `_dtb_node_find` / `find_by_*`；发现只留 `device_find_matching`；GIC/PSCI/cpu/chosen 已迁。
- 2026-12-14：删除 `dtb_find_matching_node` / `dtb_device_id`；表匹配改 `device_find_matching`。
- 2026-12-13：跨篇引用改为区号-区内序全文件名。§8 上一篇改为设备公共头；x86 对照仍是 ACPI。
- 2026-12-12：§4.2 对齐 E17——无 `device_set_ops` / 无公开 `dtb_dev_res_fill_*`；资源打开统一 `device_prepare`（详 `09-01-设备公共头与dev_res.md`）。
- 2026-12-09：`of.*` 整文件迁并为 `dtb_ops.*`（对标 `pci_ops`）；`of_read_reg`/`of_set_fdt`/`of_find_matching_node`/`of_device_id` → `dtb_read_reg`/`dtb_set_fdt`/`dtb_find_matching_node`/`dtb_device_id`；旧 `dtb_dev_res_fill_mmio` 已并入 `dtb_device_ops.fill`。
- 2026-11-29：对齐 `fdt_read_reg` / `dtb_ops` / MMU-off PHY——§1–3、§4.2（`fdt_offset`）、§5–7、§10 按现行 `dtb.c`/`dtb_ops.c`/`boot_map.c`/`pmm.c` 更新；SINGLE=0/MUL=1；early/`fdt_read_reg` 属性名取自 paddr 版 `property_types`；废止「手写 2/2 cell」「uart_len 恒过」「多对取最后一对」旧记档。同日审阅修正：§1 拆开 MMU-off UART 与 MMU 后 pmm；CPU 枚举归 `arch_enumerate_cpus`（非 `smp.c`）。
- 2026-11-19：底子重评批次——§7 opener。DTB 协议无 ≤2 MiB 上限口径与 `01-03-平台启动-aarch64.md` 一致。
- 2026-11-15：全文可读性通读（篇章架构 / 篇章引用 / 词句）。篇章引用三处：篇首全文件名 `01-03-平台启动-aarch64.md` 缩为「平台启动篇（`01-03-平台启动-aarch64.md`）」、物理内存篇补号（`02-00-物理内存与Buddy分配器.md`）；§8「（上一篇）」改「见 ACPI 篇（`09-00-ACPI与MADT-x86_64.md`）」，与 `09-00-ACPI与MADT-x86_64.md` 篇回指「DTB 篇（`09-02-DTB与设备树-aarch64.md`）」对仗；§4.1.4 尾「平台启动篇」补号。格式三处：§1.1 段末 `---` 前缺空行（setext 陷阱，会把上段渲染成二级标题）；§4.1.1 / §4.2.1 两个四级标题前缺空行；§4.1.4 的 `&lt;` HTML 实体还原为 `<`。词句两处：§4.1.4 末段开头「arm64 booting：DTB 8 字节对齐…」电报体且与上方 bullet 重复，改写为以「协议本身无上限」领起；§10「不会“吃掉”长串」的弯引号改用全篇统一的「」。§9 按实况扩写：`modules/test` 确无 DTB 测例（原句属实但过简），补齐 QEMU virt 启动实际可经眼的打印行——`check fdt header fail`、`cmdline:%s` / `no input cmdline`、`[ PSCI ] use smc call`、`[ SMP ] we only support psci smp setup method now`、arch_timer 失败 `kernel_panic`（均已对 `start_arch.c` / `psci.c` / `smp.c` / `generic_time.c` 核对）。另核 SMP 侧 `strcmp_s(method_str, "psci", 5)`、`reg` 配 4 / `enable-method` 配 14（`strlen+1`）、cmdline 手写遍历不走 `dtb_node_find_property`、`psci_func.enable = true` 先于功能 ID 检查（`psci.c` L77），均与文一致。余沿 11-14 精读，未变。

- 2026-11-14：全文对照代码复核——§3 补齐 arch_timer/SMP/cmdline 消费者与读法，注明 `dtb_node_find_property` 的 `n` 为 `strcmp_s` 比对上限（惯例 `strlen+1`）；§4.1.1 补 `fdt_check_header` 完整校验顺序、版本区间 v2–v17、u-boot 移植来源与 `no-jump-tables` 注记；§4.2 澄清 `property_read_*` 不查类型表、`struct property` 无类型字段、未识别属性按 OTHER 保留；§4.3 区分 raw（只比 compatible 第一条串）与树（逐条全等）两种匹配语义；§6.1 重写启动/平台时序（DTB 固定 2 MiB 拷贝与重叠方向、手写 bootargs 遍历、SPI 注册收尾）；§6.2 记档 `uart_len` 上限检查先于解析恒过、`reg` 多对取最后一对；§6.3 记档建树节点分配不判空；§7.2 给全 `raw_get_prop_from_dtb` 签名（定位标识节点、返回的永远是 `reg`，SINGLE=1/MUL=0 反向）；§7.3 补 `dtb_find_matching_node`/`struct dtb_device_id` 与消费者实况；§10 归并 8 条限制/记档；变更记录排序修正（三条 2026-10-05 条目原误排在初稿之后）。
- 2026-11-01：GIC 消费者改为 `gic_probe` 多 compatible（不再写死 `arm,cortex-a15-gic`）；交叉引用 `05-04-平台中断-aarch64-GIC.md`。
- 2026-10-05：修正 §4.1.4 两个 "2 MiB" 的混淆——arm64 booting 协议**无** "DTB < 2 MiB" 要求（协议只要求 DTB 位于低 128 MiB RAM 内、8 字节对齐）；"2 MiB" 实为 early map 的 block 粒度（aarch64 L2 block on 4K granule = 2 MiB），DTB 应 < 2 MiB 是该实现的一次覆盖约束，非协议上限。原 "通常 < 2 MiB" 改为 "位于低 128 MiB RAM 内"，并补两者关系说明。
- 2026-10-05：最终词句顺畅。
- 2026-10-05：硬件事实核对（对照 Devicetree Spec v0.4 / arm64 booting）——修正 structure block 示例根节点缺 END_NODE；修正 arm64 booting「D-cache 关闭」为「镜像范围 clean 到 PoC」（与现行 kernel docs 一致）；补 #address-cells/#size-cells 不继承与缺省值（2/1）、device_type 已 deprecated、/aliases 与 /reserved-memory 标准节点。
- 2026-10-05：任务 1/3/5 精读——§9「测例」→「测试用例」；§1「救急/给驱动 probe」→「应急/供驱动 probe」；§2「假问题」→「并不存在的问题」；§4.1.1「dood feed」→「d00d feed / dude feed」（修正 magic 读法）；§4.1.2「属已知简化」→「属于已知简化」；§4.2「未知名属性」→「未识别名称的属性」；§4.2.2 phandle 补全称「property handle，属性句柄」、「interrupts-parent」→规范名「interrupt-parent」、「跨树边引用」→「跨节点引用」；§4.3「搜」→「查找」、「写死过长串时」→「写死的串过长时」；§6.2「的坑」→「的问题」；§6.3「建出完整树」→「构建出完整树」；§6.4「搜 DT」→「查找 DT」；任务 1 补首次出现的缩写全称——DTB、GIC、PSCI、ECAM（篇首）、PL011（§3）、phandle（§4.2.2）。
- 2026-10-04：补硬件知识——§4.1 加 FDT 整体布局 ASCII 图（header/reservation/struct/strings 四块）、structure block token 表与节点序列化示例、memory reservation block 说明、aarch64 启动时 `x0` 传 DTB 指针约定；§4.2 加 `device_node` 树结构图（孩子/兄弟二叉链表）与 phandle 引用说明。结构无大改。语言润色——「假装」→「假设」、「长出 C 树」→「构建 C 树」、「扫」→「遍历」、「搜 compatible」→「按 compatible 查找」；§10 补 memory reservation block 与 phandle 两条限制交叉引用。
- 2026-09-27：语言润色——「真源 = … Doxygen」改为「以头文件注释为准」；one-shot→单次、bring-up→拉起、非热路径契约→非常用路径，约定从略；符号与技术事实未改。
- 2026-09-26：§7 全文审阅——`dtb.h`/`dev_tree.h` Doxygen；`build_device_tree` 声明进 `dev_tree.h`；划清 vs `01-03-平台启动-aarch64.md`/`05-04-平台中断-aarch64-GIC.md`/`09-05-PSCI与处理器电源-aarch64.md`。
- 2026-09-26：核对——changelog 误写「compatible 前缀」改为与正文/Doxygen 一致的**逐条全等**。
- 2026-09-25：语言轮——FDT 规范 / arm64 booting；raw vs 树因果；compatible **逐条全等**（非前缀）；GIC 写死串；明确无 ACPI、无 PCI 消费。
- 2026-08-29：整篇重做——`build_device_tree` 真位置；删 PCI 双源恐吓；消费者表。
- 2026-08-27：初稿。
