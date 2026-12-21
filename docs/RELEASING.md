# 发版与更新运维指南（Releasing Guide）

本仓库采用**统一版本号发版策略**（一个 `vMAJOR.MINOR.PATCH` tag 同时构建并发布 STM32 嵌入式固件与 Windows x64 原生 Rust 上位机）。

## 1. 日常发版步骤

1. **同步版本号**（必须为三段式 `0..255`，因为固件 `FW_VERSION_U32` 按 8-bit/段打包）：
   ```bash
   node scripts/version.mjs bump 1.3.2
   ```
   该命令会同步更新：
   - `host-app/Cargo.toml`（`version`）
   - `host-app/app.manifest`（`assemblyIdentity version`）
   - `firmware/Common/Inc/fw_layout.h`（`FW_VERSION_U32`）

   > 若本次变更涉及**不兼容的 USB 协议或 Bootloader 改动**，请同时手动调高根目录 `release.config.json` 中的 `minHostVersion` 或 `minBootloaderVersion`。普通功能/补丁版本无需改动。

2. **更新 `CHANGELOG.md`**：
   将 `## [Unreleased]` 下的条目归档到 `## [1.3.2] - YYYY-MM-DD`，并更新文末的对比链接。`Release` 工作流会自动提取该段落写入 GitHub Release 正文、上位机更新清单（`host-manifest.json`）及固件更新清单（`firmware-manifest.json`）。

3. **本地校验并运行测试**：
   ```powershell
   node scripts/version.mjs check
   node --test scripts/version.test.mjs
   Push-Location firmware; powershell -ExecutionPolicy Bypass -File tests/run_all_tests.ps1; Pop-Location   # 或 bash firmware/tests/run_all_tests.sh
   cd host-app; cargo test
   ```

4. **提交并推送 tag**：
   ```bash
   git add host-app/Cargo.toml host-app/Cargo.lock host-app/app.manifest firmware/Common/Inc/fw_layout.h CHANGELOG.md
   git commit -m "chore(release): v1.3.2"
   git tag -a v1.3.2 -m "Release v1.3.2"
   git push origin main --follow-tags
   ```

5. **审核并发布 Draft Release**：
   - GitHub Actions `Release` 工作流会自动运行并创建一个 **Draft GitHub Release**（`FF-PowerMeter v1.3.2`）。
   - Release 正文自动汇总 **CHANGELOG 更新说明 + 固件元数据 + SHA256 校验值**。
   - Release 附件包含：
     - `FF-PowerMeter-full.bin`（ST-Link / SWD 完整烧录镜像）
     - `FF-PowerMeter-ota.bin`（USB CDC OTA 升级镜像）
     - `firmware-manifest.json`（上位机固件更新检测清单）
     - `FF-PowerMeter-<ver>-win-x64.exe`（NSIS 安装包，兼容旧版自动更新器迁移）
     - `FF-PowerMeter-<ver>-win-x64-portable.exe`（免安装单文件便携版）
     - `FF-PowerMeter-<prev>-to-<ver>.patch`（`qbsdiff` 二进制增量热更新补丁，检测到上一版本发布时自动生成）
     - `host-manifest.json`（原生上位机更新清单，含增量补丁元数据）
     - `latest.yml`（兼容 `v1.2.0` 自动更新器的索引）
     - `latest-release.json`（扁平资产下载索引）
     - `SHA256SUMS.txt`（全部产物的 SHA256 校验清单）
   - 核对产物与说明无误后，在 GitHub Release 页面点击 **Publish release** 并勾选 **Set as the latest release**。

> **安全试跑**：如需在打 tag 前验证打包流水线，可在 GitHub Actions 页面手动触发 `Release` 工作流，保持 `dry_run = true`。

---

## 2. 上位机更新与固件 OTA 机制

### 上位机更新
- 启动后自动（或在「固件与更新」页手动）拉取 `host-manifest.json` 检测新版本。
- 若存在匹配当前版本的 `qbsdiff` 增量补丁，优先下载 `.patch` 补丁并在本地校验 SHA256 后合成新版可执行文件原地热替换；否则回退至完整便携版 `FF-PowerMeter-<ver>-win-x64-portable.exe`。
- Release 页面更新说明由内置 DirectWrite 富文本引擎原生渲染（支持 HTML/Markdown）。
- 本地构建完整 Windows 发布产物可使用：
  ```powershell
  node host-app/scripts/build-release.mjs
  ```

### 功率计固件更新检测
- 连接设备后读取设备版本信息并拉取 `firmware-manifest.json`（若开启自动检查更新），或在「固件与更新」页手动点击检查。
- 下载固件后依次校验长度上限、精确字节数、SHA256 与 IEEE CRC32；通过后载入 OTA 面板并预填版本号，**不会自动静默刷写**，须由用户确认后启动升级。

---

## 3. 自定义镜像源（`updateBaseUrl`）

在上位机更新设置中填入与 GitHub `releases/latest/download/` **目录结构完全一致的扁平 HTTPS 目录地址**（例如反向代理或静态镜像）：

```text
https://mirror.example.com/HHU-FutureFlow/FF-PowerMeter/releases/latest/download
```

启用后，上位机更新清单、增量补丁、安装包以及固件更新清单与镜像都会**统一从该地址拉取**，不会回退直连 GitHub。
