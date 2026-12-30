/*
 * SPDX-FileCopyrightText: 2010-2026 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: CC0-1.0
 */

/**
 * @brief 工程入口：只做 NVS 初始化 + 调用业务入口，其余逻辑全部下沉到 APP 模块
 */
#include "esp_err.h"
#include "nvs_flash.h"

#include "APP/FREERTOS_DEMO/freertos_demo.hpp"

extern "C" void app_main(void)
{
    /* 1. 初始化 NVS，空间不足或版本变化时擦除后重试 */
    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ret = nvs_flash_init();
    }
    ESP_ERROR_CHECK(ret);

    /* 2. 调用业务入口 */
    freertos_demo();
}
