/*
 * SPDX-FileCopyrightText: 2026 Ledge
 *
 * SPDX-License-Identifier: Apache-2.0
 */

/**
 * @brief ESP32-P4 经 UART 给 ESP32-U4WDH 烧 eFuse 与 ESSL Wi-Fi 网卡固件，
 *        再经 ESSL（SDIO Slot1）将 U4 作为 P4 的 Wi-Fi 网卡做扫描验证。
 *
 * 板级接线（P4 侧）：
 *   UART1_TX = GPIO37 -> U4_RXD（U4 侧 pin 40 U0RXD / GPIO3，网络标号 U4_RXD）
 *   UART1_RX = GPIO38 -> U4_TXD（U4 侧 pin 41 U0TXD / GPIO1，网络标号 U4_TXD）
 *   GPIO3    -> U4_EN（U4 CHIP_PU，外置 10kΩ 下拉 R3，运行时必须保持推挽高电平）
 *   GPIO2    -> U4_IO0（U4 GPIO0，boot strapping，外接 10kΩ 上拉 R7）
 *   GPIO18   -> U4_IO2（U4 GPIO2 / SDIO DAT0，Joint Download Boot strapping 脚，外接 47kΩ 上拉 R13）
 *   SDIO2（IDF SDMMC Slot1，SD 卡占用 SDIO1/Slot0）:
 *     CLK=17, CMD=16, D0=18, D1=19, D2=14, D3=15
 *
 * 注意：U4 的 IO12(MTDI, 芯片 pin 18) 是 flash 电压 strapping 且兼作 SDIO DAT2，
 * 板上 DAT2 固定焊有 47kΩ 上拉（R17）到 3.3V，软件无法选择“烧完 eFuse 才允许上拉”。
 * 未固化 eFuse 的新芯片冷启动会因 MTDI 被上拉高而把 VDD_SDIO 选为 1.8V，导致内封
 * 3.3V flash 掉电；必须先烧写 XPD_SDIO_FORCE / XPD_SDIO_REG / XPD_SDIO_TIEH = 1
 * 忽略 MTDI 电平、永久锁定 VDD_SDIO=3.3V（操作不可逆，仅限 3.3V 内封 flash 的 U4WDH）。
 */
#include "u4_essl_demo.hpp"

#include <cstring>
#include <atomic>
#include "esp_err.h"
#include "esp_log.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "driver/gpio.h"
#include "driver/uart.h"
#include "driver/sdmmc_host.h"
#include "sdmmc_cmd.h"
#include "esp_timer.h"
#include "esp_heap_caps.h"

#include "esp_serial_slave_link/essl.h"
#include "esp_serial_slave_link/essl_sdio.h"
#include "u4_link_protocol.h"

#include "esp_loader.h"
#include "esp_loader_efuse.h"
#include "esp32_port.h"
#include "efuse/esp32/esp_loader_efuse_table.h"

static const char *TAG = "U4_ESSL_DEMO";

/* ---------------- 板级接线与测试参数 ---------------- */
static constexpr gpio_num_t U4_EN_IO = GPIO_NUM_3;
static constexpr gpio_num_t U4_BOOT_IO = GPIO_NUM_2;
static constexpr gpio_num_t U4_DAT0_STRAP_IO = GPIO_NUM_18;
static constexpr gpio_num_t P4_UART_TX_IO = GPIO_NUM_37;
static constexpr gpio_num_t P4_UART_RX_IO = GPIO_NUM_38;
static constexpr uint32_t U4_FLASH_BAUD = 230400;
static constexpr uint32_t U4_FLASH_BLOCK_SIZE = 1024;

/*
 * U4 eFuse / 固件烧录开关（源码内常量，非 menuconfig 项；烧录方法完整保留在此）：
 *   true  = 每次启动经 UART1 连接 U4 ROM bootloader：烧写 flash 3.3V eFuse（已为 1/1/1 自动跳过）
 *           并将 u4_fw/u4_essl_slave.bin 写到 0x0（含 MD5 校验），再复位启动；
 *           用于新芯片首次固化 3.3V eFuse 或切换/更新 U4 固件，全流程耗时约 45s（其中烧录约 38s）。
 *           若任一步失败，会调用 recoverU4AfterFlashFailure() 释放 GPIO18 strapping 并复位 U4，
 *           跳过本次 ESSL 测试；若 flash 已被部分擦除，需保持 true 重新完整烧录成功。
 *   false = 当前默认：不烧 eFuse、不烧固件；仅通过 UART 连接 ROM 只读检查 3 个 3.3V eFuse 位，
 *           随后释放 strapping 正常复位启动 U4 并做 ESSL Wi-Fi 扫描。注意：eFuse 非 1/1/1（如新芯片）
 *           仅告警、不中断启动流程，但 flash 电压可能错误导致 U4 或 ESSL 初始化失败；
 *           若 initU4SerialPort() 失败走 startU4WithoutFlashing() 兜底，则不执行 eFuse 检查。
 * 切换方法：修改本常量 → idf.py -p <P4串口> build flash（U4 固件替换见 README 烧录章节）。
 */
static constexpr bool U4_ENABLE_UART_FLASH = false;

/* ESSL SDIO 主机参数：与已验证的 P4+U4WDH 板级配置一致 */
static constexpr gpio_num_t SD2_PIN_CLK = GPIO_NUM_17;
static constexpr gpio_num_t SD2_PIN_CMD = GPIO_NUM_16;
static constexpr gpio_num_t SD2_PIN_D0  = GPIO_NUM_18;
static constexpr gpio_num_t SD2_PIN_D1  = GPIO_NUM_19;
static constexpr gpio_num_t SD2_PIN_D2  = GPIO_NUM_14;
static constexpr gpio_num_t SD2_PIN_D3  = GPIO_NUM_15;
/* 提升到 40MHz：与 SD 卡 Slot0 同为 host_div=4/card_div=0，跨槽切换无需重配共享分频器，消除时钟重配冲突 */
static constexpr uint32_t ESSL_SDIO_FREQ_KHZ = 40000;
static constexpr uint32_t ESSL_INIT_TIMEOUT_MS = 1000;
static constexpr uint32_t ESSL_SEND_TIMEOUT_MS = 100;
static constexpr int64_t ESSL_HELLO_RETRY_US = 500 * 1000LL;
static constexpr int64_t ESSL_SCAN_TIMEOUT_US = 15000 * 1000LL;

/* 由 CMake bin2array 从 u4_fw/u4_essl_slave.bin 生成（bootloader + partition + ota_data + app，@0x0） */
extern "C" {
extern const uint8_t u4_essl_slave_bin[];
extern const uint32_t u4_essl_slave_bin_size;
extern const uint8_t u4_essl_slave_bin_md5[];
}

static esp_loader_t s_loader = {};
static esp32_port_t s_u4Port = {};
static volatile bool s_u4MonitorEnabled = false;

/* 供 UI 读取的只读网络快照（由 ESSL 任务写入，UI 任务读取） */
static portMUX_TYPE s_uiMux = portMUX_INITIALIZER_UNLOCKED;
static U4ApBrief s_topAp[5] = {};
static uint8_t s_topApCount = 0;
static int s_lastApCount = -1;
static std::atomic<bool> s_efuseOk{false};

/**
 * @brief 把 esp_loader_error_t 转成可读字符串
 */
static const char *loaderErrorName(esp_loader_error_t err)
{
    switch (err) {
    case ESP_LOADER_SUCCESS: return "SUCCESS";
    case ESP_LOADER_ERROR_FAIL: return "FAIL";
    case ESP_LOADER_ERROR_TIMEOUT: return "TIMEOUT";
    case ESP_LOADER_ERROR_IMAGE_SIZE: return "IMAGE_SIZE";
    case ESP_LOADER_ERROR_INVALID_MD5: return "INVALID_MD5";
    case ESP_LOADER_ERROR_INVALID_PARAM: return "INVALID_PARAM";
    case ESP_LOADER_ERROR_INVALID_TARGET: return "INVALID_TARGET";
    case ESP_LOADER_ERROR_UNSUPPORTED_CHIP: return "UNSUPPORTED_CHIP";
    case ESP_LOADER_ERROR_UNSUPPORTED_FUNC: return "UNSUPPORTED_FUNC";
    case ESP_LOADER_ERROR_INVALID_RESPONSE: return "INVALID_RESPONSE";
    default: return "UNKNOWN";
    }
}

/**
 * @brief 初始化 P4 -> U4 的 UART 下载端口
 * @return ESP_OK 成功
 */
static esp_err_t initU4SerialPort(void)
{
    s_u4Port = esp32_port_t{};
    s_u4Port.port.ops = &esp32_uart_ops;
    s_u4Port.baud_rate = 115200;
    s_u4Port.uart_port = UART_NUM_1;
    s_u4Port.uart_tx_pin = P4_UART_TX_IO;
    s_u4Port.uart_rx_pin = P4_UART_RX_IO;
    s_u4Port.reset_pin = U4_EN_IO;
    s_u4Port.boot_pin = U4_BOOT_IO;
    s_u4Port.rx_buffer_size = 1024;
    s_u4Port.tx_buffer_size = 1024;

    /* Joint Download Boot 要求 U4_IO0=0 且 U4_IO2=0；后者受 SDIO DAT0 上拉影响，需 P4 强驱动为低 */
    gpio_config_t dat0_cfg = {};
    dat0_cfg.pin_bit_mask = (1ULL << static_cast<int>(U4_DAT0_STRAP_IO));
    dat0_cfg.mode = GPIO_MODE_OUTPUT;
    dat0_cfg.pull_up_en = GPIO_PULLUP_DISABLE;
    dat0_cfg.pull_down_en = GPIO_PULLDOWN_DISABLE;
    dat0_cfg.intr_type = GPIO_INTR_DISABLE;
    ESP_ERROR_CHECK(gpio_config(&dat0_cfg));
    ESP_ERROR_CHECK(gpio_set_level(U4_DAT0_STRAP_IO, 0));

    esp_loader_error_t err = esp_loader_init_serial(&s_loader, &s_u4Port.port);
    if (err != ESP_LOADER_SUCCESS) {
        ESP_LOGE(TAG, "初始化 U4 UART 端口失败 (%s)", loaderErrorName(err));
        return ESP_FAIL;
    }
    ESP_LOGI(TAG, "U4 UART 端口就绪 (TX=%d, RX=%d, EN=%d, BOOT=%d, DAT0_STRAP=%d)",
             static_cast<int>(P4_UART_TX_IO), static_cast<int>(P4_UART_RX_IO),
             static_cast<int>(U4_EN_IO), static_cast<int>(U4_BOOT_IO),
             static_cast<int>(U4_DAT0_STRAP_IO));
    return ESP_OK;
}

/**
 * @brief 以 ROM bootloader 连接 U4（eFuse 操作阶段）
 */
static esp_err_t connectU4Rom(void)
{
    esp_loader_connect_args_t args = ESP_LOADER_CONNECT_DEFAULT();
    esp_loader_error_t err = esp_loader_connect(&s_loader, &args);
    if (err != ESP_LOADER_SUCCESS) {
        ESP_LOGE(TAG, "连接 U4 ROM bootloader 失败 (%s)", loaderErrorName(err));
        return ESP_FAIL;
    }
    ESP_LOGI(TAG, "U4 ROM bootloader 已连接, chip=%d", static_cast<int>(esp_loader_get_target(&s_loader)));
    return ESP_OK;
}

/**
 * @brief 读取单个 1bit eFuse 字段
 */
static esp_err_t readEfuseBit(const esp_loader_efuse_desc_t *field[], uint8_t &value)
{
    esp_loader_error_t err = esp_loader_efuse_read_field(&s_loader, field, &value, 1);
    if (err != ESP_LOADER_SUCCESS) {
        ESP_LOGE(TAG, "读取 eFuse 字段失败 (%s)", loaderErrorName(err));
        return ESP_FAIL;
    }
    return ESP_OK;
}

/**
 * @brief 只读检查 U4 的 3.3V flash 电压 eFuse 位，不做任何写操作（eFuse / flash 均不写）
 */
static esp_err_t checkU4EfuseReadOnly(void)
{
    uint8_t force = 0;
    uint8_t reg = 0;
    uint8_t tieh = 0;
    if (readEfuseBit(ESP32_EFUSE_XPD_SDIO_FORCE, force) != ESP_OK ||
        readEfuseBit(ESP32_EFUSE_XPD_SDIO_REG, reg) != ESP_OK ||
        readEfuseBit(ESP32_EFUSE_XPD_SDIO_TIEH, tieh) != ESP_OK) {
        return ESP_FAIL;
    }
    ESP_LOGI(TAG, "U4 eFuse 只读检查: XPD_SDIO_FORCE=%u, XPD_SDIO_REG=%u, XPD_SDIO_TIEH=%u",
             force, reg, tieh);
    if (force && reg && tieh) {
        s_efuseOk.store(true);
        ESP_LOGI(TAG, "U4 eFuse 检查通过: flash 电压已固定为 3.3V（未执行烧写）");
        return ESP_OK;
    }
    s_efuseOk.store(false);
    ESP_LOGW(TAG, "U4 eFuse 未固化 3.3V flash！当前仅做只读检查不烧写；新芯片内封 3.3V flash 可能因 MTDI 上拉选到 1.8V 而启动异常，请置 U4_ENABLE_UART_FLASH=true 执行首次烧写");
    return ESP_ERR_INVALID_STATE;
}

/**
 * @brief 固化 U4 flash 电压为 3.3V（不可逆）
 *
 * XPD_SDIO_FORCE + XPD_SDIO_REG + XPD_SDIO_TIEH 全为 1 时，忽略 U4_IO12(MTDI)
 * 的 strapping 电平，VDD_SDIO 固定 3.3V，从而允许 IO12 作为 SDIO DAT2 外接上拉。
 */
static esp_err_t burnFlashVoltage3V3(void)
{
    uint8_t force = 0;
    uint8_t reg = 0;
    uint8_t tieh = 0;
    ESP_ERROR_CHECK(readEfuseBit(ESP32_EFUSE_XPD_SDIO_FORCE, force));
    ESP_ERROR_CHECK(readEfuseBit(ESP32_EFUSE_XPD_SDIO_REG, reg));
    ESP_ERROR_CHECK(readEfuseBit(ESP32_EFUSE_XPD_SDIO_TIEH, tieh));
    ESP_LOGI(TAG, "U4 eFuse 当前值: XPD_SDIO_FORCE=%u, XPD_SDIO_REG=%u, XPD_SDIO_TIEH=%u",
             force, reg, tieh);

    if (force && reg && tieh) {
        ESP_LOGI(TAG, "U4 flash 电压已固化为 3.3V，跳过烧写");
        return ESP_OK;
    }

    esp_loader_efuse_ctx_t ctx = {};
    esp_loader_error_t err = esp_loader_efuse_write_field_bit(&s_loader, &ctx, ESP32_EFUSE_XPD_SDIO_FORCE);
    if (err == ESP_LOADER_SUCCESS) {
        err = esp_loader_efuse_write_field_bit(&s_loader, &ctx, ESP32_EFUSE_XPD_SDIO_REG);
    }
    if (err == ESP_LOADER_SUCCESS) {
        err = esp_loader_efuse_write_field_bit(&s_loader, &ctx, ESP32_EFUSE_XPD_SDIO_TIEH);
    }
    if (err != ESP_LOADER_SUCCESS) {
        ESP_LOGE(TAG, "暂存 3.3V eFuse 失败 (%s)，未执行烧写", loaderErrorName(err));
        return ESP_FAIL;
    }

    ESP_LOGW(TAG, "即将不可逆烧写 XPD_SDIO_FORCE / XPD_SDIO_REG / XPD_SDIO_TIEH = 1 (3.3V)");
    err = esp_loader_efuse_commit(&s_loader, &ctx);
    if (err != ESP_LOADER_SUCCESS) {
        ESP_LOGE(TAG, "烧写 eFuse 失败 (%s)", loaderErrorName(err));
        return ESP_FAIL;
    }

    /* 读回校验 */
    ESP_ERROR_CHECK(readEfuseBit(ESP32_EFUSE_XPD_SDIO_FORCE, force));
    ESP_ERROR_CHECK(readEfuseBit(ESP32_EFUSE_XPD_SDIO_REG, reg));
    ESP_ERROR_CHECK(readEfuseBit(ESP32_EFUSE_XPD_SDIO_TIEH, tieh));
    if (!force || !reg || !tieh) {
        ESP_LOGE(TAG, "eFuse 读回校验失败: %u/%u/%u", force, reg, tieh);
        return ESP_FAIL;
    }
    s_efuseOk.store(true);
    ESP_LOGI(TAG, "U4 eFuse 烧写并校验通过: flash 电压固定 3.3V");

    /* 电压切换后复位重连，确保后续刷机在 3.3V 下进行 */
    esp_loader_reset_target(&s_loader);
    return connectU4Rom();
}

/**
 * @brief 经 UART 将合并后的 U4 ESSL 固件写到 0x0，并做 MD5 校验
 */
static esp_err_t flashU4Firmware(void)
{
    esp_loader_connect_args_t args = ESP_LOADER_CONNECT_DEFAULT();
    esp_loader_error_t err = esp_loader_connect_with_stub(&s_loader, &args);
    if (err != ESP_LOADER_SUCCESS) {
        ESP_LOGE(TAG, "连接 U4 flasher stub 失败 (%s)", loaderErrorName(err));
        return ESP_FAIL;
    }
    err = esp_loader_change_transmission_rate(&s_loader, U4_FLASH_BAUD);
    if (err != ESP_LOADER_SUCCESS) {
        ESP_LOGW(TAG, "切换 U4 波特率失败 (%s)，维持 115200", loaderErrorName(err));
    } else {
        ESP_LOGI(TAG, "U4 下载波特率提升至 %u", static_cast<unsigned>(U4_FLASH_BAUD));
    }

    esp_loader_flash_cfg_t cfg = {};
    cfg.offset = 0x0;
    cfg.image_size = u4_essl_slave_bin_size;
    cfg.block_size = U4_FLASH_BLOCK_SIZE;
    cfg.skip_verify = false;

    ESP_LOGI(TAG, "开始烧写 U4 ESSL 固件 (%u B, MD5=%s)",
             static_cast<unsigned>(u4_essl_slave_bin_size), reinterpret_cast<const char *>(u4_essl_slave_bin_md5));
    err = esp_loader_flash_start(&s_loader, &cfg);
    if (err != ESP_LOADER_SUCCESS) {
        ESP_LOGE(TAG, "擦除/启动烧写失败 (%s)", loaderErrorName(err));
        return ESP_FAIL;
    }

    uint32_t written = 0;
    while (written < u4_essl_slave_bin_size) {
        uint32_t chunk = u4_essl_slave_bin_size - written;
        if (chunk > U4_FLASH_BLOCK_SIZE) {
            chunk = U4_FLASH_BLOCK_SIZE;
        }
        err = esp_loader_flash_write(&s_loader, &cfg, u4_essl_slave_bin + written, chunk);
        if (err != ESP_LOADER_SUCCESS) {
            ESP_LOGE(TAG, "写入 U4 flash 失败 @0x%06u (%s)",
                     static_cast<unsigned>(written), loaderErrorName(err));
            return ESP_FAIL;
        }
        written += chunk;
        if ((written % (64 * 1024)) < U4_FLASH_BLOCK_SIZE || written == u4_essl_slave_bin_size) {
            ESP_LOGI(TAG, "U4 烧录进度: %u / %u B", static_cast<unsigned>(written),
                     static_cast<unsigned>(u4_essl_slave_bin_size));
        }
    }

    err = esp_loader_flash_finish(&s_loader, &cfg);
    if (err != ESP_LOADER_SUCCESS) {
        ESP_LOGE(TAG, "U4 固件 MD5 校验失败 (%s)", loaderErrorName(err));
        return ESP_FAIL;
    }
    ESP_LOGI(TAG, "U4 ESSL 固件烧写完成且 MD5 校验通过");
    return ESP_OK;
}

/**
 * @brief 释放下载 strapping 并让 U4 正常启动
 *
 * 顺序要求：先释放 DAT0(GPIO18) 强驱动并把 BOOT(U4_IO0) 推高，再拉 EN 复位；
 * EN 拉高后保持引脚电平至少 5ms（大于 ESP32 strapping tH=3ms 要求）再切换串口波特率。
 */
static void bootU4AndReleaseUart(void)
{
    /* DAT0 交还给 SDIO：释放 P4 强驱动，板上 47kΩ 上拉（R13）接管；SPI Boot 只要求 GPIO0=1（GPIO2 任意值） */
    gpio_set_direction(U4_DAT0_STRAP_IO, GPIO_MODE_INPUT);

    /* 复位释放前明确把 BOOT(U4_IO0) 拉为高（正常 SPI flash 启动）并保持 EN 高，不依赖外接电阻浮空状态 */
    gpio_set_direction(U4_BOOT_IO, GPIO_MODE_OUTPUT);
    gpio_set_level(U4_BOOT_IO, 1);
    gpio_set_level(U4_EN_IO, 1);

    esp_loader_reset_target(&s_loader); /* 内部拉低 EN 约 100ms 后重新拉高释放复位 */
    vTaskDelay(pdMS_TO_TICKS(5));       /* strapping 保持时间 tH 最小 3ms */
    ESP_LOGI(TAG, "U4 已释放下载模式并复位启动");

    /* UART1 保持打开并降回 U4 控制台波特率 115200，交由 u4_slave_monitor_task 转发 */
    uart_set_baudrate(UART_NUM_1, 115200);
    uart_flush_input(UART_NUM_1);
    /* U4_EN 有外置下拉（R3 10kΩ），必须保持高电平 */
    gpio_set_level(U4_EN_IO, 1);
    u4_slave_monitor_enable();
}

/**
 * @brief U4_ENABLE_UART_FLASH=true 烧录/连接失败后清理引脚状态并复位 U4，避免 GPIO18(DAT0) 被永久强拉低
 *
 * 注意：若 flashU4Firmware() 已执行部分擦写，U4 flash 内固件可能不完整；本函数仅恢复引脚安全电平
 * 并尝试按 SPI Boot 复位，调用方应跳过本次 ESSL 测试，待重新完整烧录成功后再运行网卡。
 */
static void recoverU4AfterFlashFailure(void)
{
    gpio_set_direction(U4_DAT0_STRAP_IO, GPIO_MODE_INPUT);

    gpio_config_t out_cfg = {};
    out_cfg.pin_bit_mask = (1ULL << static_cast<int>(U4_BOOT_IO)) | (1ULL << static_cast<int>(U4_EN_IO));
    out_cfg.mode = GPIO_MODE_OUTPUT;
    out_cfg.pull_up_en = GPIO_PULLUP_DISABLE;
    out_cfg.pull_down_en = GPIO_PULLDOWN_DISABLE;
    out_cfg.intr_type = GPIO_INTR_DISABLE;
    if (gpio_config(&out_cfg) == ESP_OK) {
        gpio_set_level(U4_BOOT_IO, 1);
        gpio_set_level(U4_EN_IO, 0);
        vTaskDelay(pdMS_TO_TICKS(50));
        gpio_set_level(U4_EN_IO, 1);
        vTaskDelay(pdMS_TO_TICKS(5));
    }

    if (uart_is_driver_installed(UART_NUM_1)) {
        uart_set_baudrate(UART_NUM_1, 115200);
        uart_flush_input(UART_NUM_1);
    }
    u4_slave_monitor_enable();
    ESP_LOGW(TAG, "U4 烧录未完成：已释放 GPIO18 strapping 并复位 U4；若 flash 已被擦写，请保持 U4_ENABLE_UART_FLASH=true 重新完整烧录");
}

/**
 * @brief U4_ENABLE_UART_FLASH=false 时使用：不烧写，直接把 U4 复位为正常运行模式
 *        并打开 UART1 控制台日志转发。
 */
static void startU4WithoutFlashing(void)
{
    /* 释放 DAT0 强驱动（交还 SDIO），保证 BOOT(GPIO2) 为高（外接 10k 上拉）以正常 SPI flash 启动 */
    gpio_set_direction(U4_DAT0_STRAP_IO, GPIO_MODE_INPUT);

    gpio_config_t out_cfg = {};
    out_cfg.pin_bit_mask = (1ULL << static_cast<int>(U4_BOOT_IO)) | (1ULL << static_cast<int>(U4_EN_IO));
    out_cfg.mode = GPIO_MODE_OUTPUT;
    out_cfg.pull_up_en = GPIO_PULLUP_DISABLE;
    out_cfg.pull_down_en = GPIO_PULLDOWN_DISABLE;
    out_cfg.intr_type = GPIO_INTR_DISABLE;
    ESP_ERROR_CHECK(gpio_config(&out_cfg));
    gpio_set_level(U4_BOOT_IO, 1);
    /* EN 脉冲复位（先低 50ms 再高），复位前 U4_BOOT 保持高 */
    gpio_set_level(U4_EN_IO, 0);
    vTaskDelay(pdMS_TO_TICKS(50));
    gpio_set_level(U4_EN_IO, 1);

    /* 独立安装 UART1 驱动用于接收 U4 控制台日志 */
    uart_config_t uart_cfg = {};
    uart_cfg.baud_rate = 115200;
    uart_cfg.data_bits = UART_DATA_8_BITS;
    uart_cfg.parity = UART_PARITY_DISABLE;
    uart_cfg.stop_bits = UART_STOP_BITS_1;
    uart_cfg.flow_ctrl = UART_HW_FLOWCTRL_DISABLE;
    uart_cfg.source_clk = UART_SCLK_DEFAULT;
    ESP_ERROR_CHECK(uart_param_config(UART_NUM_1, &uart_cfg));
    ESP_ERROR_CHECK(uart_set_pin(UART_NUM_1, P4_UART_TX_IO, P4_UART_RX_IO, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE));
    if (!uart_is_driver_installed(UART_NUM_1)) {
        ESP_ERROR_CHECK(uart_driver_install(UART_NUM_1, 1024, 0, 0, nullptr, 0));
    }
    uart_flush_input(UART_NUM_1);
    u4_slave_monitor_enable();
    ESP_LOGI(TAG, "U4 已直接复位启动（未执行 UART 烧录）");
}

/* ---------------- ESSL 网卡链路验证 ---------------- */
static sdmmc_card_t s_sdioCard = {};
static essl_handle_t s_essl = nullptr;

struct EsslScanState {
    bool ready = false;
    bool wifiEnableSent = false;
    uint8_t wifiState = U4_LINK_WIFI_IDLE;
    bool scanSent = false;
    bool sawScanning = false;
    bool scanDone = false;
    uint8_t errorReason = 0;
    unsigned apCount = 0;
    int64_t lastHelloUs = 0;
    int64_t scanSentUs = 0;
};

static esp_err_t openEsslLink(void)
{
    sdmmc_host_t host = SDMMC_HOST_DEFAULT();
    host.slot = SDMMC_HOST_SLOT_1;
    host.flags = SDMMC_HOST_FLAG_4BIT | SDMMC_HOST_FLAG_ALLOC_ALIGNED_BUF;
    host.max_freq_khz = ESSL_SDIO_FREQ_KHZ;
    host.input_delay_phase = SDMMC_DELAY_PHASE_1; /* 40MHz 采样相位对齐数据眼中心（+6.25ns） */

    sdmmc_slot_config_t slot = SDMMC_SLOT_CONFIG_DEFAULT();
    slot.clk = SD2_PIN_CLK;
    slot.cmd = SD2_PIN_CMD;
    slot.d0 = SD2_PIN_D0;
    slot.d1 = SD2_PIN_D1;
    slot.d2 = SD2_PIN_D2;
    slot.d3 = SD2_PIN_D3;
    slot.d4 = GPIO_NUM_NC;
    slot.d5 = GPIO_NUM_NC;
    slot.d6 = GPIO_NUM_NC;
    slot.d7 = GPIO_NUM_NC;
    slot.cd = SDMMC_SLOT_NO_CD;
    slot.wp = SDMMC_SLOT_NO_WP;
    slot.width = 4;
    /* 板上 47k 外部上拉 + P4 内部弱上拉并联，提高电平裕量 */
    slot.flags = SDMMC_SLOT_FLAG_INTERNAL_PULLUP;

    ESP_ERROR_CHECK(sdmmc_host_init());
    ESP_ERROR_CHECK(sdmmc_host_init_slot(SDMMC_HOST_SLOT_1, &slot));

    ESP_LOGI(TAG, "SDIO 主机就绪: Slot1 4-bit %u kHz, CLK=%d CMD=%d D0=%d D1=%d D2=%d D3=%d",
             static_cast<unsigned>(ESSL_SDIO_FREQ_KHZ),
             static_cast<int>(SD2_PIN_CLK), static_cast<int>(SD2_PIN_CMD),
             static_cast<int>(SD2_PIN_D0), static_cast<int>(SD2_PIN_D1),
             static_cast<int>(SD2_PIN_D2), static_cast<int>(SD2_PIN_D3));

    if (sdmmc_card_init(&host, &s_sdioCard) != ESP_OK) {
        ESP_LOGE(TAG, "sdmmc_card_init 失败");
        return ESP_FAIL;
    }

    essl_sdio_config_t config = {
        .card = &s_sdioCard,
        .recv_buffer_size = U4_LINK_MAX_PACKET,
    };
    ESP_ERROR_CHECK(essl_sdio_init_dev(&s_essl, &config));
    esp_err_t err = essl_init(s_essl, ESSL_INIT_TIMEOUT_MS);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "essl_init 失败: %s", esp_err_to_name(err));
        return err;
    }
    ESP_LOGI(TAG, "ESSL 链路初始化完成");
    return ESP_OK;
}

static void sendLinkCmd(uint8_t opcode, const void *arg, size_t arg_len)
{
    if (!s_essl || arg_len > (U4_LINK_MAX_PAYLOAD - 1)) return;

    uint8_t buf[64];
    u4_link_header_t *hdr = reinterpret_cast<u4_link_header_t *>(buf);
    size_t payload_len = 1 + arg_len;
    size_t total = U4_LINK_HEADER_BYTES + payload_len;
    size_t padded = (total + 3U) & ~(size_t)3U;
    if (padded > sizeof(buf)) return;

    hdr->magic = U4_LINK_MAGIC;
    hdr->type = U4_LINK_MSG_CMD;
    hdr->len = static_cast<uint16_t>(payload_len);
    hdr->seq = 0;
    hdr->flags = 0;
    buf[U4_LINK_HEADER_BYTES] = opcode;
    if (arg_len && arg) {
        memcpy(buf + U4_LINK_HEADER_BYTES + 1, arg, arg_len);
    }
    hdr->crc = u4_link_crc_packet(buf, buf + U4_LINK_HEADER_BYTES, payload_len);
    if (padded > total) {
        memset(buf + total, 0, padded - total);
    }

    esp_err_t err = essl_send_packet(s_essl, buf, padded, ESSL_SEND_TIMEOUT_MS);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "essl_send_packet(op=%u) 失败: %s", static_cast<unsigned>(opcode), esp_err_to_name(err));
    }
}

static void handleLinkEvent(const uint8_t *ev, size_t payload_len, EsslScanState &st)
{
    if (!ev || payload_len < 1) return;
    const uint8_t code = ev[0];
    const uint8_t *args = ev + 1;
    const size_t arg_len = payload_len - 1;

    switch (code) {
    case U4_LINK_EVT_READY:
        st.ready = true;
        ESP_LOGI(TAG, "收到 U4 READY (protocol v%u)", arg_len >= 1 ? static_cast<unsigned>(args[0]) : 0);
        break;
    case U4_LINK_EVT_WIFI_STATE: {
        if (arg_len < 2) break;
        const uint8_t state = args[0];
        const uint8_t reason = args[1];
        st.wifiState = state;
        ESP_LOGI(TAG, "U4 Wi-Fi 状态: state=%u reason=%u", static_cast<unsigned>(state), static_cast<unsigned>(reason));
        if (state == U4_LINK_WIFI_SCANNING) {
            st.sawScanning = true;
        } else if (st.scanSent && st.sawScanning && state == U4_LINK_WIFI_ON) {
            st.scanDone = true;
        }
        if (state == U4_LINK_WIFI_ERROR) {
            st.errorReason = reason;
            st.scanDone = true;
        }
        break;
    }
    case U4_LINK_EVT_WIFI_SCAN_RESULT: {
        /* args = [ssid_len(1) + ssid(32) + rssi(1) + authmode(1)] = 35 字节 */
        if (arg_len < (1 + U4_LINK_WIFI_SSID_MAX + 2)) break;
        const uint8_t ssid_len = args[0];
        const char *ssid = reinterpret_cast<const char *>(args + 1);
        const int8_t rssi = static_cast<int8_t>(args[1 + U4_LINK_WIFI_SSID_MAX]);
        const uint8_t auth = args[1 + U4_LINK_WIFI_SSID_MAX + 1];
        ++st.apCount;
        /* 缓存信号最强的前 5 个 AP 供 UI 查询（当前仪表盘调用时取前 4 个显示；中文 SSID 以 UTF-8 原样保存） */
        portENTER_CRITICAL(&s_uiMux);
        s_lastApCount = static_cast<int>(st.apCount);
        if (s_topApCount < 5 || static_cast<int>(rssi) > s_topAp[4].rssi) {
            int pos = (s_topApCount < 5) ? s_topApCount : 4;
            while (pos > 0 && static_cast<int>(rssi) > s_topAp[pos - 1].rssi) {
                s_topAp[pos] = s_topAp[pos - 1];
                --pos;
            }
            memset(&s_topAp[pos], 0, sizeof(U4ApBrief));
            const size_t copy_len = (ssid_len < 32) ? ssid_len : 32;
            memcpy(s_topAp[pos].ssid, ssid, copy_len);
            s_topAp[pos].rssi = static_cast<int>(rssi);
            if (s_topApCount < 5) {
                ++s_topApCount;
            }
        }
        portEXIT_CRITICAL(&s_uiMux);
        ESP_LOGI(TAG, "  AP[%u]: %.*s  RSSI=%d  AUTH=%u",
                 st.apCount, static_cast<int>(ssid_len < U4_LINK_WIFI_SSID_MAX ? ssid_len : U4_LINK_WIFI_SSID_MAX),
                 ssid, static_cast<int>(rssi), static_cast<unsigned>(auth));
        break;
    }
    case U4_LINK_EVT_ERROR:
        ESP_LOGW(TAG, "U4 上报错误码: %u", arg_len >= 1 ? static_cast<unsigned>(args[0]) : 0);
        break;
    default:
        ESP_LOGW(TAG, "忽略未知事件 code=%u len=%u", static_cast<unsigned>(code), static_cast<unsigned>(payload_len));
        break;
    }
}

static void pollEsslRx(uint8_t *stream_buf, size_t &stream_len, EsslScanState &st)
{
    uint8_t chunk[1024];
    for (;;) {
        uint32_t available = 0;
        if (essl_get_rx_data_size(s_essl, &available, 0) != ESP_OK || available == 0) {
            break;
        }
        size_t want = available < sizeof(chunk) ? available : sizeof(chunk);
        size_t got = 0;
        esp_err_t err = essl_get_packet(s_essl, chunk, want, &got, 0);
        if ((err != ESP_OK && err != ESP_ERR_NOT_FINISHED) || got == 0) {
            if (err != ESP_ERR_NOT_FOUND) {
                ESP_LOGW(TAG, "essl_get_packet: %s", esp_err_to_name(err));
            }
            break;
        }
        if (stream_len + got > 4096) {
            stream_len = 0;
        }
        if (stream_len + got <= 4096) {
            memcpy(stream_buf + stream_len, chunk, got);
            stream_len += got;
        }

        /* 解析流中的完整包 */
        size_t off = 0;
        while (stream_len - off >= U4_LINK_HEADER_BYTES) {
            const uint8_t *p = stream_buf + off;
            if (p[0] != U4_LINK_MAGIC) {
                ++off;
                continue;
            }
            uint16_t payload_len = static_cast<uint16_t>(p[2] | (p[3] << 8));
            if (payload_len > U4_LINK_MAX_PAYLOAD) {
                ++off;
                continue;
            }
            size_t need = U4_LINK_HEADER_BYTES + payload_len;
            size_t padded = (need + 3U) & ~(size_t)3U;
            if (stream_len - off < padded) break;
            if (p[6] != u4_link_crc_packet(p, p + U4_LINK_HEADER_BYTES, payload_len)) {
                ++off;
                continue;
            }
            if (p[1] == U4_LINK_MSG_EVENT) {
                handleLinkEvent(p + U4_LINK_HEADER_BYTES, payload_len, st);
            }
            off += padded;
        }
        if (off) {
            memmove(stream_buf, stream_buf + off, stream_len - off);
            stream_len -= off;
        }
        if (got < want) break;
    }
}

/**
 * @brief 通过 ESSL 链路控制 U4 作为 P4 的 Wi-Fi 网卡扫描 AP
 */
static esp_err_t verifyEsslWifiScan(void)
{
    /* 等待 U4 完成启动并初始化 SDIO 从机 */
    vTaskDelay(pdMS_TO_TICKS(1500));
    if (openEsslLink() != ESP_OK) {
        return ESP_FAIL;
    }

    EsslScanState st;
    uint8_t stream_buf[4096] = {};
    size_t stream_len = 0;

    ESP_LOGI(TAG, "开始通过 ESSL 链路做 AP 扫描");
    const int64_t overall_deadline = esp_timer_get_time() + 25000 * 1000LL;

    while (esp_timer_get_time() < overall_deadline) {
        const int64_t now = esp_timer_get_time();

        if (!st.ready) {
            if (now - st.lastHelloUs >= ESSL_HELLO_RETRY_US) {
                st.lastHelloUs = now;
                sendLinkCmd(U4_LINK_CMD_HELLO, nullptr, 0);
            }
        } else if (!st.wifiEnableSent) {
            sendLinkCmd(U4_LINK_CMD_WIFI_ENABLE, nullptr, 0);
            st.wifiEnableSent = true;
        } else if (!st.scanSent && st.wifiState == U4_LINK_WIFI_ON) {
            sendLinkCmd(U4_LINK_CMD_WIFI_SCAN_START, nullptr, 0);
            portENTER_CRITICAL(&s_uiMux);
            s_lastApCount = -1;
            s_topApCount = 0;
            memset(s_topAp, 0, sizeof(s_topAp));
            portEXIT_CRITICAL(&s_uiMux);
            st.scanSent = true;
            st.sawScanning = false;
            st.scanDone = false;
            st.scanSentUs = now;
        }

        esp_err_t werr = essl_wait_int(s_essl, 50);
        if (werr == ESP_OK) {
            uint32_t raw = 0, sta = 0;
            if (essl_get_intr(s_essl, &raw, &sta, 0) == ESP_OK && raw) {
                essl_clear_intr(s_essl, raw, 0);
            }
        }
        pollEsslRx(stream_buf, stream_len, st);

        if (st.scanSent && st.scanDone) {
            if (st.errorReason != 0) {
                ESP_LOGE(TAG, "U4 扫描报错 reason=0x%x", static_cast<unsigned>(st.errorReason));
                return ESP_FAIL;
            }
            ESP_LOGI(TAG, "U4 网卡扫描完成，发现 %u 个 AP", st.apCount);
            return ESP_OK;
        }
        if (st.scanSent && (now - st.scanSentUs > ESSL_SCAN_TIMEOUT_US)) {
            ESP_LOGW(TAG, "扫描超时（已收集 %u 个 AP）", st.apCount);
            break;
        }
        vTaskDelay(pdMS_TO_TICKS(10));
    }
    return ESP_FAIL;
}

extern "C" void u4_essl_demo(void)
{
    ESP_LOGI(TAG, "========== U4 ESSL Wi-Fi 网卡测试开始 ==========");

    if (U4_ENABLE_UART_FLASH) {
        bool flash_ok = false;
        do {
            if (initU4SerialPort() != ESP_OK) break;
            if (connectU4Rom() != ESP_OK) break;
            if (burnFlashVoltage3V3() != ESP_OK) break;
            if (flashU4Firmware() != ESP_OK) break;
            flash_ok = true;
        } while (false);

        if (!flash_ok) {
            recoverU4AfterFlashFailure();
            ESP_LOGE(TAG, "========== U4 固件烧写失败，跳过本次 ESSL 网卡测试 ==========");
            return;
        }
        bootU4AndReleaseUart();
    } else {
        /* 默认路径：只读检查 eFuse（不写 eFuse、不烧固件），随后释放下载模式启动 U4 做网卡测试 */
        ESP_LOGI(TAG, "U4_ENABLE_UART_FLASH=false，固件烧写已关闭，仅执行 eFuse 只读检查");
        if (initU4SerialPort() == ESP_OK) {
            if (connectU4Rom() == ESP_OK) {
                (void)checkU4EfuseReadOnly();
            } else {
                ESP_LOGW(TAG, "未能连接 U4 ROM，跳过 eFuse 读取，直接复位启动 U4");
            }
            bootU4AndReleaseUart();
        } else {
            startU4WithoutFlashing();
        }
    }

    if (verifyEsslWifiScan() == ESP_OK) {
        ESP_LOGI(TAG, "========== U4 ESSL Wi-Fi 网卡测试通过 ==========");
    } else {
        ESP_LOGE(TAG, "========== U4 ESSL Wi-Fi 网卡测试失败 ==========");
    }
}

extern "C" void u4_essl_demo_task(void *pvParameters)
{
    pvParameters = pvParameters;
    u4_essl_demo();
    vTaskDelete(nullptr);
}

extern "C" int u4_essl_ui_ap_count(void)
{
    portENTER_CRITICAL(&s_uiMux);
    const int n = s_lastApCount;
    portEXIT_CRITICAL(&s_uiMux);
    return n;
}

extern "C" unsigned u4_essl_ui_top_aps(U4ApBrief *out, unsigned max_count)
{
    if (out == nullptr || max_count == 0) {
        return 0;
    }
    portENTER_CRITICAL(&s_uiMux);
    const unsigned n = (s_topApCount < max_count) ? s_topApCount : max_count;
    for (unsigned i = 0; i < n; ++i) {
        out[i] = s_topAp[i];
    }
    portEXIT_CRITICAL(&s_uiMux);
    return n;
}

extern "C" bool u4_essl_ui_efuse_ok(void)
{
    return s_efuseOk.load();
}

extern "C" void u4_slave_monitor_enable(void)
{
    s_u4MonitorEnabled = true;
}

extern "C" void u4_slave_monitor_task(void *pvParameters)
{
    pvParameters = pvParameters;
    char line[256] = {};
    size_t len = 0;
    uint8_t buf[128] = {};

    while (1) {
        if (!s_u4MonitorEnabled) {
            vTaskDelay(pdMS_TO_TICKS(100));
            continue;
        }
        const int n = uart_read_bytes(UART_NUM_1, buf, sizeof(buf), 200 / portTICK_PERIOD_MS);
        for (int i = 0; i < n; ++i) {
            if (buf[i] == '\n' || len >= sizeof(line) - 1) {
                line[len] = '\0';
                ESP_LOGI(TAG, "U4: %s", line);
                len = 0;
            } else if (buf[i] != '\r') {
                line[len++] = static_cast<char>(buf[i]);
            }
        }
    }
}
