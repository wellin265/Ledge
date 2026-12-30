#include "freertos_demo.hpp"
#include "esp_system.h"
#include "esp_chip_info.h"
#include "esp_psram.h"
#include "esp_flash.h"
#include "esp_log.h"
#include <stdio.h>
#include <string.h>
/*BSP*********************************************************************************************/
/*FreeRTOS*********************************************************************************************/
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "APP/LCD_TOUCH_DEMO/lcd_touch_demo.hpp"
#include "APP/U4_ESSL_DEMO/u4_essl_demo.hpp"
#include "APP/PERIPH_DEMO/periph_demo.hpp"
#include "APP/BOARD_UI/board_ui.hpp"

/******************************************************************************************************/
/*FreeRTOS配置：所有任务统一在本入口注册*/

/* message_task 任务 配置 */
#define MESSAGE_PRIO      1                   /* 任务优先级 */
#define MESSAGE_STK_SIZE  3*1024              /* 任务堆栈大小 */
TaskHandle_t            MessageTask_Handler;  /* 任务句柄 */
void message_task(void *pvParameters);        /* 任务函数 */

/* board_ui_task 任务 配置（替代彩条 lcd_touch_task，绘制中文仪表盘 + 屏检页） */
#define BOARD_UI_PRIO       2
#define BOARD_UI_STK_SIZE   10*1024
TaskHandle_t            BoardUiTask_Handler;

/* u4_essl_demo_task 任务 配置 */
#define U4_ESSL_PRIO      3
#define U4_ESSL_STK_SIZE  10*1024
TaskHandle_t            U4EsslTask_Handler;

/* u4_slave_monitor_task 任务 配置（转发 U4 控制台日志） */
#define U4_MONITOR_PRIO     1
#define U4_MONITOR_STK_SIZE 3*1024
TaskHandle_t            U4MonitorTask_Handler;

/* key_test_task 任务 配置（10ms 轮询，只在松开时产生事件） */
#define KEY_TEST_PRIO       4
#define KEY_TEST_STK_SIZE   3*1024
TaskHandle_t            KeyTestTask_Handler;

/* periph_test_task 任务 配置（PMIC / SD 热插拔 / CS43131 / MIC + UI 请求处理与快照刷新） */
#define PERIPH_TEST_PRIO    2
#define PERIPH_TEST_STK_SIZE 8*1024
TaskHandle_t            PeriphTestTask_Handler;

/******************************************************************************************************/

/**
 * @brief       FreeRTOS例程入口函数：统一注册全部业务任务
 * @param       无
 * @retval      无
 */
void freertos_demo(void)
{
    /* 任务1：系统信息打印 */
    if (xTaskCreatePinnedToCore((TaskFunction_t)message_task,
                                (const char *)"message_task",
                                (uint16_t)MESSAGE_STK_SIZE,
                                (void *)NULL,
                                (UBaseType_t)MESSAGE_PRIO,
                                (TaskHandle_t *)&MessageTask_Handler,
                                (BaseType_t)0) != pdPASS) {
        ESP_LOGE("freertos_demo", "创建 message_task 失败");
    }

    /* 任务2：先完成 LCD/触摸硬件初始化，再运行中文仪表盘 UI（替代原彩条测试任务） */
    void *band_buf = lcd_touch_demo();
    if (band_buf != nullptr) {
        if (xTaskCreatePinnedToCore((TaskFunction_t)board_ui_task,
                                    (const char *)"board_ui",
                                    (uint16_t)BOARD_UI_STK_SIZE,
                                    band_buf,
                                    (UBaseType_t)BOARD_UI_PRIO,
                                    (TaskHandle_t *)&BoardUiTask_Handler,
                                    (BaseType_t)0) != pdPASS) {
            ESP_LOGE("freertos_demo", "创建 board_ui 任务失败");
            heap_caps_free(band_buf);
        }
    }

    /* 任务3：U4 eFuse 只读检查（默认不烧录）+ ESSL Wi-Fi 网卡扫描 */
    if (xTaskCreatePinnedToCore((TaskFunction_t)u4_essl_demo_task,
                                (const char *)"u4_essl_demo",
                                (uint16_t)U4_ESSL_STK_SIZE,
                                (void *)NULL,
                                (UBaseType_t)U4_ESSL_PRIO,
                                (TaskHandle_t *)&U4EsslTask_Handler,
                                (BaseType_t)0) != pdPASS) {
        ESP_LOGE("freertos_demo", "创建 u4_essl_demo 任务失败");
    }

    /* 任务4：U4 UART0 控制台日志转发 */
    if (xTaskCreatePinnedToCore((TaskFunction_t)u4_slave_monitor_task,
                                (const char *)"u4_monitor",
                                (uint16_t)U4_MONITOR_STK_SIZE,
                                (void *)NULL,
                                (UBaseType_t)U4_MONITOR_PRIO,
                                (TaskHandle_t *)&U4MonitorTask_Handler,
                                (BaseType_t)0) != pdPASS) {
        ESP_LOGE("freertos_demo", "创建 u4_monitor 任务失败");
    }

    /* 板载外设初始化：须在 lcd_touch_demo() 后执行（依赖 ESP_LDO_V04=1.8V 与 GPIO28/29 共享 I2C）；
       内部 usb_sd_service_start() / audio_player_start() 还会额外创建 usb_sd_svc 与 audio_player 两个任务 */
    periph_demo();

    /* 任务5：按键松开检测（10ms 轮询） */
    if (xTaskCreatePinnedToCore((TaskFunction_t)key_test_task,
                                (const char *)"key_test",
                                (uint16_t)KEY_TEST_STK_SIZE,
                                (void *)NULL,
                                (UBaseType_t)KEY_TEST_PRIO,
                                (TaskHandle_t *)&KeyTestTask_Handler,
                                (BaseType_t)0) != pdPASS) {
        ESP_LOGE("freertos_demo", "创建 key_test 任务失败");
    }

    /* 任务6：全外设综合测试（PMIC / SD 热插拔 / CS43131 / MIC） */
    if (xTaskCreatePinnedToCore((TaskFunction_t)periph_test_task,
                                (const char *)"periph_test",
                                (uint16_t)PERIPH_TEST_STK_SIZE,
                                (void *)NULL,
                                (UBaseType_t)PERIPH_TEST_PRIO,
                                (TaskHandle_t *)&PeriphTestTask_Handler,
                                (BaseType_t)1) != pdPASS) {
        ESP_LOGE("freertos_demo", "创建 periph_test 任务失败");
    }
}

/**
 * @brief       message_task
 * @param       pvParameters : 传入参数(未用到)
 * @retval      无
 */
void message_task(void *pvParameters)
{
    pvParameters = pvParameters;

    const char* TAG = "message_task";
    char * buff;
    uint8_t cnt = 0;
    uint32_t flash_size;
    esp_chip_info_t chip_info;      /* 芯片相关信息 */
    float psram_used = 0.0;

    /* 获取flash大小 */
    ESP_ERROR_CHECK(esp_flash_get_size(NULL, &flash_size));
    /* 芯片信息 */
    esp_chip_info(&chip_info);

    ESP_LOGI(TAG, "| %-12s | %-10s |", "describe", "explain");
    ESP_LOGI(TAG, "|--------------|------------|");

    if (chip_info.model == CHIP_ESP32P4)
    {
        ESP_LOGI(TAG, "| %-12s | %-10s |", "model", "ESP32P4");                                     /* 芯片型号 */
    }

    ESP_LOGI(TAG, "| %-12s | %-d          |", "cores",      chip_info.cores);                       /* 获取芯片的内核数量 */
    ESP_LOGI(TAG, "| %-12s | %-d          |", "revision",   chip_info.revision);                    /* 获取芯片的内核数量 */
    ESP_LOGI(TAG, "| %-12s | %-ld         |", "FLASH size", flash_size / (1024 * 1024));            /* 获取FLASH大小(MB) */
    ESP_LOGI(TAG, "| %-12s | %-2d         |", "PSRAM size", esp_psram_get_size() / (1024 * 1024));  /* 获取PSRAM的大小(MB) */
    ESP_LOGI(TAG, "|--------------|------------|");

    while (1)
    {
        if (++cnt >= 10)
        {
            cnt = 0;
            printf("free_heap_size = %ld\r\n", esp_get_free_heap_size());
            printf("PSRAM usage rate:%0.2f%%\r\n", psram_used);

            buff = (char *)heap_caps_malloc(512 * sizeof(char), MALLOC_CAP_SPIRAM);
            if (buff == NULL)
            {
                ESP_LOGE("PRINTF_TASL", "内存不足");
                vTaskDelay(pdMS_TO_TICKS(2000));
                continue;
            }
            vTaskList(buff);
            printf("任务名      任务状态  优先级  剩余栈 任务序号 运行核心\r\n");
            printf("%s\r\n\r\n", buff);

            memset(buff, 0, 512);
            vTaskGetRunTimeStats(buff);
            printf("任务名         运行计数    使用率\r\n");
            printf("%s", buff);
            printf("---------------------------------------------\r\n\n");
            heap_caps_free(buff);
        }
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}
