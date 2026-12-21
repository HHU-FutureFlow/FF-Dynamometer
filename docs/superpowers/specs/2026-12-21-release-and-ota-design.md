# FF-PowerMeter 统一发版体系、上位机 OTA 与固件更新检测设计

> **历史文档说明：** 本设计文档记录 `v1.1.0` 时期基于 Electron 的发版与更新方案（`2026-12-21`）。自 `v1.3.0` 起上位机已迁移至原生 Rust + Win32 + Direct2D + DirectWrite + `qbsdiff` 增量更新架构，当前发版与更新流程请参阅 [docs/RELEASING.md](../../RELEASING.md)。

- **日期**：2026-12-21
- **仓库**：`HHU-FutureFlow/FF-PowerMeter`
- **范围**：版本单一来源脚本、跨平台固件测试、兼容性基线配置、GitHub Actions CI/Release 流水线、`electron-builder` 多平台打包、`electron-updater` 上位机 OTA、功率计固件更新检测与校验、更新相关 UI 及文档。

---

## 1. 目标与动机

目前 `FF-PowerMeter` 仓库没有 Git tag、没有 `.github/workflows`、没有桌面端打包与自动更新，且版本号分散在 `firmware/Common/Inc/fw_layout.h`、`host-app/package.json` 和 `host-app/renderer/index.html` 三处。固件端已经具备 `GET_INFO`（上报固件与 Bootloader 版本）以及 4 阶段掉电安全 USB CDC OTA（`OTA_BEGIN` / `OTA_DATA` / `OTA_COMMIT`），但上位机尚不能自动检查云端新版本并校验下载。

本设计建立一套**零服务器运维成本、开箱即用、面向 FutureFlow 开源项目维护**的统一发版与更新体系：
1. 推送一个 `vX.Y.Z` tag 即可自动校验版本、运行测试、编译 STM32 固件与生成清单、打包 Windows / macOS / Linux 上位机安装包，并产出 Draft GitHub Release。
2. Electron 上位机支持检查、下载并安装自身更新（对未签名 macOS 与不支持原地覆盖的安装格式自动降级为外链下载引导）。
3. 连接功率计设备后自动（或手动）检测是否有新版固件，经多重校验后预填到现有 OTA 面板，由用户点击确认刷写。

### 非目标（Non-Goals）
- 不采用固件与上位机独立版本号（用户已选定方案 A：统一发版）。
- 不静默自动刷写功率计硬件固件（必须由用户在 OTA 页面显式点击「开始升级」）。
- 不修改 STM32 Bootloader 或现有 USB CDC 二进制协议帧（当前协议已满足需求）。
- 不强制要求初期购买 Windows/macOS 代码签名证书（CI 以可选 Secrets 形式预留签名能力）。
- 不在本次部署自建静态更新服务器（仅预留可配置的 `updateBaseUrl` 覆盖入口）。

### 反目标（Anti-Goals）
- 绝不在大小、SHA256 或 IEEE CRC32 任一校验失败时允许加载或刷写下载的固件。
- 绝不在未签名的 macOS 包上调用 Squirrel.Mac 原地更新（避免签名校验报错）。
- 绝不在渲染进程发起外部 HTTP 请求（遵守 `default-src 'self'` CSP，所有网络请求留在 Electron 主进程）。
- 绝不在版本不一致、单元测试失败或固件超 64 KB 时产出可发布的 Release。

---

## 2. 约束与现状

- **GitHub 托管**：`https://github.com/HHU-FutureFlow/FF-PowerMeter.git`，当前无 tag、无 CI。
- **原生模块约束**：`host-app` 依赖 `serialport` v12（含 C++ 原生模块 `@serialport/bindings-cpp`），必须在各目标平台/架构的原生 runner 上执行构建打包，不能单机交叉打包所有平台。
- **安全策略**：`host-app/renderer/index.html` 配置了 `Content-Security-Policy: default-src 'self'; ...`，联网逻辑必须放在主进程。
- **固件分区与版本编码**：
  - Bootloader ≤ `4,096 B`（`BL_VERSION_U16 = 0x0100U`，即 `v1.0`）
  - Application ≤ `61,440 B`（`FW_VERSION_U32 = 0x00010100UL`，即 `(major<<16)|(minor<<8)|patch`，各段限 `0..255`）
  - Combined full image ≤ `65,536 B`
  - 由于 `FW_VERSION_U32` 不含预发布段，正式发版 tag 严格采用 `vMAJOR.MINOR.PATCH`。
- **测试脚本平台现状**：`firmware/tests/run_all_tests.ps1` 仅支持 PowerShell，需要补充等价 Bash 脚本供 Linux CI 执行。
- **OTA 页面现状**：commit `2513a9d` 已重构 `host-app/renderer/index.html` 的 OTA 视图并对齐 `app.js` 的全部元素 ID，本次只需在此基础上新增云端固件检测横幅卡片与侧栏更新入口，保持现有 OTA UI 交互完整。

---

## 3. 备选方案对比

| 方案 | 描述 | 权衡 | 结论 |
| :--- | :--- | :--- | :--- |
| **方案 1：GitHub Releases 全托管 + 预留镜像 URL** | `electron-builder` + `electron-updater`（`github` provider），固件与 `firmware-manifest.json` 同发 Release；主进程预留 `updateBaseUrl` 可选配置 | 零服务器运维成本、开源协作者易复现；国内直连 GitHub 偶有波动，但可通过 `updateBaseUrl` 后续无痛切镜像 | **已选定（用户确认）** |
| 方案 2：自建静态服务器 / 对象存储（Generic Provider） | 将安装包、`latest*.yml`、清单与固件推送到 OSS/R2/学校服务器 | 国内访问稳定，但需额外维护服务器、域名、HTTPS 证书、上传凭据与清理脚本 | 未选定 |

---

## 4. 详细设计

### 4.1 统一版本管理（`scripts/version.mjs`）

> 以下实现细节为工程默认决定（Builder's call）：使用零依赖 Node.js ESM 脚本（仓库已要求 Node.js 与 Python 3），避免引入额外发版 CLI 依赖。

- **版本与兼容性配置同步范围**：
  - `host-app/package.json` → `version`
  - `host-app/package-lock.json` → 顶层 `version` 与 `packages[""].version`
  - `firmware/Common/Inc/fw_layout.h` → `#define FW_VERSION_U32 0x00MMmmppUL /* vM.m.p */`
  - `release.config.json`（新增，仓库根目录）→ 显式维护固件 OTA 兼容性下限，避免补丁发版无故锁死旧版上位机或 `v1.0` Bootloader：
    ```json
    {
      "minHostVersion": "1.1.0",
      "minBootloaderVersion": "1.0.0"
    }
    ```
    仅当发生不兼容的协议或 Bootloader 变更时，才由维护者手动调高这两个字段。
- **子命令**：
  - `node scripts/version.mjs check [--tag vX.Y.Z]`：校验上述三处版本完全一致（指定 `--tag` 时还需匹配 Git tag，且符合 `^v(\d+)\.(\d+)\.(\d+)$`，每段 `0..255`），并校验 `release.config.json` 中两个字段为合法 semver。不一致时打印差异并返回非零退出码。
  - `node scripts/version.mjs bump <X.Y.Z> [--dry-run]`：同步修改上述三处版本文件（不自动抬高 `release.config.json` 下限），并打印下一步提交/打 tag 建议命令（不自动 `git commit` 或 `git push`）。
- **界面动态读取版本**：
  - 新增 IPC `app:getInfo`，返回 `app.getVersion()` 等信息。
  - `host-app/renderer/app.js` 启动时用真实版本号填充侧栏 `.brand-ver`（如 `v1.1.0 · DC Meter`）与 OTA 输入框默认版本 `#ota-version`，消除 HTML 硬编码。

### 4.2 固件跨平台测试与发布清单

1. **Linux 测试脚本**：新增 `firmware/tests/run_all_tests.sh`（严格对齐 `run_all_tests.ps1` 的 7 套主机端 C 单元测试与 `-std=c11 -Wall -Wextra -Werror` 参数）。
2. **清单生成器**：新增 `firmware/tools/gen_manifest.py`，输入 `--version`、`--ota`、`--full`、`--out`、`--repo`、`--config`（默认读取根目录 `release.config.json` 中的 `minHostVersion` / `minBootloaderVersion`）、可选覆盖项 `--min-host-version` / `--min-bootloader-version`、`--changelog-file`（可选），校验 `ota <= 61440 B` 与 `full <= 65536 B`，计算 IEEE CRC32（与固件 `fw_crc32` 及上位机 `protocol.crc32` 一致）与 SHA256，生成 `firmware-manifest.json`：

```json
{
  "schemaVersion": 1,
  "version": "1.2.0",
  "versionU32": "0x00010200",
  "releaseDate": "2026-12-21",
  "minHostVersion": "1.1.0",
  "minBootloaderVersion": "1.0.0",
  "notesUrl": "https://github.com/HHU-FutureFlow/FF-PowerMeter/releases/tag/v1.2.0",
  "changelog": "...",
  "ota": {
    "file": "FF-PowerMeter-ota.bin",
    "size": 52224,
    "maxSize": 61440,
    "crc32": "0x12345678",
    "sha256": "<64-hex>",
    "url": "https://github.com/HHU-FutureFlow/FF-PowerMeter/releases/download/v1.2.0/FF-PowerMeter-ota.bin"
  },
  "full": {
    "file": "FF-PowerMeter-full.bin",
    "size": 56320,
    "sha256": "<64-hex>",
    "url": "https://github.com/HHU-FutureFlow/FF-PowerMeter/releases/download/v1.2.0/FF-PowerMeter-full.bin"
  }
}
```

3. **上位机发布索引生成（`scripts/gen-latest-release.mjs`）**：在 `release.yml` 的 `publish` 阶段汇总完所有安装包与固件后，生成扁平的 `latest-release.json` 一并上传到 GitHub Release，供 `external` 更新模式（未签名 macOS / Windows portable / Linux `.deb`）与自定义镜像复用，避免触发 GitHub API 匿名限流：

```json
{
  "schemaVersion": 1,
  "version": "1.2.0",
  "releaseDate": "2026-12-21",
  "notesUrl": "https://github.com/HHU-FutureFlow/FF-PowerMeter/releases/tag/v1.2.0",
  "releaseNotes": "...",
  "assets": {
    "win-x64-nsis": { "file": "FF-PowerMeter-1.2.0-win-x64.exe", "url": "..." },
    "win-x64-portable": { "file": "FF-PowerMeter-1.2.0-win-x64-portable.exe", "url": "..." },
    "mac-arm64-dmg": { "file": "FF-PowerMeter-1.2.0-mac-arm64.dmg", "url": "..." },
    "mac-x64-dmg": { "file": "FF-PowerMeter-1.2.0-mac-x64.dmg", "url": "..." },
    "linux-x64-appimage": { "file": "FF-PowerMeter-1.2.0-linux-x64.AppImage", "url": "..." },
    "linux-x64-deb": { "file": "FF-PowerMeter-1.2.0-linux-x64.deb", "url": "..." }
  }
}
```

### 4.3 Electron 多平台打包（`electron-builder`）

> 以下平台架构与图标方案为工程默认决定（Builder's call）：macOS 同时构建 `arm64`（`macos-latest`）与 `x64`（`macos-15-intel`）；应用图标基于侧栏现有波形 SVG 生成 `host-app/build/icon.svg` 与 `1024×1024` `host-app/build/icon.png` 占位（无需先等设计稿）。

- **依赖变更（`host-app/package.json`）**：
  - `dependencies`: 新增 `electron-updater`（`^6.3.9` 或当前兼容 Electron 35 的稳定版本）
  - `devDependencies`: 新增 `electron-builder`（`^25.1.8` 或当前兼容 Electron 35 的稳定版本）
  - `scripts`:
    - `"dist": "electron-builder --publish never"`
    - `"dist:dir": "electron-builder --dir --publish never"`
    - `"test": "node tests/protocol.test.js && node tests/update.test.js"`
- **配置文件（`host-app/electron-builder.yml`）**：
  - `appId`: `edu.hhu.futureflow.ff-powermeter`
  - `productName`: `FF-PowerMeter`
  - `directories.output`: `dist`
  - `npmRebuild`: `true`（确保 `serialport` 原生模块按目标 Electron ABI 与架构重编译）
  - `asar`: `true`（`electron-builder` 自动处理 `asarUnpack` 中的 `.node` 原生库，并显式保留 `asarUnpack: ["**/*.node"]`）
  - `extraResources`: 携带 `build/updater-meta.json`（CI 打包前写入 `{ "macSigned": true|false, "buildTarget": "..." }`；本地默认 `macSigned: false`）
  - `publish`: `[{ provider: github, owner: HHU-FutureFlow, repo: FF-PowerMeter, releaseType: draft }]`
  - 产物格式与命名（`artifactName: "FF-PowerMeter-${version}-${os}-${arch}.${ext}"`）：
    - **Windows** (`x64`): `nsis`（`oneClick: false`, `allowToChangeInstallationDirectory: true`, `createDesktopShortcut: true`）+ `portable`
    - **macOS** (`arm64`, `x64`): `dmg` + `zip`（`category: public.app-category.utilities`）
    - **Linux** (`x64`): `AppImage` + `deb`（`category: Utility`, `maintainer: HHU-FutureFlow`）
- **签名策略（可选 Secrets）**：
  - Windows：存在 `WIN_CSC_LINK` / `WIN_CSC_KEY_PASSWORD` 时启用签名，否则直接出未签名安装包。
  - macOS：存在 `MAC_CSC_LINK` / `MAC_CSC_KEY_PASSWORD`（及可选公证变量 `APPLE_ID` / `APPLE_APP_SPECIFIC_PASSWORD` / `APPLE_TEAM_ID`）时启用签名并写入 `macSigned: true`；否则设 `CSC_IDENTITY_AUTO_DISCOVERY=false` 并写入 `macSigned: false`。

### 4.4 上位机 OTA 自动更新（`host-app/electron/app-updater.js`）

- **用户设置持久化**：在 `app.getPath('userData')/app-settings.json` 保存：
  - `autoCheckUpdates`: `boolean`（默认 `true`）
  - `updateBaseUrl`: `string`（默认 `""`；留空时直连 GitHub Releases，填写后须为 `https://` 或 `http://localhost` / `http://127.0.0.1`）
- **统一镜像契约（`updateBaseUrl`）**：
  - 留空时默认直连 `https://github.com/HHU-FutureFlow/FF-PowerMeter/releases/latest/download`。
  - 填写自定义 `updateBaseUrl`（须为 `https://` 或 `http://localhost` / `http://127.0.0.1`，去尾斜杠）时，**采用扁平目录契约**——与 GitHub `releases/latest/download/` 结构完全一致：
    - `electron-updater`：`autoUpdater.setFeedURL({ provider: 'generic', url: updateBaseUrl })`（读取 `${updateBaseUrl}/latest*.yml` 与同名安装包）
    - `external` 上位机检测：读取 `${updateBaseUrl}/latest-release.json`，资产下载链接按 `${updateBaseUrl}/${asset.file}` 解析
    - 固件更新检测：读取 `${updateBaseUrl}/firmware-manifest.json`，固件下载链接按 `${updateBaseUrl}/${manifest.ota.file}` 解析（未配置 `updateBaseUrl` 时直接使用 `manifest.ota.url`）
  - 因此用户可直接填入任意静态镜像目录或 GitHub Releases 反向代理地址（如 `https://mirror.example.com/HHU-FutureFlow/FF-PowerMeter/releases/latest/download`），全部请求都会走镜像且不回退直连 GitHub。
- **三种更新模式判定（`resolveUpdateMode`）**：
  1. `dev`：`!app.isPackaged` → 仅展示「开发模式，不执行原地更新」，允许手动测试拉取 `latest-release.json` 查看云端最新版本。
  2. `auto`：已打包且支持 `electron-updater` 原地更新：
     - Windows NSIS（非 `PORTABLE_EXECUTABLE_FILE`）
     - Linux AppImage（`Boolean(process.env.APPIMAGE)`）
     - macOS 且 `updater-meta.json` 中 `macSigned === true`
  3. `external`：已打包但无法安全原地更新（未签名 macOS、Windows portable、Linux `.deb`）→ 拉取 `latest-release.json`（默认 `https://github.com/HHU-FutureFlow/FF-PowerMeter/releases/latest/download/latest-release.json` 或 `${updateBaseUrl}/latest-release.json`），比对 semver 后返回对应平台/架构资产直链与 Release 页面，点击「前往下载」调用 `shell.openExternal`。
- **`electron-updater` 行为**：
  - `autoUpdater.autoDownload = false`（由用户决定何时下载）
  - `autoUpdater.autoInstallOnAppQuit = true`
  - 若 `updateBaseUrl` 非空，调用 `autoUpdater.setFeedURL({ provider: 'generic', url: updateBaseUrl.replace(/\/$/, '') })`；否则默认使用 `electron-builder` 注入的 GitHub provider。
  - 启动后延迟 3 秒执行一次静默检查（仅在 `autoCheckUpdates === true` 时触发，离线或超时静默失败不弹报错 toast）。
  - 完整状态机：`idle` → `checking` → `available` / `up-to-date` / `error` → `downloading`（带进度）→ `downloaded`（点击「重启并安装」调用 `autoUpdater.quitAndInstall()`）。
- **IPC 契约（通过 `preload.js` 暴露）**：
  - `app:getInfo` → `{ version, platform, arch, isPackaged, updateMode, settings }`
  - `update:saveSettings` → 校验并持久化 `{ autoCheckUpdates, updateBaseUrl }`
  - `update:checkApp` → 触发上位机更新检查
  - `update:downloadApp` → 下载更新（仅 `auto` 模式）
  - `update:installApp` → 退出并安装（仅 `auto` 模式）
  - `update:openExternal` → 仅允许 `https:`（或 `http://localhost`）后打开外部浏览器
  - 事件 `event:appUpdate` → `{ state, mode, currentVersion, version, releaseNotes, releaseUrl, downloadUrl, progress, error }`

### 4.5 功率计固件更新检测与校验下载（`host-app/electron/fw-update-service.js`）

- **清单与固件下载地址**：
  - 默认清单：`https://github.com/HHU-FutureFlow/FF-PowerMeter/releases/latest/download/firmware-manifest.json`，固件使用 `manifest.ota.url`。
  - 配置了 `updateBaseUrl` 时：清单读取 `${updateBaseUrl}/firmware-manifest.json`，固件强制改为 `${updateBaseUrl}/${manifest.ota.file}`（遵循 §4.4 统一扁平镜像契约，避免下载仍直连 GitHub）。
  - 超时 10 秒，使用 `fetch`（主进程执行，自动跟随 GitHub 302 重定向到 CDN）。
- **纯逻辑判定函数（便于单元测试）**：
  - `compareSemver(a, b)`：比较 `v?X.Y.Z`
  - `parseManifest(raw)`：校验 `schemaVersion === 1`、版本格式、`ota.size`（`1..61440`）、`ota.crc32`（8 位 hex）、`ota.sha256`（64 位 hex）、`ota.url`（仅 `https:` 或 `http://localhost`）
  - `evaluateFirmwareUpdate({ fwVersion, blVersion }, manifest, hostVersion)`：
    - `updateAvailable`: `compareSemver(manifest.version, fwVersion) > 0`
    - `bootloaderCompatible`: `compareSemver(blVersion, manifest.minBootloaderVersion) >= 0`
    - `hostCompatible`: `compareSemver(hostVersion, manifest.minHostVersion) >= 0`
    - `canOta`: `updateAvailable && bootloaderCompatible && hostCompatible`
    - 区分状态：`update-available` / `up-to-date` / `ahead`（设备版本高于发布版）/ `incompatible`
  - `verifyFirmwareBuffer(buf, otaMeta)`：依次校验 `buf.length === otaMeta.size`、`buf.length <= APP_MAX_SIZE`、SHA256、IEEE CRC32。
- **缓存与原子写入**：
  - 下载时限制接收字节上限（≤ `61,440 B`），防异常大响应。
  - 校验通过后写入 `app.getPath('userData')/firmware-cache/FF-PowerMeter-ota-${version}.bin`（先写 `.tmp` 再 `renameSync`）。
  - 返回与 `inspectFirmwareFile()` 兼容的对象并附带 `version`，直接加载进现有 OTA 面板。
- **IPC 契约**：
  - `fw:checkUpdate`（入参 `{ fwVersion, blVersion }`，可空，空时仅拉取最新清单信息）
  - `fw:downloadUpdate`（入参 `manifest`，下载校验后返回本地文件信息）
  - 事件 `event:fwUpdateProgress` → `{ received, total, pct }`

### 4.6 界面改动

- **沿用现有 OTA 视图**：基于 commit `2513a9d` 重构后的 OTA 布局与元素 ID，不破坏既有拖拽/浏览/校验/日志交互。
- **侧栏底部更新区**：
  - 显示当前真实上位机版本（如 `v1.1.0`）、紧凑的「检查更新」按钮与「设置」弹窗触发按钮（含 `autoCheckUpdates` 开关与 `updateBaseUrl` 输入框）。
  - 当有新版本时显示可点击状态条（`auto` 模式支持「下载更新」→ 进度条 →「重启并安装」；`external` 模式显示「前往下载新版」）。
- **「固件升级」导航与页面**：
  - 检测到当前连接设备有兼容新固件时，侧栏「固件升级」按钮显示小圆点提示。
  - OTA 页面顶部新增紧凑的「云端固件检测」横幅卡片：显示设备当前 FW / BL 版本、云端最新版本、兼容性提示、「检查固件更新」按钮、「下载并载入 OTA」按钮与「查看更新日志」链接。
  - 下载校验完成后自动把 `.bin` 载入下方既有 OTA 区域并预填目标版本号，仍需用户手工点击「开始升级」。
  - 连上设备且 `GET_INFO` 成功后，若 `autoCheckUpdates === true`，后台静默触发一次 `fw:checkUpdate`。

### 4.7 GitHub Actions 工作流

#### `.github/workflows/ci.yml`
- **触发**：`push` 到 `main`、`pull_request` 到 `main`。
- **Job 1 `version-check`**（`ubuntu-latest`）：`node scripts/version.mjs check`。
- **Job 2 `firmware`**（`ubuntu-latest`）：安装 `gcc`、`gcc-arm-none-eabi`、`cmake`、`ninja-build`、`python3`，运行 `bash firmware/tests/run_all_tests.sh`，执行 `cmake --preset Release && cmake --build --preset Release`（含 ≤ 64 KB `pack_firmware` 门禁），上传构建产物（供检查，不发布）。
- **Job 3 `host-app`**（`ubuntu-latest` + `windows-latest`）：Node 22/24 执行 `cd host-app && npm ci && npm test`。

#### `.github/workflows/release.yml`
- **触发**：推送 `v[0-9]+.[0-9]+.[0-9]+` tag；或 `workflow_dispatch`（参数 `dry_run` 默认 `true`，可安全试跑而不创建 Release）。
- **权限**：`contents: write`。
- **Job 1 `validate`**（`ubuntu-latest`）：校验 `scripts/version.mjs check --tag <ref_name>`，并从 `CHANGELOG.md` 提取对应版本说明（若无则标记回退到 GitHub 自动生成说明）。
- **Job 2 `firmware`**（`ubuntu-latest`）：运行 C 单元测试 + 编译 Release 固件 + 调用 `gen_manifest.py` 生成 `firmware-manifest.json` → 上传 `release-firmware`。
- **Job 3 `host-app`**（矩阵并行）：
  - `windows-latest` (`win`, `x64`)
  - `macos-latest` (`mac`, `arm64`)
  - `macos-15-intel` (`mac`, `x64`)
  - `ubuntu-latest` (`linux`, `x64`)
  - 步骤：`npm ci` → `npm test` → 根据 Secrets 写入 `host-app/build/updater-meta.json` 并决定是否启用签名 → `electron-builder` 打包 → 上传安装包 + `latest*.yml` + `.blockmap`。
- **Job 4 `publish`**（`ubuntu-latest`，`needs: [validate, firmware, host-app]`，仅非 `dry_run` 执行）：
  - 汇总全部产物至 `dist-all/`。
  - 运行 `node scripts/gen-latest-release.mjs` 生成 `dist-all/latest-release.json`。
  - 生成统一 `SHA256SUMS.txt`（覆盖所有 `.bin`、`firmware-manifest.json`、`latest-release.json` 和各平台安装包）。
  - 使用 `softprops/action-gh-release@v2` 创建 **Draft** GitHub Release（附加 `dist-all/*` 与 `CHANGELOG.md` 说明），由维护者确认无误后点击 Publish 设为 Latest。

### 4.8 文档与发版流程
- `CHANGELOG.md`：采用 Keep a Changelog 格式，初始化 `[Unreleased]` 与 `[1.1.0]`。
- `docs/RELEASING.md`：记录完整发版步骤（`version.mjs bump` → 编写 CHANGELOG → 提交并打 tag → 推送触发 Draft Release → 验收产物并发布）、签名 Secrets 配置、以及可选 `updateBaseUrl` 镜像接入方式。

---

## 5. 测试与验证计划

1. **版本脚本单测**（`node --test scripts/version.test.mjs`）：覆盖 `check` 一致/不一致、`bump` 写入及 `--dry-run`、非法 semver 与 `>255` 溢出拒绝。
2. **上位机更新逻辑单测**（`host-app/tests/update.test.js`，接入 `npm test`）：覆盖 `compareSemver`、`parseManifest`、`evaluateFirmwareUpdate`（可升级 / 已最新 / 本地超前 / Bootloader 过低 / 上位机过低）、`verifyFirmwareBuffer`（正常 / 长度错 / >60 KB / CRC32 错 / SHA256 错）、`updateBaseUrl` 白名单校验、`resolveUpdateMode`（`dev` / `auto` / `external`）。
3. **固件测试**：运行 `firmware/tests/run_all_tests.ps1`（本地 Windows）与验证 `run_all_tests.sh` 语法及逻辑（CI Linux）；运行 `gen_manifest.py` 对现有 `Release` 构建产物做端到端清单校验。
4. **本地打包冒烟验证**：在 `host-app/` 运行 `npm run dist:dir`，验证 `electron-builder` 能正确打包 `serialport` 原生模块、`updater-meta.json` 与图标。
5. **Workflow 静态校验**：校验 `.github/workflows/ci.yml` 与 `.github/workflows/release.yml` YAML 语法与 job 依赖无误。

---

## 6. 留给实施阶段决定的细节
- `electron-builder` 与 `electron-updater` 的具体小版本号（以安装时兼容 Electron 35 的最新稳定版为准）。
- `host-app/renderer/styles.css` 中更新横幅与设置弹窗的具体配色/间距（复用现有 CSS 变量体系，保证深/浅色主题一致）。
- `firmware-manifest.json` 缓存检查节流策略（如同一会话内避免短时间重复请求，但手动点击「检查更新」始终立即请求）。
- 如需为 macOS `x64` 调整 runner 标签或临时禁用以节省 Actions 分钟数，可在 `release.yml` 矩阵中直接注释/配置。
