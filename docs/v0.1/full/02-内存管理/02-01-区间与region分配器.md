# 区间与 region 分配器

v0.1 · 2026-12-13

本篇覆盖：`include/common/mm.h` 中的 `struct region` 与区间小原语；`include/rendezvos/mm/region_alloc.h` · `kernel/mm/region_alloc.c`。

**不是**物理内存表，也**不是** buddy（见 `02-00-物理内存与Buddy分配器.md`）；**不是** `MM_COMMON` 内核堆（见 `02-04-kmalloc与内核堆.md` / `allocator.h`）。`addr` / `len` 的单位（字节、页号等）由调用方约定。当前主要消费者：内核 MMIO VA 窗（`02-02-虚拟地址空间与页表.md` / `mm_kernel_utils`，分配单位是 **字节** ，须页对齐；设备资源见 `09-01-设备公共头与dev_res.md`）。

---

## 1. 概述

两层东西：

1. **`struct region { addr, len }`** —— 半开区间 `[addr, addr+len)`。小原语在 `common/mm.h`：`region_set`、`region_from_bounds`、`region_end`、`region_is_zero`、`region_overflow`、`region_equal`、`region_overlap`、`region_contains`、`region_left_adjacent`。boot 的 `m_regions`、PCI BAR、`page_chunk_node` 都嵌或使用它。挖洞、差分不放进 `common/mm.h`，留在各调用方。**抽出来的是区间几何，不是分配器。**

2. **`region_allocator`** —— 运行期**有序 free-list** 区间分配：可插拔 `select`（first / next / best / worst-fit），`alloc`/`free` 都带长度。现行主消费者是 **MMIO 的内核 VA arena**（`map_kernel_mmio_range`）：底下不是 buddy，而是设备树/平台给出的一段物理窗 + 软件划出的 VA 空洞。`02-00` 总图管的是 NORMAL zone 的普通 RAM；identity 终身窗与 MMIO 是另外两条内存形态，本分配器服务后者的 VA 记账。注入 `node_alloc`/`node_free` 是为了可替换节点来源（也可再包一层内置堆），不是为了测试框架本身——目前用外部工厂就够，尚未觉得有必要内置固定大小堆。

四种 fit 都留下，是通用区间分配器的基本能力；调用方当然可以只用 first-fit（MMIO 现状即如此）。公开四种是稳定的可选项，不是「预留但未承诺」的半吊子 API。

```c
struct region_node {
        struct list_entry node;
        struct region reg;
};

struct region_allocator {
        struct list_entry free_list;
        struct region_node *(*select)(struct region_allocator *, u64 len);
        struct list_entry *last_access; /* next-fit 游标 */
        struct region_node *(*node_alloc)(void);
        void (*node_free)(struct region_node *);
};
```

---

## 2. 目标与边界

提供：`region_allocator_init`（种子整段 + 选策略 + 节点工厂）、`region_allocator_alloc`、`region_allocator_free`；四种内置 `select`。

不做：

- 不透明 `void*` 堆 / `m_free(p)` 语义（→ 那是 `MM_COMMON`）；
- 内置锁（并发由调用方持有，例如 MMIO 侧的 `mmio_va_lock`）；
- 页表、zone、buddy、VMA。

与 `m_regions`：只共享 `struct region` 几何；boot 表是槽数组 + reserve，本分配器是链表 free-list。

---

## 3. 策略与 free 合并

| `select` | 行为 |
|----------|------|
| `region_alloc_first_fit` | 链表从头找第一块 `len` 够的 |
| `region_alloc_next_fit` | 从 `last_access` 起环形找；命中后推进游标 |
| `region_alloc_best_fit` | 够大的块里选最短 |
| `region_alloc_worst_fit` | 够大的块里选最长 |

**何时选哪种 fit（调用方约定，分配器本身无偏好）：**

| 场景 | 建议 | 理由 |
|------|------|------|
| 内核 MMIO VA arena（现行） | `first_fit` | 实现简单、确定性好；arena 页粒度、分配不频繁，碎片不是主矛盾（`mm_kernel_utils`） |
| 分配热点、希望少扫链表头 | `next_fit` | 游标接着上次位置；代价是碎片形态不如 first 直观 |
| 想压碎片、可接受扫全表 | `best_fit` | 优先啃最短够用块；每次 O(n) |
| 想留大块给后续大请求 | `worst_fit` | 优先啃最长块；同样扫全表 |

`alloc`：整块拿走则删节点；否则从该块低址切开，留下高址残余。

`free`：按 `addr` 有序找插入点；与邻居重叠 → `-E_IN_PARAM`。`len == 0` 直接成功；`addr + len` 溢出同样 `-E_IN_PARAM`。合并顺序：**先处理孤立洞（插入新节点）**；否则**先并 next，再按需折入 prev**（避免先扩 prev 再并 next 时游标和节点寿命搞乱）。

### 3.1 错误码

| API | 返回 | 条件 |
|-----|------|------|
| `region_allocator_init` | `REND_SUCCESS` | 种子节点入 free-list |
| | `-E_IN_PARAM` | `allocator`/`select`/`node_alloc`/`node_free` 空，或 `len==0`，或种子 `region_overflow` |
| | `-E_REND_NO_MEM` | `node_alloc()` 失败 |
| `region_allocator_alloc` | `REND_SUCCESS` | `*out_start` 已写；整块或切低址 |
| | `-E_IN_PARAM` | `allocator`/`select`/`out_start` 空，或 `len==0` |
| | `-E_REND_NO_MEM` | `select` 找不到够大的块（语义上是「无足够空闲区间」，不是堆 OOM） |
| `region_allocator_free` | `REND_SUCCESS` | 已并入 free-list（含 `len==0` 空操作） |
| | `-E_IN_PARAM` | `allocator`/`node_*` 空，或 `region_overflow`，或与邻居重叠 |
| | `-E_REND_NO_MEM` | 孤立洞需新节点时 `node_alloc()` 失败 |

---

## 4. 代码对应

| 文件 | 职责 |
|------|------|
| `include/common/mm.h` | `struct region` + 小原语 |
| `include/rendezvos/mm/region_alloc.h` | 分配器 API / 四种 fit |
| `kernel/mm/region_alloc.c` | 实现 |

嵌入示例：`pci_resource.reg`（`09-04-PCI枚举与配置空间.md`）、`page_chunk_node.reg`（`02-04-kmalloc与内核堆.md`）。boot 槽操作见 `02-00-物理内存与Buddy分配器.md`。

---

## 5. 变更记录

- 2026-12-15：Maintainer 动机口述入库（设计动机维）。

- 2026-12-13：MMIO 消费者改为**字节**量度（页对齐长度）；篇首说明同步。
- 2026-12-13：§3 补「何时选哪种 fit」与 §3.1 错误码表（对照 `region_alloc.c`）。
- 2026-12-13：交叉引用改为新区号全名。嵌入字段按源码写作 `reg`（`pci_resource.reg`、`page_chunk_node.reg`）。补 `len == 0` 与溢出的返回。
- 2026-12-13：从物理内存篇抽出独立短篇；划清与 buddy / `MM_COMMON` / `m_regions` 的边界。
