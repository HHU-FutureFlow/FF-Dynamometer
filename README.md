# FF-Dynamometer

[![License: MIT](https://img.shields.io/badge/License-MIT-blue.svg)](LICENSE)

高精度双向直流小功率计项目，由 **河海大学 FutureFlow 硬件团队（Hohai University FutureFlow Hardware Team）** 在开源硬件参考方案基础上进一步优化软件架构、固件 UI、掉电安全 OTA、历史记录与配套桌面端上位机并开源发布。

系统基于 **STM32F103C8T6 + INA226 + LM75BD + W25Q80 + ST7789V (320×172)**，包含双区嵌入式固件（4 KB Bootloader + 60 KB App）及配套 **Electron 桌面端上位机**。

---

## 目录结构

```text
FF-dynamometer/
├── firmware/                   # STM32F103C8T6 嵌入式固件（CMake / Ninja）
│   ├── App/                    # 应用层驱动、计量引擎、按键状态机、多页 UI、开机动画与 USB 协议
│   ├── Bootloader/             # 4 KB 掉电安全 OTA 引导程序
│   ├── Common/                 # Flash 分区布局 (fw_layout.h) 与 CRC16/CRC32 工具
│   ├── Core/                   # 启动文件、时钟配置、中断与主循环 (main.c)
│   ├── Drivers/ & Middlewares/ # STM32F1xx HAL / CMSIS 与 STM32 USB Device CDC 协议栈
│   ├── linker/                 # Bootloader / App 分区链接脚本
│   ├── tests/                  # 7 套主机端 C 单元测试 (GCC -Wall -Wextra -Werror)
│   └── tools/                  # 字库生成 (gen_fonts.py)、Logo 生成 (gen_logos.py) 与 <=64KB 打包 (pack_firmware.py)
├── host-app/                   # Electron 桌面端上位机
│   ├── electron/               # 主进程、preload、USB CDC 协议编解码、串口管理与 OTA 服务
│   ├── renderer/               # 工作台界面（深/浅色跟随系统）、HiDPI 示波器、ST7789V 预览
│   └── tests/                  # Node.js 协议与 OTA 端到端单元测试
├── docs/                       # 历史设计规范与开发计划文档
├── LICENSE                     # MIT 开源协议
└── README.md
```

---

## 硬件概览与引脚映射

| 子系统 | 芯片 / 器件 | MCU 引脚 | 说明 |
| :--- | :--- | :--- | :--- |
| **显示** | ST7789V (1.47" 320×172 IPS) | `PA2=BLK`, `PA3=CS`, `PA4=DC`, `PA5=RES`, `PA6=SDA`, `PA7=SCL` | 位翻转 SPI；`PA2` 经 P-MOS 低电平有效控制背光 (`TIM2_CH3` 1 kHz PWM) |
| **按键** | KEY1 / KEY2 | `PB0=KEY1`, `PB1=KEY2` | 低电平有效，外部 10 kΩ 上拉 + 内部上拉 |
| **测量** | INA226 (`0x40`) | `PB6=SCL`, `PB7=SDA` | `I2C1` 400 kHz；默认分流电阻 0.5 mΩ（5 W，1%），支持双向电流 |
| **测温** | LM75BD (`0x48`) | `PB6=SCL`, `PB7=SDA` | 与 INA226 共用 `I2C1`；11 位温度（0.125 °C/LSB） |
| **存储** | W25Q80 (1 MB SPI NOR) | `PB12=CS`, `PB13=SCK`, `PB14=MISO`, `PB15=MOSI` | `SPI2` 18 MHz；OTA 暂存 + 双扇区配置 + 环形历史日志 |
| **通信** | USB Type-C (Full-Speed CDC) | `PA11=DM`, `PA12=DP` | 免驱虚拟串口；启动时拉低 `PA12` 20 ms 触发重新枚举 |

> **硬件说明：** 3.3 V 电源由 XT60 输入经 `LMR16006XDDCR` 降压产生，使用 USB 通信时需确保 XT60 供电或 SWD 供电已接入。

---

## Flash 分区布局

| 存储器 | 地址范围 | 容量 | 用途 |
| :--- | :--- | :--- | :--- |
| 内部 Flash (64 KB) | `0x08000000 - 0x08000FFF` | 4 KB | Bootloader（4 × 1 KB 页） |
| 内部 Flash (64 KB) | `0x08001000 - 0x0800FFFF` | 60 KB | Application（60 × 1 KB 页，`SCB->VTOR = 0x08001000`） |
| W25Q80 (1 MB) | `0x000000 - 0x00EFFF` | 60 KB | OTA 固件暂存区（15 × 4 KB 扇区） |
| W25Q80 (1 MB) | `0x00F000 - 0x00FFFF` | 4 KB | OTA 控制头与状态机（CRC32） |
| W25Q80 (1 MB) | `0x010000 - 0x011FFF` | 8 KB | 双扇区 A/B 乒乓配置与校准参数（64 B 结构体，CRC32） |
| W25Q80 (1 MB) | `0x012000 - 0x0FFFFF` | 952 KB | 0.1 s (10 Hz) 环形历史日志（238 扇区，最多 60,928 条） |

---

## 固件特性 (v1.1.0)

### 4 页面 ST7789V 仪表 UI（320×172）

| 页面 | 说明 |
| :--- | :--- |
| **MAIN** | 三栏大数字 `U/V`、`I/A`、`P/W` + 方向 / USB / 日志状态块 + `VP%` 进度条 + 底部可切换信息（电量 / 峰值 / 等效负载）+ 温度与 `RUN`/`WARN`/`ERR`/`HOLD` 徽章 |
| **STATS** | 2×3 会话统计卡片：`V MAX`、`I MAX`、`P MAX`、`V MIN`、`P AVG`、`R LOAD`，以及运行时间、`Ah/Wh` 与 `TMAX` |
| **WAVE** | 120 点自动量程抗锯齿实时示波器，支持 `P/W`、`I/A`、`U/V`、`T/C` 四通道与 `12s`（10 Hz）/ `120s`（1 Hz）双时基切换 |
| **SET** | 设备端快捷设置：背光亮度（15/40/70/100%）、屏幕旋转（0°/180°）、反显开关、本地 Flash 日志启停、一键清零、保存退出 |

### 双按键交互映射（KEY1 = PB0，KEY2 = PB1）

| 当前页面 | KEY1 短按 | KEY1 长按 (≥0.7s) | KEY2 短按 | KEY2 长按 (≥0.7s) | KEY1+KEY2 组合长按 (≥1s) |
| :--- | :--- | :--- | :--- | :--- | :--- |
| **MAIN** | 切换到 STATS | 冻结/恢复显示 (HOLD) | 底部切换：电量 / 峰值 / 负载 | 清零统计与 Ah/Wh | 旋转屏幕 180° 并保存 |
| **STATS** | 切换到 WAVE | 冻结/恢复显示 (HOLD) | 冻结/恢复显示 (HOLD) | 清零统计与 Ah/Wh | 旋转屏幕 180° 并保存 |
| **WAVE** | 切换到 SET | 冻结/恢复显示 (HOLD) | 切换波形通道：P/I/U/T | 切换时基：12s/120s | 旋转屏幕 180° 并保存 |
| **SET** | 光标下移 | 保存修改并返回 MAIN | 调节当前项 / 触发清零 | 立即写入 W25Q80 | 旋转屏幕 180° 并保存 |

### 构建与单元测试

```powershell
cd firmware
# 1. 运行全部 7 套主机端单元测试
powershell -ExecutionPolicy Bypass -File tests/run_all_tests.ps1

# 2. 编译 Release 固件并执行 <= 64 KB 校验打包
cmake --preset Release
cmake --build --preset Release
```

输出镜像位于 `firmware/build/Release/`：
- `FF-dynamometer-full.bin`：完整合并镜像（Bootloader + App，ST-Link/SWD 首次烧录用）
- `FF-dynamometer-ota.bin`：≤ 60 KB 应用镜像（供上位机 USB CDC OTA 升级用）

当前资源占用（Release `-Os`）：
- **Bootloader**：Flash `1,668 / 4,096 B` (40.7%)，RAM `1,056 / 20,480 B` (5.2%)
- **Application**：Flash `52,224 / 61,440 B` (85.0%)，RAM `11,856 / 20,480 B` (57.9%)
- **Combined image**：`56,320 / 65,536 B`（`code+rodata = 53,892 B`）

---

## Electron 桌面端上位机

### 主要功能

- **实时监控**：仪表读数卡片（`U/V`、`I/A`、`P/W`、`VP%`、温度、等效负载、状态标志与 ST7789V 屏幕预览）+ 全高 HiDPI Canvas 多通道示波器（十字准星游标读数、独立归一化量程、通道开关、时间窗口、暂停、导出 CSV）
- **历史记录**：W25Q80 环形日志索引读取、分片批量下载、历史曲线与数据表分屏查看、检索筛选、导出 CSV/JSON、确认弹窗清空 Flash
- **参数配置**：64 字节双扇区 A/B CRC32 参数读写（分流电阻、增益/偏置校准、OVP/OCP/OTP 阈值、VP% 区间、背光/旋转/反显/BGR），支持未保存修改提示
- **固件升级 (OTA)**：拖放或浏览选择 `.bin` 镜像、自动校验 60 KB 上限与 IEEE CRC32、4 阶段进度与传输速率显示
- **协议调试**：USB CDC TX/RX Hex 帧监视器（`0xAA 0x55` 同步头 + `CRC-16/CCITT-FALSE`）、实时流过滤、手动发包、实体按键映射表
- **外观**：跟随系统深/浅色主题，支持侧栏切换并持久化到本地

### 启动与测试

```powershell
cd host-app
npm install
npm test      # 运行协议编解码与 OTA 流程单元测试
npm start     # 启动 Electron 桌面上位机
```

---

## 鸣谢（Acknowledgments）

本项目由 **河海大学 FutureFlow 硬件团队** 进一步优化、完善软件生态并开源，衷心感谢以下开源硬件项目、芯片/器件厂商及开源软件生态的支持：

### 开源硬件参考
- **[FRME 彩屏电流表 功率计 双XT60接口 - 立创开源硬件平台](https://oshwhub.com/frostautumn/frme-pm-01a-ky)**（原作者：`frostautumn`）—— 本项目的硬件设计参考来源与起点，感谢作者的无私开源！

### 核心硬件与器件
- **STMicroelectronics** — `STM32F103C8T6`（ARM Cortex-M3 主控 MCU）
- **Texas Instruments** — `INA226`（高精度双向电流/电压监控 IC）、`LMR16006XDDCR`（降压稳压 IC）
- **NXP Semiconductors** — `LM75BD`（I2C 数字温度传感器）
- **Winbond** — `W25Q80`（1 MB SPI NOR Flash 存储器）
- **Sitronix** — `ST7789V`（1.47" 320×172 IPS TFT LCD 驱动 IC）
- **其他关键器件** — `AO3401A` P-MOSFET（背光开关）、双 `XT60` 功率接口、0.5 mΩ (5 W, 1%) 分流电阻、USB Type-C 接口

### 软件依赖与工具链
- **固件端：** `STM32Cube_FW_F1 V1.8.7`（`STM32F1xx HAL Driver v1.1.10`、`CMSIS`、`STM32 USB Device Library`）、`arm-none-eabi-gcc`（Arm GNU Toolchain）、`CMake`、`Ninja`、`MinGW-w64 GCC`（主机端单元测试）
- **资源与打包脚本：** `Python 3`、`Pillow`（字库与开机 Logo 光栅化）、`NumPy`（Logo 图像处理与 RLE 编码）
- **上位机端：** `Electron` (`^35.0.0`)、`serialport` (`^12.0.0`)、`Node.js`

---

## 开源协议（License）

本项目（**河海大学 FutureFlow 硬件团队** 优化与新增的代码及文档）采用 **[MIT License](LICENSE)** 开源发布。

> **说明：** `firmware/Drivers/` 与 `firmware/Middlewares/` 目录下的 STMicroelectronics 官方 HAL/CMSIS 及 USB 协议栈文件保留其原有许可条款（详见各目录内的许可声明）。
