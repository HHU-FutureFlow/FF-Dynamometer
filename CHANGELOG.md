# Changelog

本文件记录 **FF-PowerMeter**（STM32F103C8T6 嵌入式固件 + 原生 Rust Windows 桌面端上位机）的重要变更。

格式参考 [Keep a Changelog](https://keepachangelog.com/zh-CN/1.1.0/)，版本号遵循 [Semantic Versioning](https://semver.org/lang/zh-CN/)。

## [Unreleased]

## [1.4.2] - 2026-12-24

### Added
- **固件与上位机**：新增无源蜂鸣器驱动（`PB10` / `TIM3`）与 7 种音效预设、3 档音量、分项报警开关，并新增 `USB_CMD_BUZZER_TEST (0x23)` 试听指令与欠压（`UVP`）/过功率（`OPP`）报警阈值。
- **上位机**：参数修改与保存新增固件版本一致性校验（`device_info.fw_version` 必须与上位机版本完全一致）；版本不匹配时锁定配置编辑控件、禁止 `CFG_SET` 写入（含协议终端手动发包）并在配置页顶部显示提示。

### Changed
- **固件存储优化**：`config_store` 升级为双 4 KB 扇区 × 64 槽位追加写模式（完全兼容 v1.4.1 单槽格式），跳过无变更重复写入与空白扇区擦除，并增加写后回读校验，将 Flash 擦写磨损降低约 64 倍。

### Fixed
- **固件**：`USB_CMD_CFG_SET` 保存配置成功后同步清除 `g_ui.cfg_dirty` 与 `USB_UI_META_CFG_DIRTY` 标志，避免板端仍显示 `*UNSAVED`。
- **上位机**：补齐 `CfgUvp` / `CfgOpp` 输入框修改时的未保存状态标记。

## [1.4.1] - 2026-12-22

### Added
- **上位机**：实时监控页面新增固件报警详情横幅与 `ERR` 标志徽章（汇总 `ERR_INA226`、`ERR_LM75`、`ERR_FLASH`、`OV`、`OC`、`OT` 等状态并显示 `flags` 十六进制值）。

### Changed
- **固件性能**：`st7789.c` 恢复展开内联的 SPI bit-bang 发送路径以提升刷屏速率。

### Fixed
- **固件**：恢复 HAL I2C1 驱动实现（`ina226.c`、`lm75bd.c`、`main.c`、`stm32f1xx_hal_msp.c`），并优化 LM75BD 读取失败时的快速重试逻辑。

## [1.4.0] - 2026-12-22

### Added
- **固件与上位机**：扩展 `GET_LIVE` 协议（在 33 字节兼容头后追加 27 字节 UI 与统计扩展负载），实时同步页面子状态、统计极值与 Toast 提示（`usb_proto` / `protocol.rs` / `app.rs` / `ui.rs`）。
- **上位机**：固件 OTA 更新完成后支持后台自动重连设备。

### Changed
- **固件体积与性能优化**：
  - 外设驱动改用 CMSIS 寄存器操作，并对字库与开机 Logo 资源进行 LZ 压缩
  - `meter_engine` 以 `udiv64_32` 替换 64 位除法运算
  - `ui_frme` 移除 `snprintf` 依赖并精简渲染路径；`usb_proto` 精简帧处理逻辑
  - CMake 编译启用 LTO、short enums 并禁用 unwind tables
- **开机动画**：恢复 Astra 前的 FutureFlow 开机动画，并将配置项简化为启用开关与停留延时两项（保留配置结构体 ABI 兼容）。
- **上位机性能**：降低 OTA 日志输出延迟与空闲时软件重绘开销。
- **许可协议**：由 **PolyForm Noncommercial License 1.0.0** 变更为更常见的 **CC BY-NC-SA 4.0**（署名-非商业性使用-相同方式共享 4.0 国际）。
- **CI/CD**：优化缓存策略、路径过滤并复用固件构建 Action。

### Fixed
- **固件**：SETUP 页面标题版本号改为从 `FW_VERSION_U32` 动态格式化；通过单次扫描线 blit 消除 SETUP 列表闪烁。
- **UI**：移除 MAIN、STATS 与 WAVE 页面上的青色角括号装饰。
- **上位机**：对齐 320×172 LCD 屏幕镜像与当前固件 UI 布局；修复标题栏最小化/最大化/关闭图标缩放尺寸问题。

## [1.3.2] - 2026-12-22

### Added
- **固件**：新增可配置的 Astra 开机与 UI 动效设置（`boot_anim_flags`、`ui_anim_flags`、`anim_speed`、`boot_anim_hold`），并补充对应配置与协议单元测试。
- **上位机**：在设备配置页新增开机与 UI 动效配置控件（开关各项动效、调节动画速度与开机停留时长）及协议编解码支持。

### Changed
- **上位机**：将连接状态标签移至顶部居中胶囊旁并统一样式。
- **文档与协议**：按主流软硬件开源项目风格重写 `README.md` 与 `docs/RELEASING.md`，更新历史设计文档说明；统一署名标识为 **FutureFlow**；许可协议变更为 **PolyForm Noncommercial License 1.0.0**（禁止商用）。

### Fixed
- **上位机**：修复串口下拉选中项透明度显示问题，并将 Win32/Shell/对话框调用延迟到 `RefCell` 借用之外执行。

## [1.3.1] - 2026-12-22

### Added
- **固件**：移植 Astra 风格 UI 动效：
  - 新增 Q8 定点指数缓动引擎（`ui_anim.h`）与裁剪高亮字符绘制原语，并补充 Q8 缓动单元测试
  - 开机动画新增星空与地平线幕布效果
  - 新增页面过渡、滑动列表选择框与浮动提示框动画
- **上位机**：
  - 启动时自动检查更新，发现新版本时弹出跳转提示窗口
  - 新增原生 DirectWrite 富文本渲染引擎（`richtext.rs`），支持原生渲染 HTML/Markdown 更新日志

### Changed
- **上位机**：加宽侧栏并整体优化界面布局；简化连接弹窗文案并调整跳过按钮位置。

### Fixed
- **上位机**：过滤并清洗 HTML 更新日志内容，并在发布清单 `firmware-manifest.json` 中填充更新说明。

## [1.3.0] - 2026-12-22

### Changed
- 上位机迁移至原生 Rust + Win32 + Direct2D + DirectWrite + WinHTTP 架构（无 Electron / 无 WebView2 / 无 Tokio 运行时）：
  - 单文件便携版约 `608 KB`（原 `311.8 MB`），NSIS 安装包约 `404 KB`（原 `108.4 MB`）
  - 单进程运行，高分屏（144 DPI）实测工作集约 `66 MB` / 私有内存约 `51 MB`，空闲 CPU 占 `0%`
  - 保留并增强五视图（实时监控、历史记录、设备配置、固件与更新、协议终端），支持深浅主题切换、弹簧物理过渡动画、平滑示波曲线与实时屏幕镜像
  - 上位机更新支持 `qbsdiff` 二进制增量补丁原地热替换；同时提供兼容 `v1.2.0` 自动更新器的 `latest.yml` 与迁移安装包（静默卸载旧版并自动迁移配置）
- 更新 CI/Release 工作流与 `scripts/version.mjs`，切换至 Cargo + NSIS 发布流程。

## [1.2.0] - 2026-12-22

### Breaking Changes
- **项目全面更名为 FF-PowerMeter**：仓库迁移至 `HHU-FutureFlow/FF-PowerMeter`，固件构建产物改为 `FF-PowerMeter-full.bin` / `FF-PowerMeter-ota.bin`，USB CDC 产品字符串改为 `FF-PowerMeter`，上位机 `appId` 改为 `edu.hhu.futureflow.ff-powermeter`、包名改为 `ff-powermeter-host`、Windows 安装包与便携版产物改为 `FF-PowerMeter-<ver>-win-x64*.exe`。
- **移除对 v1.1.1 及更早版本的兼容设计**：上位机串口自动识别规则移除旧名称 `ff-dynamometer`（仅保留 `/ff-powermeter|stm32/i`）；旧版 `FF-Dynamometer` Windows 用户无法通过自动更新原地覆盖升级，需手动卸载旧版并安装 `FF-PowerMeter v1.2.0`（同时因 `userData` 目录变更，自定义镜像源需重新配置为 `/HHU-FutureFlow/FF-PowerMeter/releases/latest/download`）。
- **提升 OTA 最低上位机版本门槛**：`release.config.json` 中 `minHostVersion` 由 `1.1.0` 提升至 `1.2.0`，旧版上位机（`v1.1.x`）将被拦截，必须先升级到 `FF-PowerMeter v1.2.0` 上位机后再执行固件 OTA；4 KB Bootloader 协议未变更，`minBootloaderVersion` 保持 `1.0.0`，已升级至新版上位机的设备仍可直接通过 USB CDC OTA 刷写 `v1.2.0` 固件。

### Changed
- 整合上位机应用更新与固件 OTA 面板到「固件与更新」视图，优化内联状态反馈与弹窗交互。
- 同步更新 CI/CD 工作流、发版脚本、单元测试及文档（含 `docs/superpowers/` 历史设计与计划文档）中的项目名与链接。

### Removed
- 清理早期遗留的 3 个 `STM32C051` 模板/工具链文件：`firmware/FF-PowerMeter.ioc`、`firmware/.mxproject`、`firmware/cmake/starm-clang.cmake`（当前工程为 `STM32F103C8T6` 双区 CMake 构建，默认使用 `gcc-arm-none-eabi.cmake`）。

## [1.1.1] - 2026-12-21

### Changed
- 升级上位机依赖：`electron` 35.7.5 → 45.8.2（修复多项 Electron 安全公告）、`serialport` 12.0.0 → 13.0.0、`electron-builder` 26.18.0 → 26.18.1、`electron-updater` 6.8.11 → 6.8.12，并清理冗余传递依赖
- `host-app/electron-builder.yml` 设置 `npmRebuild: false`，直接使用 `@serialport/bindings-cpp@13` 官方 N-API v8 预编译包（兼容 Electron 45 的 N-API v10，避开 `@electron/rebuild@4.2` 未识别 `prebuildify@6` 文件名触发 `node-gyp` 重编的问题）
- 升级 GitHub Actions 工作流至最新主版本（`actions/checkout@v7`、`actions/setup-node@v7`、`actions/upload-artifact@v7`、`actions/download-artifact@v8`、`softprops/action-gh-release@v3`），CI/Release Node.js 版本升级至 24
- 移除 CI 工作流的 `push` 触发，仅保留 `pull_request` 检查

## [1.1.0] - 2026-12-21

### Added
- 统一发版体系：`scripts/version.mjs`、`release.config.json`、跨平台 C 单元测试脚本 `firmware/tests/run_all_tests.sh` 及 `firmware/tools/gen_manifest.py`
- GitHub Actions CI（`ci.yml`）与 tag 触发的 Windows Release 工作流（`release.yml`，自动生成 `SHA256SUMS.txt`、更新日志与 `firmware-manifest.json`）
- 上位机 `electron-builder` Windows（NSIS + Portable）打包配置与 `electron-updater` 自动更新（支持 Portable 降级外链下载及自定义 `updateBaseUrl` 镜像源）
- 上位机连机后的功率计固件云端更新检测（校验大小 ≤ 60 KB、SHA256、IEEE CRC32 与 Bootloader/上位机兼容性后预填 OTA 面板）
- 更新设置弹窗、侧栏更新状态卡与固件更新横幅提示，发版流程文档 `docs/RELEASING.md`
- 固件新增开机动画禁用选项及 SETUP 页面开关
- 上位机参数配置页新增禁用开机动画设置项
- 固件新增基于 Bahnschrift 字库与 °/Ω 字形的 baseline 对齐显示
- 添加 MIT 开源许可、硬件鸣谢与标准化文档

### Changed
- 重构上位机侧栏布局与过渡动画，优化 OTA 界面布局与进度反馈
- 精简 ST7789V 界面层级、标签与启动画面
- 移除上位机内置模拟客户端与冗余串口辅助代码

### Fixed
- 清理固件死代码并统一头文件与注释规范

[Unreleased]: https://github.com/HHU-FutureFlow/FF-PowerMeter/compare/v1.4.2...HEAD
[1.4.2]: https://github.com/HHU-FutureFlow/FF-PowerMeter/compare/v1.4.1...v1.4.2
[1.4.1]: https://github.com/HHU-FutureFlow/FF-PowerMeter/compare/v1.4.0...v1.4.1
[1.4.0]: https://github.com/HHU-FutureFlow/FF-PowerMeter/compare/v1.3.2...v1.4.0
[1.3.2]: https://github.com/HHU-FutureFlow/FF-PowerMeter/compare/v1.3.1...v1.3.2
[1.3.1]: https://github.com/HHU-FutureFlow/FF-PowerMeter/compare/v1.3.0...v1.3.1
[1.3.0]: https://github.com/HHU-FutureFlow/FF-PowerMeter/compare/v1.2.0...v1.3.0
[1.2.0]: https://github.com/HHU-FutureFlow/FF-PowerMeter/compare/v1.1.1...v1.2.0
[1.1.1]: https://github.com/HHU-FutureFlow/FF-PowerMeter/compare/v1.1.0...v1.1.1
[1.1.0]: https://github.com/HHU-FutureFlow/FF-PowerMeter/releases/tag/v1.1.0
