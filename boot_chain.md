# 零洞 NX5 引导与启动链分析 (Lingdong NX5 Boot Chain Analysis)

[中文](#中文文档) | [English](#english-documentation)

---

<a id="中文文档"></a>

## 中文文档

本文档记录 **零洞 NX5 (Lingdong NX5)** 设备从硬件上电（SPL / U-Boot）到 Linux 内核、系统初始化脚本、原厂业务进程以及自定义启动钩子的完整启动流程。

---

### 启动总览

```text
上电 -> SPL (mtd0) -> U-Boot (mtd1)
                         ├─ 检查 mtd8 (update) 是否有有效 OTA 包
                         └─ 加载 Kernel (mtd4) + DTB (mtd3) + initrd (mtd5) -> bootz
                                 │
                                 ▼
                      Linux Kernel 4.9.138 -> /init (BusyBox init)
                                 │
                                 ▼
                      /etc/inittab -> /etc/init.d/rcS
                         ├─ S01logging (syslogd / klogd)
                         ├─ S10udev
                         ├─ S20urandom
                         ├─ S40network (ifup -a / ifconfig eth0 up)
                         └─ Sinit
                              ├─ 挂载 /system (mtdblock6, squashfs) & /data (mtdblock9, yaffs2)
                              ├─ /system/ko/loadkol.sh -i (加载硬件驱动与 MMZ)
                              ├─ /system/user/start_app.sh & (原厂业务链)
                              └─ /data/bin/start_app.sh & (自定义扩展钩子，需存在 data_app.sh)
```

---

### 1. Bootloader 阶段 (`mtd0` / `mtd1`)

1. **SPL (`mtd0`, 512 KiB)**：初始化基础时钟与 DDR（128 MiB），加载 U-Boot。
2. **U-Boot (`mtd1`, 1 MiB)**：
   - **OTA 检查 (`check_update`)**：检测 `mtd8`（`update` 分区，40 MiB）末尾是否存在合法的 `otainfo` 升级校验头（`partcnt`、`pagecnt`、`checksum`）。若有效则自动擦写目标分区并清空 `mtd8` 后重启；否则继续正常启动。
   - **内核加载 (`bootcmd`)**：
     ```text
     sf probe 0;
     sf read 0x40008000 0x280000 0x300000;
     sf read 0x41000000 0x200000 0x10000;
     sf read 0x41100000 0x900000 0x400000;
     bootz 0x40008000 - 0x41000000;
     ```
     - `0x40008000`：Linux 内核 (`zImage`)
     - `0x41000000`：设备树 (`dtb`)
     - `0x41100000`：initrd 根文件系统 (`mtd5`)
   - **内核启动参数 (`bootargs`)**：
     ```text
     earlyprintk initrd=0x41100000,0x400000 root=/dev/ram rw init=/init
     ```

---

### 2. 内核与 `init` 阶段 (`mtd4` / `mtd5`)

1. 内核将 `0x41100000` 处的 initrd 挂载为 `/`（`ext2`，7.8 MiB 内存盘），执行 `/init`（软链接至 `/bin/busybox`）。
2. BusyBox `init` 读取 `/etc/inittab`：
   - `::sysinit:` 依次挂载 `proc`（`/proc`）、`mount -o remount,rw /`、创建 `/dev/pts` 与 `/dev/shm`、执行 `mount -a`、设置主机名 `NX5`（`/etc/hostname`）。
   - 执行 `/etc/init.d/rcS`。
   - 串口控制台：`ttyS0::respawn:login -f root`（115200bps 免密登录根终端）。

---

### 3. 系统服务与驱动加载 (`/etc/init.d/rcS`)

`rcS` 按文件名顺序执行 `/etc/init.d/S??*`：

| 脚本 | 作用 |
| :--- | :--- |
| `S01logging` | 启动 `/sbin/syslogd -n` 与 `/sbin/klogd -n`（日志输出至 `/tmp/messages`） |
| `S10udev` | 设备节点初始化 |
| `S20urandom` | 初始化随机数熵池 |
| `S40network` | 执行 `/sbin/ifup -a`（仅配置 `lo`），并执行 `ifconfig eth0 up`、`ifconfig lo up` |
| `Sinit` | 核心挂载、驱动加载与应用拉起脚本（见下节） |

#### `Sinit` 执行流程
1. 创建 `/tmp/media`，挂载 `/dev/mtdblock6`（`squashfs` 只读）到 `/system`，挂载 `/dev/mtdblock9`（`yaffs2` 可读写）到 `/data`。
2. 进入 `/system/ko` 执行 `./loadkol.sh -i`：
   - 划分物理内存：`os_mem_size=96M`，`mmz_start=0x46000000`，`mmz_size=32M`。
   - 加载驱动：`mmz.ko` -> `fy_media.ko` -> `fybase.ko` -> `sys.ko` -> `lcm.ko (lcm=3 1024x600@60)` -> `vou.ko` -> `jpeg.ko` -> `vdu.ko` -> `vppu.ko` -> `fyfb.ko` -> `acw.ko` -> `tp.ko (gslX680)` -> `ssv6x5x.ko (SSV6006C Wi-Fi)` -> `hwtimer.ko` -> `ioctrl.ko`。
   - 通过 `devmem` 配置复用寄存器（`0x3f10001c`、`0x3f100020`）。
3. 后台启动 `/system/user/start_app.sh &`。
4. 检查 `/data/bin/data_app.sh` 是否存在：若存在，则 `chmod 777 data_app.sh` 并后台启动 `/data/bin/start_app.sh &`。

---

### 4. 原厂应用层启动链 (`/system/user/`)

1. **`/system/user/start_app.sh`**：
   - 写入 DNS 配置到 `/tmp/resolv.conf`，创建 `/dev/pts/0~5` 并挂载 `devpts`，启动 `telnetd &`。
   - 若不存在 `/data/productionTest` 产测标志文件，则启动 `./lingdong_app.sh &`。

2. **`/system/user/lingdong_app.sh`**：
   - 先执行 `ifconfig eth0 0.0.0.0 netmask 0.0.0.0` 与 `route add default gw 0.0.0.0`。
   - 配置 `PATH`、`LD_LIBRARY_PATH`、`QT_PLUGIN_PATH`、`TZ='CST-8'`。
   - 若 `/data/{conf,etc,yeelight,lvgl}` 缺失则从 `/system/user/etc/useretc/` 拷贝默认配置；比对 `/data/etc/version` 与系统版本 MD5，不一致时同步 `wav` 音频、Zigbee 模型库与设备库。
   - 依次启动核心业务进程：
     - `aciga_broker`：本地 IPC 消息总线
     - `aciga_devinfo`：设备信息管理，读取 `/data/etc/gateway.conf` 配置 `eth0` 与网络参数
     - `aciga_ult_dg`：底层诊断服务
     - `aciga_guardian`：业务守护进程，拉起 `aciga_z3gateway`（`/dev/ttyS3` Zigbee）、`mgw_bt`（`/dev/ttyS2` 蓝牙）、`aciga_yeelight`、`aciga_calllift`、`aciga_adaptor`、`aciga_child_dev`、`ota_module`（启动时会执行 `chmod 777 /data/ -R`）、`aciga_automation`、`aciga_client` 等
     - `aciga_lvgl`：LVGL 图形交互界面

---

### 5. 自定义扩展启动钩子 (`/data/bin/start_app.sh`)

利用 `Sinit` 中对 `/data/bin/data_app.sh` 的检测逻辑，通过部署 `/data/bin/start_app.sh` 实现开机自启：
1. 将 `/data/root/` 完整复制到内存盘 `/tmp/root_home/` 并 bind 挂载到 `/root`（同时生成 `README_NOT_PERSISTENT.txt` 提示），使 `/data/root/` 下的任意自定义配置（如 `.ssh/authorized_keys`、`.profile` 等）开机自动生效，同时避免运行期读写磨损 Flash。
2. 将 `/nohup.out` 软链接至 `/tmp/nohup.out`，将 `/etc/dropbear` 软链接至 `/data/dropbear/etc`，避免占满 `/` 内存盘。
3. 启动 `/data/dropbear/start_dropbear.sh`（Dropbear SSH 服务，端口 `22`）。
4. 从 `/dev/mtd7` 读取出厂 MAC 地址初始化 `eth0` 与 `wlan0`，启动 `wpa_supplicant` 与 `udhcpc`。
5. 若存在 `/data/bin/ha_panel`，则后台拉起 `/data/bin/ha_panel`；若同时存在 `/data/productionTest`，原厂 `lingdong_app.sh` 将被跳过，防止 `ota_module` 对 `/data/` 执行 `chmod 777 -R`。

---

<a id="english-documentation"></a>

## English Documentation

This document details the complete boot chain of the **Lingdong NX5 (零洞 NX5)** device, from power-on (SPL / U-Boot) through the Linux kernel, init scripts, stock services, and custom startup hooks.

---

### Boot Overview

```text
Power-on -> SPL (mtd0) -> U-Boot (mtd1)
                             ├─ Check mtd8 (update) for valid OTA header
                             └─ Load Kernel (mtd4) + DTB (mtd3) + initrd (mtd5) -> bootz
                                     │
                                     ▼
                          Linux Kernel 4.9.138 -> /init (BusyBox init)
                                     │
                                     ▼
                          /etc/inittab -> /etc/init.d/rcS
                             ├─ S01logging (syslogd / klogd)
                             ├─ S10udev
                             ├─ S20urandom
                             ├─ S40network (ifup -a / ifconfig eth0 up)
                             └─ Sinit
                                  ├─ Mount /system (mtdblock6, squashfs) & /data (mtdblock9, yaffs2)
                                  ├─ /system/ko/loadkol.sh -i (Load drivers & MMZ)
                                  ├─ /system/user/start_app.sh & (Stock application chain)
                                  └─ /data/bin/start_app.sh & (Custom hook if data_app.sh exists)
```

---

### 1. Bootloader Stage (`mtd0` / `mtd1`)

1. **SPL (`mtd0`, 512 KiB)**: Initializes base clocks and 128 MiB DDR, then loads U-Boot.
2. **U-Boot (`mtd1`, 1 MiB)**:
   - **OTA Check (`check_update`)**: Checks the end of `mtd8` (`update`, 40 MiB) for a valid `otainfo` header (`partcnt`, `pagecnt`, `checksum`). If valid, flashes target partitions, erases `mtd8`, and reboots.
   - **Kernel Load (`bootcmd`)**:
     ```text
     sf probe 0;
     sf read 0x40008000 0x280000 0x300000;
     sf read 0x41000000 0x200000 0x10000;
     sf read 0x41100000 0x900000 0x400000;
     bootz 0x40008000 - 0x41000000;
     ```
     - `0x40008000`: Linux kernel (`zImage`)
     - `0x41000000`: Device Tree Blob (`dtb`)
     - `0x41100000`: initrd rootfs (`mtd5`)
   - **Kernel Command Line (`bootargs`)**:
     ```text
     earlyprintk initrd=0x41100000,0x400000 root=/dev/ram rw init=/init
     ```

---

### 2. Kernel & `init` Stage (`mtd4` / `mtd5`)

1. The kernel mounts the initrd at `0x41100000` as `/` (`ext2`, 7.8 MiB RAM disk) and executes `/init` (symlink to `/bin/busybox`).
2. BusyBox `init` reads `/etc/inittab`:
   - `::sysinit:` mounts `proc`, remounts `/` rw, creates `/dev/pts` and `/dev/shm`, runs `mount -a`, and sets hostname `NX5`.
   - Executes `/etc/init.d/rcS`.
   - Serial console: `ttyS0::respawn:login -f root` (115200bps passwordless root shell).

---

### 3. System Services & Driver Loading (`/etc/init.d/rcS`)

| Script | Purpose |
| :--- | :--- |
| `S01logging` | Starts `/sbin/syslogd -n` & `/sbin/klogd -n` (logs to `/tmp/messages`) |
| `S10udev` | Device node initialization |
| `S20urandom` | Initializes entropy pool |
| `S40network` | Runs `/sbin/ifup -a` (`lo`), `ifconfig eth0 up`, `ifconfig lo up` |
| `Sinit` | Core mount, driver loading, and app launch script |

#### `Sinit` Flow
1. Mounts `/dev/mtdblock6` (`squashfs` RO) at `/system` and `/dev/mtdblock9` (`yaffs2` RW) at `/data`.
2. Runs `/system/ko/loadkol.sh -i`:
   - Configures memory split: `os_mem_size=96M`, `mmz_start=0x46000000`, `mmz_size=32M`.
   - Loads kernel modules: `mmz.ko`, `fy_media.ko`, `fybase.ko`, `sys.ko`, `lcm.ko (lcm=3 1024x600@60)`, `vou.ko`, `jpeg.ko`, `vdu.ko`, `vppu.ko`, `fyfb.ko`, `acw.ko`, `tp.ko (gslX680)`, `ssv6x5x.ko (SSV6006C Wi-Fi)`, `hwtimer.ko`, `ioctrl.ko`.
   - Configures pinmux registers via `devmem` (`0x3f10001c`, `0x3f100020`).
3. Launches `/system/user/start_app.sh &`.
4. Checks if `/data/bin/data_app.sh` exists; if present, `chmod 777`s it and launches `/data/bin/start_app.sh &`.

---

### 4. Stock Application Chain (`/system/user/`)

1. **`/system/user/start_app.sh`**: Configures `/tmp/resolv.conf`, `/dev/pts/0~5`, starts `telnetd &`, and launches `./lingdong_app.sh &` unless `/data/productionTest` exists.
2. **`/system/user/lingdong_app.sh`**: Resets `eth0`, exports `PATH`/`LD_LIBRARY_PATH`/`QT_PLUGIN_PATH`/`TZ='CST-8'`, initializes `/data` defaults from `/system/user/etc/useretc/`, and starts `aciga_broker`, `aciga_devinfo`, `aciga_ult_dg`, `aciga_guardian` (which supervises `aciga_z3gateway`, `mgw_bt`, `ota_module`, etc.), and `aciga_lvgl`.

---

### 5. Custom Startup Hook (`/data/bin/start_app.sh`)

Leveraging `Sinit`'s `/data/bin/data_app.sh` check, persistent deployments use `/data/bin/start_app.sh` to:
1. Copies `/data/root/` into `/tmp/root_home/` (`tmpfs`) and bind-mounts it onto `/root` (alongside `README_NOT_PERSISTENT.txt`), making custom `/data/root/` files and SSH `authorized_keys` take effect on boot while keeping runtime writes in RAM; symlinks `/etc/dropbear` -> `/data/dropbear/etc`.
2. Start Dropbear SSH (`/data/dropbear/start_dropbear.sh`, port `22`).
3. Restore factory MAC addresses from `/dev/mtd7` for `eth0` and `wlan0`, and start `wpa_supplicant` + `udhcpc`.
4. Launch `/data/bin/ha_panel` (while `/data/productionTest` prevents the stock `lingdong_app.sh` and `ota_module`'s `chmod 777 /data/ -R` from running).
