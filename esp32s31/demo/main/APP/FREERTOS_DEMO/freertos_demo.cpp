/*
 * 业务总入口：在这里创建全部工作任务
 * - voice_agent 任务：板级 QSPI/触摸/LCD/LVGL 初始化并启动 UI_APP 框架（工作台 / 正在播放 / UI 检视）后自删，
 *                     后续界面刷新由 esp_lvgl_port LVGL 任务与框架定时器完成
 * - message_task：打印芯片信息表，之后每 10 秒打印堆占用与任务运行统计
 */
#include "freertos_demo.hpp"

#include <stdio.h>
#include <string.h>

#include "esp_chip_info.h"
#include "esp_flash.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_psram.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "lcd_lvgl.hpp"

/* ---------- FreeRTOS 任务配置：优先级 / 栈大小放文件顶部 ---------- */
#define VOICE_AGENT_PRIO   5                     /* voice_agent 界面任务优先级 */
#define VOICE_AGENT_STK_SIZE (24 * 1024)         /* 界面框架任务栈（沿用历史 24KiB 配置） */
#define MESSAGE_PRIO       1             /* message_task 优先级 */
#define MESSAGE_STK_SIZE   (3 * 1024)    /* message_task 栈大小 */

static constexpr const char *TAG = "FREERTOS_DEMO";

static TaskHandle_t g_voice_agent_task_handle = nullptr; /* voice_agent 任务句柄 */
static TaskHandle_t g_message_task_handle = nullptr;  /* message_task 任务句柄 */

static void voice_agent_task(void *pvParameters);
static void message_task(void *pvParameters);

/**
 * @brief       FreeRTOS 业务入口：创建全部工作任务
 * @param       无
 * @retval      无
 */
void freertos_demo(void)
{
    ESP_LOGI(TAG, "创建 voice_agent 任务");
    xTaskCreatePinnedToCore(reinterpret_cast<TaskFunction_t>(voice_agent_task), /* 任务函数 */
                            "voice_agent",                                   /* 任务名称 */
                            VOICE_AGENT_STK_SIZE,                            /* 任务堆栈大小 */
                            nullptr,                                         /* 传入给任务函数的参数 */
                            VOICE_AGENT_PRIO,                                /* 任务优先级 */
                            &g_voice_agent_task_handle,                      /* 任务句柄 */
                            0);                                              /* 运行内核 */

    ESP_LOGI(TAG, "创建 message_task");
    xTaskCreatePinnedToCore(reinterpret_cast<TaskFunction_t>(message_task), /* 任务函数 */
                            "message_task",                                 /* 任务名称 */
                            MESSAGE_STK_SIZE,                               /* 任务堆栈大小 */
                            nullptr,                                        /* 传入给任务函数的参数 */
                            MESSAGE_PRIO,                                   /* 任务优先级 */
                            &g_message_task_handle,                         /* 任务句柄 */
                            0);                                             /* 运行内核 */
}

/**
 * @brief       voice_agent 任务：调用 S31 LVGL + UI_APP 页面层入口
 * @param       pvParameters : 传入参数(未用到)
 * @retval      无
 */
static void voice_agent_task(void *pvParameters)
{
    (void)pvParameters;
    lcd_lvgl();
    g_voice_agent_task_handle = nullptr;
    /* lcd_lvgl() 完成初始化并启动 UI 框架后即返回；此后界面由 esp_lvgl_port 的 LVGL 任务与框架定时器驱动 */
    vTaskDelete(nullptr);
}

/**
 * @brief       message_task：芯片信息表 + 每 10 秒堆占用 / 任务表 / 运行时间统计
 * @param       pvParameters : 传入参数(未用到)
 * @retval      无
 */
static void message_task(void *pvParameters)
{
    (void)pvParameters;
    const char *TAG = "message_task";

    uint8_t cnt = 0;
    uint32_t flash_size = 0;
    esp_chip_info_t chip_info = {};

    /* vTaskList / vTaskGetRunTimeStats 不带长度参数，缓冲必须按任务数预留，
       写穿会破坏堆元数据；显示缓冲与内嵌字体拷贝等放在 PSRAM，统计缓冲同样优先放 PSRAM，
       放不下再退回内部 RAM */
    size_t buff_size = 0;
    char *buff = nullptr;

    /* 获取 flash 大小 */
    ESP_ERROR_CHECK(esp_flash_get_size(NULL, &flash_size));
    /* 芯片信息 */
    esp_chip_info(&chip_info);

    ESP_LOGI(TAG, "| %-12s | %-10s |", "describe", "explain");
    ESP_LOGI(TAG, "|--------------|------------|");
    if (chip_info.model == CHIP_ESP32S31) {
        ESP_LOGI(TAG, "| %-12s | %-10s |", "model", "ESP32-S31");          /* 芯片型号 */
    }
    ESP_LOGI(TAG, "| %-12s | %-d          |", "cores", chip_info.cores);  /* 内核数量 */
    ESP_LOGI(TAG, "| %-12s | %-d          |", "revision", chip_info.revision);
    ESP_LOGI(TAG, "| %-12s | %-ld         |", "FLASH size", static_cast<long>(flash_size / (1024 * 1024)));
    ESP_LOGI(TAG, "| %-12s | %-2d         |", "PSRAM size",
             static_cast<int>(esp_psram_get_size() / (1024 * 1024)));
    ESP_LOGI(TAG, "|--------------|------------|");

    while (1) {
        if (++cnt >= 10) {
            cnt = 0;

            /* PSRAM 占用率：总量减去 PSRAM 堆剩余量；本板未启用 PSRAM 时为 0% */
            const size_t psram_total = esp_psram_get_size();
            const size_t psram_free = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
            const float psram_used = psram_total > 0
                                         ? 100.0f * static_cast<float>(psram_total - psram_free) /
                                               static_cast<float>(psram_total)
                                         : 0.0f;

            printf("free_heap_size = %ld\r\n", static_cast<long>(esp_get_free_heap_size()));
            printf("PSRAM usage rate:%0.2f%%\r\n", psram_used);
            printf("internal free = %u, largest = %u\r\n",
                   static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)),
                   static_cast<unsigned>(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL)));

            /* 任务数可能在运行中变化，缓冲不够就重新分配 */
            const size_t need = (static_cast<size_t>(uxTaskGetNumberOfTasks()) + 1U) * 64U;
            if (need > buff_size) {
                if (buff != nullptr) {
                    heap_caps_free(buff);
                }
                buff = static_cast<char *>(heap_caps_malloc(need, MALLOC_CAP_SPIRAM));
                if (buff == nullptr) {
                    buff = static_cast<char *>(heap_caps_malloc(need, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
                }
                buff_size = buff != nullptr ? need : 0;
                if (buff == nullptr) {
                    ESP_LOGE(TAG, "任务统计缓冲分配 %u 字节失败，任务统计停用", static_cast<unsigned>(need));
                }
            }

            if (buff != nullptr) {
                vTaskList(buff);
                printf("任务名      任务状态  优先级  剩余栈 任务序号 运行核心\r\n");
                printf("%.*s\r\n\r\n", static_cast<int>(buff_size), buff);

                memset(buff, 0, buff_size);
                vTaskGetRunTimeStats(buff);
                printf("任务名         运行计数    使用率\r\n");
                printf("%.*s", static_cast<int>(buff_size), buff);
                printf("---------------------------------------------\r\n\n");
            }
        }
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}
