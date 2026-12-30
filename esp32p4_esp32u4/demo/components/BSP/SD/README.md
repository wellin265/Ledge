# SD — microSD 卡驱动（硬件 SDIO1 = IDF Slot0 + FATFS）

## 硬件连接

| 信号 | P4 引脚 | 说明 |
| --- | --- | --- |
| SD1_CLK | GPIO43 | SDMMC Slot0 时钟 |
| SD1_CMD | GPIO44 | SDMMC Slot0 命令线（需上拉） |
| SD1_D0 / D1 / D2 / D3 | GPIO39 / 40 / 41 / 42 | 4-bit 数据线（需上拉，驱动同时开内部弱上拉） |
| SD_DET | GPIO45 | 卡检测，**插卡拉低**（`cd_active_low=true`） |
| SD VDD | AXP2101 ALDO3 = 3.3V | 挂载前须由 AXP2101 驱动开启并稳定 |

**槽位隔离**：本驱动固定 `slot = SDMMC_HOST_SLOT_0`（硬件 SDIO1）；U4 ESSL 使用 `Slot1`（硬件 SDIO2，GPIO14~19），两者完全独立。非 4-bit 本驱动也支持 1-bit，但固定拒绝配置 Slot1。

## 用法示例

```cpp
SdCardConfig cfg = {};
cfg.clk_io = GPIO_NUM_43; cfg.cmd_io = GPIO_NUM_44; cfg.d0_io = GPIO_NUM_39;
cfg.d1_io = GPIO_NUM_40; cfg.d2_io = GPIO_NUM_41; cfg.d3_io = GPIO_NUM_42;
cfg.cd_io = GPIO_NUM_45; cfg.cd_active_low = true;
static SdCard sd(cfg);
esp_err_t ret = sd.mount(); /* 未插卡返回 ESP_ERR_NOT_FOUND，不会格式化 */
```

## 配置字段

| 字段 | 默认值 | 说明 |
| --- | --- | --- |
| `clk_io/cmd_io/d0..d3_io` | `GPIO_NUM_NC` | SDMMC 引脚（业务层必填） |
| `cd_io` / `cd_active_low` | `GPIO_NUM_NC` / `true` | 检测脚与有效电平 |
| `bus_width` | `4` | 4 或 1 |
| `slot` | `SDMMC_HOST_SLOT_0` | 只允许 Slot0 |
| `max_freq_khz` | `SDMMC_FREQ_DEFAULT` (20MHz) | 驱动字段默认速度优先稳定；本板业务层 `periph_demo.cpp` 显式配置为 `SDMMC_FREQ_HIGHSPEED`（40MHz） |
| `mount_point` | `"/sdcard"` | VFS 挂载路径 |
| `max_files` / `allocation_unit_size` | `5` / `16384` | 最大同时打开文件数 / FAT 分配单元大小 |
| `format_if_mount_failed` | `false` | 禁止自动格式化 |

## 方法

| 方法 | 说明 |
| --- | --- |
| `esp_err_t mount()` / `unmount()` | 挂载 FATFS / 卸载并释放卡与槽位（幂等；`mount() = initCard() + mountFat()`，`unmount() = unmountFat() + releaseCard()`） |
| `esp_err_t initCard()` / `releaseCard()` | 仅初始化 / 释放 SDMMC host、槽位与 `m_card`（不挂载 FATFS），供 USB MSC 裸扇区访问 |
| `esp_err_t mountFat()` / `unmountFat()` | 在卡已初始化前提下挂载 / 卸载 FATFS+VFS；`unmountFat()` **保持卡与槽位在线**，供 USB MSC 安全接管 |
| `bool cardPresent()` / `mounted()` | 读 SD_DET 插卡状态 / 当前挂载状态 |
| `esp_err_t info(SdCardInfo*)` | 填充 `mounted`/`present`/`capacity_bytes`（字节数）/`sector_size`/`name` |

## USB MSC（U 盘）共享配合

业务层 `main/APP/USB_MSC/usb_sd_service.cpp` 使用 `initCard()`/`unmountFat()` 将 FATFS 卸载而保留 `card()` 供 `tinyusb_msc_new_storage_sdmmc()` 裸块读写；进入 USB 前先通过播放器静默握手关闭所有本地 `FILE*`，退出 USB 后重新初始化卡并挂载 FATFS，避免 PC 与本地并发写同一 FAT 文件系统。
