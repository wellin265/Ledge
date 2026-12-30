#pragma once

#include <cstdint>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lvgl.h"

/*
 * 状态栏数据源。框架不关心数据从哪来（蜂窝模组 / WiFi / 电池 / RTC），
 * 只要求按 UiStatusInfo 快照提供；无真实数据源时使用内置 mock。
 */
struct UiStatusInfo {
    bool timeSynced = false;
    uint8_t hour = 0;
    uint8_t minute = 0;
    bool hour12 = false;         /* 跟随系统设置，默认 24 小时制 */
    bool hasCellular = true;
    int32_t rsrp = 0;            /* dBm */
    bool wifiConnected = false;
    bool wifiInternet = false;   /* 已连接但无外网时状态栏只降色，文案交给 StatusBanner */
    bool bluetoothOn = false;
    bool bluetoothConnected = false;
    uint8_t batteryPercent = 100;
    bool charging = false;
};

class UiStatusProvider {
public:
    virtual ~UiStatusProvider() = default;
    virtual void read(UiStatusInfo *out) = 0;
};

/*
 * 状态栏：40du，左时间右图标（信号 -> WiFi -> 蓝牙 -> 电量），最多 4 枚。
 * 采样周期 1000ms；信号档位带去抖（升 2 次确认、降 3 次确认）。
 * 四类图标始终显示（关闭态用 off 图标 + text-tertiary），只在状态值真正变化时重绘。
 */
class UiStatusbar {
public:
    static void init(lv_obj_t *parent);
    static void setProvider(UiStatusProvider *provider);  /* 传 nullptr 回到 mock */
    static void refresh();                                /* 立即采样并刷新一次（授时 / 时区变更时也调用） */
    static void start();                                  /* 启动采样任务 */
    static void stop();

    /* 主题模式变更后重刷：作废「上次落到屏幕上的状态」缓存，否则会被判成没变化而跳过重绘 */
    static void reapplyTheme();
    /* 当前是否在用内置 mock 数据源（产品未注入 provider 时为 true） */
    static bool usingMock();

private:
    static void statusbarTask(void *arg);
    static void apply(const UiStatusInfo &info);
    static void applyTime(const UiStatusInfo &info);
    static void applySignal(const UiStatusInfo &info);
    static void applyWifi(const UiStatusInfo &info);
    static void applyBluetooth(const UiStatusInfo &info);
    static void applyBattery(const UiStatusInfo &info);
    static uint8_t signalLevel(int32_t rsrp);
    static void drawSignal(uint8_t level);

    static lv_obj_t *s_root;
    static lv_obj_t *s_time;
    static lv_obj_t *s_icons;
    static lv_obj_t *s_signal;
    static lv_obj_t *s_signalBars[4];
    static lv_obj_t *s_wifi;
    static lv_obj_t *s_bluetooth;
    static lv_obj_t *s_battery;

    static UiStatusProvider *s_provider;
    static TaskHandle_t s_task;
    static uint8_t s_signalLevel;
    static uint8_t s_signalUpCount;
    static uint8_t s_signalDownCount;

    /* 上一次真正落到屏幕上的状态：与本次一致就整段跳过重绘 */
    static char s_lastTime[12];
    static int8_t s_lastSignalLevel;
    static uint8_t s_lastWifiState;
    static uint8_t s_lastBluetoothState;
    static uint8_t s_lastBatteryKey;
};
