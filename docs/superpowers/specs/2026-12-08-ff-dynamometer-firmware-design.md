# FF-Dynamometer (`FRME-PM-01A_2`) Firmware Design Specification

**Date:** 2026-12-08  
**Target MCU:** `STM32F103C8T6` (ARM Cortex-M3, LQFP48, 64 KB Flash, 20 KB SRAM, 8 MHz HSE)  
**Toolchain:** CMake + Ninja + `arm-none-eabi-gcc` + `STM32Cube_FW_F1_V1.8.7`  
**Reference Project:** `FRME-PM-01A` (`https://oshwhub.com/frostautumn/frme-pm-01a-ky`)  
**Hardware Source:** `ProPrj_FRME 彩屏电流表 功率计 双XT60接口_2026-12-07.epro2`

---

## 1. Intent, Goals, and Constraints

### 1.1 Intent & Why
Build complete, production-ready firmware for a modified `FRME-PM-01A` inline XT60 bidirectional DC power meter (`FRME-PM-01A_2`). The firmware must faithfully reproduce the original device's visual UI on a larger `1.47"` `320×172` IPS display while supporting the modified hardware (0.5 mΩ shunt, `LM75BD` temperature sensor, `W25Q80` 1 MB SPI NOR Flash, and Type-C USB communication).

### 1.2 Goals
- **64 KB Flash Budget:** Complete system (`Bootloader + Application`) strictly fits within **64 KB (`65,536 bytes`)** of internal Flash, verified at build time.
- **Original-Style UI (`320×172` ST7789V):** Reproduce the `FRME-PM-01A` layout (capsule badges `U/V`, `I/A`, `P/W`, 3 large numeric readouts with `NULL` under 10 mA, right-side direction/alert/status tiles, and bottom status bar with `VP`, temperature color coding, and `RUN`/`CAU`/`ERR` badge) using partial dirty-rectangle updates.
- **USB Connectivity:** Native USB Full-Speed CDC (Virtual COM Port) on `PA11`/`PA12` so Windows 10/11 recognizes the device driver-free and a future PC host can stream live telemetry, download historical logs, update calibration/settings, and upload OTA firmware.
- **W25Q80 OTA & 0.1 s Circular Logging:** Partition the 1 MB `W25Q80` into a power-fail-safe OTA staging slot, ping-pong configuration/calibration storage, and a ~952 KB circular history buffer recording every `0.1 s` (10 Hz) with dynamic sector overwrite.
- **Git Discipline:** Regular, clean incremental commits as modules and milestones are implemented and verified.

### 1.3 Non-Goals & Anti-Goals
- **Non-Goals:**
  - PC host software development (deferred per user request; only the device-side USB CDC protocol and firmware are in scope).
  - `KEY1` (`PB0`) and `KEY2` (`PB1`) interactive menus or button-driven UI navigation (user explicitly asked to leave buttons unused for now; GPIOs will be initialized safely as pull-up inputs).
  - Humidity measurement (original `SHT30` was replaced with `LM75BD`, which only measures temperature).
- **Anti-Goals:**
  - Single-image in-place IAP self-flashing without a bootloader (risks bricking on mid-erase power loss).
  - Heavy GUI frameworks (e.g., LVGL) that jeopardize the 64 KB Flash / 20 KB RAM budget.
  - Blocking `W25Q80` 4 KB sector erases inside the display/USB loop that freeze telemetry or drop USB SOF/packets.

---

## 2. Hardware Architecture & Pin Mapping (Verified from EDA Netlist)

> **Important Repo Migration:** The existing repository template (`FF-dynamometer.ioc`, `CMakeLists.txt`, `Drivers/STM32C0xx_HAL_Driver`) was mistakenly initialized for `STM32C051C8T6` (which has no USB peripheral and an incompatible LQFP48 power pinout). Implementation will migrate the CMake build, startup, linker scripts, and `Drivers/` to **`STM32F103C8T6`** using `STM32Cube_FW_F1_V1.8.7`.

### 2.1 Clock & System Configuration
- **HSE:** `8 MHz` crystal (`X1`) on `PD0`/`PD1` -> PLL × 9 -> **`72 MHz` SYSCLK**
- **Buses:** `AHB = 72 MHz`, `APB1 = 36 MHz`, `APB2 = 72 MHz`, `USBCLK = 72 MHz / 1.5 = 48 MHz`
- **Debug:** SWD (`PA13=SWDIO`, `PA14=SWCLK`), JTAG disabled via AFIO remap (`SWJ_CFG = 010`)
- **Boot:** `BOOT0` (10 kΩ PD), `PB2/BOOT1` (10 kΩ PD)

### 2.2 Pin Assignment Table

| Subsystem | Signal | MCU Pin | LQFP48 | Electrical / Notes |
|---|---|---|---|---|
| **ST7789V LCD** (`PMCN1`) | `BLK` | `PA2` | 12 | `PMR3` (1 kΩ) -> `FQ1` (`AO3401A` P-MOS), **active-LOW** (`TIM2_CH3` inverted PWM or GPIO) |
| | `CS` | `PA3` | 13 | Via `TXR1` (0 Ω), active-LOW |
| | `DC` | `PA4` | 14 | `0 = Cmd`, `1 = Data` |
| | `RES` | `PA5` | 15 | Active-LOW hardware reset |
| | `SPI_SDA` | `PA6` | 16 | Swapped vs HW SPI1 -> **fast GPIO `BSRR`/`BRR` bit-bang MOSI** |
| | `SPI_SCL` | `PA7` | 17 | Swapped vs HW SPI1 -> **fast GPIO `BSRR`/`BRR` bit-bang SCK** |
| **Buttons** (Unused) | `KEY1` | `PB0` | 18 | Active-LOW, 10 kΩ pull-up `R1`; init as Input Floating/PU, ignored |
| | `KEY2` | `PB1` | 19 | Active-LOW, 10 kΩ pull-up `R2`; init as Input Floating/PU, ignored |
| **USB Type-C** (`USBC1`) | `USB_DM` | `PA11` | 32 | USB FS D- |
| | `USB_DP` | `PA12` | 33 | USB FS D+ (**HW note:** no external 1.5 kΩ pull-up on schematic; see §2.3) |
| **Sensors** (`I2C1`) | `SCL` | `PB6` | 42 | 4.7 kΩ pull-up `INAR2`, 400 kHz Fast Mode |
| | `SDA` | `PB7` | 43 | 4.7 kΩ pull-up `INAR3` |
| - `INA226` (`INAU1`) | Addr `0x40` | `PB6/PB7` | — | `A0=GND, A1=GND`; `R3 = 0.5 mΩ` (5 W, 1%), bidirectional `VIN <-> VOUT` |
| - `LM75BD` (`U1`) | Addr `0x48` | `PB6/PB7` | — | `A0=A1=A2=GND`; 11-bit temp (`0.125 °C/LSB`) |
| **SPI Flash** (`W25Q80`) | `FLASH_CS` | `PB12` | 25 | GPIO output, active-LOW |
| (`SPI2`, `APB1=36MHz`) | `SPI2_SCK` | `PB13` | 26 | HW `SPI2` AF_PP (`18 MHz`, prescaler `/2`) |
| | `SPI2_MISO` | `PB14` | 27 | HW `SPI2` Input |
| | `SPI2_MOSI` | `PB15` | 28 | HW `SPI2` AF_PP |

### 2.3 Hardware Caveats (Documented for Bring-Up)
1. **USB D+ Pull-Up:** Genuine `STM32F103C8T6` requires an external `1.5 kΩ` pull-up from `PA12` (`D+`) to `3V3` to signal Full-Speed attachment. Firmware will pulse `PA12` LOW for 20 ms at startup before enabling `USB` so host re-enumeration triggers reliably when the pull-up is present (or on F103-compatible clones with internal pull-up).
2. **USB Power:** `TypeC_5V` on `USBC1` only drives `LED2` via `R9`; `3V3` is generated from `VIN` (`XT60`) via `DCU1` (`LMR16006XDDCR`). Therefore XT60 input power (≥ 4.5 V) or SWD `3V3` must be present when using USB.

---

## 3. Selected Approach & Memory Architecture

### 3.1 Dual-Region Architecture (`4 KB Bootloader + 60 KB App`)
Chosen over single-image SRAM IAP (brick-prone on power loss) and LVGL (exceeds 64 KB Flash / 20 KB RAM).

```
Internal Flash (64 KB = 64 × 1 KB pages, 0x08000000 - 0x0800FFFF)
├── [0x08000000 - 0x08000FFF]  4 KB   Bootloader (Pages 0..3)
└── [0x08001000 - 0x0800FFFF]  60 KB  Application (Pages 4..63, SCB->VTOR = 0x08001000)

External W25Q80 SPI NOR Flash (1024 KB = 256 × 4 KB sectors, 0x000000 - 0x0FFFFF)
├── [0x000000 - 0x00EFFF]  60 KB   (15 sectors)  OTA App Binary Staging Slot
├── [0x00F000 - 0x00FFFF]  4 KB    (1 sector)    OTA Control Header
├── [0x010000 - 0x011FFF]  8 KB    (2 sectors)   Ping-Pong Config & Calibration (A/B)
└── [0x012000 - 0x0FFFFF]  952 KB  (238 sectors) 0.1 s Circular History Log
```

### 3.2 Build Artifacts & Size Enforcement
CMake builds two targets (`bootloader.elf/.bin` and `app.elf/.bin`) plus a post-build Python step that:
1. Asserts `sizeof(bootloader.bin) <= 4096` and `sizeof(app.bin) <= 61440`.
2. Produces `FF-dynamometer-full.bin` (Bootloader padded to 4096 bytes + App) ≤ 65,536 bytes for initial SWD flashing.
3. Produces `FF-dynamometer-ota.bin` (raw `app.bin` + optional trailer/CRC info) for USB OTA upload.

**Estimated Flash Budget:**
- Bootloader (register-level/CMSIS + SPI2 + Flash IAP + CRC32): **~2.0–2.8 KB** (limit 4 KB)
- Application (LL/minimal HAL + ST USB CDC + bit-bang ST7789 + INA226 + LM75 + W25Q80 logger + FRME UI + fonts): **~26–38 KB** (limit 60 KB)
- Combined image target: **~30–41 KB** (comfortable headroom under 64 KB).

---

## 4. Detailed Subsystem Design

### 4.1 Bootloader & Power-Fail-Safe OTA (`0x08000000`)
- **Minimal Footprint:** Pure CMSIS + direct register access (RCC HSI/HSE-free or 8 MHz default HSI is fine for SPI2/Flash, CRC32 software table or nibble-based CRC32, SPI2 W25Q80 read, Flash unlock/erase/program).
- **OTA Control Header (`0x00F000` in W25Q80, 32 bytes):**
  - `uint32_t magic` (`0x4F544131` = `"OTA1"`)
  - `uint32_t version`
  - `uint32_t image_size` (`1 .. 61440`)
  - `uint32_t image_crc32` (standard IEEE 802.3 CRC-32)
  - `uint32_t state` (`0xFFFFFFFF` erased, `0x53544147` = `STAGED`, `0x444F4E45` = `DONE`, `0x4641494C` = `FAIL`)
  - `uint32_t header_crc32`
- **Boot Flow:**
  1. Init `SPI2` (`PB12..PB15`). Read OTA header at `0x00F000`.
  2. If `header_crc32` is valid AND `state == STAGED` AND `1 <= image_size <= 61440`:
     - Stream-verify `image_size` bytes from `W25Q80 @ 0x000000` against `image_crc32`.
     - If CRC fails: mark header `FAIL` (or erase header) and boot existing App (if valid).
     - If CRC passes: unlock internal Flash, erase pages 4..63 (`0x08001000..` up to `image_size` rounded to 1 KB), copy from `W25Q80 @ 0x000000` in 256-byte RAM chunks via half-word writes, and read-back verify against `image_crc32`.
     - Once verified: update `W25Q80` OTA header `state = DONE` (clear bit-programming or erase & rewrite `DONE`).
     - *(Power-loss safety: if power drops during internal Flash copy, header stays `STAGED`, so next power-on retries automatically!)*
  3. Validate App reset vector at `0x08001000` (check initial MSP in `[0x20000000, 0x20005000]` and reset handler in `[0x08001000, 0x0800FFFF]`). If valid, de-init `SPI2`, set `__set_MSP()`, set `SCB->VTOR = 0x08001000`, and jump to App. Otherwise spin/blink backlight or hold in safe loop.

### 4.2 Measurement & Accumulation Engine (`10 ms` / `100 ms`)
- **INA226 Configuration (`0x40`):**
  - `Config (0x00)`: Continuous Shunt & Bus (`MODE = 111`), `VBUSCT = 1.1 ms`, `VSHCT = 1.1 ms`, `AVG = 4` (`0x4327` -> conversion pair every `~8.8 ms`), polled at `10 ms` (`100 Hz`) and reported/logged at `100 ms` (`10 Hz`) filtered average.
  - **Polarity (verified from PCB `PAD_NET`):** `IN+` (pin 10) connects to `VIN` (`XTI`), `IN-` (pin 9) connects to `VOUT` (`XTO`). Therefore `Shunt Voltage > 0` indicates forward flow `VIN -> VOUT` (`>>>`), and `Shunt Voltage < 0` indicates reverse flow `VOUT -> VIN` (`<<<`).
  - **Calibration:** `R_shunt = 0.5 mΩ`, `Shunt Voltage` (`0x01`) is `2.5 µV/LSB` (`±81.92 mV` = `±163.84 A`), `Bus Voltage` (`0x02`) is `1.25 mV/LSB` (`0 .. 40.96 V`). Firmware reads raw `0x01` & `0x02` and applies configurable `int64_t` fixed-point calibration (`shunt_uohm`, `v_gain_ppm`, `v_offset_mv`, `i_gain_ppm`, `i_offset_ma`) to compute `voltage_mv` (`uint16_t`) and signed `current_ma` (`int32_t`). Signed `power_mw = (int32_t)(((int64_t)voltage_mv * current_ma) / 1000)`.
  - **Deadband (`NULL` rule) & Accumulation (*Builder-checked call*):** When `|current_ma| < 10`, UI displays `NULL` for `I/A` and `P/W`, direction tile is blank, and `mAh`/`mWh` do not integrate noise. When `|current_ma| >= 10`, `mAh` and `mWh` integrate total absolute throughput (`|I|`, `|P|`) at `100 Hz` (`mAh` and `mWh` unsigned `uint32_t`), while USB live telemetry and `W25Q80` history logs preserve signed `current_ma` (and signed `power_mw` on USB).
- **LM75BD (`0x48`):**
  - Read `0x00` (2 bytes) every `500 ms` -> `int16_t temp_01c = ((raw >> 5) * 125) / 100` (0.1 °C units).
- **Alert & Status State Machine (*Builder-checked call*, aligned with `FRME-PM-01A` manual & photos):**
  - **Caution (`CAU` amber, Tile 2 = `!`, auto-clears with hysteresis):**
    - `OV` (`voltage_mv >= ovp_mv`, default `34000 mV`, hysteresis `500 mV`)
    - `OC` (`|current_ma| >= ocp_ma`, default `30000 mA` rated limit, hysteresis `500 mA`)
    - `OT` (`temp_01c >= otp_01c`, default `600` = `60.0 °C`, hysteresis `20` = `2.0 °C`)
    - If multiple caution limits exceed simultaneously, Tile 3 badge priority is `OC` > `OV` > `OT` (and bitmask in USB `status_flags` reports all active flags independently).
  - **Error (`ERR` red, Tile 2 = `!`):** Triggered if `INA226` or `LM75BD` I2C transaction fails consecutively (≥ 3 retries) OR hard absolute maximums are exceeded (`voltage_mv > 36000`, `|current_ma| > 80000`, or `temp_01c > 800`).
  - **Normal (`RUN` green):** No caution, error, or hard limit active.

### 4.3 W25Q80 Ping-Pong Config & 0.1 s Circular History Logger
- **Config (`0x010000` & `0x011000`, A/B ping-pong, exact 64-byte packed struct):**
  ```c
  typedef struct __attribute__((packed)) {
      uint32_t magic;         // 0x43464731 ("CFG1")
      uint32_t seq;           // Monotonic write counter
      uint32_t shunt_uohm;    // Default: 500 (0.5 mOhm)
      uint32_t v_gain_ppm;    // Default: 1000000
      int32_t  v_offset_mv;   // Default: 0
      uint32_t i_gain_ppm;    // Default: 1000000
      int32_t  i_offset_ma;   // Default: 0
      uint32_t ovp_mv;        // Default: 34000 (34.0 V caution)
      uint32_t ocp_ma;        // Default: 30000 (30.0 A rated caution)
      int16_t  otp_01c;       // Default: 600 (60.0 C caution)
      uint16_t vp_min_mv;     // Default: 10000 (10.0 V -> 0%)
      uint16_t vp_max_mv;     // Default: 29200 (29.2 V -> 100%)
      uint8_t  backlight_pct; // Default: 100 (10..100%)
      uint8_t  lcd_rotation;  // Default: 0 (0=MADCTL 0x60, 1=0xA0 180-deg flip)
      uint8_t  lcd_invert;    // Default: 1 (1=INVON 0x21 for IPS, 0=INVOFF 0x20)
      uint8_t  lcd_bgr;       // Default: 0 (0=RGB, 1=BGR MADCTL bit3)
      uint8_t  reserved[14];  // Zero-padded to 64 bytes
      uint32_t crc32;         // IEEE 802.3 CRC32 over bytes 0..59
  } DeviceConfig_t; // Exact 64 bytes
  ```
  - Updates write to the older/lower-seq sector after erasing it, so one valid copy always survives power loss.
- **0.1 s History Ring Buffer (`0x012000 - 0x0FFFFF`, 238 sectors × 4 KB = 952 KB):**
  - **Record Format (16 bytes, exact divisor of 256-byte Flash page -> 16 records/page, 256 records/sector):**
    ```c
    typedef struct __attribute__((packed)) {
        uint32_t seq;         // Monotonic sequence (0xFFFFFFFF = erased)
        uint32_t uptime_100ms;// 0.1s tick since boot
        int32_t  current_ma;  // Signed mA (bidirectional)
        uint16_t voltage_mv;  // Bus voltage in mV
        int16_t  temp_01c;    // LM75BD temp in 0.1°C
    } HistRecord_t; // 16 bytes -> 60,928 records = ~101.5 min @ 10 Hz
    ```
  - **Boot Recovery:** Read only the first 4 bytes (`seq`) of each of the 238 sectors (~1 ms total). Find the sector with the largest valid `seq != 0xFFFFFFFF` (handling wrap-around if needed via `seq` comparison), then binary-search its 256 slots to find the next empty `0xFFFFFFFF` slot.
  - **Dynamic Overwrite (`动态覆写`) & Non-Blocking Pacing:**
    - Every `0.1 s`, push one `HistRecord_t` into a 16-entry (`256 B`) RAM page buffer (plus a small 32-entry overflow ring in RAM in case a sector erase is in progress).
    - When crossing into a new 4 KB sector (`slot == 0`), issue `Sector Erase (0x20)` **once** and poll `WIP` bit non-blockingly in the main loop (typical W25Q80 4 KB erase is `45 ms`–`200 ms`, which never stalls USB interrupts or sensor sampling; the 32-entry RAM overflow FIFO absorbs up to `3.2 s` of 10 Hz samples while erase finishes!).
    - Flush full 256-byte pages (`Page Program 0x02`, < 1 ms) every `1.6 s` (or immediately on USB `LOG_READ` flush command).

### 4.4 Display Driver & Original-Style UI (`320×172` ST7789V)
- **ST7789V Driver (`PA2..PA7`):**
  - Landscape `320×172` (*Builder-checked default*): `lcd_rotation = 0` uses `MADCTL = 0x60` (and `lcd_rotation = 1` uses `0xA0`), `rowstart = 34`, `colstart = 0`, `INVON (0x21)` (`lcd_invert = 1`), `RGB` subpixel order (`lcd_bgr = 0`). All three panel flags are persisted in `DeviceConfig_t` and adjustable at runtime via `CFG_SET` without reflashing.
  - Fast GPIO bit-bang SPI using `GPIOA->BSRR` / `BRR` with inline 8-bit loop (~14–16 MHz SCK at 72 MHz CPU).
  - Direct glyph-strip / solid-rect partial dirty-rect rendering using < 2 KB SRAM (keeps RAM plentiful for USB + Flash).
- **Visual Layout (`320×172`, faithful to `FRME-PM-01A`):**
  ```
  ┌──────────────────────────────────────────────────────────────────┐ y=0
  │  ┌────────┐                                        ┌──────────┐  │
  │  │  U/V   │   23.517   (Orange-bordered capsule)   │   >>>    │  │ Row 1 (y=6..44)
  │  └────────┘                                        └──────────┘  │
  │  ┌────────┐                                        ┌──────────┐  │
  │  │  I/A   │   12.345   (Green-bordered capsule)    │   USB    │  │ Row 2 (y=48..86)
  │  └────────┘     (or NULL when |I| < 10 mA)         └──────────┘  │
  │  ┌────────┐                                        ┌──────────┐  │
  │  │  P/W   │   290.32   (Blue-bordered capsule)     │   REC    │  │ Row 3 (y=90..128)
  │  └────────┘     (or NULL; auto XXX.XX / XXXX.X)    └──────────┘  │
  ├─────────────────┬───────────────────────┬──────────┬─────────────┤ y=134
  │   VP > 069%     │     1.23Ah  28.4Wh    │   31 °C  │     RUN     │ Bottom Bar (y=136..170)
  └─────────────────┴───────────────────────┴──────────┴─────────────┘
  ```
  - **Numeric Display:** `U/V`, `I/A`, and `P/W` display unsigned magnitudes (`|I|`, `|P|`) matching the original `FRME-PM-01A`; current flow direction is shown exclusively by Tile 1 (`>>>` forward / `<<<` reverse / blank when `NULL`). `P/W` auto-formats `XXX.XX` below `1000 W` and `XXXX.X` at `>= 1000 W`.
  - **Capsules & Colors:** Dark slate/navy fill (`#0D1B2A` / `#000000`) with rounded borders: `U/V` orange (`#FF9800`), `I/A` green (`#2EE66B`), `P/W` blue (`#3B9EFF`), right tiles steel-blue (`#5C85B8` border, `#1C3454` fill).
  - **Right-Side Tiles (3 rounded squares, `54×36` px):**
    - Tile 1: Current direction (`>>>` forward / `<<<` reverse / blank when `NULL`).
    - Tile 2: Caution / USB status (`!` amber when OVP/OCP/OTP active, else `USB` icon/text in cyan when CDC host connected, else blank).
    - Tile 3: Protection / Logger badge (`OV` / `OC` / `OT` when tripped, else `REC` dim green when 0.1 s logger active).
  - **Bottom Status Bar (4 cells):**
    - Cell 1: `VP > XXX%` (mapped linearly from `vp_min_mv .. vp_max_mv`, clamped `000%..100%`).
    - Cell 2: Accumulated `Ah / Wh` (alternates or shows `X.XXAh X.XWh`, replacing `%RH` since `LM75BD` has no humidity).
    - Cell 3: `XX °C` (white normally, amber ≥ 50 °C, red ≥ `otp_01c`).
    - Cell 4: Status badge (`RUN` green, `CAU` yellow/amber on warning, `ERR` red on sensor/fault).

### 4.5 USB CDC Device & Binary Frame Protocol (*Self-defined Wire Spec*)
- **USB Enumeration:** Standard STM32 USB FS Device CDC ACM (`VID=0x0483, PID=0x5740`, product string `"FF-Dynamometer PM01A"`). Windows 10/11 loads `usbser.sys` automatically.
- **Frame Format:** `[0xAA][0x55][CMD:1][LEN:2 LE][PAYLOAD:LEN][CRC16:2 LE]`
  - `LEN` range: `0 .. 264` bytes (fits in single 512 B RX/TX packet buffer).
  - `CRC16`: Standard **CRC-16/CCITT-FALSE** (`poly=0x1021, init=0xFFFF, refin=false, refout=false, xorout=0x0000`), computed over `[CMD, LEN_L, LEN_H, PAYLOAD...]` (excluding the `0xAA 0x55` sync bytes).
  - **Response Framing:** Device responds with `CMD | 0x80` and payload `[STATUS:1][DATA...]` (`STATUS = 0x00` OK, `0x01` BAD_CRC, `0x02` BAD_LEN/PARAM, `0x03` UNKNOWN_CMD, `0x04` BUSY, `0x05` FLASH_ERR).
- **Command Set (all multi-byte integers little-endian):**
  - `0x01 GET_INFO` (req `0 B` -> rsp `32 B`): `status(1), fw_ver(4), bl_ver(2), uid96(12), jedec_id(3), sensor_flags(1), log_count(4), newest_seq(4), reserved(1)`.
  - `0x02 GET_LIVE` (req `0 B` -> rsp `33 B`) / `0x03 STREAM_CTRL` (req `1 B`: `0=off, 1=10Hz` -> pushes `0x82` telemetry frames at 10 Hz):
    - Live payload (`32 B` after `status`): `uptime_100ms(u32), voltage_mv(u16), temp_01c(i16), current_ma(i32), power_mw(i32), mah(u32), mwh(u32), log_seq(u32), status_flags(u16), keys_raw(u8), reserved(u8)`.
    - `status_flags` bitmask: `bit0=OV`, `bit1=OC`, `bit2=OT`, `bit3=ERR_INA226`, `bit4=ERR_LM75`, `bit5=ERR_FLASH`, `bit6=LOG_ACTIVE`, `bit7=USB_STREAM`, `bit8=REV_CURRENT`, `bit9=DEADBAND_NULL`.
  - `0x10 LOG_INFO` (req `0 B` -> rsp `13 B`: `status(1), oldest_seq(u32), newest_seq(u32), count(u32)`).
  - `0x11 LOG_READ` (req `6 B`: `start_seq(u32), count(u8 <= 15), pad(u8)` -> rsp `5 + n*16 B`: `status(1), actual_count(u8), pad(3), HistRecord_t[actual_count]`).
  - `0x12 LOG_CLEAR` (req `0 B` -> erases 238 log sectors, responds `1 B` `status`).
  - `0x20 CFG_GET` (req `0 B` -> rsp `65 B`: `status(1), DeviceConfig_t(64)`).
  - `0x21 CFG_SET` (req `64 B`: `DeviceConfig_t` — firmware ignores incoming `magic/seq/crc32` and recalculates them before ping-pong Flash write -> rsp `1 B` `status`).
  - `0x22 ENERGY_RESET` (req `0 B` -> zeroes `mah`/`mwh` -> rsp `1 B` `status`).
  - `0x30 OTA_BEGIN` (req `12 B`: `image_size(u32), image_crc32(u32), version(u32)` -> erases 15 OTA sectors -> rsp `1 B` `status`).
  - `0x31 OTA_DATA` (req `4 + N B`, `N <= 256`: `offset(u32), data[N]` -> writes to `W25Q80` -> rsp `5 B`: `status(1), next_offset(u32)`).
  - `0x32 OTA_COMMIT` (req `0 B` -> verifies full CRC32 in `W25Q80`, writes `STAGED` header, responds `1 B` `status`, delays `50 ms`, calls `NVIC_SystemReset()`).

---

## 5. Verification Plan

1. **Build & Size Gate:** CMake Release (`-Os`) build succeeds with zero warnings in user code; `bootloader.bin <= 4096 B` and `app.bin <= 61440 B` (`total <= 65536 B`).
2. **Host-Side Unit Tests (Python / GCC host test or pure-C unit tests):** Verify `CRC32`, `CRC16`, `INA226`/`LM75BD` fixed-point conversion math, `16 B` circular log indexing & wrap-around logic, and USB frame parser/encoder.
3. **Hardware-in-the-Loop Bring-Up Checklist (to provide to user if no probe attached here):** SWD flash `FF-dynamometer-full.bin`, verify ST7789V display orientation/offsets (`col/row start`), INA226 `0x40` & LM75BD `0x48` I2C ACK, W25Q80 JEDEC ID `0xEF4014` + 0.1 s logging wrap, and Windows COM port recognition + OTA test.
