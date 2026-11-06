# 更新日志

本项目的所有重要变更都记录在此文件中。

## 发布说明

**v2.0.2**

- 新增符号内任意指令位置 intercept：`shadowhook_intercept_sym_addr_offset()` 和 `shadowhook_intercept_sym_offset()`，下钩前做指令边界校验（新增错误码 `46 - Invalid instruction offset in symbol`）。
- 新增 `shadowhook_init_2()`，带 `nothing_fd` 参数（原有 `shadowhook_init()` 保持 ABI 兼容，仍从磁盘加载），Java 层新增 `ConfigBuilder.setNothingFd()`：通过 `android_dlopen_ext` 从 memfd 加载 `libshadowhook_nothing.so`，不再从磁盘读取。
- 强化符号偏移 intercept：校验完整指令、A32/Thumb 模式、BLX 与原始代码字节；校验按名偏移 0 并保留 pending errno；关闭 memfd nothing 句柄并传递 linker monitor 可用性。
- 修复：从上游移植 `xdl_dsym()` 的非片段 NOTYPE 后缀兜底。
- 修复：linker 初始化失败不再导致整体初始化失败（提升在更新版本 Android 上的兼容性）。
- 修复：使用 `pthread_once` 保证初始化线程安全。
- 修复：从 xDL dev 移植路径匹配与 IFUNC 初始化竞态修复。
- 新增 arm64 与 thumb 的 intercept-by-symbol-offset systest 覆盖。
- 新增 CI：GitHub Actions 构建工作流，支持手动触发。
