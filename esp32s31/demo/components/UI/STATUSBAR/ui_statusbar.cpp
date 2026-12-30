#include "ui_statusbar.hpp"

#include <cstdio>
#include <cstring>

#include "esp_log.h"
#include "esp_lvgl_port.h"
#include "ui_board.hpp"
#include "ui_font.hpp"
#include "ui_icon.hpp"
#include "ui_theme.hpp"
#include "ui_tokens.hpp"

/* 任务配置 */
#define STATUSBAR_TASK_NAME "ui_statusbar"
#define STATUSBAR_TASK_STACK 4096
#define STATUSBAR_TASK_PRIO 3
#define STATUSBAR_TASK_CORE 0
/* 采样任务等 LVGL 锁的上限：超时跳过本次采样，不无限等待 */
#define STATUSBAR_LOCK_TIMEOUT_MS 1000

/* 信号条几何（du）：4 条，宽 3，间距 1，高 4 / 7 / 10 / 13 */
#define SIGNAL_BAR_COUNT 4
#define SIGNAL_BAR_WIDTH_DU 3
#define SIGNAL_BAR_GAP_DU 1

namespace {
constexpr const char *TAG = "UI_STATUSBAR";

/* 无真实数据源时的 mock：验证框架用，不参与产品逻辑 */
class MockStatusProvider : public UiStatusProvider {
public:
    void read(UiStatusInfo *out) override
    {
        out->timeSynced = true;
        out->hour = 9;
        out->minute = 41;
        out->hour12 = false;
        out->hasCellular = true;
        out->rsrp = -85;
        out->wifiConnected = true;
        out->wifiInternet = true;
        out->bluetoothOn = true;
        out->bluetoothConnected = false;
        out->batteryPercent = 82;
        out->charging = false;
    }
};

MockStatusProvider s_mock;

lv_obj_t *makePlain(lv_obj_t *parent)
{
    lv_obj_t *obj = lv_obj_create(parent);
    lv_obj_remove_style_all(obj);
    lv_obj_clear_flag(obj, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_opa(obj, LV_OPA_TRANSP, LV_PART_MAIN);
    return obj;
}

lv_obj_t *makeIconLabel(lv_obj_t *parent)
{
    lv_obj_t *icon = lv_image_create(parent);
    lv_obj_set_style_pad_all(icon, 0, LV_PART_MAIN);
    return icon;
}
}  // namespace

lv_obj_t *UiStatusbar::s_root = nullptr;
lv_obj_t *UiStatusbar::s_time = nullptr;
lv_obj_t *UiStatusbar::s_icons = nullptr;
lv_obj_t *UiStatusbar::s_signal = nullptr;
lv_obj_t *UiStatusbar::s_signalBars[SIGNAL_BAR_COUNT] = {};
lv_obj_t *UiStatusbar::s_wifi = nullptr;
lv_obj_t *UiStatusbar::s_bluetooth = nullptr;
lv_obj_t *UiStatusbar::s_battery = nullptr;

UiStatusProvider *UiStatusbar::s_provider = nullptr;
TaskHandle_t UiStatusbar::s_task = nullptr;
uint8_t UiStatusbar::s_signalLevel = 0;
uint8_t UiStatusbar::s_signalUpCount = 0;
uint8_t UiStatusbar::s_signalDownCount = 0;

char UiStatusbar::s_lastTime[12] = {};
int8_t UiStatusbar::s_lastSignalLevel = -1;
uint8_t UiStatusbar::s_lastWifiState = 0xFF;
uint8_t UiStatusbar::s_lastBluetoothState = 0xFF;
uint8_t UiStatusbar::s_lastBatteryKey = 0xFF;

void UiStatusbar::init(lv_obj_t *parent)
{
    if (parent == nullptr) {
        ESP_LOGE(TAG, "父对象为空");
        return;
    }

    s_root = parent;

    /* 重建后缓存必须作废，否则会误判「状态没变」而跳过首次绘制 */
    s_signalLevel = 0;
    s_signalUpCount = 0;
    s_signalDownCount = 0;
    s_lastTime[0] = '\0';
    s_lastSignalLevel = -1;
    s_lastWifiState = 0xFF;
    s_lastBluetoothState = 0xFF;
    s_lastBatteryKey = 0xFF;

    /* 尺寸取状态栏带本身，不能用视口高度：否则子对象会溢出到内容区并吞掉触摸。
     * get_width/height 读的是 coords，必须先跑一次布局，否则拿到的是设尺寸前的旧值 */
    lv_obj_update_layout(parent);
    const int32_t bandW = lv_obj_get_width(parent);
    const int32_t bandH = lv_obj_get_height(parent);

    const int32_t inset = UiBoard::px(ui::size(tok::Size::StatusBarInset));
    const int32_t iconDu = ui::size(tok::Size::StatusBarIcon);
    const int32_t iconPx = UiBoard::px(iconDu);
    const int32_t gapPx = UiBoard::px(ui::size(tok::Size::StatusBarIconGap));

    /* 步骤 1：时间，左对齐，垂直居中 */
    s_time = lv_label_create(s_root);
    lv_obj_set_style_pad_all(s_time, 0, LV_PART_MAIN);
    lv_obj_set_style_text_font(s_time, UiFont::get(tok::Type::Caption, UiWeight::SemiBold), LV_PART_MAIN);
    lv_obj_set_style_text_align(s_time, LV_TEXT_ALIGN_LEFT, LV_PART_MAIN);
    lv_obj_set_size(s_time, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_align(s_time, LV_ALIGN_LEFT_MID, inset, 0);
    lv_label_set_text(s_time, "--:--");

    /* 步骤 2：图标组，右对齐 */
    s_icons = makePlain(s_root);
    lv_obj_set_pos(s_icons, 0, 0);
    lv_obj_set_size(s_icons, bandW, bandH);
    lv_obj_set_flex_flow(s_icons, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(s_icons, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(s_icons, gapPx, LV_PART_MAIN);
    lv_obj_set_style_pad_right(s_icons, inset, LV_PART_MAIN);

    /* 步骤 3：信号用自绘 4 条（内置符号没有信号格），其余用符号 */
    s_signal = makePlain(s_icons);
    lv_obj_set_size(s_signal, iconPx, iconPx);
    lv_obj_set_flex_flow(s_signal, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(s_signal, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_END);
    lv_obj_set_style_pad_column(s_signal, UiBoard::px(SIGNAL_BAR_GAP_DU), LV_PART_MAIN);

    static const int32_t barHeightDu[SIGNAL_BAR_COUNT] = {4, 7, 10, 13};
    for (int32_t i = 0; i < SIGNAL_BAR_COUNT; ++i) {
        lv_obj_t *bar = makePlain(s_signal);
        lv_obj_set_size(bar, UiBoard::px(SIGNAL_BAR_WIDTH_DU), UiBoard::px(barHeightDu[i]));
        lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, LV_PART_MAIN);
        lv_obj_set_style_radius(bar, UiBoard::px(1), LV_PART_MAIN);
        s_signalBars[i] = bar;
    }

    s_wifi = makeIconLabel(s_icons);
    s_bluetooth = makeIconLabel(s_icons);
    s_battery = makeIconLabel(s_icons);

    UiIcon::apply(s_wifi, UiIconId::Wifi, iconDu);
    UiIcon::apply(s_bluetooth, UiIconId::Bluetooth, iconDu);
    UiIcon::apply(s_battery, UiIconId::BatteryFull, iconDu);

    ESP_LOGI(TAG, "状态栏带 %d x %d px，图标 %d px，间距 %d px", static_cast<int>(bandW), static_cast<int>(bandH),
             static_cast<int>(iconPx), static_cast<int>(gapPx));
    if (s_provider == nullptr) {
        ESP_LOGW(TAG, "未注入状态栏数据源：当前显示内置 mock（内置数据），产品请调用 setProvider()");
    }

    refresh();
}

void UiStatusbar::setProvider(UiStatusProvider *provider)
{
    s_provider = provider;
    s_signalUpCount = 0;
    s_signalDownCount = 0;
    if (provider == nullptr) {
        ESP_LOGW(TAG, "状态栏回到内置 mock 数据源：显示的是内置数据，不是真实设备状态");
    }
    refresh();
}

uint8_t UiStatusbar::signalLevel(int32_t rsrp)
{
    if (rsrp >= ui::threshold(tok::Threshold::SignalRsrp4)) {
        return 4;
    }
    if (rsrp >= ui::threshold(tok::Threshold::SignalRsrp3)) {
        return 3;
    }
    if (rsrp >= ui::threshold(tok::Threshold::SignalRsrp2)) {
        return 2;
    }
    if (rsrp >= ui::threshold(tok::Threshold::SignalRsrp1)) {
        return 1;
    }
    return 0;
}

void UiStatusbar::drawSignal(uint8_t level)
{
    for (uint8_t i = 0; i < SIGNAL_BAR_COUNT; ++i) {
        const bool active = i < level;
        UiTheme::applyBg(s_signalBars[i], active ? tok::Color::TextPrimary : tok::Color::TextTertiary);
    }
}

void UiStatusbar::apply(const UiStatusInfo &info)
{
    applyTime(info);
    applySignal(info);
    applyWifi(info);
    applyBluetooth(info);
    applyBattery(info);
}

void UiStatusbar::applyTime(const UiStatusInfo &info)
{
    char text[12];
    if (!info.timeSynced) {
        std::snprintf(text, sizeof(text), "--:--");
    } else if (info.hour12) {
        const unsigned hour = info.hour % 12 == 0 ? 12U : static_cast<unsigned>(info.hour % 12);
        std::snprintf(text, sizeof(text), "%u:%02u %s", hour, static_cast<unsigned>(info.minute),
                      info.hour < 12 ? "AM" : "PM");
    } else {
        std::snprintf(text, sizeof(text), "%02u:%02u", static_cast<unsigned>(info.hour),
                      static_cast<unsigned>(info.minute));
    }

    /* 采样按秒跑，但只有分钟位真的变了才重绘：不显示秒，也不会同一分钟内跳字 */
    if (std::strcmp(text, s_lastTime) == 0) {
        return;
    }
    std::strncpy(s_lastTime, text, sizeof(s_lastTime) - 1);
    s_lastTime[sizeof(s_lastTime) - 1] = '\0';

    lv_label_set_text(s_time, s_lastTime);
    UiTheme::applyTextColor(s_time, info.timeSynced ? tok::Color::TextPrimary : tok::Color::TextTertiary);
}

void UiStatusbar::applySignal(const UiStatusInfo &info)
{
    if (!info.hasCellular) {
        /* 无 SIM / 未注册：直接 signal0 + text-tertiary，不参与去抖 */
        s_signalLevel = 0;
        s_signalUpCount = 0;
        s_signalDownCount = 0;
    } else {
        const uint8_t level = signalLevel(info.rsrp);
        if (level > s_signalLevel) {
            s_signalDownCount = 0;
            if (++s_signalUpCount >= ui::threshold(tok::Threshold::SignalUpConfirm)) {
                s_signalLevel = level;
                s_signalUpCount = 0;
            }
        } else if (level < s_signalLevel) {
            s_signalUpCount = 0;
            if (++s_signalDownCount >= ui::threshold(tok::Threshold::SignalDownConfirm)) {
                s_signalLevel = level;
                s_signalDownCount = 0;
            }
        } else {
            s_signalUpCount = 0;
            s_signalDownCount = 0;
        }
    }

    if (static_cast<int8_t>(s_signalLevel) == s_lastSignalLevel) {
        return;
    }
    s_lastSignalLevel = static_cast<int8_t>(s_signalLevel);
    drawSignal(s_signalLevel);
}

void UiStatusbar::applyWifi(const UiStatusInfo &info)
{
    /* 0 = 未连接/已关闭，1 = 已连接但无外网，2 = 已连接且有外网 */
    const uint8_t state = !info.wifiConnected ? 0U : (info.wifiInternet ? 2U : 1U);
    if (state == s_lastWifiState) {
        return;
    }
    s_lastWifiState = state;

    /* 关闭时也显示 wifiOff，让用户区分「关了」与「坏了」 */
    UiIcon::apply(s_wifi, state == 0 ? UiIconId::WifiOff : UiIconId::Wifi, ui::size(tok::Size::StatusBarIcon));
    UiTheme::applyTextColor(s_wifi, state == 2 ? tok::Color::TextPrimary : tok::Color::TextTertiary);
}

void UiStatusbar::applyBluetooth(const UiStatusInfo &info)
{
    /* 0 = 已关闭，1 = 已开启无连接，2 = 已连接外设 */
    const uint8_t state = !info.bluetoothOn ? 0U : (info.bluetoothConnected ? 2U : 1U);
    if (state == s_lastBluetoothState) {
        return;
    }
    s_lastBluetoothState = state;

    UiIcon::apply(s_bluetooth, state == 0 ? UiIconId::BluetoothOff : UiIconId::Bluetooth,
                  ui::size(tok::Size::StatusBarIcon));
    UiTheme::applyTextColor(s_bluetooth, state == 2 ? tok::Color::TextPrimary : tok::Color::TextTertiary);
}

void UiStatusbar::applyBattery(const UiStatusInfo &info)
{
    /* 充电态优先：充电时一律显示 batteryCharging，不显示具体档位 */
    UiIconId icon = UiIconId::BatteryFull;
    if (info.charging) {
        icon = UiIconId::BatteryCharging;
    } else if (info.batteryPercent >= ui::threshold(tok::Threshold::BatteryFull)) {
        icon = UiIconId::BatteryFull;
    } else if (info.batteryPercent >= ui::threshold(tok::Threshold::BatteryLevel3)) {
        icon = UiIconId::Battery3;
    } else if (info.batteryPercent >= ui::threshold(tok::Threshold::BatteryLevel2)) {
        icon = UiIconId::Battery2;
    } else if (info.batteryPercent >= ui::threshold(tok::Threshold::BatteryLevel1)) {
        icon = UiIconId::Battery1;
    } else {
        icon = UiIconId::BatteryLow;
    }

    /* 只有 batteryLow 用状态色，其余全部 text-primary */
    const bool low = icon == UiIconId::BatteryLow;
    const uint8_t key = static_cast<uint8_t>(static_cast<uint8_t>(icon) * 2U + (low ? 1U : 0U));
    if (key == s_lastBatteryKey) {
        return;
    }
    s_lastBatteryKey = key;

    UiIcon::apply(s_battery, icon, ui::size(tok::Size::StatusBarIcon));
    UiTheme::applyTextColor(s_battery, low ? tok::Color::StateError : tok::Color::TextPrimary);
}

void UiStatusbar::refresh()
{
    UiStatusInfo info{};
    (s_provider != nullptr ? s_provider : &s_mock)->read(&info);

    if (lvgl_port_lock(STATUSBAR_LOCK_TIMEOUT_MS)) {
        apply(info);
        lvgl_port_unlock();
    }
}

void UiStatusbar::reapplyTheme()
{
    /* 缓存作废后走一次正常刷新：颜色按新模式重新取令牌 */
    s_lastTime[0] = '\0';
    s_lastSignalLevel = -1;
    s_lastWifiState = 0xFF;
    s_lastBluetoothState = 0xFF;
    s_lastBatteryKey = 0xFF;
    if (s_time != nullptr) {
        UiTheme::applyTextColor(s_time, tok::Color::TextPrimary);
    }
    drawSignal(s_signalLevel);
    refresh();
}

bool UiStatusbar::usingMock()
{
    return s_provider == nullptr;
}

void UiStatusbar::statusbarTask(void *arg)
{
    (void)arg;

    const TickType_t period = pdMS_TO_TICKS(ui::threshold(tok::Threshold::SignalSampleMs));
    while (1) {
        refresh();
        vTaskDelay(period);
    }
}

void UiStatusbar::start()
{
    if (s_task != nullptr) {
        return;
    }
    xTaskCreatePinnedToCore(statusbarTask, STATUSBAR_TASK_NAME, STATUSBAR_TASK_STACK, nullptr, STATUSBAR_TASK_PRIO,
                            &s_task, STATUSBAR_TASK_CORE);
}

void UiStatusbar::stop()
{
    if (s_task != nullptr) {
        vTaskDelete(s_task);
        s_task = nullptr;
    }
}
