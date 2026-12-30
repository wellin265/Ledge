# U4 ESSL Wi-Fi 网卡固件（u4_essl_scanner）

本工程是运行在 **ESP32-U4WDH**（经典 ESP32 架构，IDF target 为 **`esp32`**，4MB 内封 **3.3V** Flash，无 PSRAM）上的最小 Wi-Fi 协处理器固件。ESP32-P4 作为 SDIO 主机通过 **ESSL**（`esp_serial_slave_link`）控制它在本地做 2.4GHz Wi-Fi STA 扫描并回传 AP 列表。

> 命名与硬件提示：
> - 工程与代码里的 **U4** 指 ESP32-U4WDH 芯片，**在原理图 `core` 页的位号是 `U3`**（原理图 `mic` 页的 `U4` 是一颗 ZTS6672 麦克风，不要搞混）。
> - target **只能写 `esp32`**（不存在 `esp32u4` target，也不是 RISC-V 芯片）；下面命令中的构建路径统一使用正斜杠，Git Bash 与 PowerShell 均可执行（续行写法分别给出）。

## 文件说明

- `main/sdio_link.c`：基于 IDF `driver/sdio_slave.h` 的传输层，`SDIO_SLAVE_SEND_PACKET` 模式，单包精确长度收发；收到合法包即标记 P4 在线。
- `main/link_protocol.h`：8 字节帧头（`magic=0xA5`）+ CRC8（多项式 `0x07`，覆盖 `type/len/seq/flags` 与 payload，不含 `magic/crc`）+ SDIO 传输 4 字节对齐 0 填充（填充不计入 `len` 与 CRC）。线格式与 P4 侧 `../main/APP/U4_ESSL_DEMO/u4_link_protocol.h` 一一对应，修改需两端同步。
- `main/main.c`：命令队列（`u4_mgr` 任务，栈 6144B、优先级 5）与 U4 本地 `esp_wifi` 状态机（`HELLO` / `WIFI_ENABLE` / `WIFI_SCAN_START` / `WIFI_DISABLE`）。Wi-Fi STA 启动后立即调用 `esp_wifi_set_max_tx_power(40)` 将最大发射功率限制为 **10 dBm**（40 个 0.25 dBm 单位；Kconfig 编译期默认上限仍是 20 dBm），单次最多上报 16 个非空 SSID。

## 硬件与 eFuse 前提（重要）

- **U4 侧 SDIO 固定引脚**（经典 ESP32 SDIO 从机 IOMUX，与本板 `SD2_*` 网络对应）：

  | 信号 | U4 GPIO / 复用脚名 | U3 芯片脚号 | 原理图网络标号 | 板上上拉 |
  | --- | --- | --- | --- | --- |
  | CLK | GPIO14 / MTMS | pin 17 | `SD2_CLK` | 无外接上拉 |
  | CMD | GPIO15 / MTDO | pin 21 | `SD2_CMD` | 47kΩ（R15）到 3.3V |
  | D0 | GPIO2 | pin 22 | `SD2_D0` | 47kΩ（R13）到 3.3V |
  | D1 | GPIO4 | pin 24 | `SD2_D1` | 47kΩ（R12）到 3.3V |
  | D2 | GPIO12 / MTDI | pin 18 | `SD2_D2` | 47kΩ（R17）到 3.3V |
  | D3 | GPIO13 / MTCK | pin 20 | `SD2_D3` | 47kΩ（R16）到 3.3V |

  注意：芯片 pin 27~32 的 `SD_DATA_*/SD_CMD/SD_CLK` 符号属于内封 flash/另一组引脚域，不是这里的 SDIO 从机信号。`MTDO`（CMD 脚）有 47kΩ 上拉，复位时锁存为高，保证 ROM 启动日志正常打印；不要随意去掉 R15 或在复位期间强拉低它。

- **UART0 控制台/下载**：`U0TXD = GPIO1 (pin 41)`（网络 `U4_TXD`，旁标 `P4_RX`）、`U0RXD = GPIO3 (pin 40)`（网络 `U4_RXD`，旁标 `P4_TX`），默认 115200 波特率。进 UART 下载模式需复位释放瞬间 U4 自身 `GPIO0=0`（pin 23，`U4_BOOT`）且 `GPIO2=0`（pin 22，`SD2_D0`），正常 `false` 模式下这些由 P4 自动驱动，无需外部跳线。
- **eFuse 必须固化 3.3V（不可逆，OTP）**：`XPD_SDIO_FORCE=1 / XPD_SDIO_REG=1 / XPD_SDIO_TIEH=1` 固定内部 `VDD_SDIO=3.3V`。因为 `GPIO12/MTDI` 兼作 `DAT2` 且板上有固定 47kΩ 上拉 R17，未烧 eFuse 的新芯片冷启动可能因 MTDI 为高而选到 1.8V，导致内封 3.3V flash 掉电无法启动。
  - **新芯片首次上板**：请回到上级 P4 工程，把 `main/APP/U4_ESSL_DEMO/u4_essl_demo.cpp` 的 `U4_ENABLE_UART_FLASH` 改为 `true` 后重新编译烧录 P4（完整方法与安全注意事项见 [`../README.md`](../README.md) 的「U4 eFuse 与固件烧录方法」第 0 节）。
  - eFuse 只能烧写一次，**严禁用于非 3.3V 内封 flash 的芯片**。

## 编译与合并镜像

### 1. 编译（IDF v6.1.1，`esp32` target）

建议在 PowerShell 或 Git Bash 中先激活 ESP-IDF v6.1.1 环境。以下在 **`demo/` 目录下**执行（构建目录放在 `demo/build/u4_essl_build`，不会污染 `u4_essl_slave/` 源码目录）：

- Git Bash：

  ```bash
  cd u4_essl_slave
  idf.py -B ../build/u4_essl_build set-target esp32 build
  ```

- PowerShell：

  ```powershell
  Set-Location u4_essl_slave
  idf.py -B ../build/u4_essl_build set-target esp32 build
  ```

### 2. 合并成 P4 UART 烧录用的单镜像

分区偏移与 `partitions.csv` 对应：bootloader `0x1000`（经典 ESP32 固定位置）、分区表 `0x8000`、`ota_data_initial` `0xd000`、app `0x10000`。合并后由 P4 写到 U4 Flash 的 **`0x0`** 地址（**不要**把合并文件写到 `0x10000`）。请确认 app 大小不超出 `ota_0`（`0x1c0000`）分区。

在 `demo/build/u4_essl_build` 目录下执行（或在 `demo/` 下直接用上面相对路径调整）：

- Git Bash：

  ```bash
  cd ../build/u4_essl_build
  python -m esptool --chip esp32 merge_bin -o ../../u4_fw/u4_essl_slave.bin \
    0x1000 bootloader/bootloader.bin \
    0x8000 partition_table/partition-table.bin \
    0xd000 ota_data_initial.bin \
    0x10000 u4_essl_scanner.bin
  ```

- PowerShell（单行，不用 `\` 续行）：

  ```powershell
  Set-Location ../build/u4_essl_build
  python -m esptool --chip esp32 merge_bin -o ../../u4_fw/u4_essl_slave.bin 0x1000 bootloader/bootloader.bin 0x8000 partition_table/partition-table.bin 0xd000 ota_data_initial.bin 0x10000 u4_essl_scanner.bin
  ```

### 3. 让 P4 烧录新合并的 U4 固件

1. 保持合并输出文件名严格为 `u4_essl_slave.bin`（P4 侧 C 符号名由文件名生成），并确保 `demo/u4_fw/` 下只有这一个 bin。
2. 因为 `u4_fw_bin.c` 由 `create_resources()` 在 **CMake 配置期**生成，仅 `idf.py build` 不会更新，替换 bin 后必须重新 `reconfigure`。
3. 将 P4 侧 `u4_essl_demo.cpp` 的 `U4_ENABLE_UART_FLASH` 置为 `true`，然后在 `demo/` 下执行（`<P4串口>` 按你的机器替换，如 `COM5`）：

   ```bash
   idf.py -p <P4串口> reconfigure flash
   ```

4. 烧录 P4 后在串口日志确认 `开始烧写 U4 ESSL 固件 (xxx B, MD5=...)` 的 MD5 与 `u4_fw/u4_essl_slave.bin` 文件 MD5 一致并显示 `U4 ESSL 固件烧写完成且 MD5 校验通过`。若中途失败，程序会自动释放 GPIO18 strapping 并复位 U4；若 flash 已被部分擦除，保持 `true` 重新复位 P4 完整烧录一次即可。成功后改回 `false` 可跳过每次开机的下载阶段。

## 仓库内预置合并镜像

`../u4_fw/u4_essl_slave.bin` 已随仓库附带（已加 `.gitignore` 例外）：

- 大小：`752736 B`
- MD5：`6e7c6c1956cbfa08830d82ca2165fcc9`
- 对应链路协议版本 `v1`。若你修改了 `u4_essl_slave` 协议或逻辑，请按上面步骤重新编译、合并并更新文件后再烧录。

## 链路协议摘要

所有消息共用一个 8 字节头：`magic(1B=0xA5), type(1B: 2=CMD, 3=EVENT), len(2B 小端, payload 长度不含填充), seq(2B), crc(1B CRC8), flags(1B)`，随后是 `len` 字节 payload，SDIO 单次包长向上按 4 字节对齐补 0。

### 命令（P4 → U4，`type=2`，`payload[0]` 为 opcode）

| opcode | 名称 | 参数 | 说明 |
| --- | --- | --- | --- |
| 1 | `LINK_CMD_HELLO` | 无 | U4 回 `READY` + 当前 `WIFI_STATE` |
| 16 | `LINK_CMD_WIFI_ENABLE` | 无 | 初始化并启动 Wi-Fi STA（若未启动），限制 TX 功率 10 dBm，回 `state=ON(1)` |
| 17 | `LINK_CMD_WIFI_DISABLE` | 无 | 停止并反初始化 Wi-Fi，回 `state=IDLE(0)` |
| 18 | `LINK_CMD_WIFI_SCAN_START` | 无 | 非阻塞启动扫描（若尚未使能 Wi-Fi 会先自动使能），回 `state=SCANNING(2)` |

### 事件（U4 → P4，`type=3`，`payload[0]` 为 event code）

下表“负载格式”指 `payload[0]`（事件码）**之后**的参数部分：

| code | 名称 | 参数格式（接在 `code` 后） | 说明 |
| --- | --- | --- | --- |
| 1 | `LINK_EVT_READY` | `u8 version` | 协议版本（当前 1） |
| 7 | `LINK_EVT_ERROR` | `u8 err_code` | 未知命令等错误码（err_code 即未知 opcode） |
| 11 | `LINK_EVT_WIFI_STATE` | `u8 state, u8 reason` | 状态变化（`IDLE=0, ON=1, SCANNING=2, CONNECTING=3, CONNECTED=4, ERROR=5`）；扫描完成后回到 `ON(1)` 代表本轮结束，`reason` 非 0 表示失败原因码 |
| 12 | `LINK_EVT_WIFI_SCAN_RESULT` | `u8 ssid_len, char ssid[32], i8 rssi, u8 authmode` | 参数固定 35 字节（整条事件 payload 含 code 为 36 字节），扫描完成事件之前发送；`ssid` 未用字节补 0，`authmode` 为 IDF `wifi_auth_mode_t` 枚举值 |
