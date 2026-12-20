# FF-Dynamometer PM01A

基于 **STM32F103C8T6 + INA226 + LM75BD + W25Q80 + ST7789V (320×172)** 的高精度直流小功率计项目，包含嵌入式双区固件（4 KB Bootloader + 60 KB App）及配套 **Electron 桌面端上位机**（FF-Dynamometer Studio）。

---

## 目录结构

```text
FF-dynamometer/
├── firmware/                  # STM32F103C8T6 嵌入式固件（CubeMX / CMake / Ninja）
│   ├── App/                   # 应用层驱动、计量引擎、按键状态机、多页 UI 与 USB 协议
│   ├── Bootloader/            # 4 KB 掉电安全 OTA 引导程序
│   ├── Common/                # Flash 布局定义 (fw_layout.h) 与 CRC16/CRC32 工具
│   ├── Core/                  # 启动文件、时钟与主循环 (main.c)
│   ├── Drivers/ & Middlewares/# STM32 HAL 与 USB CDC 协议栈
│   ├── linker/                # Bootloader / App 分区链接脚本
│   ├── tests/                 # 7 套主机端 C 单元测试 (GCC -Wall -Wextra -Werror)
│   └── tools/                 # 字库生成 (gen_fonts.py) 与 <=64KB 固件打包 (pack_firmware.py)
├── host-app/                  # Electron 桌面端上位机 (FF-Dynamometer Studio)
│   ├── electron/              # 主进程、preload、USB CDC 协议、串口管理、OTA、虚拟模拟器
│   ├── renderer/              # 深色/浅色仪器级界面、HiDPI 多通道示波器、LCD 镜像组件
│   └── tests/                 # Node.js 协议与 OTA 端到端单元测试
├── docs/                      # 设计规范与开发计划文档
└── README.md
```

---

## 固件特性 (v1.1.0)

### 4 页面 ST7789V 仪表 UI（320×172）

| 页面 | 说明 |
| :--- | :--- |
| **MAIN** | FRME-PM-01A 经典三栏大数字 `U/V`、`I/A`、`P/W` + 方向/USB/告警/REC 状态块 + `VP%` 进度条 + 底部可切换信息（电量 / 峰值 / 等效负载）+ 温度与 `RUN`/`CAU`/`ERR`/`HLD` 徽章 |
| **STATS** | 2×3 会话统计卡片：`V MAX`、`I MAX`、`P MAX`、`V MIN`、`P AVG`、`R LOAD`，以及运行时间、`Ah/Wh` 与 `Tmax` |
| **WAVE** | 120 点自动量程实时示波器，支持 `P/W`、`I/A`、`U/V`、`T/C` 四通道与 `12s`（10 Hz）/ `120s`（1 Hz）双时基无缝切换 |
| **SET** | 设备端快捷设置：背光亮度（15/40/70/100%）、屏幕旋转（0°/180°）、反显开关、本地 Flash 日志启停、一键清零、保存退出 |

### 双按键交互映射（KEY1 = PB0，KEY2 = PB1）

| 当前页面 | KEY1 短按 | KEY1 长按 (≥0.7s) | KEY2 短按 | KEY2 长按 (≥0.7s) | KEY1+KEY2 组合长按 (≥1s) |
| :--- | :--- | :--- | :--- | :--- | :--- |
| **MAIN** | 切换到 STATS | 冻结/恢复显示 (HLD) | 底部切换：电量 / 峰值 / 负载 | 清零统计与 Ah/Wh | 旋转屏幕 180° 并保存 |
| **STATS** | 切换到 WAVE | 冻结/恢复显示 (HLD) | 冻结/恢复显示 (HLD) | 清零统计与 Ah/Wh | 旋转屏幕 180° 并保存 |
| **WAVE** | 切换到 SET | 冻结/恢复显示 (HLD) | 切换波形通道：P/I/U/T | 切换时基：12s/120s | 旋转屏幕 180° 并保存 |
| **SET** | 光标下移 | 保存修改并返回 MAIN | 调节当前项 / 触发清零 | 立即写入 W25Q80 | 旋转屏幕 180° 并保存 |

### 构建与主机端单元测试

```powershell
cd firmware
# 1. 运行全部 7 套主机端单元测试
powershell -ExecutionPolicy Bypass -File tests/run_all_tests.ps1

# 2. 编译 Release 固件并执行 <= 64 KB 校验打包
cmake --preset Release
cmake --build --preset Release
```

输出镜像位于 `firmware/build/Release/`：
- `FF-dynamometer-full.bin`：完整 64 KB 合并镜像（Bootloader + App，ST-Link/SWD 首次烧录用）
- `FF-dynamometer-ota.bin`：≤ 60 KB 应用镜像（供上位机 USB CDC OTA 升级用）

当前体积占用：
- Bootloader：`1,668 / 4,096 B` (40.7%)
- Application：`42,776 / 61,440 B` (69.6%)

---

## Electron 上位机 (FF-Dynamometer Studio)

### 功能亮点

- **实时监控**：大字号 `U/V`、`I/A`、`P/W` 指标卡、ST7789V 屏幕 1:1 实时镜像与按键状态同步、多通道 HiDPI Canvas 示波器（十字准星悬浮提示、通道开关、时间窗口、暂停、导出 CSV）
- **内置高保真虚拟设备**：无需连接硬件即可体验完整协议通信、波形切换（常规/脉冲/回馈/告警）、600 条模拟 Flash 日志、配置读写与 OTA 升级流程
- **历史记录**：读取板载 W25Q80 环形日志索引、分片批量下载、曲线回放、检索表格、导出 CSV/JSON、确认弹窗清空 Flash
- **设备配置**：读写 64 字节双扇区 A/B CRC32 配置（分流电阻、增益/偏置校准、OVP/OCP/OTP 阈值、VP% 区间、背光/旋转/反显/BGR）
- **OTA 固件升级**：拖放或选择 `.bin` 镜像、自动校验 60 KB 上限与 IEEE CRC32、分步进度与速率显示
- **协议调试 & 按键速查**：TX/RX Hex 帧实时监视器、高频流过滤、手动发送指令、内置双按键交互速查表
- **双主题切换**：默认深色精密仪器主题，支持一键切换浅色主题

### 启动与测试

```powershell
cd host-app
npm install
npm test      # 运行协议、模拟设备与 OTA 端到端单元测试
npm start     # 启动 Electron 桌面上位机
```
