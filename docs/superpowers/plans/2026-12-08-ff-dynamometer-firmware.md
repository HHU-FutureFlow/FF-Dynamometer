# FF-Dynamometer (`FRME-PM-01A_2`) Firmware Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Build complete, production-ready STM32F103C8T6 firmware (`Bootloader + App <= 64 KB`) for the modified `FRME-PM-01A_2` bidirectional XT60 power meter with `320×172 ST7789V` original-style UI, `INA226` (`0.5 mΩ`) + `LM75BD` sensing, `W25Q80` OTA & `0.1 s` circular logging, and `USB CDC` host communication.

**Architecture:** Dual-region CMake firmware (`4 KB` bare-metal CMSIS Bootloader at `0x08000000` + `60 KB` Application at `0x08001000`) built against `STM32Cube_FW_F1_V1.8.7` (`-Os`, `nano.specs`). Hardware-independent logic (CRC, structs, circular logger, measurement/alert engine, UI formatting, USB frame protocol) is isolated into pure-C modules verified by host `gcc` unit tests alongside ARM target compilation and automated `<= 64 KB` size gating.

**Tech Stack:** C11, CMake + Ninja, `arm-none-eabi-gcc` (target), `C:\msys64\mingw64\bin\gcc.exe` (host unit tests), Python 3 (`tools/pack_firmware.py`), `STM32Cube_FW_F1_V1.8.7` (HAL/LL + STM32 USB Device CDC).

**Spec:** [2026-12-08-ff-dynamometer-firmware-design.md](file:///c:/Users/imagi/Documents/Project/FF-%E5%B0%8F%E5%8A%9F%E7%8E%87%E8%AE%A1/software/FF-dynamometer/docs/superpowers/specs/2026-12-08-ff-dynamometer-firmware-design.md)

## Global Constraints

- Target MCU: `STM32F103C8T6` (Cortex-M3, 64 KB Flash `0x08000000–0x0800FFFF`, 1 KB page size, 20 KB SRAM `0x20000000–0x20004FFF`, `8 MHz` HSE -> `72 MHz` SYSCLK / `48 MHz` USBCLK).
- Flash limits: `bootloader.bin <= 4096 B` (`0x08000000–0x08000FFF`), `app.bin <= 61440 B` (`0x08001000–0x0800FFFF`, `SCB->VTOR = 0x08001000`), combined `FF-dynamometer-full.bin <= 65536 B`.
- Exact Pinout:
  - LCD (`ST7789V 320×172`): `PA2=BLK` (active-LOW via P-MOS `FQ1`, `TIM2_CH3`), `PA3=CS`, `PA4=DC`, `PA5=RES`, `PA6=SPI_SDA` (bit-bang MOSI), `PA7=SPI_SCL` (bit-bang SCK).
  - Sensors (`I2C1` 400 kHz): `PB6=SCL`, `PB7=SDA`; `INA226` (`0x40`, `0.5 mΩ`, `IN+=VIN`, `IN-=VOUT`), `LM75BD` (`0x48`).
  - SPI Flash (`W25Q80`, `SPI2` 18 MHz): `PB12=FLASH_CS`, `PB13=SCK`, `PB14=MISO`, `PB15=MOSI`.
  - USB (`USB_FS` CDC): `PA11=D-`, `PA12=D+` (20 ms LOW pulse before USB init).
  - Buttons (unused): `PB0=KEY1`, `PB1=KEY2` (active-LOW, init as input only).
- `W25Q80` Partitioning (1024 KB = 256 × 4 KB sectors): `0x000000–0x00EFFF` OTA binary (60 KB), `0x00F000–0x00FFFF` OTA header (4 KB), `0x010000–0x011FFF` A/B ping-pong config (8 KB), `0x012000–0x0FFFFF` 0.1 s circular history log (238 sectors = 952 KB, 16 B records).
- Git Discipline: Commit cleanly at the end of every task.

## Review Focus

1. **Packed Struct ABI Parity:** `OtaHeader_t` (`24 B`), `DeviceConfig_t` (`64 B`), and `HistRecord_t` (`16 B`) must have identical size and field offsets across ARM and x86_64 host tests (tested in Task 2).
2. **W25Q80 Blank / Partial-Write / Wrap-Around Recovery:** Boot recovery on an all-`0xFF` chip, a partially filled sector, or wrapped sector sequence `237 -> 0` must never corrupt or lose ordering (tested in Task 4).
3. **Non-Blocking Erase Overflow FIFO:** While a 4 KB sector erase holds `WIP=1` for up to 200 ms, incoming `10 Hz` records must buffer in the 32-entry RAM FIFO and flush without dropping samples (tested in Task 4).
4. **64-Bit Fixed-Point & UI Formatting Bounds:** `voltage_mv <= 40960` and `|current_ma| <= 163840` must compute `power_mw` without 32-bit overflow; `P >= 1000 W` must format `XXXX.X`; `vp_max_mv <= vp_min_mv` must not divide by zero (tested in Tasks 5 & 6).
5. **USB CDC Stream Framing Robustness:** Fragmented USB OUT packets, coalesced back-to-back frames, leading noise bytes, and corrupted CRCs must recover cleanly at the next `0xAA 0x55` sync header (tested in Task 7).

---

### Task 1: Migrate Baseline to `STM32F103C8T6` & Dual-Target CMake Build

**Files:**
- Remove stale STM32C0 files (`Drivers/STM32C0xx_HAL_Driver`, `Drivers/CMSIS/Device/ST/STM32C0xx`, `startup_stm32c051xx.s`, `STM32C051xx_FLASH.ld`, `Core/Src/stm32c0xx_*.c`, `Core/Inc/stm32c0xx_*.h`)
- Import from `C:\Users\imagi\STM32Cube\Repository\STM32Cube_FW_F1_V1.8.7`:
  - `Drivers/CMSIS/Include/` & `Drivers/CMSIS/Device/ST/STM32F1xx/`
  - `Drivers/STM32F1xx_HAL_Driver/`
  - `Middlewares/ST/STM32_USB_Device_Library/Core/` & `Class/CDC/`
- Create: `linker/STM32F103C8_BL.ld`, `linker/STM32F103C8_APP.ld`, `tools/pack_firmware.py`
- Create: `Bootloader/Src/startup_stm32f103xb.s`, `Bootloader/Src/bl_main.c` (minimal stub jumping to App)
- Create/Update: `Core/Inc/stm32f1xx_hal_conf.h`, `Core/Inc/stm32f1xx_it.h`, `Core/Src/stm32f1xx_it.c`, `Core/Src/stm32f1xx_hal_msp.c`, `Core/Src/system_stm32f1xx.c`, `Core/Src/main.c`, `Core/Inc/main.h`
- Modify: `CMakeLists.txt`, `cmake/gcc-arm-none-eabi.cmake`, `CMakePresets.json` (remove `stm32cubemx` C0 subproject)

**Interfaces:**
- Produces: Working CMake `Release` (`-Os`) build generating `bootloader.bin` (`<= 4096 B`), `app.bin` (`<= 61440 B`), `FF-dynamometer-full.bin` (`<= 65536 B`), and `FF-dynamometer-ota.bin`.

- [ ] **Step 1: Initialize clean git commit of original repo + design docs, then replace C0 Drivers with F1 Drivers & Middleware**
  Commit current baseline + `docs/superpowers/` first, remove `STM32C0*` HAL/CMSIS/startup/linker files, and copy `CMSIS`, `STM32F1xx_HAL_Driver`, `STM32_USB_Device_Library` (`Core` + `Class/CDC`), and `startup_stm32f103xb.s` from `STM32Cube_FW_F1_V1.8.7`.

- [ ] **Step 2: Create dual-region linker scripts `linker/STM32F103C8_BL.ld` and `linker/STM32F103C8_APP.ld`**
  - `BL.ld`: `FLASH (rx) : ORIGIN = 0x08000000, LENGTH = 4K`, `RAM (xrw) : ORIGIN = 0x20000000, LENGTH = 20K`, `_Min_Stack_Size = 0x400`, `_Min_Heap_Size = 0x0`.
  - `APP.ld`: `FLASH (rx) : ORIGIN = 0x08001000, LENGTH = 60K`, `RAM (xrw) : ORIGIN = 0x20000000, LENGTH = 20K`, `_Min_Stack_Size = 0x600`, `_Min_Heap_Size = 0x200`.

- [ ] **Step 3: Write `tools/pack_firmware.py` size gate & image packer**
  Verify `len(bl) <= 4096`, `len(app) <= 61440`, pad `bl` to `4096` bytes with `0xFF`, concatenate `app` -> `FF-dynamometer-full.bin`, assert `len(full) <= 65536`, copy `app` -> `FF-dynamometer-ota.bin`, print exact byte/percentage usage, and exit non-zero on overflow.

- [ ] **Step 4: Write minimal `Bootloader/Src/bl_main.c`, `Core/Src/system_stm32f1xx.c` (`USER_VECT_TAB_ADDRESS` / `VECT_TAB_OFFSET = 0x1000`), `Core/Src/main.c` (`72 MHz` HSE PLL + `48 MHz` USBCLK), and update `CMakeLists.txt` + `cmake/gcc-arm-none-eabi.cmake` (`-mcpu=cortex-m3 -mthumb`)**
  Configure targets `bootloader.elf` and `app.elf` plus custom target `pack_firmware` running `pack_firmware.py`.

- [ ] **Step 5: Build `Release` preset and verify size gate passes**
  Run: `cmake --preset Release; cmake --build build/Release`
  Expected: Build succeeds with 0 errors; `pack_firmware.py` prints `bootloader <= 4096 B`, `app <= 61440 B`, `full <= 65536 B`.

- [ ] **Step 6: Commit Task 1**
  ```powershell
  git add -A; git commit -m "build: migrate project from STM32C051 to STM32F103C8T6 dual-region build"
  ```

---

### Task 2: Shared Flash Layout, CRC16/CRC32 Utilities & Host Test Harness

**Files:**
- Create: `Common/Inc/fw_layout.h`, `Common/Inc/fw_crc.h`, `Common/Src/fw_crc.c`
- Create: `tests/test_assert.h`, `tests/test_crc_layout.c`

**Interfaces:**
- Produces:
  - `fw_layout.h`: partition constants (`BL_FLASH_ORIGIN`, `APP_FLASH_ORIGIN`, `APP_MAX_SIZE`, `W25Q_OTA_IMG_ADDR`, `W25Q_OTA_HDR_ADDR`, `W25Q_CFG_A_ADDR`, `W25Q_CFG_B_ADDR`, `W25Q_LOG_START_ADDR`, `W25Q_LOG_SECTOR_COUNT = 238`, `W25Q_LOG_RECORDS_PER_SECTOR = 256`), `OtaHeader_t` (24 B), `DeviceConfig_t` (64 B), `HistRecord_t` (16 B), `OTA_MAGIC`, `OTA_STATE_*`, `CFG_MAGIC`.
  - `uint32_t fw_crc32_update(uint32_t crc, const uint8_t *data, size_t len);` (pass `0xFFFFFFFF` initially, finalize with `^ 0xFFFFFFFF`)
  - `uint32_t fw_crc32(const uint8_t *data, size_t len);`
  - `uint16_t fw_crc16_ccitt(const uint8_t *data, size_t len);` (poly `0x1021`, init `0xFFFF`)

- [ ] **Step 1: Write failing host test `tests/test_crc_layout.c`**
  Assert:
  - `sizeof(OtaHeader_t) == 24`, `sizeof(DeviceConfig_t) == 64`, `sizeof(HistRecord_t) == 16`
  - `offsetof(DeviceConfig_t, crc32) == 60`, `offsetof(OtaHeader_t, header_crc32) == 20`
  - `fw_crc32((const uint8_t *)"123456789", 9) == 0xCBF43926U`
  - `fw_crc16_ccitt((const uint8_t *)"123456789", 9) == 0x29B1U`
  - Incremental `fw_crc32_update` split at arbitrary boundaries matches `fw_crc32`.

- [ ] **Step 2: Run host test to verify it fails**
  Run: `gcc -Wall -Wextra -Werror -ICommon/Inc tests/test_crc_layout.c Common/Src/fw_crc.c -o build/test_crc.exe`
  Expected: FAIL (files do not exist yet).

- [ ] **Step 3: Implement `Common/Inc/fw_layout.h`, `Common/Inc/fw_crc.h`, and `Common/Src/fw_crc.c`**
  Use nibble-lookup or bit-by-bit CRC32 & CRC16 (`<= 150 bytes` code footprint so Bootloader stays tiny!). Include `_Static_assert`s in `fw_layout.h`.

- [ ] **Step 4: Compile and run `tests/test_crc_layout.c`**
  Run: `gcc -std=c11 -Wall -Wextra -Werror -ICommon/Inc tests/test_crc_layout.c Common/Src/fw_crc.c -o build/test_crc.exe; .\build\test_crc.exe`
  Expected: Exit 0, all assertions PASS.

- [ ] **Step 5: Commit Task 2**
  ```powershell
  git add Common tests; git commit -m "feat: add shared flash layout structs, CRC16/32 utilities, and host unit tests"
  ```

---

### Task 3: 4 KB Bootloader & Power-Fail-Safe W25Q80 OTA Engine

**Files:**
- Create: `Bootloader/Inc/bl_ota.h`, `Bootloader/Src/bl_ota.c`
- Modify: `Bootloader/Src/bl_main.c`, `CMakeLists.txt`
- Create: `tests/test_bl_ota.c`

**Interfaces:**
- Consumes: `fw_layout.h`, `fw_crc.h`
- Produces (`bl_ota.h`):
  - Abstract HAL callbacks struct `BlFlashOps_t` (`ext_read`, `ext_write`, `ext_erase_4k`, `int_erase_1k`, `int_write_halfword`, `int_read`)
  - `bool bl_ota_header_valid(const OtaHeader_t *hdr);`
  - `int bl_ota_process(const BlFlashOps_t *ops);` (returns `0` no-op/updated, `< 0` error/fallback)
  - `bool bl_app_vector_valid(uint32_t sp, uint32_t reset_vec);`

- [ ] **Step 1: Write failing host test `tests/test_bl_ota.c`**
  Using in-memory `1 MB` external flash + `64 KB` internal flash mocks:
  - Test 1: Blank external flash -> returns `0` without erasing internal App.
  - Test 2: Valid `STAGED` header + valid 8 KB image -> erases internal pages 4..11, copies exact bytes, updates header `state = DONE`, returns `0`.
  - Test 3: Corrupt image CRC -> marks header `FAIL`, leaves existing internal App untouched!
  - Test 4: `image_size == 0` or `image_size > APP_MAX_SIZE` -> rejected safely.
  - Test 5: `bl_app_vector_valid` accepts `sp = 0x20005000, rv = 0x080010C1`, rejects `0xFFFFFFFF`.

- [ ] **Step 2: Run host test to verify it fails**
  Run: `gcc -std=c11 -Wall -Wextra -Werror -ICommon/Inc -IBootloader/Inc tests/test_bl_ota.c Bootloader/Src/bl_ota.c Common/Src/fw_crc.c -o build/test_bl_ota.exe`
  Expected: FAIL.

- [ ] **Step 3: Implement `Bootloader/Inc/bl_ota.h`, `Bootloader/Src/bl_ota.c`, and bare-metal `SPI2` + internal Flash IAP backend in `Bootloader/Src/bl_main.c`**
  - Keep `bl_main.c` pure CMSIS register-level (`RCC->APB2ENR`, `RCC->APB1ENR`, `GPIOB`, `SPI2`, `FLASH->KEYR/CR/SR/AR`, `SCB->VTOR`, `__set_MSP`) so Bootloader stays well under `4096 bytes`.
  - On jump: disable IRQs, deinit `SPI2`/`GPIOB`, set `SCB->VTOR = APP_FLASH_ORIGIN`, set MSP, jump to reset handler.

- [ ] **Step 4: Run host test & ARM Release build**
  Run: `gcc -std=c11 -Wall -Wextra -Werror -ICommon/Inc -IBootloader/Inc tests/test_bl_ota.c Bootloader/Src/bl_ota.c Common/Src/fw_crc.c -o build/test_bl_ota.exe; .\build\test_bl_ota.exe; cmake --build build/Release`
  Expected: Host test PASSES; `bootloader.bin <= 4096 B`.

- [ ] **Step 5: Commit Task 3**
  ```powershell
  git add Bootloader tests CMakeLists.txt; git commit -m "feat: implement 4KB bootloader with power-safe W25Q80 OTA engine"
  ```

---

### Task 4: `W25Q80` Driver, Ping-Pong Config Store & `0.1 s` Circular History Logger

**Files:**
- Create: `App/Inc/board_pins.h`
- Create: `App/Inc/w25q80.h`, `App/Src/w25q80.c`
- Create: `App/Inc/config_store.h`, `App/Src/config_store.c`
- Create: `App/Inc/hist_logger.h`, `App/Src/hist_logger.c`
- Create: `tests/test_config_and_logger.c`

**Interfaces:**
- Produces (`w25q80.h`):
  - `typedef struct { int (*read)(uint32_t addr, uint8_t *buf, size_t len); int (*page_prog)(uint32_t addr, const uint8_t *buf, size_t len); int (*sector_erase_start)(uint32_t addr); bool (*is_busy)(void); uint32_t (*jedec_id)(void); } FlashDev_t;`
  - `const FlashDev_t *w25q80_init_and_get_dev(SPI_HandleTypeDef *hspi);`
- Produces (`config_store.h`):
  - `void config_defaults(DeviceConfig_t *cfg);`
  - `int config_load(const FlashDev_t *dev, DeviceConfig_t *cfg);`
  - `int config_save(const FlashDev_t *dev, DeviceConfig_t *cfg);`
- Produces (`hist_logger.h`):
  - `void hist_init(HistLogger_t *log, const FlashDev_t *dev);`
  - `void hist_push_sample(HistLogger_t *log, uint32_t uptime_100ms, int32_t current_ma, uint16_t voltage_mv, int16_t temp_01c);`
  - `void hist_poll(HistLogger_t *log);` (non-blocking erase/page-program state machine)
  - `int hist_flush(HistLogger_t *log);` (flushes buffered page before USB read/clear)
  - `int hist_clear(HistLogger_t *log);`
  - `void hist_get_info(const HistLogger_t *log, uint32_t *oldest_seq, uint32_t *newest_seq, uint32_t *count);`
  - `int hist_read_seq(HistLogger_t *log, uint32_t start_seq, HistRecord_t *out, uint8_t max_count, uint8_t *actual_count);`

- [ ] **Step 1: Write failing host test `tests/test_config_and_logger.c`**
  Simulate `1 MB` W25Q80 (`0xFF` erase, AND-only page programming, configurable busy-erase ticks `is_busy` staying `true` for 20 calls):
  - Test 1 (`config_store`): blank flash loads defaults (`shunt_uohm == 500`, `ocp_ma == 30000`, `ovp_mv == 34000`, `otp_01c == 600`, `lcd_invert == 1`); saving increments `seq` alternating A/B sectors; corrupting newer sector falls back to older valid sector.
  - Test 2 (`hist_logger` blank boot & push): blank flash -> `count == 0`, push 20 samples (`10 Hz`) -> `hist_flush` -> `hist_read_seq(0, ..., 15)` returns exact records `0..14`.
  - Test 3 (`hist_logger` wrap-around & recovery): push `238 * 256 + 40 = 60968` records (wrapping past sector 237 back to sector 0, dynamically overwriting sector 0!), verify `count == 237 * 256 + 40` (or exact active span), `oldest_seq` advances past erased sector 0 (`256`), re-initialize fresh `HistLogger_t` from simulated flash and verify `newest_seq == 60967`!
  - Test 4 (Review Focus — non-blocking erase overflow FIFO): while `is_busy()` returns `true` for 20 `hist_poll()` calls during a sector boundary crossing, push 5 more `0.1 s` samples -> once `is_busy()` clears, all 5 samples flush in order without loss.

- [ ] **Step 2: Run host test to verify it fails**
  Run: `gcc -std=c11 -Wall -Wextra -Werror -ICommon/Inc -IApp/Inc tests/test_config_and_logger.c App/Src/config_store.c App/Src/hist_logger.c Common/Src/fw_crc.c -o build/test_cfg_log.exe`
  Expected: FAIL.

- [ ] **Step 3: Implement `board_pins.h`, `w25q80.c`, `config_store.c`, `hist_logger.c`**
  - In `hist_logger.c`: maintain `page_buf[16]`, `overflow_fifo[32]`, non-blocking `ERASING -> READY` FSM, and 238-sector header scan on `hist_init`.
  - Note: in `hist_read_seq`, read from Flash first and also append any matching uncommitted RAM `page_buf`/`overflow_fifo` records if requested, OR call `hist_flush` cleanly when idle.

- [ ] **Step 4: Compile & run `tests/test_config_and_logger.c` and verify ARM compile**
  Run: `gcc -std=c11 -Wall -Wextra -Werror -ICommon/Inc -IApp/Inc tests/test_config_and_logger.c App/Src/config_store.c App/Src/hist_logger.c Common/Src/fw_crc.c -o build/test_cfg_log.exe; .\build\test_cfg_log.exe`
  Expected: Exit 0, all assertions PASS.

- [ ] **Step 5: Commit Task 4**
  ```powershell
  git add App tests; git commit -m "feat: add W25Q80 driver, A/B config store, and 0.1s circular history logger"
  ```

---

### Task 5: `INA226` + `LM75BD` Drivers & `MeterEngine` (100 Hz Integration & Alert FSM)

**Files:**
- Create: `App/Inc/ina226.h`, `App/Src/ina226.c`
- Create: `App/Inc/lm75bd.h`, `App/Src/lm75bd.c`
- Create: `App/Inc/meter_engine.h`, `App/Src/meter_engine.c`
- Create: `tests/test_meter_engine.c`

**Interfaces:**
- Produces (`ina226.h`, `lm75bd.h`):
  - `int ina226_init(I2C_HandleTypeDef *hi2c);` (`0x40`, writes `0x4327` to reg `0x00`)
  - `int ina226_read_raw(I2C_HandleTypeDef *hi2c, int16_t *shunt_raw, uint16_t *bus_raw);`
  - `int lm75bd_read_temp_01c(I2C_HandleTypeDef *hi2c, int16_t *temp_01c);` (`0x48`, reg `0x00`)
- Produces (`meter_engine.h`):
  - `typedef struct { uint16_t voltage_mv; int32_t current_ma; int32_t power_mw; int16_t temp_01c; uint32_t mah; uint32_t mwh; uint16_t status_flags; uint8_t ui_state; /* 0=RUN,1=CAU,2=ERR */ uint8_t badge_code; /* 0=NONE,1=OV,2=OC,3=OT */ uint8_t dir; /* 0=NONE,1=FWD,2=REV */ bool is_null; uint8_t vp_pct; } MeterSnapshot_t;`
  - `void meter_init(MeterEngine_t *m, const DeviceConfig_t *cfg);`
  - `void meter_step_10ms(MeterEngine_t *m, int16_t shunt_raw, uint16_t bus_raw, bool ina_ok, int16_t temp_01c, bool lm75_ok, uint32_t dt_ms);`
  - `void meter_get_snapshot_100ms(MeterEngine_t *m, MeterSnapshot_t *out);`
  - `void meter_reset_energy(MeterEngine_t *m);`

- [ ] **Step 1: Write failing host test `tests/test_meter_engine.c`**
  Test:
  - `0.5 mΩ` scaling: `shunt_raw = +4000` (`10 mV`) -> `+20000 mA` (`dir = FWD`); `shunt_raw = -4000` -> `-20000 mA` (`dir = REV`); `bus_raw = 9536` (`11.920 V`) -> `11920 mV`.
  - Deadband (`NULL`): `shunt_raw = +1` (`5 mA < 10 mA`) -> `is_null == true`, `dir == 0`, `mah` stays `0` after 1000 ticks.
  - Review Focus (64-bit math): `bus_raw = 32768` (`40.960 V`), `shunt_raw = 32767` (`163.835 A`) -> `power_mw` computed accurately without 32-bit overflow.
  - Energy accumulation (`|I|` throughput): 360000 ticks of `10 ms` at `1000 mA` / `10000 mV` -> `mah == 1000`, `mwh == 10000`; reverse `-1000 mA` also increments `mah`!
  - Alert priority & hysteresis: `30.5 A` + `34.5 V` + `61.0 °C` -> `ui_state == CAU`, `badge_code == OC` (priority `OC > OV > OT`), all 3 flags set in `status_flags`; dropping current to `29.8 A` (inside 500 mA hysteresis) keeps `OC`, dropping to `29.4 A` clears `OC`; 3 consecutive I2C errors -> `ui_state == ERR`; `vp_max_mv <= vp_min_mv` -> `vp_pct == 0` (no div-by-zero).

- [ ] **Step 2: Run host test to verify it fails**
  Run: `gcc -std=c11 -Wall -Wextra -Werror -ICommon/Inc -IApp/Inc tests/test_meter_engine.c App/Src/meter_engine.c -o build/test_meter.exe`
  Expected: FAIL.

- [ ] **Step 3: Implement `ina226.c`, `lm75bd.c`, and `meter_engine.c`**
  Use `int64_t` for all scaling/power math and `uint64_t` sub-mAh/sub-mWh fractional accumulators (`uAs` / `uWs` divided by `3600000`) so zero rounding drift occurs at `10 ms` steps!

- [ ] **Step 4: Compile & run `tests/test_meter_engine.c`**
  Run: `gcc -std=c11 -Wall -Wextra -Werror -ICommon/Inc -IApp/Inc tests/test_meter_engine.c App/Src/meter_engine.c -o build/test_meter.exe; .\build\test_meter.exe`
  Expected: Exit 0, all assertions PASS.

- [ ] **Step 5: Commit Task 5**
  ```powershell
  git add App tests; git commit -m "feat: implement INA226/LM75BD drivers and 100Hz meter/alert engine"
  ```

---

### Task 6: `ST7789V` 320×172 Display Driver, Compact Fonts & Original-Style `FRME-PM-01A` UI

**Files:**
- Create: `App/Inc/st7789.h`, `App/Src/st7789.c`
- Create: `App/Inc/ui_fonts.h`, `App/Src/ui_fonts.c`
- Create: `App/Inc/ui_frme.h`, `App/Src/ui_frme.c`
- Create: `tests/test_ui_format.c`

**Interfaces:**
- Produces (`st7789.h`):
  - `void st7789_init(uint8_t rotation, uint8_t invert, uint8_t bgr);`
  - `void st7789_set_backlight(uint8_t pct);` (`TIM2_CH3` inverted PWM on `PA2`)
  - `void st7789_fill_rect(uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint16_t color565);`
  - `void st7789_draw_round_rect(uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint8_t r, uint16_t border, uint16_t fill);`
  - `void st7789_draw_glyph_1bpp(uint16_t x, uint16_t y, uint8_t w, uint8_t h, const uint8_t *bmp, uint16_t fg, uint16_t bg);`
- Produces (`ui_frme.h`):
  - `typedef struct { char u_str[8]; char i_str[8]; char p_str[8]; char vp_str[10]; char energy_str[16]; char temp_str[8]; char state_str[4]; uint16_t state_color; uint16_t temp_color; const char *tile1; const char *tile2; uint16_t tile2_color; const char *tile3; uint16_t tile3_color; } UiRenderModel_t;`
  - `void ui_format_model(const MeterSnapshot_t *snap, bool usb_connected, bool log_active, UiRenderModel_t *out);`
  - `void ui_frme_init(void);`
  - `void ui_frme_render(const MeterSnapshot_t *snap, bool usb_connected, bool log_active);` (dirty-rect partial updates!)

- [ ] **Step 1: Write failing host test `tests/test_ui_format.c`**
  Assert:
  - Normal `11920 mV, 50017 mA, 596200 mW, 580 (58.0°C)`: `u_str == "11.920"`, `i_str == "50.017"`, `p_str == "596.20"`, `tile1 == ">>>"`, `tile2 == "!"`, `tile3 == "OC"`, `state_str == "CAU"`.
  - Deadband `is_null == true`: `i_str == "NULL"`, `p_str == "NULL"`, `tile1 == ""`.
  - Review Focus (`P >= 1000 W` V1.1.1 fix): `1254800 mW` -> `p_str == "1254.8"` (6 chars, never overflows 7-char display box!); `25000 mV, -12345 mA` -> `i_str == "12.345"`, `tile1 == "<<<"`.
  - `temp_01c == 310` -> `temp_str == "31"`, `vp_pct == 69` -> `vp_str == "VP > 069%"`.

- [ ] **Step 2: Run host test to verify it fails**
  Run: `gcc -std=c11 -Wall -Wextra -Werror -ICommon/Inc -IApp/Inc tests/test_ui_format.c App/Src/ui_frme.c -DUI_HOST_TEST -o build/test_ui.exe`
  Expected: FAIL.

- [ ] **Step 3: Implement `st7789.c`, `ui_fonts.c`, and `ui_frme.c`**
  - `st7789.c`: Fast `GPIOA->BSRR`/`BRR` SPI TX macro, `MADCTL` (`0x60`/`0xA0` | `bgr<<3`), `rowstart=34`, `0x21`/`0x20`, `TIM2_CH3` active-LOW PWM on `PA2`.
  - `ui_fonts.c`: Clean geometric/crisp `20×32` big digit font (`0-9 . N U L space`) + `8×16` medium UI font + `6×12` small font (`<= 5 KB` total).
  - `ui_frme.c`: Draw static capsules (`U/V` orange, `I/A` green, `P/W` blue, 3 right rounded tiles, bottom bar dividers) once in `ui_frme_init()`, and compare `UiRenderModel_t` against previous frame to redraw only changed cells!

- [ ] **Step 4: Run host test & check ARM Release build size**
  Run: `gcc -std=c11 -Wall -Wextra -Werror -ICommon/Inc -IApp/Inc tests/test_ui_format.c App/Src/ui_frme.c -DUI_HOST_TEST -o build/test_ui.exe; .\build\test_ui.exe`
  Expected: Host test PASSES.

- [ ] **Step 5: Commit Task 6**
  ```powershell
  git add App tests; git commit -m "feat: add ST7789V 320x172 display driver, compact fonts, and FRME UI"
  ```

---

### Task 7: `USB CDC` Device Stack & Binary Protocol Handler (`usb_proto.c`)

**Files:**
- Create: `App/Inc/usbd_conf.h`, `App/Src/usbd_conf.c`
- Create: `App/Inc/usbd_desc.h`, `App/Src/usbd_desc.c`
- Create: `App/Inc/usbd_cdc_if.h`, `App/Src/usbd_cdc_if.c`
- Create: `App/Inc/usb_proto.h`, `App/Src/usb_proto.c`
- Create: `tests/test_usb_proto.c`

**Interfaces:**
- Produces (`usb_proto.h`):
  - `void usb_proto_init(UsbProto_t *p, const UsbProtoOps_t *ops);`
  - `void usb_proto_feed_rx(UsbProto_t *p, const uint8_t *data, size_t len);` (safe from USB ISR or RX ring)
  - `void usb_proto_poll(UsbProto_t *p);` (parses complete frames, executes command via `UsbProtoOps_t`, sends `0xAA 0x55 ... CRC16` response)
  - `void usb_proto_send_live(UsbProto_t *p, const MeterSnapshot_t *snap, uint32_t uptime_100ms, uint32_t log_seq, uint8_t keys_raw);` (called at 10 Hz when streaming enabled)

- [ ] **Step 1: Write failing host test `tests/test_usb_proto.c`**
  Test:
  - `0x01 GET_INFO` framed `[0xAA 0x55 0x01 0x00 0x00 CRC16]` -> responds `0x81` with `status=0x00`, `jedec_id=0xEF4014`.
  - Review Focus (fragmented + noise + coalesced): feed 3 random garbage bytes + first half of `GET_LIVE` frame in call 1, second half + full `STREAM_CTRL(1)` frame in call 2 -> both frames decoded cleanly!
  - Bad CRC frame -> responds with `STATUS = 0x01 (BAD_CRC)` and parser resets cleanly for next frame.
  - Full OTA sequence (`OTA_BEGIN` -> N × `OTA_DATA` -> `OTA_COMMIT`) against mock `W25Q80` -> verifies `OtaHeader_t` written at `0x00F000` with `state == OTA_STATE_STAGED`, valid `image_crc32`, and `request_reset` callback triggered!
  - `CFG_SET` updates `DeviceConfig_t`, rejects wrong length (`STATUS = 0x02`).

- [ ] **Step 2: Run host test to verify it fails**
  Run: `gcc -std=c11 -Wall -Wextra -Werror -ICommon/Inc -IApp/Inc tests/test_usb_proto.c App/Src/usb_proto.c Common/Src/fw_crc.c -o build/test_usb.exe`
  Expected: FAIL.

- [ ] **Step 3: Implement ST USB CDC (`usbd_conf.c`, `usbd_desc.c`, `usbd_cdc_if.c`) & `usb_proto.c`**
  - Configure `VID=0x0483, PID=0x5740`, product `"FF-Dynamometer PM01A"`.
  - In `usb_cdc_init()`, pull `PA12` LOW as push-pull output for 20 ms, release to floating/USB AF, then `USBD_Init` + `USBD_Start`.
  - Use a 512-byte lock-free SPSC RX ring buffer between `CDC_Receive_FS` (ISR) and `usb_proto_poll` (main loop) so flash/I2C calls never execute inside the USB interrupt!

- [ ] **Step 4: Run `tests/test_usb_proto.c`**
  Run: `gcc -std=c11 -Wall -Wextra -Werror -ICommon/Inc -IApp/Inc tests/test_usb_proto.c App/Src/usb_proto.c Common/Src/fw_crc.c -o build/test_usb.exe; .\build\test_usb.exe`
  Expected: Exit 0, all assertions PASS.

- [ ] **Step 5: Commit Task 7**
  ```powershell
  git add App tests; git commit -m "feat: add STM32 USB CDC stack and binary protocol handler"
  ```

---

### Task 8: Application Integration, `< 64 KB` Size Gate Verification & Final Checks

**Files:**
- Modify: `Core/Src/main.c`, `Core/Src/stm32f1xx_it.c`, `Core/Src/stm32f1xx_hal_msp.c`, `Core/Inc/stm32f1xx_hal_conf.h`, `CMakeLists.txt`
- Create: `tests/run_all_tests.ps1`

**Interfaces:**
- Integrates all modules in `main.c` cooperative scheduler:
  - `10 ms` (`100 Hz`): `ina226_read_raw` -> `meter_step_10ms`
  - `100 ms` (`10 Hz`): `meter_get_snapshot_100ms` -> `hist_push_sample` + `ui_frme_render` + (`usb_proto_send_live` if streaming)
  - `500 ms` (`2 Hz`): `lm75bd_read_temp_01c`
  - Continuous main loop: `usb_proto_poll` + `hist_poll` (non-blocking W25Q80 page write / sector erase)

- [ ] **Step 1: Wire `Core/Src/main.c`, `stm32f1xx_hal_msp.c` (`I2C1`, `SPI2`, `TIM2_CH3`, `KEY1/KEY2`), `stm32f1xx_it.c` (`USB_LP_CAN1_RX0_IRQHandler`), and `CMakeLists.txt`**
  Ensure unused HAL modules are disabled in `stm32f1xx_hal_conf.h` and `-Os -flto` (if needed, verify no LTO issues with interrupt vectors!) keeps total binary well below 64 KB.

- [ ] **Step 2: Build `Release` preset & verify exact binary sizes**
  Run: `cmake --preset Release; cmake --build build/Release`
  Expected: `bootloader.bin <= 4096 B`, `app.bin <= 61440 B`, `FF-dynamometer-full.bin <= 65536 B`. Inspect `arm-none-eabi-size` output for Flash & RAM (`<= 20480 B` SRAM including heap+stack).

- [ ] **Step 3: Run full host test suite `tests/run_all_tests.ps1`**
  Compile and execute all 6 host test executables (`test_crc`, `test_bl_ota`, `test_cfg_log`, `test_meter`, `test_ui`, `test_usb`).
  Expected: All 6 suites exit 0 with 100% pass.

- [ ] **Step 4: Final Commit**
  ```powershell
  git add -A; git commit -m "feat: integrate FF-dynamometer firmware and verify <=64KB build"
  ```
