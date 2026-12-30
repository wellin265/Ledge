/**
 * @brief 工程入口：只做 NVS 初始化 + 调用业务入口，其余逻辑全部下沉到 APP 模块
 */
#include "esp_err.h"
#include "nvs_flash.h"

#include "freertos_demo.hpp"

extern "C" void app_main(void)
{
    /* 1. 初始化 NVS，空间不足或版本变化时擦除后重试 */
    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ret = nvs_flash_init();
    }
    ESP_ERROR_CHECK(ret);

    /* 2. 调用业务入口：由 freertos_demo 创建全部工作任务 */
    freertos_demo();
}
