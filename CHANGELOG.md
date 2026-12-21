# Changelog

本文件记录 **FF-PowerMeter**（STM32F103C8T6 嵌入式固件 + Electron 桌面端上位机）的重要变更。

格式参考 [Keep a Changelog](https://keepachangelog.com/zh-CN/1.1.0/)，版本号遵循 [Semantic Versioning](https://semver.org/lang/zh-CN/)。

## [Unreleased]

### Changed
- 项目整体更名为 **FF-PowerMeter**（仓库 `HHU-FutureFlow/FF-PowerMeter`、固件产物 `FF-PowerMeter-{full,ota}.bin`、USB 产品字符串 `FF-PowerMeter`、上位机 `appId` 为 `edu.hhu.futureflow.ff-powermeter`、包名为 `ff-powermeter-host`），不再保留对 v1.1.1 及更早版本的兼容设计。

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

[Unreleased]: https://github.com/HHU-FutureFlow/FF-PowerMeter/compare/v1.1.1...HEAD
[1.1.1]: https://github.com/HHU-FutureFlow/FF-PowerMeter/compare/v1.1.0...v1.1.1
[1.1.0]: https://github.com/HHU-FutureFlow/FF-PowerMeter/releases/tag/v1.1.0
