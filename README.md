# 零洞 NX5 Home Assistant 触控面板 (Lingdong NX5 HA Panel)

[![License: GPL v3](https://img.shields.io/badge/License-GPLv3-blue.svg)](LICENSE)

[中文](#中文文档) | [English](#english-documentation)

---

<a id="中文文档"></a>

## 中文文档

### 1. 项目简介与功能特性

本项目为 **零洞 NX5 (Lingdong NX5)** 嵌入式智能中控屏（双核 Cortex-A7 / 128 MiB RAM / `1024×600` MIPI 电容触控屏）定制开发了一套基于 **LVGL 9.2.2** 的原生 **Home Assistant** 控制面板，彻底替代原厂封闭应用，支持零修改恢复原厂系统。

**我们能做什么：**
- **原生 Home Assistant 控制**：通过 REST API 与 WebSocket 实时同步实体状态，支持 HTTPS/TLS（内置 CA 证书加载）与局域网直连。
- **丰富的卡片类型（12×8 流式网格自适应排版）**：
  - **开关 / 灯光 / 按键 (`switch` / `light` / `button`)**：支持普通开关、可调光滑动条（`dimmable`）、实体状态颜色与 MDI 图标映射。
  - **传感器 (`sensor`)**：支持单行/多行布局（`single` / `multi`）、折线/填充历史曲线（`line` / `fill`）、自定义颜色。
  - **空调 (`climate`)**：高密度紧凑排版，单屏可同显 16 台空调；支持设定温度 `+/-`、传感器实时温度、模式/风速下拉选择与边框状态指示。
  - **窗帘 (`cover`)**：支持开/停/关及实时位置进度条控制。
  - **扫地机器人 (`vacuum`)**：支持启动/暂停、停止、回充及电量/状态显示。
  - **监控摄像头 (`camera`)**：基于 NX5 硬件解码器（`FY_MPI_VDEC`）与硬件缩放器（`FY_MPI_VGS`）实现多路 RTSP 子码流同屏实时预览（实测可稳定同显 16 路），点击任意画面切换全屏主码流（点击任意位置退出），支持无圆角 1px 紧凑拼接与拉伸/16:9 比例切换。
- **可视化编辑与配置热重载**：
  - 支持在设备屏幕直接开启 **Card Edit Mode** 增删改页面、面板与卡片。
  - 主程序持续监控 `/data/etc/ha_dashboard.json` 修改时间，检测到变更自动校验并热重载（若 JSON 不合法则弹窗提示并自动回退）。
- **板载硬件与网络管理**：
  - **网络配置**：Wi-Fi 扫描与连接（`wpa_supplicant`）、以太网 DHCP / 静态 IP 配置、独立弹窗持续 Ping 测试。
  - **硬件控制**：LCD 亮度调节（`/dev/gl_ioctrl`）、4 颗物理按键独立 LED、3 路 PWM RGB 氛围灯（含呼吸模式）、4 个物理按键事件监听。
  - **安全刷机**：支持临时内存/数据区试运行与一键持久化安装，随时可在设置中恢复原厂 UI。

---

### 2. 界面预览 (实机 `/dev/fb0` 截图)

| 灯光控制 (`Lighting`) | 传感器与历史曲线 (`Sensors`) |
| :---: | :---: |
| ![Lighting](docs/images/lighting.png) | ![Sensors](docs/images/sensors.png) |

| 16 路空调总控 (`HVAC`) | 16 路硬件解码监控 (`Cameras`) |
| :---: | :---: |
| ![HVAC](docs/images/hvac.png) | ![Cameras](docs/images/cameras.png) |

| 系统与网络设置 (`Settings`) |
| :---: |
| ![Settings](docs/images/settings.png) |

---

### 3. 从初始状态编译

#### 3.1 宿主机依赖
需要一台 Linux 主机（或 WSL2），安装基础工具链依赖：`curl`、`tar`、`make`、`ssh`、`python3`。

#### 3.2 编译主程序 `ha_panel`（静态链接 musl）
主程序使用 `arm-linux-musleabi-gcc` 静态编译，不依赖板载系统动态库：

```bash
# 方式一：使用脚本自动下载交叉编译工具链与 LVGL 9.2.2 并编译
./scripts/deploy_panel.sh <NX5_IP>

# 方式二：手动编译（需先指定 TOOLCHAIN 与 LVGL_DIR）
cd ha_panel
make -j$(nproc) \
  TOOLCHAIN=/path/to/arm-linux-musleabi-cross/bin \
  LVGL_DIR=/path/to/lvgl-9.2.2
```

编译产物为 `ha_panel/ha_panel`（约 `840 KB`）。

#### 3.3 编译硬件解码伴生进程 `vdec_helper`（可选，用于摄像头功能）
`vdec_helper` 通过 `dlopen` 调用 NX5 `/system/lib/` 下的 glibc 动态库（`libVideoDec.so` 等），需使用 **ARM glibc 软浮点/softfp 工具链**（链接器 `/lib/ld-linux.so.3`）动态编译：

```bash
arm-linux-gnueabi-gcc -O2 -mfpu=neon -mfloat-abi=softfp \
  ha_panel/vdec_helper.c -o ha_panel/vdec_helper -ldl -lpthread -lm
```

---

### 4. 临时安装与持久部署

零洞 NX5 原厂系统开启了串口免密 root 及 Telnet 调试（默认密码通常为 `123456`）。

#### 4.1 二进制包免编译一键安装（推荐，基于 GitHub Releases）
无需克隆仓库或配置交叉编译环境，即使是**全新未开启 SSH 的原厂设备**，也可直接通过以下命令一步到位完成 Dropbear SSH 引导、`ha_panel` 与 `vdec_helper` 部署（需原厂 Telnet 可用，默认密码 `123456`）：

```bash
# 一键下载最新 Release 二进制并部署到 NX5（将 <NX5_IP> 替换为设备 IP）
bash -c "$(curl -fsSL https://raw.githubusercontent.com/manors/NX5/main/scripts/install_release.sh)" -- <NX5_IP>

# 如需指定版本（例如 v0.0.1）：
bash -c "$(curl -fsSL https://raw.githubusercontent.com/manors/NX5/main/scripts/install_release.sh)" -- <NX5_IP> v0.0.1
```

> 发布新版本时，只需推送形如 `v*` 的 Git Tag（如 `git tag v0.0.1 && git push origin v0.0.1`），GitHub Actions 会自动编译 `ha_panel`、`vdec_helper` 并发布 Release 压缩包与 `SHA256SUMS.txt`。

#### 4.2 源码临时安装（重启即恢复原厂）
在宿主机配置 `scripts/env.sh` 或直接传参执行一键脚本：

```bash
./scripts/setup.sh <NX5_IP> [telnet_password]
```

该脚本会自动完成：
1. 通过 `scripts/deploy_ssh.sh` 在 `/tmp/dropbear` 拉起临时 Dropbear SSH 服务。
2. 上传 CA 根证书到 `/data/etc/ca-certificates.crt`（用于 Home Assistant HTTPS 请求）。
3. 停止原厂 `aciga_*` 进程，上传图标字体 `/data/etc/mdi.ttf`（如存在）、`ha_panel` 到 `/data/bin/ha_panel` 与 `vdec_helper` 到 `/data/bin/vdec_helper` 并立即启动。

#### 4.3 持久部署（开机自启）
NX5 引导脚本 `/etc/init.d/Sinit` 会在启动时检查 `/data/bin/data_app.sh` 是否存在，若存在则执行 `/data/bin/start_app.sh`。

1. 在设备屏幕进入 **Settings -> System**。
2. 点击 **Persistent Install**（持久化安装）：
   - 程序会自动创建 `/data/productionTest`（阻止原厂 `lingdong_app.sh` 启动）、`/data/bin/data_app.sh` 与 `/data/bin/start_app.sh`。
   - 同时持久化 Dropbear SSH、网卡 MAC 初始化、Wi-Fi/ETH 自动连接及 `/data/bin/ha_panel` 开机自启。
3. **恢复原厂 UI**：在同一界面点击 **Restore Default UI**（删除上述钩子文件）并重启设备，即可无缝回到原厂界面。

> **注意（`/root` 目录非持久化）**：为避免交互式命令历史（`.ash_history`）频繁写入 Flash，开机脚本会将 `/tmp/root_home`（内存盘）挂载到 `/root`。因此运行期直接写入 `/root` 的文件（如新执行 `ssh-copy-id` 添加的公钥）在重启后会丢失；如需持久化新添加的 SSH 公钥，请在执行 `ssh-copy-id` 后于屏幕再次点击 **Persistent Install**（会自动将其合并保存至 `/data/root/.ssh/authorized_keys`），或直接编辑 `/data/root/.ssh/authorized_keys`。

---

### 5. 配置文件格式

设备端运行时配置均保存在 `/data/etc/`（不纳入 Git 版本管理）：
- **系统与 HA 连接配置**：`/data/etc/ha_panel.json`（由界面 Settings 自动生成与保存，包含 `ha_url`、`ha_token`、`ha_lan_ip`、`ha_insecure`、亮度、RGB、按键灯、以太网配置）。
- **仪表盘布局配置**：`/data/etc/ha_dashboard.json`。首次启动若文件不存在，会自动生成内置演示配置；支持通过文件修改时间戳自动热重载。

#### `ha_dashboard.json` 结构说明

```json
{
  "grid_columns": 12,
  "grid_rows": 8,
  "pages": [
    {
      "title": "Lighting",
      "icon": "mdi:lightbulb-on",
      "subpages": [
        {
          "title": "B2",
          "items": [
            {
              "type": "panel",
              "title": "走廊",
              "column_span": 6,
              "row_span": 4,
              "grid_columns": 2,
              "grid_rows": 2,
              "show_background": true,
              "show_border": true,
              "gap": 8,
              "items": [
                {
                  "type": "light",
                  "title": "顶灯",
                  "icon": "mdi:ceiling-light",
                  "entity_id": "switch.example_light",
                  "column_span": 1,
                  "row_span": 1,
                  "dimmable": false
                }
              ]
            }
          ]
        }
      ]
    }
  ]
}
```

#### 节点字段说明 (`panel` 与各类 `card`)
| 字段 | 适用类型 | 默认值 | 说明 |
| :--- | :--- | :--- | :--- |
| `type` | 全部 | `"switch"` | `panel` / `light` / `switch` / `button` / `sensor` / `climate` / `cover` / `vacuum` / `camera` |
| `title` | 全部 | `""` | 显示标题（`panel` 为空时不占用标题行高度） |
| `icon` | 页面 / 卡片 | `""` | Material Design Icons 名称，如 `"mdi:ceiling-light"` |
| `entity_id` | 卡片 | `""` | HA 实体 ID；`camera` 类型此处填 **SD 子码流 RTSP URL** |
| `hd_url` | `camera` | `""` | 全屏时加载的 **HD 主码流 RTSP URL** |
| `column_span` / `row_span` | 全部 | `1` / `1` | 在父级网格中占据的列数与行数（流式自动排版） |
| `grid_columns` / `grid_rows` | `panel` | `2` / `2` | 子面板内部网格行列数 |
| `show_background` / `show_border` | `panel` | `true` | 是否显示面板背景与边框 |
| `gap` | `panel` | 自动 | 子卡片间距（px）；`camera` 面板默认 `1`，其他默认 `8` |
| `radius` | 卡片 | 自动 | 卡片圆角（px）；`camera` 默认 `0`，其他默认 `8` |
| `keep_aspect` | `camera` | `false` | `false` 忽略比例拉伸撑满，`true` 保持 16:9 比例 |
| `dimmable` | `light` | `false` | 是否显示亮度调节滑条 |
| `sensor_layout` | `sensor` | `"multi"` | `"multi"`（多行+大图表）或 `"single"`（紧凑单行） |
| `show_chart` / `chart_style` | `sensor` | `true` / `"line"` | 是否显示历史曲线；`"line"` 折线或 `"fill"` 填充 |
| `title_color` / `value_color` / `chart_color` | `sensor` | 默认配色 | 十六进制颜色字符串，如 `"#10B981"` |

---

### 6. 文件结构

```text
NX5/
├── README.md                 # 本说明文档
├── hardware_info.md          # NX5 硬件规格、Flash 分区与 ioctl 逆向文档
├── boot_chain.md             # NX5 上电引导与系统启动链分析
├── docs/images/              # README 实机截图
├── scripts/                  # 部署与初始化辅助脚本
│   ├── setup.sh              # 首次一键临时安装（SSH + CA + ha_panel）
│   ├── deploy_panel.sh       # 编译并部署 ha_panel
│   ├── deploy_ssh.sh         # 通过 Telnet 注入临时 Dropbear SSH
│   └── env.sh                # 默认 IP 与依赖检查
└── ha_panel/                 # 面板核心源码
    ├── Makefile              # 静态交叉编译构建脚本
    ├── main.c                # 主入口、LVGL/fb0 双缓冲 VSync、热重载监听
    ├── lv_conf.h             # LVGL 9.2.2 裁剪与渲染配置
    ├── dash_cfg.c / .h       # 仪表盘 JSON 解析、校验、序列化与默认模板
    ├── app_cfg.c / .h        # 系统配置读写 (/data/etc/ha_panel.json)
    ├── ha_api.c / .h         # Home Assistant REST/WS 客户端与历史数据拉取
    ├── ui_dashboard.c / .h   # 侧边栏、Subpage 与 12×8 流式网格布局调度
    ├── ui_editor.c / .h      # 屏幕端可视化 Edit Card / Panel 编辑器
    ├── ui_settings.c / .h    # 系统设置、HA 配置、硬件测试与持久化安装
    ├── ui_network.c / .h     # Wi-Fi 扫描连接、ETH 配置与弹窗 Ping 工具
    ├── card_common.h         # 卡片运行时结构体 card_rt_t 与接口声明
    ├── card_switch.c         # light / switch / button 卡片
    ├── card_sensor.c         # sensor 卡片（含图表）
    ├── card_climate.c        # climate 空调卡片
    ├── card_cover.c          # cover 窗帘卡片
    ├── card_vacuum.c         # vacuum 扫地机卡片
    ├── card_camera.c         # camera 监控卡片
    ├── cam_mgr.c / .h        # 共享内存帧同步与全屏切换调度
    ├── vdec_helper.c         # 独立硬件解码进程（RTSP + VDEC + VGS + NEON）
    ├── hw_io.c / .h          # /dev/gl_ioctrl 与 /dev/vo 硬件抽象
    ├── net_mgr.c / .h        # wpa_cli / udhcpc / ifconfig 网络管理封装
    └── app_fonts.c / mdi_icons.c  # 内置中文字体与 MDI 图标映射表
```

---

### 7. 二次开发引导

#### 7.1 新增自定义卡片类型
1. **配置字段**：若需新增配置属性，在 `ha_panel/dash_cfg.h` 的 `dash_node_t` 中添加字段，并在 `dash_cfg.c` 的 `dash_node_new()`、`parse_node()` 和 `write_node()` 中同步解析与序列化。
2. **卡片实现**：在 `ha_panel/card_common.h` 中扩展 `card_rt_t` 控件指针并声明 `card_<type>_build()`、`card_<type>_update()`（及可选 `card_<type>_click()`），新建 `ha_panel/card_<type>.c` 实现渲染与状态刷新。
3. **注册分发**：
   - 将新 `.c` 文件加入 `ha_panel/Makefile` 的 `APP_SRCS`。
   - 在 `ha_panel/ui_dashboard.c` 的 `render_items()` 和 `ui_dashboard_refresh_states()` 中添加对应 `type` 分支。
   - 在 `ha_panel/ui_editor.c` 中补充类型下拉选项及专属属性编辑控件。

#### 7.2 硬件接口与显示注意事项
- **内存限制**：NX5 总物理内存 128 MiB（OS 96 MiB + MMZ 32 MiB），开发多路媒体或大缓存功能时需严格控制内存与 VDEC VB 块数量。
- **单句柄独占**：`/dev/gl_ioctrl` 仅允许单进程打开，子进程（如 `udhcpc`、`vdec_helper`）务必注意 FD 继承问题（使用 `O_CLOEXEC`）。
- **按钮防误触**：所有可点击控件建议移除 `LV_OBJ_FLAG_PRESS_LOCK`，确保手指移出按钮边界松开时不触发误点击。
- 更多底层硬件与引导细节请参阅 [hardware_info.md](hardware_info.md) 与 [boot_chain.md](boot_chain.md)。

---

### 8. 功能规划 (Roadmap)

- [ ] **实现蓝牙代理**：基于板载蓝牙/BLE 模组（`/dev/ttyS2`）实现 Home Assistant Bluetooth Proxy。
- [ ] **实现 Zigbee 代理**：基于板载 Zigbee 模组（`/dev/ttyS3`，`115200bps`）实现 Zigbee 串口透传 / 网关代理（兼容 Zigbee2MQTT / ZHA）。
- [ ] **实现声音输入与输出**：基于 `acw.ko`（`/dev/acw-0`）与 `libAudioIn.so` / `libAudioOut.so` / `libAudioCodec.so` 实现提示音/MP3 播放、HA TTS 语音播报以及麦克风推流至 Home Assistant Assist。
- [ ] **实现远程语音广播与对讲**：支持按住按键（物理按键或屏幕按钮）说话，单播或广播到预设远端设备，并支持双向实时语音对讲。

---

### 9. 开源协议 (License)

本项目基于 **[GNU General Public License v3.0 (GPL-3.0)](LICENSE)** 协议开源。任何衍生或二次分发作品须继续以 GPL-3.0 协议开放源码。

---

<a id="english-documentation"></a>

## English Documentation

### 1. Overview & Features

This project provides a native **Home Assistant** touch control panel built on **LVGL 9.2.2** for the **Lingdong NX5 (零洞 NX5)** embedded wall panel (dual-core Cortex-A7, 128 MiB RAM, `1024×600` MIPI capacitive touchscreen). It completely replaces the stock closed firmware UI while remaining 100% reversible.

**Key Capabilities:**
- **Native Home Assistant Integration**: Real-time state synchronization and service calls via REST API & WebSocket, supporting HTTPS/TLS (with CA bundle) and local LAN connections.
- **Rich Card Types (12×8 Auto-Flow Grid)**:
  - **Switch / Light / Button (`switch` / `light` / `button`)**: Toggle controls, `dimmable` brightness sliders, state colors, and MDI icons.
  - **Sensor (`sensor`)**: `multi` or compact `single`-line layout, historical `line` or `fill` charts, customizable colors.
  - **Climate (`climate`)**: High-density layout fitting 16 thermostats on a single screen with `+`/`-` target temperature, ambient temperature, HVAC mode & fan speed dropdowns, and border state indicators.
  - **Cover (`cover`)**: Open / Stop / Close controls with live position bar.
  - **Vacuum (`vacuum`)**: Start/Pause, Stop, Return-to-Dock controls with battery and status display.
  - **Camera (`camera`)**: Hardware-accelerated multi-stream RTSP decoding (`FY_MPI_VDEC`) and hardware scaling (`FY_MPI_VGS`) supporting up to **16 simultaneous sub-streams** on a single page; tap any feed for fullscreen HD main-stream playback (tap anywhere to exit). Defaults to borderless 1px-gap stretched tiling (`gap`, `radius`, and `keep_aspect` are configurable).
- **On-Screen Visual Editor & Config Hot-Reload**:
  - Toggle **Card Edit Mode** directly on the touchscreen to add, edit, or delete pages, panels, and cards.
  - Automatically watches `/data/etc/ha_dashboard.json` modification time and hot-reloads changes with syntax validation and automatic rollback on error.
- **Hardware & Network Management**:
  - **Network**: Wi-Fi scan & connect (`wpa_supplicant`), Ethernet DHCP/Static IP, and a live-streaming popup Ping tool.
  - **Hardware I/O**: LCD backlight PWM (`/dev/gl_ioctrl`), 4 physical key LEDs, 3-channel PWM RGB status LED (including breathing mode), and 4 physical key inputs.
  - **Safe Deployment**: Run non-persistently in RAM/data first, or enable **Persistent Install** from the Settings UI; restore the stock UI at any time.

---

### 2. Screenshots (Captured from `/dev/fb0`)

| Lighting (`Lighting`) | Sensors & Charts (`Sensors`) |
| :---: | :---: |
| ![Lighting](docs/images/lighting.png) | ![Sensors](docs/images/sensors.png) |

| 16-Way HVAC (`HVAC`) | 16-Way Hardware RTSP (`Cameras`) |
| :---: | :---: |
| ![HVAC](docs/images/hvac.png) | ![Cameras](docs/images/cameras.png) |

| Settings & Network (`Settings`) |
| :---: |
| ![Settings](docs/images/settings.png) |

---

### 3. Building from Scratch

#### 3.1 Host Prerequisites
A Linux host (or WSL2) with `curl`, `tar`, `make`, `ssh`, and `python3`.

#### 3.2 Build `ha_panel` (Static musl Binary)
`ha_panel` is statically linked with `arm-linux-musleabi-gcc` and requires no runtime libraries on the device:

```bash
# Option A: Automatically download toolchain + LVGL 9.2.2, build, and deploy
./scripts/deploy_panel.sh <NX5_IP>

# Option B: Manual build
cd ha_panel
make -j$(nproc) \
  TOOLCHAIN=/path/to/arm-linux-musleabi-cross/bin \
  LVGL_DIR=/path/to/lvgl-9.2.2
```

#### 3.3 Build `vdec_helper` (Optional, for RTSP Camera Streams)
`vdec_helper` dynamically `dlopen`s vendor libraries (`/system/lib/libVideoDec.so`, etc.) built against glibc EABI5 (`/lib/ld-linux.so.3`). Compile it using an **ARM glibc softfp toolchain**:

```bash
arm-linux-gnueabi-gcc -O2 -mfpu=neon -mfloat-abi=softfp \
  ha_panel/vdec_helper.c -o ha_panel/vdec_helper -ldl -lpthread -lm
```

---

### 4. Temporary Run & Persistent Deployment

#### 4.1 One-Liner Binary Release Installation (No Build Required, Recommended)
Deploy pre-built `dropbearmulti`, `ha_panel`, and `vdec_helper` directly from GitHub Releases without cloning the repo or setting up a cross-compiler—even on a **fresh stock NX5 without SSH** (via Telnet bootstrap, default password `123456`):

```bash
# Download latest release binaries and deploy to NX5
bash -c "$(curl -fsSL https://raw.githubusercontent.com/manors/NX5/main/scripts/install_release.sh)" -- <NX5_IP>

# Or pin a specific release tag (e.g. v0.0.1):
bash -c "$(curl -fsSL https://raw.githubusercontent.com/manors/NX5/main/scripts/install_release.sh)" -- <NX5_IP> v0.0.1
```

> Pushing a `v*` tag (e.g. `git tag v0.0.1 && git push origin v0.0.1`) automatically triggers GitHub Actions to build `ha_panel` and `vdec_helper` and publish a GitHub Release with `SHA256SUMS.txt`.

#### 4.2 Source-Based Non-Persistent Setup (Reverts on Reboot)
```bash
./scripts/setup.sh <NX5_IP> [telnet_password]
```
This script:
1. Starts a temporary Dropbear SSH server in `/tmp/dropbear` via `scripts/deploy_ssh.sh`.
2. Uploads `/data/etc/ca-certificates.crt` for HTTPS Home Assistant endpoints.
3. Stops the stock `aciga_*` processes, uploads `/data/etc/mdi.ttf` (if present), `/data/bin/ha_panel`, and `/data/bin/vdec_helper`, and launches `ha_panel`.

#### 4.3 Persistent Deployment (Autostart)
The stock `/etc/init.d/Sinit` script automatically executes `/data/bin/start_app.sh` if `/data/bin/data_app.sh` exists.
1. On the NX5 screen, navigate to **Settings -> System**.
2. Tap **Persistent Install**: creates `/data/productionTest`, `/data/bin/data_app.sh`, and `/data/bin/start_app.sh` to persist Dropbear SSH, MAC/network initialization, and `ha_panel` autostart.
3. To revert to the factory UI, tap **Restore Default UI** on the same screen and reboot.

> **Note (`/root` is non-persistent)**: To avoid wearing Flash with interactive shell history (`.ash_history`), the startup hook bind-mounts `/tmp/root_home` (`tmpfs`) onto `/root`. Files written to `/root` at runtime (e.g., new keys added via `ssh-copy-id`) will not survive a reboot unless you tap **Persistent Install** again on the screen (which merges them into `/data/root/.ssh/authorized_keys`) or edit `/data/root/.ssh/authorized_keys` directly.

---

### 5. Configuration Format

Runtime configs live in `/data/etc/` (excluded from Git):
- `/data/etc/ha_panel.json`: Home Assistant URL/token, LCD brightness, RGB/key LEDs, and Ethernet settings (managed via Settings UI).
- `/data/etc/ha_dashboard.json`: Dashboard layout (auto-generated from a built-in template on first boot; hot-reloaded on file modification).

#### Key Node Properties (`panel` & Cards)
- **Top-level**: `grid_columns` (default `12`), `grid_rows` (default `8`), `pages` -> `subpages` -> `items`.
- **Common**: `type` (`panel`, `light`, `switch`, `button`, `sensor`, `climate`, `cover`, `vacuum`, `camera`), `title`, `icon` (`mdi:...`), `entity_id`, `column_span`, `row_span`.
- **Panel-only**: `grid_columns`, `grid_rows`, `show_background`, `show_border`, `gap` (auto: `1` for camera panels, `8` otherwise).
- **Card-specific**:
  - `radius` (auto: `0` for `camera`, `8` otherwise).
  - `light`: `dimmable` (`bool`).
  - `sensor`: `sensor_layout` (`"multi"` / `"single"`), `show_chart` (`bool`), `chart_style` (`"line"` / `"fill"`), `title_color`, `value_color`, `chart_color`.
  - `camera`: `entity_id` (SD RTSP URL), `hd_url` (HD RTSP URL for fullscreen), `keep_aspect` (`false` stretches to fill, `true` preserves 16:9).

---

### 6. Project Structure

- `ha_panel/main.c`: Entry point, LVGL `fbdev` double-buffering + VSync, JSON file watcher.
- `ha_panel/dash_cfg.c/.h`, `app_cfg.c/.h`: JSON config parsing, validation, and serialization.
- `ha_panel/ha_api.c/.h`: Home Assistant REST/WebSocket client & history fetcher.
- `ha_panel/ui_dashboard.c`, `ui_editor.c`, `ui_settings.c`, `ui_network.c`: Layout engine, visual editor, settings, and network manager.
- `ha_panel/card_*.c` & `card_common.h`: Modular card renderers (`switch`, `sensor`, `climate`, `cover`, `vacuum`, `camera`).
- `ha_panel/cam_mgr.c/.h` & `vdec_helper.c`: Shared-memory video bridge and hardware VDEC+VGS RTSP decoder.
- `ha_panel/hw_io.c/.h` & `net_mgr.c/.h`: `/dev/gl_ioctrl`, `/dev/vo`, `wpa_cli`, and `udhcpc` wrappers.

---

### 7. Secondary Development Guide

1. **Adding a New Card Type**:
   - Add any new config fields to `dash_node_t` in `ha_panel/dash_cfg.h` and update `dash_node_new()`, `parse_node()`, and `write_node()` in `ha_panel/dash_cfg.c`.
   - Add widget handles to `card_rt_t` and declare `card_<type>_build()` / `card_<type>_update()` in `ha_panel/card_common.h`, then implement `ha_panel/card_<type>.c`.
   - Add the new source file to `APP_SRCS` in `ha_panel/Makefile` and wire it into `ui_dashboard.c` and `ui_editor.c`.
2. **Hardware Constraints**:
   - Total RAM is 128 MiB (96 MiB OS + 32 MiB MMZ at `0x46000000`); keep VDEC VB pool sizes conservative when scaling channel counts.
   - `/dev/gl_ioctrl` only allows a single open file descriptor; use `O_CLOEXEC` and avoid leaking FDs into child processes.
   - Remove `LV_OBJ_FLAG_PRESS_LOCK` on interactive widgets so dragging off a button before release does not trigger unintended clicks.
   - See [hardware_info.md](hardware_info.md) and [boot_chain.md](boot_chain.md) for full hardware and boot-chain documentation.

---

### 8. Roadmap

- [ ] **Bluetooth Proxy**: Implement a Home Assistant Bluetooth Proxy using the onboard BLE module (`/dev/ttyS2`).
- [ ] **Zigbee Proxy**: Implement a Zigbee serial bridge / coordinator proxy over the onboard Zigbee module (`/dev/ttyS3`, `115200bps`, for Zigbee2MQTT / ZHA).
- [ ] **Audio Input & Output**: Implement audio playback, Home Assistant TTS announcements, and microphone streaming to HA Assist via `acw.ko` (`/dev/acw-0`) and `libAudioIn.so` / `libAudioOut.so` / `libAudioCodec.so`.
- [ ] **Remote Voice Broadcast & Intercom**: Support push-to-talk (via physical keys or on-screen button) to unicast or broadcast voice to preset remote endpoints, as well as two-way intercom.

---

### 9. License

This project is licensed under the **[GNU General Public License v3.0 (GPL-3.0)](LICENSE)**. Any derivative or redistributed works must also be released under the GPL-3.0 license.
