# 设备公共头与 `dev_res`（E17）

v0.1 · 2026-12-13（对齐现行代码；后续仍会小改）

本篇描述：`device_node` / `device_ops` / `dev_res`，以及驱动侧唯一打开入口 `device_prepare`。固件树（PCI / DTB）仍分家；公共层只统一「打开资源 + 可选绑中断」。本区阅读序在 `09-00-ACPI与MADT-x86_64.md` 之后、`09-02-DTB与设备树-aarch64.md` 之前。

权威头文件：`include/rendezvos/device/device_types.h`（布局）、`include/rendezvos/device/device.h`（公开 API + `dev_root`）。`common/irq_attr.h` 管 trigger/polarity。决策见 `doc/ai/DECISIONS.md`（E17 / prepare / route）。

---

## 1. 分层（勿扁平化）

```text
驱动 / arch probe
    device_find_matching(from, matches, &hit)  // 发现：按固件键扫 dev_root
    device_prepare(dev, irq_index)             // 打开资源：fill → route → MMIO map
    device_get_mmio(dev, i)                    // prepare 后取窗
    device_request_irq / release_irq           // 投递（prepare 不占向量）
    device_unprepare(dev)                      // disable_hw + unmap MMIO + free res
        │
        ├─ device_ops.match / fill / enable_hw / disable_hw
        ├─ arch_device_irq_route                 // 每 arch device/irq_route.c
        └─ trap 原语                             // request_irq 内组合
```

| 角色 | 做什么 | 不做什么 |
|------|--------|----------|
| **驱动** | `find_matching` / `prepare` / `unprepare` / `get_mmio` / `request`·`release_irq` | 不调 `ops->…`、不调 `arch_device_irq_route`；发现不必点名 `pci_*` / `dtb_*` |
| **`device_ops`** | `match`（本节点是否命中一条 `device_match`）；固件 → `dev_res` | 不做平台 Line/cells→GSI/INTID；不发明新 id 空间 |
| **`arch_device_irq_route`** | 覆盖 `hwirq` 为平台号 + sense | 不见于公开头；仅 `device.c` 调用 |
| **trap** | `irq_global_alloc` / `irq_notify_isr` / enable | 不做设备编排 |

**发现（唯一走树入口）：** `device_find_matching` DFS 扫 `dev_root`；`from == NULL` 从根起，非 NULL 从该节点**之后**继续；只借指针。`device_node.refcount` 与全局 `device_tree_lock` **预留**给以后动态生命周期（当前 find **不**持锁、不加减计数）。每节点由 `ops->match` 判断。`struct device_match`：`DEVICE_MATCH_PCI`（vendor/device）、`DEVICE_MATCH_DT_COMPAT` / `DT_NAME` / `DT_TYPE`（共用字段 `str`），表以 `DEVICE_MATCH_END` 结尾。固件模块**不再**提供自带走树的 `find_by_*` / `pci_get_device`。DT `compatible` string list 的有界逐条匹配见 `09-02` §4.3（`strlen_s`）。

身份：`dev->ops == &pci_device_ops` / `&dtb_device_ops`，再 `container_of`。无 kind 标志。建树时写 `dev_node.ops = &…_device_ops`（无 `device_set_ops`）。

布局类型在 `device_types.h`；公开 API 与 `dev_root` 在 `device.h`。firmware 模块 include `device_types.h`；需要 `dev_root` 时再 include `device.h`。

---

## 2. 数据结构

```c
struct device_ops {
        error_t (*fill)(struct device_node *dev, u32 index);
        error_t (*enable_hw)(struct device_node *dev);
        error_t (*disable_hw)(struct device_node *dev);
        bool (*match)(struct device_node *dev, const struct device_match *target);
};

struct device_node {
        struct tree_node node;
        const struct device_ops *ops;
        struct dev_res *res; /* prepare 前常为 NULL */
};

struct dev_mmio { vaddr vaddr; u64 len; paddr paddr; };
struct dev_irq {
        hwirq_t hwirq; /* DEV_HWIRQ_INVALID = 无 / 未解析 */
        enum irq_trigger trigger;
        enum irq_polarity polarity;
};
/* mmios[] 按 n_mmio 精确分配；DEV_MMIO_MAX(16) = fill 栈 scratch / 溢出上限 */
struct dev_res {
        struct dev_irq irq;
        u32 n_mmio;
        struct dev_mmio mmios[];
};
```

`DEV_MMIO_MAX` **有意取 16**（DT `reg` 窗口上限；PCI BAR 数为 6，compile-time `#error` 要求 `MAX_PCI_BAR_NUMBER ≤ DEV_MMIO_MAX`）。堆上最终块仍按真实 `n_mmio` 精确分配，16 只约束 scratch 与溢出检查。

`pci_node` / `dtb_device_node` 均以 `device_node` 为**第一字段**。全局一棵逻辑根：`dev_root`（x86→PCI 根；aarch64→DTB 根）。不合并两棵固件拓扑。

---

## 3. `device_prepare(dev, irq_index)`

内部（`device.c`，对驱动不可见）：

1. **要求 `dev->res == NULL`（prepare 一次）**；栈上按 `dev_res` + `DEV_MMIO_MAX` 开 scratch → `ops->fill` 写入；失败则 `dev->res = NULL`（scratch 从不成为 owned res）。
2. **按 `n_mmio` 精确 `kallocator` 一块**并 `memcpy`（无旧块可 free）。
3. **`ops->enable_hw`**（可选）— 如 PCI COMMAND。失败 → `device_unprepare`。
4. **`arch_device_irq_route`** — 覆盖 `hwirq`（+ sense）。失败 → 同上。
5. **MMIO map** — `map_kernel_mmio_range`（在 `mm_kernel_utils`；取代原 empty-identity；`region_alloc` + `region_alloc_first_fit` 于 `KERNEL_MMIO_VA_*`；同 phys 页可异址）。跳过 `len==0`；`n_mmio==0` 直接成功。失败 → `device_unprepare`（含 unmap）。

**失败契约：** 任一失败出口后 `dev->res == NULL`，可再次 `prepare`。回滚与正式拆卸共用 `device_unprepare`。

PCI `pci_enable_resources`（`enable_hw`）失败语义（对照 `pci_ops.c`）：`pci_power_up` 失败则直接返回；`pci_enable_command` 失败则只调 `pci_power_down`，**不**调 `pci_disable_command`（不回滚 COMMAND）。现行 `pci_enable_command` / `pci_power_*` 均为 stub（恒成功 / 空操作），该分支暂为死代码，但契约按源码写死——不要写成「失败回滚 COMMAND」。prepare 外层若 `enable_hw` 失败仍走 `device_unprepare`（会再调 `disable_hw` → `pci_disable_resources`，那时才清 COMMAND）。

固件终身映射（ACPI / IOAPIC / LAPIC）仍走 `ensure_kernel_identity_range`。

### 3.1 `device_unprepare(dev)`

对称收尾（亦用于 prepare 失败回滚）：`ops->disable_hw`（若有）→ unmap MMIO 窗 → `m_free(dev->res)` → `dev->res = NULL`。之后可再次 `prepare`。

- 无论 `disable_hw` 成败都完成 unmap/free；其错误码仍返回给调用方（prepare 回滚路径可忽略）。
- 曾 `request_irq` 的须先 `release_irq`（`res` 上不存 `local_irq_id`，框架不强制检查）。

消费者示例：GIC bind、virtio、`arch_get_timer_irq_num`（`prepare(..., ARCH_TIMER_NS_PHYS)`）。

---

## 4. 固件后端 `fill`

### 4.1 DTB（`dtb_ops_fill`）

- 上限 `DEV_MMIO_MAX`（16）。按 `reg` 填；`n==0` 为 irq-only。
- `hwirq = INVALID`；真正 INTID 由 aarch64 `arch_device_irq_route` 读 `interrupts[irq_index]` 三 cell，再 `gic_dt_route_irq`。缺/坏 specifier → `SUCCESS` 且 `hwirq` 仍为 INVALID（可选中断）。

### 4.2 PCI（`pci_ops_fill`）

- 上限 `MAX_PCI_BAR_NUMBER`（6，≤ `DEV_MMIO_MAX`）。按 BAR 下标填 `mmios[i]`，`n_mmio = MAX_PCI_BAR_NUMBER`（稀疏槽；无 MEM BAR → 失败）。
- 有 Pin/Line 则暂存 Line 到 `hwirq`；x86 route → `madt_irq_route` 写成 GSI（route 失败则 prepare 整段 abort）。

模块 `fill` / `enable_hw` / `disable_hw` 约定回 **0 / -1**；`device.c` 与 `REND_SUCCESS` 比较即可。

---

## 5. `device_request_irq` / `release_irq`

- **prepare 不占向量。** 需要投递时在本核调用 `device_request_irq`：亲和 = `percpu(cpu_number)` → `irq_global_alloc` → 装 `ack` → 存属性 → `irq_enable`。投递走 `irq_notify_isr`；要有人收消息再 `irq_notify_global_bind`。
- `irq_enable` 失败 → 清 ack、empty bind、再 `irq_global_free(gid)`。free 只卸占用，回滚路径必须自己清投递状态。
- `release_irq`：须在属主核；`irq_disable` → unbind dest → `irq_global_ack_set(..., NULL, NULL)` → `irq_global_free`。`disable` 或 unbind 失败则不 free。
- 无中断 / `hwirq == INVALID` → `-E_REND_NOFOUND`。换核走 trap migrate 口令；四步不清 `ack`/`notify`，线已被重新 alloc，**不要**再调 `device_request_irq`。

---

## 6. 边界与未做

- 不做整机合成拓扑、bus registry、真 get-put / 热插拔（仍属 E17；`refcount` / `device_tree_lock` 仅占位）。
- 不做 virtio 特有 `reg` 长度抬升；合法 DT/QEMU 应自洽（示例/QEMU virt 为 `0x200`）。
- PCI 仍停在 Pin/Line；`_PRT` 若做，进 `arch_device_irq_route`，不进 `pci_ops`。

---

## 7. 源码索引

| 路径 | 内容 |
|------|------|
| `include/rendezvos/device/device.h` | 驱动侧公开 API + `dev_root` |
| `include/rendezvos/device/device_types.h` | `device_node` / ops / `dev_mmio` / `dev_irq` / `dev_res` |
| `include/common/irq_attr.h` | `irq_trigger` / `irq_polarity` |
| `include/rendezvos/mm/region_alloc.h` · `kernel/mm/region_alloc.c` | 区间 free-list（见 `02-01-区间与region分配器.md`） |
| `include/rendezvos/mm/mm_kernel_utils.h` · `kernel/mm/mm_kernel_utils.c` | ensure identity + MMIO map/unmap |
| `kernel/device/device.c` | prepare / unprepare / request·release / map |
| `modules/pci/pci_ops.c` · `modules/dtb/dtb_ops.c` | `*_device_ops` |
| `arch/*/device/irq_route.c` | `arch_device_irq_route` |

交叉：`09-02-DTB与设备树-aarch64.md`、`09-04-PCI枚举与配置空间.md`、`09-00-ACPI与MADT-x86_64.md`（`madt_irq_route`）、演进表 **E17**。

---

## 8. 测试

core 无单独覆盖 `device_prepare` / `dev_res` 的测试用例。间接覆盖：

- aarch64 启动链上 GIC / 定时器经 `device_prepare` 打开 MMIO 与 route；起来并能打时钟即说明 prepare→map 主路径通。
- virtio 等消费者走同一套公开 API；失败面（二次 prepare、`disable_hw` 失败仍清 `res`）目前靠代码审阅，无断言测例。

---

## 9. 变更记录
- 2026-12-27：`irq_global_free` 只卸占用；`device_release_irq` / request 失败回滚先 unbind 并清 ack。下一条同日记录里的「free 清 ack/notify」已被本条取代。
- 2026-12-27：`device_request_irq` 改为 alloc → 装 `ack` → enable；free 清 `ack`/`notify`，不再写「保留 handler」。
- 2026-12-14：删 PCI `ref_count`；`device_node.refcount` + `device_tree_lock` 预留动态生命周期。
- 2026-12-14：发现段交叉引用 `09-02` §4.3（COMPAT + `strlen_s`）。
- 2026-12-14：发现收干净——删 DTB `find_by_*` / `_dtb_node_find` 与 `pci_get_device`；match 键扩 `DT_COMPAT`/`NAME`/`TYPE`；走树仅 `device_find_matching`。
- 2026-12-14：删除 `dtb_find_matching_node` / `dtb_device_id`；virtio-mmio 改 `device_find_matching`。
- 2026-12-13：补 `device_find_matching` / `device_match` / `ops->match`；timer 改走统一发现入口。
- 2026-12-14：用词——「门面」改「公开 API / 统一入口」。
- 2026-12-13：去掉 `device_res_drop`；prepare 回滚与正式拆卸共用 `device_unprepare`（始终 unmap/free；`disable_hw` 错误仍返回）。
- 2026-12-13：纠正 `pci_enable_resources` 失败语义（仅 `power_down`，不回滚 COMMAND）；`DTB_REG_MMIO_MAX` 旧名改为 `DEV_MMIO_MAX`；补薄 §8 测试。
- 2026-12-13：交叉引用改为全文件名；阅读序接在 ACPI 与 DTB 之间。对照 `device_types.h` / `device.c`，prepare 与 unprepare（disable + unmap + free）仍与正文一致。
- 2026-12-13：MMIO 并入 `mm_kernel_utils`（取代 empty-identity）；`region_alloc` 抽象算法。
- 2026-12-12：`DEV_MMIO_MAX`=16；`mmios[]` FAM + scratch；prepare 失败 `device_res_drop`；公开 API prepare/unprepare/request/release/get_mmio。
- 2026-12-09：E17 初稿篇名占位（旧文已过时，以本版为准）。
