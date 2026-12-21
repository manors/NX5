# 零洞 NX5 硬件配置与系统信息 (Lingdong NX5 Hardware & System Info)

[中文](#中文文档) | [English](#english-documentation)

---

<a id="中文文档"></a>

## 中文文档

- **设备主机名**: `NX5`（终端 Banner: `LINGDONG` / `Welcome to X5 Linux OS`）
- **固件版本**: `2.3.2(54)`（`UBOOT_VERSION=1.0.1` / `KERNEL_VERSION=1.0.1` / `ROOTFS_VERSION=1.0.1` / `DATA_VERSION=1.0.1`）
- **内核版本**: `Linux 4.9.138 #96 SMP armv7l`（Buildroot `2016.11` + BusyBox `v1.25.1`）

---

### 1. 主控与计算资源

| 项目 | 规格与实测信息 |
| :--- | :--- |
| **SoC / 平台** | `ARM-DPCHIP`（设备树 `compatible`: `nx5arm,dpchip`） |
| **CPU 架构** | 双核 ARMv7（Cortex-A7，`CPU implementer: 0x41`，`CPU part: 0xc07`，`revision: 5`） |
| **算力与特性** | `1280.00 BogoMIPS`/核，`640.00 MHz` arch timer；支持 `half thumb fastmult vfp edsp neon vfpv3 tls vfpv4 idiva idivt vfpd32 lpae evtstrm` |
| **物理内存 (RAM)** | 总计 **128 MiB**（物理起始地址 `0x40000000`）：<br>• **96 MiB** 分配给 Linux OS（`/proc/meminfo` `MemTotal: 91664 kB`，约 89.5 MiB）<br>• **32 MiB** 作为 MMZ 多媒体专用连续内存（`0x46000000`，`mmz_size=32M`） |

---

### 2. 存储与 Flash 分区

- **Flash 芯片**: `XTX26G02C` 3.3V SPI NAND（Manufacturer ID: `0x0b`, Chip ID: `0x12`）
- **容量与几何参数**: **256 MiB** SLC NAND，块擦除大小 `128 KiB`，页大小 `2048 B`，OOB `64 B`

#### MTD 分区表 (`/proc/mtd`)

| 分区 | 大小 (Hex / 换算) | 擦除块 | 名称 | 挂载点 / 文件系统 / 用途 |
| :--- | :--- | :--- | :--- | :--- |
| `mtd0` | `0x00080000` (512 KiB) | `0x20000` | `spl` | 一级引导程序 (SPL) |
| `mtd1` | `0x00100000` (1 MiB) | `0x20000` | `uboot` | U-Boot 引导程序（内含 `bootargs` / `bootcmd`） |
| `mtd2` | `0x00080000` (512 KiB) | `0x20000` | `logo` | 开机 Logo |
| `mtd3` | `0x00080000` (512 KiB) | `0x20000` | `dtb` | 设备树二进制 (Device Tree Blob) |
| `mtd4` | `0x00680000` (6.5 MiB) | `0x20000` | `kernel` | Linux 内核 (`zImage`) |
| `mtd5` | `0x00900000` (9 MiB) | `0x20000` | `rootfs` | initrd 根文件系统（`ext2` 挂载于 `/`，`7.8M`） |
| `mtd6` | `0x02800000` (40 MiB) | `0x20000` | `system` | **SquashFS 只读**挂载于 `/system`（压缩后 `32.4M`，未压缩 `70.4M`） |
| `mtd7` | `0x00080000` (512 KiB) | `0x20000` | `config` | 出厂配置 JSON（`mac`、`did`、`key`、`checkValue`） |
| `mtd8` | `0x02800000` (40 MiB) | `0x20000` | `update` | OTA 升级分区 |
| `mtd9` | `0x09d00000` (157 MiB) | `0x20000` | `user` | **YAFFS2 可读写**挂载于 `/data`（剩余约 `130M`） |

---

### 3. 显示、触摸与多媒体硬件

| 模块 | 详细配置 |
| :--- | :--- |
| **显示屏** | MIPI 接口液晶屏（`lcm.ko lcm=3`，`1024x600@60fps`），32 bpp，`/dev/fb0` 虚拟分辨率 `1024x1200`（双缓冲），配合 `vou.ko`、`fyfb.ko` |
| **触摸屏** | `gslX680` 电容触摸芯片，I2C 接口 `/dev/i2c-0`（地址 `0x40`），对应 `/dev/input/event0`（`mouse0`），驱动 `tp.ko` |
| **媒体编解码** | `fy_media.ko`、`fybase.ko`、`sys.ko`、`vdu.ko`（视频解码）、`vppu.ko`（视频前后处理）、`jpeg.ko`（JPEG 编解码） |
| **音频** | `acw.ko` 音频编解码驱动，GPIO66 控制扬声器功放使能（支持 AEC 回声消除） |

---

### 4. 网络与无线通信外设

| 接口 / 设备 | 硬件与驱动信息 |
| :--- | :--- |
| **有线以太网 (`eth0`)** | `dwceqos`（`1b800000.ethernet`，irq `144`），`10/100Mbps`，MAC `78:91:DE:xx:xx:xx` |
| **Wi-Fi (`wlan0`)** | **SSV6006C**（SDIO 接口，驱动 `ssv6x5x.ko`，`MODALIAS=platform:SSV6006C`），MAC `78:91:DE:xx:xx:yy` |
| **UART 串口 (`ttyS0`~`ttyS3`)** | • `ttyS0` (`0x18400000`, irq 132)：调试控制台<br>• `ttyS1` (`0x18300000`, irq 133)<br>• `ttyS2` (`0x18200000`, irq 134)：连接 **蓝牙 / BLE 模组**（`mgw_bt`）<br>• `ttyS3` (`0x18600000`, irq 135)：连接 **Zigbee 模组**（`115200bps`，`aciga_z3gateway`） |

---

### 5. U-Boot 启动参数（位于 `/dev/mtd1`）

- **`bootargs`**:
  ```text
  earlyprintk initrd=0x41100000,0x400000 root=/dev/ram rw init=/init
  ```
- **`bootcmd`**:
  ```text
  sf probe 0;sf read 0x40008000 0x280000 0x300000;sf read 0x41000000 0x200000 0x10000;sf read 0x41100000 0x900000 0x400000;bootz 0x40008000 - 0x41000000;
  ```

---

### 6. 实测硬件控制接口 (`/dev/gl_ioctrl` & `/dev/vo`)

> 注意：`/dev/gl_ioctrl` 同时仅允许一个进程打开（建议带 `O_CLOEXEC`）。

- **LCD 电源与背光**：
  - `/dev/vo`：需先绑定 `voDev(0)` (`0x40044f00`)、设置 `pub_attr` (`0x403c4f04`, `MIPI 1024x600@60`)、使能 (`0x4f02`) 并保持文件句柄打开。
  - `/dev/gl_ioctrl`：`0x866` (`lcd_pwr_pio`: `1` 开 / `0` 关)、`0x869` (`bk_on_pio`: `1`)、`0x86a` (`bk_off_pio`: `0`)、`0x867` (PWM 亮度 `0`~`10`)。
- **4 个物理按键（`key0_pio` ~ `key3_pio`）**：
  - 通过 `read(fd, &ev, 4)` 读取 4 字节事件（可用 `0x86c` 主动触发一次状态读取）。
  - `(ev >> 8) & 0x0F`（即 `0x0000F*FF` 中的 `*` 位，低电平有效）：
    - Key 1: `0xE` (`bit 0 = 0`)
    - Key 2: `0xD` (`bit 1 = 0`)
    - Key 3: `0xB` (`bit 2 = 0`)
    - Key 4: `0x7` (`bit 3 = 0`)
    - 全松开: `0xF`
- **4 颗按键独立 LED 指示灯（`led0_pio` ~ `led3_pio`）**：
  - `ioctl`：`0x862` (Key 1 LED)、`0x863` (Key 2 LED)、`0x864` (Key 3 LED)、`0x865` (Key 4 LED)，参数 `1` 点亮、`0` 熄灭。
- **3 路 PWM RGB 状态灯（支持混色）**：
  - `ioctl`：**`0x86e` (Red)**、**`0x86f` (Green)**、**`0x870` (Blue)**。
  - 参数：`0` 熄灭，`1`~`99` 调节亮度百分比，`>= 100` 开启呼吸闪烁模式。

---

<a id="english-documentation"></a>

## English Documentation

- **Hostname**: `NX5` (Console Banner: `LINGDONG` / `Welcome to X5 Linux OS`)
- **Firmware Version**: `2.3.2(54)` (`UBOOT_VERSION=1.0.1` / `KERNEL_VERSION=1.0.1` / `ROOTFS_VERSION=1.0.1` / `DATA_VERSION=1.0.1`)
- **Kernel**: `Linux 4.9.138 #96 SMP armv7l` (Buildroot `2016.11` + BusyBox `v1.25.1`)

---

### 1. SoC & Compute Resources

| Item | Specifications |
| :--- | :--- |
| **SoC / Platform** | `ARM-DPCHIP` (Device Tree `compatible`: `nx5arm,dpchip`) |
| **CPU Architecture** | Dual-core ARMv7 (Cortex-A7, `CPU implementer: 0x41`, `CPU part: 0xc07`, `revision: 5`) |
| **Performance & ISA** | `1280.00 BogoMIPS`/core, `640.00 MHz` arch timer; features: `half thumb fastmult vfp edsp neon vfpv3 tls vfpv4 idiva idivt vfpd32 lpae evtstrm` |
| **Physical RAM** | **128 MiB** total (base `0x40000000`):<br>• **96 MiB** assigned to Linux OS (`/proc/meminfo` `MemTotal: 91664 kB`, ~89.5 MiB)<br>• **32 MiB** reserved as contiguous MMZ multimedia memory (`0x46000000`, `mmz_size=32M`) |

---

### 2. Storage & Flash Partitions

- **Flash Chip**: `XTX26G02C` 3.3V SPI NAND (Manufacturer ID: `0x0b`, Chip ID: `0x12`)
- **Capacity & Geometry**: **256 MiB** SLC NAND, erase block `128 KiB`, page size `2048 B`, OOB `64 B`

#### MTD Partition Table (`/proc/mtd`)

| Partition | Size (Hex / Human) | Erase Size | Name | Mount / Filesystem / Purpose |
| :--- | :--- | :--- | :--- | :--- |
| `mtd0` | `0x00080000` (512 KiB) | `0x20000` | `spl` | First-stage bootloader (SPL) |
| `mtd1` | `0x00100000` (1 MiB) | `0x20000` | `uboot` | U-Boot bootloader (`bootargs` / `bootcmd`) |
| `mtd2` | `0x00080000` (512 KiB) | `0x20000` | `logo` | Boot logo |
| `mtd3` | `0x00080000` (512 KiB) | `0x20000` | `dtb` | Device Tree Blob |
| `mtd4` | `0x00680000` (6.5 MiB) | `0x20000` | `kernel` | Linux kernel (`zImage`) |
| `mtd5` | `0x00900000` (9 MiB) | `0x20000` | `rootfs` | initrd rootfs (`ext2` mounted at `/`, `7.8M`) |
| `mtd6` | `0x02800000` (40 MiB) | `0x20000` | `system` | **Read-only SquashFS** at `/system` (`32.4M` compressed, `70.4M` uncompressed) |
| `mtd7` | `0x00080000` (512 KiB) | `0x20000` | `config` | Factory JSON config (`mac`, `did`, `key`, `checkValue`) |
| `mtd8` | `0x02800000` (40 MiB) | `0x20000` | `update` | OTA update partition |
| `mtd9` | `0x09d00000` (157 MiB) | `0x20000` | `user` | **Read-write YAFFS2** at `/data` (~`130M` free) |

---

### 3. Display, Touch & Multimedia Hardware

| Module | Details |
| :--- | :--- |
| **Display** | MIPI LCD (`lcm.ko lcm=3`, `1024x600@60fps`), 32 bpp, `/dev/fb0` virtual resolution `1024x1200` (double-buffered), backed by `vou.ko` & `fyfb.ko` |
| **Touchscreen** | `gslX680` capacitive touch controller on `/dev/i2c-0` (`0x40`), `/dev/input/event0` (`mouse0`), driver `tp.ko` |
| **Media Codec** | `fy_media.ko`, `fybase.ko`, `sys.ko`, `vdu.ko` (video decoder), `vppu.ko` (video pre/post-processing), `jpeg.ko` |
| **Audio** | `acw.ko` audio codec driver, GPIO66 controls speaker amplifier enable (supports AEC) |

---

### 4. Network & Wireless Peripherals

| Interface / Device | Hardware & Driver Info |
| :--- | :--- |
| **Ethernet (`eth0`)** | `dwceqos` (`1b800000.ethernet`, irq `144`), `10/100Mbps`, MAC `78:91:DE:xx:xx:xx` |
| **Wi-Fi (`wlan0`)** | **SSV6006C** (SDIO, driver `ssv6x5x.ko`, `MODALIAS=platform:SSV6006C`), MAC `78:91:DE:xx:xx:yy` |
| **UART (`ttyS0`~`ttyS3`)** | • `ttyS0` (`0x18400000`, irq 132): Debug console<br>• `ttyS1` (`0x18300000`, irq 133)<br>• `ttyS2` (`0x18200000`, irq 134): **Bluetooth / BLE module** (`mgw_bt`)<br>• `ttyS3` (`0x18600000`, irq 135): **Zigbee module** (`115200bps`, `aciga_z3gateway`) |

---

### 5. U-Boot Parameters (`/dev/mtd1`)

- **`bootargs`**:
  ```text
  earlyprintk initrd=0x41100000,0x400000 root=/dev/ram rw init=/init
  ```
- **`bootcmd`**:
  ```text
  sf probe 0;sf read 0x40008000 0x280000 0x300000;sf read 0x41000000 0x200000 0x10000;sf read 0x41100000 0x900000 0x400000;bootz 0x40008000 - 0x41000000;
  ```

---

### 6. Reverse-Engineered Hardware Control (`/dev/gl_ioctrl` & `/dev/vo`)

> Note: `/dev/gl_ioctrl` only allows one open file descriptor at a time (always open with `O_CLOEXEC`).

- **LCD Power & Backlight**:
  - `/dev/vo`: Bind `voDev(0)` (`0x40044f00`), set `pub_attr` (`0x403c4f04`, `MIPI 1024x600@60`), enable (`0x4f02`), and keep the FD open.
  - `/dev/gl_ioctrl`: `0x866` (`lcd_pwr_pio`: `1` on / `0` off), `0x869` (`bk_on_pio`: `1`), `0x86a` (`bk_off_pio`: `0`), `0x867` (PWM brightness `0`~`10`).
- **4 Physical Keys (`key0_pio` ~ `key3_pio`)**:
  - Read 4-byte events via `read(fd, &ev, 4)` (use `0x86c` to poll current state).
  - `(ev >> 8) & 0x0F` (active-low nibble in `0x0000F*FF`):
    - Key 1: `0xE` (`bit 0 = 0`)
    - Key 2: `0xD` (`bit 1 = 0`)
    - Key 3: `0xB` (`bit 2 = 0`)
    - Key 4: `0x7` (`bit 3 = 0`)
    - Released: `0xF`
- **4 Key LEDs (`led0_pio` ~ `led3_pio`)**:
  - `ioctl`: `0x862` (Key 1), `0x863` (Key 2), `0x864` (Key 3), `0x865` (Key 4); arg `1` = on, `0` = off.
- **3-Channel PWM RGB Status LED (Color Mixing)**:
  - `ioctl`: **`0x86e` (Red)**, **`0x86f` (Green)**, **`0x870` (Blue)**.
  - Arg: `0` = off, `1`~`99` = duty cycle %, `>= 100` = breathing blink mode.
