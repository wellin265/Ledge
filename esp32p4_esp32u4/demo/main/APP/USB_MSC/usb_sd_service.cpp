/*
 * SD 卡资源仲裁与 USB MSC 暴露服务（复用乐鑫 esp_tinyusb 的 tinyusb_msc SDMMC 后端）
 *
 * 状态机只在本任务内执行 FAT 挂载/卸载与 USB 栈装卸；外部请求只改原子标志：
 *   - auto_mount_off = 1：禁止 TinyUSB 在 tud_mount_cb/tud_umount_cb 中私自装卸 FATFS，
 *     所有 FAT 卸载都先经过播放器静默握手（关闭 FILE* 与解码器、停 DAC）后再执行。
 *   - USB 模式期间不保留本地 FAT 挂载，电脑读写裸扇区时没有任何本地文件句柄并发。
 */
#include "usb_sd_service.hpp"

#include <atomic>
#include <cstdio>
#include <cstring>

#include "esp_err.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "tinyusb.h"
#include "tinyusb_default_config.h"
#include "tinyusb_msc.h"

#include "sd_card.hpp"
#include "audio_player.hpp"

static const char *TAG = "USB_SD_SVC";

static SdCard *s_sd = nullptr;
static std::atomic<bool> s_running{false};
static std::atomic<int> s_state{USB_SD_STATE_NO_CARD};
static std::atomic<bool> s_want_usb{false};
static std::atomic<bool> s_usb_running{false};
static std::atomic<bool> s_usb_attached{false};
static std::atomic<unsigned> s_local_gen{0};

static SemaphoreHandle_t s_fat_mux = nullptr;
static portMUX_TYPE s_msg_mux = portMUX_INITIALIZER_UNLOCKED;
static char s_status_msg[64] = "初始化";

static tinyusb_msc_storage_handle_t s_storage = nullptr;
static bool s_msc_drv_installed = false;   /* 仅服务任务访问 */
static bool s_usb_task_installed = false;  /* 仅服务任务访问 */
static uint32_t s_last_mount_try_ms = 0;
static uint32_t s_last_cclk_ms = 0;

static void set_status(const char *msg)
{
    portENTER_CRITICAL(&s_msg_mux);
    if (msg == nullptr) {
        s_status_msg[0] = '\0';
    } else {
        snprintf(s_status_msg, sizeof(s_status_msg), "%s", msg);
    }
    portEXIT_CRITICAL(&s_msg_mux);
}

static uint32_t nowMs()
{
    return static_cast<uint32_t>(xTaskGetTickCount() * portTICK_PERIOD_MS);
}

static void usb_event_cb(tinyusb_event_t *event, void *arg)
{
    (void)arg;
    if (event == nullptr) {
        return;
    }
    if (event->id == TINYUSB_EVENT_ATTACHED) {
        s_usb_attached.store(true);
        ESP_LOGI(TAG, "USB 主机已挂载设备");
    } else if (event->id == TINYUSB_EVENT_DETACHED) {
        s_usb_attached.store(false);
        ESP_LOGI(TAG, "USB 主机已卸载/断开设备");
    }
}

static void msc_event_cb(tinyusb_msc_storage_handle_t handle, tinyusb_msc_event_t *event, void *arg)
{
    (void)handle;
    (void)arg;
    if (event != nullptr) {
        ESP_LOGI(TAG, "MSC storage 事件 id=%d mount_point=%d", static_cast<int>(event->id),
                 static_cast<int>(event->mount_point));
    }
}

bool usb_sd_service_running(void)
{
    return s_running.load();
}

bool usb_sd_can_access_fat(void)
{
    return s_state.load() == USB_SD_STATE_LOCAL && s_sd != nullptr && s_sd->mounted();
}

void usb_sd_fat_lock(void)
{
    if (s_fat_mux != nullptr) {
        (void)xSemaphoreTake(s_fat_mux, portMAX_DELAY);
    }
}

void usb_sd_fat_unlock(void)
{
    if (s_fat_mux != nullptr) {
        xSemaphoreGive(s_fat_mux);
    }
}

void usb_sd_request_msc(void)
{
    s_want_usb.store(true);
}

void usb_sd_request_local(void)
{
    s_want_usb.store(false);
}

void usb_sd_toggle_mode(void)
{
    if (s_want_usb.load()) {
        s_want_usb.store(false);
    } else {
        s_want_usb.store(true);
    }
}

void usb_sd_get_info(UsbSdInfo *out)
{
    if (out == nullptr) {
        return;
    }
    out->state = s_state.load();
    out->sd_present = (s_sd != nullptr && s_sd->cardPresent()) ? 1U : 0U;
    out->fat_mounted = (s_sd != nullptr && s_sd->mounted()) ? 1U : 0U;
    out->usb_running = s_usb_running.load() ? 1U : 0U;
    out->usb_attached = s_usb_attached.load() ? 1U : 0U;
    out->want_usb = s_want_usb.load() ? 1U : 0U;
    out->local_generation = s_local_gen.load();
    portENTER_CRITICAL(&s_msg_mux);
    memcpy(out->status_msg, s_status_msg, sizeof(out->status_msg));
    out->status_msg[sizeof(out->status_msg) - 1] = '\0';
    portEXIT_CRITICAL(&s_msg_mux);
}

static void stop_usb_stack(void)
{
    /* 顺序：先移除存储 LUN（禁止继续响应块 IO），再卸 MSC 驱动，最后停 TinyUSB 设备栈/PHY */
    if (s_storage != nullptr) {
        /* 异步 IO 模式 delete_storage 内部会先 unmap LUN 并 drain 所有在途读写（完成前不释放 storage），
         * 必须在 TinyUSB 任务还活着时调用，确保 worker 的 tud_msc_async_io_done() 能完成投递。 */
        esp_err_t r = ESP_FAIL;
        for (int attempt = 0; attempt < 5; ++attempt) {
            r = tinyusb_msc_delete_storage(s_storage);
            if (r == ESP_OK) break;
            vTaskDelay(pdMS_TO_TICKS(50));
        }
        if (r != ESP_OK) {
            ESP_LOGW(TAG, "tinyusb_msc_delete_storage 重试后仍返回: %s", esp_err_to_name(r));
        } else {
            s_storage = nullptr;
        }
    }
    if (s_msc_drv_installed) {
        const esp_err_t r = tinyusb_msc_uninstall_driver();
        if (r != ESP_OK) {
            ESP_LOGW(TAG, "tinyusb_msc_uninstall_driver: %s", esp_err_to_name(r));
        }
        s_msc_drv_installed = false;
    }
    if (s_usb_task_installed) {
        const esp_err_t r = tinyusb_driver_uninstall();
        if (r != ESP_OK) {
            ESP_LOGW(TAG, "tinyusb_driver_uninstall: %s", esp_err_to_name(r));
        }
        s_usb_task_installed = false;
    }
    s_usb_running.store(false);
    s_usb_attached.store(false);
}

static esp_err_t start_usb_stack(void)
{
    if (s_sd == nullptr || !s_sd->cardInited() || s_sd->card() == nullptr || s_sd->mounted()) {
        return ESP_ERR_INVALID_STATE;
    }

    tinyusb_msc_driver_config_t msc_cfg = {};
    msc_cfg.user_flags.auto_mount_off = 1; /* 关键：禁止 TinyUSB 回调自动切 FATFS */
    msc_cfg.callback = msc_event_cb;
    /* 独立 async IO worker 跑 SDMMC 读写：带写后缓冲流控与在途排空，避免阻塞 TinyUSB 协议栈导致电脑端卡死 */
    msc_cfg.async_io_task.size = 8192;
    msc_cfg.async_io_task.priority = 5;
    msc_cfg.async_io_task.xCoreID = 0;
    esp_err_t ret = tinyusb_msc_install_driver(&msc_cfg);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "tinyusb_msc_install_driver 失败: %s", esp_err_to_name(ret));
        return ret;
    }
    s_msc_drv_installed = true;

    tinyusb_msc_storage_config_t st_cfg = {};
    st_cfg.medium.card = s_sd->card();
    st_cfg.fat_fs.base_path = const_cast<char *>(s_sd->mountPoint());
    st_cfg.fat_fs.config.max_files = 8;
    st_cfg.fat_fs.config.format_if_mount_failed = false;
    st_cfg.fat_fs.do_not_format = true;
    st_cfg.mount_point = TINYUSB_MSC_STORAGE_MOUNT_USB;

    ret = tinyusb_msc_new_storage_sdmmc(&st_cfg, &s_storage);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "tinyusb_msc_new_storage_sdmmc 失败: %s", esp_err_to_name(ret));
        stop_usb_stack();
        return ret;
    }

    tinyusb_config_t t_cfg = TINYUSB_DEFAULT_CONFIG(usb_event_cb);
    /* TinyUSB 协议任务放 Core 0、优先级 6：避开 Core 1 上播放器/刷屏高负载时的抢占延迟 */
    t_cfg.task = TINYUSB_TASK_CUSTOM(4096, 6, 0);
    ret = tinyusb_driver_install(&t_cfg);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "tinyusb_driver_install 失败: %s", esp_err_to_name(ret));
        stop_usb_stack();
        return ret;
    }

    s_usb_task_installed = true;
    s_usb_running.store(true);
    s_usb_attached.store(false);
    return ESP_OK;
}

static esp_err_t mount_local_fat_locked(void)
{
    if (!s_sd->cardPresent()) {
        return ESP_ERR_NOT_FOUND;
    }
    esp_err_t ret = ESP_OK;
    usb_sd_fat_lock();
    ret = s_sd->mount();
    usb_sd_fat_unlock();
    if (ret == ESP_OK) {
        s_local_gen.fetch_add(1);
        set_status("本地模式：SD 卡已挂载");
        s_state.store(USB_SD_STATE_LOCAL);
        audio_player_notify_sd_local(true);
    }
    return ret;
}

static esp_err_t enter_usb_msc(void)
{
    s_state.store(USB_SD_STATE_SWITCHING);
    set_status("正在切换到 USB 磁盘...");

    if (!s_sd->cardPresent()) {
        s_want_usb.store(true);
        s_state.store(USB_SD_STATE_NO_CARD);
        set_status("USB 磁盘模式：等待插入 SD 卡");
        return ESP_ERR_NOT_FOUND;
    }

    /* 1. 停本地播放并等确认所有 FILE 句柄、解码器与 DAC 已释放 */
    if (!audio_player_quiesce_for_usb(2500)) {
        ESP_LOGE(TAG, "等待播放器释放 SD 超时，取消进入 USB");
        s_want_usb.store(false);
        set_status("播放器未释放 SD，已取消 USB");
        s_state.store(s_sd->mounted() ? USB_SD_STATE_LOCAL : USB_SD_STATE_NO_CARD);
        return ESP_ERR_TIMEOUT;
    }

    /* 2. 卸载本地 FATFS，但保持 SDMMC 卡与槽位在线供裸扇区读写 */
    usb_sd_fat_lock();
    const esp_err_t ret = s_sd->unmountFat();
    usb_sd_fat_unlock();
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "本地 FAT 卸载失败，放弃 USB 挂载: %s", esp_err_to_name(ret));
        s_want_usb.store(false);
        set_status("FAT 卸载失败，保持本地模式");
        s_state.store(USB_SD_STATE_LOCAL);
        audio_player_notify_sd_local(true);
        return ret;
    }

    /* 3. 启动 USB MSC */
    set_status("USB 磁盘模式（电脑独占 SD）");
    if (start_usb_stack() != ESP_OK) {
        ESP_LOGW(TAG, "USB MSC 启动失败，回退到本地 FAT 模式");
        set_status("USB 启动失败，恢复本地模式");
        s_want_usb.store(false);
        s_sd->releaseCard();
        if (mount_local_fat_locked() != ESP_OK) {
            s_state.store(USB_SD_STATE_NO_CARD);
        }
        return ESP_FAIL;
    }

    s_state.store(USB_SD_STATE_USB_MSC);
    ESP_LOGI(TAG, "SD 卡已通过 USB HS 暴露给电脑（本地 FAT 已卸载）");
    return ESP_OK;
}

static void exit_to_local(void)
{
    s_state.store(USB_SD_STATE_SWITCHING);
    set_status("正在归还本地存储...");
    stop_usb_stack();
    /* 释放并重建卡句柄，避免 PC 写卡后本地缓存状态不一致 */
    (void)s_sd->releaseCard();
    s_want_usb.store(false);

    if (s_sd->cardPresent()) {
        if (mount_local_fat_locked() != ESP_OK) {
            set_status("本地重新挂载失败，将自动重试");
            s_state.store(USB_SD_STATE_LOCAL);
            audio_player_notify_sd_local(true);
        }
    } else {
        set_status("SD 卡未插入");
        s_state.store(USB_SD_STATE_NO_CARD);
        audio_player_notify_sd_local(false);
    }
    ESP_LOGI(TAG, "已退出 USB 磁盘模式，回到本地模式");
}

static void service_task(void *pvParameters)
{
    pvParameters = pvParameters;
    s_running.store(true);
    set_status(s_sd->mounted() ? "本地模式：SD 卡已挂载" : "本地模式：等待 SD 卡");
    s_state.store(s_sd->mounted() ? USB_SD_STATE_LOCAL : USB_SD_STATE_NO_CARD);
    if (s_sd->mounted()) {
        s_local_gen.store(1);
    }

    unsigned present_streak = 0;
    while (1) {
        const bool present = s_sd->cardPresent();
        present_streak = present ? (present_streak < 100 ? present_streak + 1 : 100) : 0;

        switch (s_state.load()) {
        case USB_SD_STATE_USB_MSC:
            if (!present) {
                ESP_LOGW(TAG, "USB 模式期间 SD 卡被拔出：安全关闭 USB 并释放句柄");
                set_status("SD 卡被拔出，USB 磁盘已断开");
                stop_usb_stack();
                (void)s_sd->releaseCard();
                s_state.store(USB_SD_STATE_NO_CARD);
            } else if (!s_want_usb.load()) {
                exit_to_local();
            }
            break;

        case USB_SD_STATE_NO_CARD:
            if (s_want_usb.load() && present && present_streak >= 2) {
                /* 卡已重新插入且仍处于 USB 模式意向：重新初始化卡并暴露给电脑 */
                usb_sd_fat_lock();
                const esp_err_t cr = s_sd->initCard();
                usb_sd_fat_unlock();
                if (cr == ESP_OK) {
                    if (enter_usb_msc() != ESP_OK) {
                        s_want_usb.store(false);
                    }
                }
            } else if (!s_want_usb.load() && present && present_streak >= 3) {
                /* 防抖后挂载本地 FAT */
                if (mount_local_fat_locked() != ESP_OK) {
                    set_status("SD 挂载失败，稍后重试");
                    s_last_mount_try_ms = nowMs();
                }
            }
            break;

        case USB_SD_STATE_LOCAL:
        default:
            /* 若 U4 Slot1 时钟配置把全局分频重置过导致卡时钟重配，定期补回 cclk_always_on */
            if (!s_want_usb.load() && s_sd != nullptr && s_sd->cardInited() && s_sd->card() != nullptr &&
                nowMs() - s_last_cclk_ms >= 5000U) {
                s_last_cclk_ms = nowMs();
                (void)sdmmc_host_set_cclk_always_on(s_sd->card()->host.slot, true);
            }
            if (s_want_usb.load()) {
                (void)enter_usb_msc();
            } else if (!present) {
                usb_sd_fat_lock();
                (void)s_sd->unmount();
                usb_sd_fat_unlock();
                set_status("未插入 SD 卡");
                s_state.store(USB_SD_STATE_NO_CARD);
            } else if (!s_sd->mounted() && nowMs() - s_last_mount_try_ms >= 2000U) {
                s_last_mount_try_ms = nowMs();
                if (mount_local_fat_locked() != ESP_OK) {
                    set_status("SD 挂载重试中...");
                }
            }
            break;
        }

        vTaskDelay(pdMS_TO_TICKS(100));
    }
}

esp_err_t usb_sd_service_start(void *sd_card_obj)
{
    if (s_running.load()) {
        return ESP_OK;
    }
    if (sd_card_obj == nullptr) {
        return ESP_ERR_INVALID_ARG;
    }
    s_sd = static_cast<SdCard *>(sd_card_obj);
    s_state.store(s_sd->mounted() ? USB_SD_STATE_LOCAL : USB_SD_STATE_NO_CARD);
    if (s_sd->mounted()) {
        s_local_gen.store(1);
    }
    s_fat_mux = xSemaphoreCreateMutex();
    if (s_fat_mux == nullptr) {
        return ESP_ERR_NO_MEM;
    }
    if (xTaskCreatePinnedToCore(service_task, "usb_sd_svc", 12288, nullptr, 4,
                                nullptr, 0) != pdPASS) {
        ESP_LOGE(TAG, "创建 usb_sd_svc 任务失败");
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}
