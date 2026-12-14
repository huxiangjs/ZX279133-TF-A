# `contrib/` — upstream submodules intentionally removed

This directory is intentionally **empty** (apart from this file).

Upstream ARM Trusted Firmware (baseline tag `v2.16.0`,
<https://github.com/ARM-software/arm-trusted-firmware>) declares nine
submodules under `contrib/` in its `.gitmodules`. They were **removed** from
this repository (gitlinks + `.gitmodules` deleted) for two reasons:

1. **The `zx279133` platform build does not use any of them.** This tree
   builds a minimal EL3 monitor (BL31) for the ZTE ZX279133 SoC using the
   host cross toolchain and the system `dtc` (`device-tree-compiler`
   package). No contrib library (TPM, mbedTLS, EventLog, mcuboot, …) is
   referenced by the platform code or the build. Board-verified: the full
   build + boot chain works with `contrib/` empty.

2. **This repository is vendored as a submodule** of the
   `ZX279133-Bootloader` superproject, which itself may be embedded in other
   projects. Keeping the gitlinks would make `git submodule update
   --recursive` at any outer level attempt to fetch nine external
   repositories — unnecessary network dependencies, some hosted on
   `review.trustedfirmware.org` / `git.kernel.org`, which are slow or
   unreachable from some networks (e.g. mainland China). With the gitlinks
   gone, recursive submodule updates are a no-op here.

## Reference: the removed submodules

If a future platform genuinely needs one of these libraries, clone it
manually into `contrib/<name>` at the commit listed below (pinned by
upstream v2.16.0), or re-add it as a submodule:

| Path | Upstream URL | Pinned commit (v2.16.0) |
|---|---|---|
| `contrib/dtc` | <https://git.kernel.org/pub/scm/utils/dtc/dtc.git> | `8f48565e5cfedc74d3f7512f1e0188e9d85dc1de` |
| `contrib/libeventlog` | <https://review.trustedfirmware.org/shared/libEventLog> | `8e26457289dc2742f8cfc1c017b6054a1b249b7c` |
| `contrib/libtl` | <https://review.trustedfirmware.org/shared/transfer-list-library> | `25d25c59332a37795e0d35403087e7b38f40ab73` |
| `contrib/libtpm` | <https://review.trustedfirmware.org/shared/libTPM> | `591e2ed5633688d59123b92ed3c16c824a8bae50` |
| `contrib/mbed-tls` | <https://github.com/Mbed-TLS/mbedtls.git> | `068ff080b369adfac81509f9b57b2afabaf82dc5` |
| `contrib/mcuboot` | <https://github.com/mcu-tools/mcuboot.git> | `e19ad039b4864a2a49883c8279e4a24abbbcfe84` |
| `contrib/mv-ddr` | <https://github.com/MarvellEmbeddedProcessors/mv-ddr-marvell.git> | `7bcb9dc7ea7fa233bf96bd0350a4ec7c205e342e` |
| `contrib/qcbor` | <https://github.com/laurencelundblade/QCBOR.git> | `930708bb86481e88879eb1d87fd4d664f1d69503` |
| `contrib/zlib` | <https://github.com/madler/zlib.git> | `da607da739fa6047df13e66a2af6b8bec7c2a498` |

---

## 中文说明

本目录**有意保持为空**(除本文件外)。

上游 ARM Trusted Firmware(基线 tag `v2.16.0`)在 `contrib/` 下声明了九个
子模块。本仓库已将它们**移除**(删除 gitlink 与 `.gitmodules`),原因有二:

1. **`zx279133` 平台构建不使用其中任何一个。** 本树为 ZTE ZX279133 SoC
   构建最小化 EL3 monitor(BL31),使用宿主交叉工具链与系统 `dtc`
   (`device-tree-compiler` 包)。平台代码与构建不引用任何 contrib 库
   (TPM、mbedTLS、EventLog、mcuboot 等)。已板测验证:`contrib/` 为空时
   完整构建 + 启动链正常工作。

2. **本仓库作为子模块被 `ZX279133-Bootloader` 超级工程引用**,而该超级
   工程本身也可能被嵌入其他工程。若保留 gitlink,外层执行
   `git submodule update --recursive` 时会尝试拉取九个外部仓库——不必要
   的网络依赖,且部分托管在 `review.trustedfirmware.org` /
   `git.kernel.org`,从某些网络(如中国大陆)访问缓慢或不可达。移除
   gitlink 后,递归子模块更新在此处即为空操作。

若未来某平台确实需要其中某个库,请按上表手动 clone 到 `contrib/<name>`
(对应 v2.16.0 pinned commit),或重新添加为子模块。
