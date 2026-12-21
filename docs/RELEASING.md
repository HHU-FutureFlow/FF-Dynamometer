# 发版与更新运维指南（Releasing Guide）

本仓库采用**统一版本号发版策略**（一个 `vMAJOR.MINOR.PATCH` tag 同时构建发布 STM32 固件与 Windows / macOS / Linux 三端 Electron 上位机）。

## 1. 日常发版步骤

1. **同步版本号**（必须满足 `0..255` 三段式，因为固件 `FW_VERSION_U32` 为 8-bit/段打包）：
   ```bash
   node scripts/version.mjs bump 1.2.0
   ```
   该命令会同步更新：
   - `host-app/package.json`
   - `host-app/package-lock.json`
   - `firmware/Common/Inc/fw_layout.h` (`FW_VERSION_U32`)

   > 若本次变更涉及**不兼容的 USB 协议或 Bootloader 改动**，请同时手动调高仓库根目录 `release.config.json` 中的 `minHostVersion` / `minBootloaderVersion`。补丁发版无需改动。

2. **更新 `CHANGELOG.md`**：
   将 `## [Unreleased]` 下的条目归档到 `## [1.2.0] - YYYY-MM-DD`。Release 工作流会自动提取该段落写入 GitHub Release 正文。

3. **本地校验并运行测试**：
   ```bash
   node scripts/version.mjs check
   node --test scripts/version.test.mjs
   powershell -ExecutionPolicy Bypass -File firmware/tests/run_all_tests.ps1   # 或 bash firmware/tests/run_all_tests.sh
   cd host-app && npm test
   ```

4. **提交并推送 tag**：
   ```bash
   git add host-app/package.json host-app/package-lock.json firmware/Common/Inc/fw_layout.h CHANGELOG.md
   git commit -m "chore(release): v1.2.0"
   git tag -a v1.2.0 -m "Release v1.2.0"
   git push origin main --follow-tags
   ```

5. **审核并发布 Draft Release**：
   - GitHub Actions `Release` 工作流会自动运行并创建一个 **Draft GitHub Release**（`FF-Dynamometer v1.2.0`）。
   - Release 正文自动包含：**CHANGELOG 更新内容 + 固件元数据 + SHA256 校验值**。
   - Release 附件包含：
     - `FF-dynamometer-full.bin`（ST-Link/SWD 完整烧录镜像）
     - `FF-dynamometer-ota.bin`（≤ 60 KB USB CDC OTA 镜像）
     - `firmware-manifest.json`（上位机固件更新检测清单）
     - `FF-Dynamometer-<ver>-win-x64.exe` / `-portable.exe` / `latest.yml`
     - `FF-Dynamometer-<ver>-mac-arm64.dmg` / `-mac-x64.dmg` / `.zip` / `latest-mac.yml`
     - `FF-Dynamometer-<ver>-linux-x64.AppImage` / `.deb` / `latest-linux.yml`
     - `latest-release.json`（外链降级更新索引）
     - `SHA256SUMS.txt`（全部产物的 SHA256 校验文件）
   - 核对产物与说明无误后，在 GitHub Release 页面点击 **Publish release** 并勾选 **Set as the latest release**。

> **安全试跑**：如需在打 tag 前测试多平台打包流水线，可在 GitHub Actions 页面手动触发 `Release` 工作流，保持 `dry_run = true`。

---

## 2. 上位机 OTA 与固件更新检测

### 上位机更新模式
| 运行环境 | 更新模式 | 行为 |
| :--- | :--- | :--- |
| Windows NSIS 安装版 | `auto` | `electron-updater` 自动检查 → 下载 → 重启安装 |
| Linux AppImage | `auto` | `electron-updater` 自动检查 → 下载 → 重启安装 |
| macOS（已签名） | `auto` | Squirrel.Mac 原地自动更新 |
| macOS（未签名）/ Win Portable / Linux `.deb` | `external` | 读取 `latest-release.json` 提示新版，点击跳转浏览器下载 |
| 本地 `npm start` 开发模式 | `dev` | 仅检查版本，不执行原地覆盖 |

### 功率计固件更新检测
- 连接设备后（`GET_INFO` 成功）自动拉取 `firmware-manifest.json`（若设置中开启「自动检查更新」），或在「固件升级」页手动点击「检查更新」。
- 发现兼容新固件时侧栏出现蓝点提示，点击「下载并载入 OTA」会依次校验：**文件大小 ≤ 60 KB + 精确字节数 + SHA256 + IEEE CRC32**，通过后自动载入 OTA 面板并预填版本号；**不会自动静默刷写**，须由用户确认后点击「开始升级」。

---

## 3. 配置代码签名（可选）

未配置证书时，CI 仍可正常产出各平台安装包（macOS 自动写入 `macSigned: false` 并降级为外链下载引导）。日后取得证书后，在 GitHub 仓库 **Settings → Secrets and variables → Actions** 中添加以下 Secrets 即可自动启用签名：

- **Windows**：`WIN_CSC_LINK`（base64 `.pfx`）、`WIN_CSC_KEY_PASSWORD`
- **macOS**：`MAC_CSC_LINK`（base64 `.p12`）、`MAC_CSC_KEY_PASSWORD`
- **macOS 公证（可选）**：`APPLE_ID`、`APPLE_APP_SPECIFIC_PASSWORD`、`APPLE_TEAM_ID`

---

## 4. 国内镜像 / 自定义更新源（`updateBaseUrl`）

在上位机侧栏左下角点击齿轮图标「更新与镜像源设置」，填入与 GitHub `releases/latest/download/` **目录结构完全一致的扁平 HTTPS 目录地址**（例如反向代理地址）：

```text
https://mirror.example.com/HHU-FutureFlow/FF-Dynamometer/releases/latest/download
```

启用后，上位机更新（`latest*.yml`、`latest-release.json`、安装包）与固件更新（`firmware-manifest.json`、`FF-dynamometer-ota.bin`）都会**统一从该地址拉取**，不会回退直连 GitHub。
