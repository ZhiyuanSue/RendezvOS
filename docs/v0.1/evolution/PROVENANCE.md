# 第三方来源与许可（provenance）

记录 core 仓库中**非自研或需单独标注**的来源、上游许可与本仓库选用。  
与 [`LICENSE`](../../../LICENSE)、[`NOTICE`](../../../NOTICE)、[`Licenses/`](../../../Licenses/) 配套；**不是** full 现行技术契约。新增第三方或改选用时同步改本文件与对应源码头。

## 发布边界与主体许可

| 项 | 内容 |
|----|------|
| 范围 | **core 仓库**全部内容（不含仓库外的兼容层、servers、busybox 等） |
| 主体 | **Apache-2.0** — [`LICENSE`](../../../LICENSE) / [`Licenses/apache-2.0.txt`](../../../Licenses/apache-2.0.txt) |
| 第三方 | 见下表与 [`NOTICE`](../../../NOTICE)；可与主体不同许可共存 |
| 集成镜像 | 不强制与 core 同许可；演示镜像不当作「整树 Apache 产品」 |

## 第三方一览

### libfdt（经 U-Boot `scripts/dtc/libfdt/` / DTC）

| 本仓库文件 | 上游大致对应 | 说明 |
|------------|--------------|------|
| `include/modules/dtb/fdt.h` | `fdt.h` | 头结构 / tag / 版本尺寸宏 |
| `include/modules/dtb/libfdt.h` | `libfdt.h` | 错误码与头字段宏（已裁剪） |
| `modules/dtb/dtb.c` | 主要为 `fdt.c`、`fdt_ro.c` | walk/check；另含本仓库 `fdt_read_reg` 等 |

- **上游：** 双许可 `GPL-2.0-or-later OR BSD-2-Clause`（David Gibson；`fdt.h` 另有 Kim Phillips）。
- **本仓库选用：** **BSD-2-Clause**（[`Licenses/bsd-2-clause.txt`](../../../Licenses/bsd-2-clause.txt)）。文件头 SPDX + 上游版权行已保留。
- **同目录自研（Apache-2.0）：** `dev_tree` / `property` / `print_property` / `of` 及对应头——**不是** libfdt 拷贝。

### 其它

| 路径 | 许可 | 说明 |
|------|------|------|
| `.ycm_extra_conf.py` | Unlicense | 编辑器配置模板；不进运行时镜像。可保留或移出发布包。 |

ELF 头（`include/modules/elf/elf_*.h`）与常见 ELF ABI 布局相似，按规范自研处理，**不**登记为 Linux 衍生。

## 核验摘要（2026-12）

发宽松许可前做过全仓许可证字符串扫描，并与 U-Boot/DTC libfdt、Linux 热路径样本做相似度抽查：

- 需单独标注的衍生代码：**仅上表 libfdt 三文件**（已按 BSD-2 处理）。
- **未发现**未标注的 Linux/GPL 大段源码拷贝；构建产物上的许可证命中视为误报，不在源码发布面。

（过程产物与对照树已删除，不入库。）
