# SD — ESP32-S31 microSD（SDMMC 4-bit + FATFS）

## 硬件连接

| 信号 | GPIO | 说明 |
|---|---|---|
| CLK | GPIO24 | S31 SDMMC 固定 IO MUX |
| CMD | GPIO25 | 固定 IO MUX，需外部上拉 |
| D0 / D1 / D2 / D3 | GPIO20 / 21 / 22 / 23 | 4-bit，需外部上拉 |
| SD_DET | GPIO19 | 低有效，本驱动开启内部上拉 |
| VDD | AXP2101 ALDO4 | 3.3V，挂载前由业务层使能 |

## 用法示例

```cpp
static SdCard sd(makeSdCardConfig());
ESP_ERROR_CHECK(sd.mount());
SdCardInfo info;
sd.info(&info);
ESP_LOGI("APP", "SD %llu MiB", (unsigned long long)(info.capacity_bytes >> 20));
```

## 配置字段

| 字段 | 默认值 | 说明 |
|---|---|---|
| `clk_io` / `cmd_io` | `GPIO_NUM_NC` | 业务层必填 |
| `d0_io` .. `d3_io` | `GPIO_NUM_NC` | 业务层必填 |
| `cd_io` | `GPIO_NUM_NC` | SD_DET；NC 时跳过检测 |
| `cd_active_low` | `true` | 插入时检测脚为低 |
| `bus_width` | `4` | 1 或 4 |
| `max_freq_khz` | `SDMMC_FREQ_DEFAULT`（20MHz） | 优先稳定，不启用高速 |
| `mount_point` | `/sdcard` | FATFS 挂载点 |
| `max_files` | `5` | 同时打开文件上限 |
| `format_if_mount_failed` | `false` | 禁止自动格式化用户卡 |

## 方法

| 方法 | 说明 |
|---|---|
| `esp_err_t mount()` | 检查插卡并挂载，幂等；不格式化 |
| `esp_err_t unmount()` | 卸载 FATFS/SDMMC，幂等 |
| `bool cardPresent()` | 读取 SD_DET，已挂载直接返回 true |
| `esp_err_t info(SdCardInfo *)` | 返回挂载状态、容量、扇区大小、卡名 |
| `sdmmc_card_t *card()` | 获取底层句柄，供 `esp_vfs_fat_info` 等查询 |
