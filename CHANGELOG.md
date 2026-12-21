# Changelog

本文件记录 **FF-Dynamometer**（STM32F103C8T6 嵌入式固件 + Electron 桌面端上位机）的重要变更。

格式参考 [Keep a Changelog](https://keepachangelog.com/zh-CN/1.1.0/)，版本号遵循 [Semantic Versioning](https://semver.org/lang/zh-CN/)。

## [Unreleased]

### Added
- 统一发版体系：`scripts/version.mjs`、`release.config.json`、跨平台 C 单元测试脚本 `firmware/tests/run_all_tests.sh` 及 `firmware/tools/gen_manifest.py`
- GitHub Actions CI（`ci.yml`）与 tag 触发的多平台 Release 工作流（`release.yml`，覆盖 Windows / macOS arm64 & x64 / Linux，自动生成 `SHA256SUMS.txt`、更新日志与 `firmware-manifest.json`）
- 上位机 `electron-builder` 打包配置与 `electron-updater` 自动更新（支持未签名 macOS / Portable / deb 降级外链下载及自定义 `updateBaseUrl` 镜像源）
- 上位机连机后的功率计固件云端更新检测（校验大小 ≤ 60 KB、SHA256、IEEE CRC32 与 Bootloader/上位机兼容性后预填 OTA 面板）
- 更新设置弹窗、侧栏更新状态卡与固件更新横幅提示，发版流程文档 `docs/RELEASING.md`

## [1.1.0] - 2026-12-21

### Added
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

[Unreleased]: https://github.com/HHU-FutureFlow/FF-Dynamometer/compare/v1.1.0...HEAD
[1.1.0]: https://github.com/HHU-FutureFlow/FF-Dynamometer/releases/tag/v1.1.0
