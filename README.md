# FF-PowerMeter

[![Release](https://img.shields.io/github/v/release/HHU-FutureFlow/FF-PowerMeter?label=Release)](https://github.com/HHU-FutureFlow/FF-PowerMeter/releases/latest)
[![License](https://img.shields.io/badge/License-PolyForm_Noncommercial_1.0.0-orange.svg)](LICENSE)
[![MCU](https://img.shields.io/badge/MCU-STM32F103C8T6-03234B.svg)](https://www.st.com/en/microcontrollers-microprocessors/stm32f103c8.html)
[![Host](https://img.shields.io/badge/Host-Windows_x64_%7C_Rust-DEA584.svg)](host-app/)
[![CI](https://img.shields.io/github/actions/workflow/status/HHU-FutureFlow/FF-PowerMeter/ci.yml?branch=main&label=CI)](.github/workflows/ci.yml)

高精度双向直流小功率计项目，由 **FutureFlow** 基于开源硬件参考方案重构软件架构并持续维护，包含 **STM32 嵌入式固件** 与 **原生 Rust Windows 桌面端上位机**。

[功能特性](#功能特性) · [快速开始](#快速开始) · [架构与目录](#架构与目录) · [从源码构建](#从源码构建) · [文档](#文档) · [致谢](#致谢) · [许可协议](#许可协议)

---

## 功能特性

### 嵌入式固件（STM32F103C8T6）

- **双向直流精密计量**：基于 `INA226` 与 `LM75BD`，实时采集电压、双向电流、功率、温度、等效负载及累计电量（`Ah` / `Wh`），支持过压 / 过流 / 过温告警。
- **四页彩屏仪表 UI**：适配 `1.47"` `320×172` IPS 屏（`ST7789V`），提供 **MAIN**（主读数）、**STATS**（会话统计）、**WAVE**（四通道实时示波器，双时基）、**SET**（设备快捷设置）四个页面。
- **流畅动效与可配置项**：内置定点指数缓动引擎（Astra 风格开机星空/地平线动画、页面切换过渡、滑动选择框与浮动提示），支持在上位机中按需开关各项动效及调节速度与停留时长。
- **掉电安全 OTA 与本地存储**：双区架构（Bootloader + App），搭配板载 `W25Q80` SPI NOR Flash 实现固件暂存校验升级、A/B 双扇区配置存储与 10 Hz 环形历史记录。
- **免驱 USB 通信**：通过 USB Full-Speed CDC 虚拟串口与上位机交互，支持实时遥测流、历史记录读取、参数配置与在线固件升级。

### 桌面端上位机（Windows x64 / Rust）

- **原生轻量架构**：基于 `Rust + Win32 + Direct2D + DirectWrite + WinHTTP` 构建，无 Electron 或 WebView2 依赖，单进程低内存占用，支持高分屏（Per-Monitor DPI Aware V2）与深/浅色主题切换。
- **五合一工作台**：
  - **实时监控**：仪表读数卡片、实时屏幕镜像与 HiDPI 多通道示波曲线。
  - **历史记录**：读取板载环形日志，支持分片下载、曲线/表格联合查看、检索筛选与导出 CSV/JSON。
  - **设备配置**：读写并校准分流电阻、增益/偏置、保护阈值、显示选项及开机/UI 动效配置。
  - **固件与更新**：支持本地或云端校验刷写固件 OTA，上位机自身支持 `qbsdiff` 二进制增量热更新，并可通过 `updateBaseUrl` 切换自定义镜像源。
  - **协议终端**：实时监视 USB CDC 帧收发、过滤数据流与手动发包调试。
- **原生富文本更新说明**：内置 DirectWrite 富文本渲染引擎，可直接展示 Release 的 HTML/Markdown 更新日志。

---

## 快速开始

### 1. 获取发布产物

前往 [GitHub Releases](https://github.com/HHU-FutureFlow/FF-PowerMeter/releases/latest) 下载最新版本：

| 产物 | 用途 |
| :--- | :--- |
| `FF-PowerMeter-<ver>-win-x64.exe` | Windows 安装包（NSIS） |
| `FF-PowerMeter-<ver>-win-x64-portable.exe` | Windows 免安装便携版 |
| `FF-PowerMeter-ota.bin` | 在线升级镜像（通过上位机 USB CDC OTA 刷写） |
| `FF-PowerMeter-full.bin` | 完整合并镜像（首次使用 ST-Link / SWD 烧录） |

> 完整哈希校验值见每次 Release 附带的 `SHA256SUMS.txt`。

### 2. 连接与使用

1. 为功率计接入 XT60 输入供电（或通过 SWD 供电；板载 3.3 V 电源由 XT60 输入降压产生）。
2. 使用 USB Type-C 数据线连接电脑，Windows 10/11 可免驱识别为虚拟串口。
3. 启动 `FF-PowerMeter` 上位机，选择对应串口即可开始实时监控、配置参数、导出日志或执行固件升级。

### 3. 设备端按键操作

- **KEY1**：短按切换页面（在 `SET` 页下移光标）；长按切换冻结/恢复显示（在 `SET` 页保存并返回 `MAIN`）。
- **KEY2**：短按切换当前页子项 / 波形通道 / 调整设置项；长按清零统计数据（在 `WAVE` 页切换时基，在 `SET` 页立即保存至 Flash）。
- **KEY1 + KEY2**：组合长按旋转屏幕 180° 并保存。

---

## 架构与目录

```mermaid
flowchart LR
    subgraph HW["功率计硬件"]
        SENSE["INA226 / LM75BD"]
        FLASH["W25Q80 Flash"]
        LCD["ST7789V 320×172"]
        MCU["STM32F103C8T6<br/>(Bootloader + App)"]
        SENSE --> MCU
        FLASH <--> MCU
        MCU --> LCD
    end

    subgraph PC["桌面端上位机 (Windows x64)"]
        HOST["FF-PowerMeter Native<br/>Rust / Win32 / Direct2D"]
    end

    MCU <-->|"USB Type-C (CDC)"| HOST
    HOST <-->|"WinHTTP (OTA / 增量更新)"| GH["GitHub Releases / 自定义镜像"]
```

```text
FF-PowerMeter/
├── firmware/               # STM32F103C8T6 嵌入式固件 (CMake / Ninja)
│   ├── App/                # 驱动、计量引擎、按键状态机、UI、动效与 USB 协议
│   ├── Bootloader/         # 掉电安全 OTA 引导程序
│   ├── Common/             # Flash 布局定义与 CRC 工具
│   ├── Core/               # 启动文件、时钟与主循环
│   ├── Drivers/            # STM32F1xx HAL / CMSIS (第三方库)
│   ├── Middlewares/        # STM32 USB Device CDC 协议栈 (第三方库)
│   ├── linker/             # 链接脚本
│   ├── tests/              # 主机端 C 单元测试
│   └── tools/              # 字库、Logo、打包与发布清单脚本
├── host-app/               # 原生 Rust Windows 桌面端上位机
│   ├── src/                # UI、Direct2D/DirectWrite 渲染、串口协议、OTA 与更新器
│   ├── scripts/            # Windows 发布打包与 NSIS 安装脚本
│   └── icons/              # 应用图标
├── scripts/                # 统一版本同步、Changelog 提取与发布索引脚本
├── docs/                   # 发版运维指南与设计文档
└── .github/workflows/      # CI 检查与自动化发布流水线
```

---

## 从源码构建

### 环境要求

- **固件端**：`arm-none-eabi-gcc`、`CMake`、`Ninja`、`Python 3`、`GCC`（主机端单元测试）
- **上位机端**：`Rust`（`1.80+`，Windows 目标工具链）、`NSIS`（仅构建安装包时需要）
- **发版辅助脚本**：`Node.js 24+`（或兼容的 LTS 版本）

### 构建与测试固件

```powershell
# 运行主机端 C 单元测试 (Linux/macOS 可使用 bash firmware/tests/run_all_tests.sh)
powershell -ExecutionPolicy Bypass -File firmware/tests/run_all_tests.ps1

# 编译 Release 固件并执行打包校验
cd firmware
cmake --preset Release
cmake --build --preset Release
```

输出镜像位于 `firmware/build/Release/`（`FF-PowerMeter-full.bin` 与 `FF-PowerMeter-ota.bin`）。

### 构建与测试上位机

```powershell
cd host-app
cargo test
cargo build --release --bin ff-powermeter --bin mkpatch
```

如需本地生成完整 Windows 发布包（便携版、NSIS 安装包、`latest.yml` 与 `host-manifest.json`）：

```powershell
node host-app/scripts/build-release.mjs
```

### 版本一致性检查

```powershell
node scripts/version.mjs check
node --test scripts/version.test.mjs
```

---

## 文档

- [发版与更新运维指南](docs/RELEASING.md)
- [更新日志（CHANGELOG）](CHANGELOG.md)
- [设计规范与历史计划](docs/superpowers/)

---

## 反馈与贡献

欢迎通过 [Issues](https://github.com/HHU-FutureFlow/FF-PowerMeter/issues) 提交问题报告与功能建议，或通过 Pull Request 参与改进。提交代码前请确保 CI 检查（版本校验、固件单元测试与构建、`cargo test`）全部通过。

---

## 致谢

感谢以下开源项目、硬件方案与工具链：

- **硬件参考**：[FRME 彩屏电流表 功率计 双XT60接口](https://oshwhub.com/frostautumn/frme-pm-01a-ky)（作者：`frostautumn`，立创开源硬件平台）
- **核心器件**：`STM32F103C8T6`（STMicroelectronics）、`INA226` / `LMR16006XDDCR`（Texas Instruments）、`LM75BD`（NXP）、`W25Q80`（Winbond）、`ST7789V`（Sitronix）
- **软件生态**：`STM32Cube_FW_F1`、`arm-none-eabi-gcc`、`CMake`、`Ninja`、`Rust`、`windows-rs`、`serialport`、`qbsdiff`、`NSIS`

---

## 许可协议

本项目由 **FutureFlow** 发布，采用 **[PolyForm Noncommercial License 1.0.0](LICENSE)** 许可协议：**允许非商业用途的使用、修改与分发，禁止任何商业用途。**

> **商业授权：** 如需将本项目用于任何商业用途，请联系 **FutureFlow** 获取单独授权。
>
> **第三方声明：** `firmware/Drivers/` 与 `firmware/Middlewares/` 目录下的 STMicroelectronics 官方 HAL/CMSIS 及 USB 协议栈文件保留其原有许可条款（详见各目录内的许可声明）。
