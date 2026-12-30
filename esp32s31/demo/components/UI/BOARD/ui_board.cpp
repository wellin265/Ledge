#include "ui_board.hpp"

#include "esp_log.h"
#include "ui_tokens_gen.h"

namespace {
constexpr const char *TAG = "UI_BOARD";
}

UiBoardProfile UiBoard::s_real{};
UiBoardProfile UiBoard::s_active{};
bool UiBoard::s_simulated = false;
int32_t UiBoard::s_duX1000 = 1000;
int32_t UiBoard::s_duX100 = 100;
int32_t UiBoard::s_logicalW = 0;
int32_t UiBoard::s_logicalH = 0;

void UiBoard::derive(const UiBoardProfile &p)
{
    /* 横屏时基准长边与短边互换：du = min(W / refLong, H / refShort) */
    const int64_t refW = p.orientation == 0 ? tok::kScaleRefWidth : tok::kScaleRefHeight;
    const int64_t refH = p.orientation == 0 ? tok::kScaleRefHeight : tok::kScaleRefWidth;

    const int64_t byW = (static_cast<int64_t>(p.hres) * 1000 + refW / 2) / refW;
    const int64_t byH = (static_cast<int64_t>(p.vres) * 1000 + refH / 2) / refH;
    const int32_t du = static_cast<int32_t>(byW < byH ? byW : byH);

    s_duX1000 = du > 0 ? du : 1000;
    s_duX100 = (s_duX1000 + 5) / 10;
    s_logicalW = static_cast<int32_t>((static_cast<int64_t>(p.hres) * 1000 + s_duX1000 / 2) / s_duX1000);
    s_logicalH = static_cast<int32_t>((static_cast<int64_t>(p.vres) * 1000 + s_duX1000 / 2) / s_duX1000);
}

bool UiBoard::init(const UiBoardProfile &profile)
{
    if (profile.hres == 0 || profile.vres == 0) {
        ESP_LOGE(TAG, "非法分辨率 %u x %u", profile.hres, profile.vres);
        return false;
    }
    if (profile.name == nullptr) {
        ESP_LOGE(TAG, "板型名无效");
        return false;
    }

    s_real = profile;
    s_active = profile;
    s_simulated = false;
    derive(s_active);

    ESP_LOGI(TAG, "板型 %s: %u x %u, du=%.2f, 逻辑画布 %d x %d du", s_active.name, s_active.hres,
             s_active.vres, static_cast<double>(s_duX100) / 100.0, s_logicalW, s_logicalH);
    return true;
}

bool UiBoard::setSimulated(const UiBoardProfile *profile)
{
    if (profile == nullptr) {
        s_active = s_real;
        s_simulated = false;
        derive(s_active);
        ESP_LOGI(TAG, "视口模拟关闭，恢复真实板型 %s", s_real.name);
        return true;
    }

    if (profile->hres == 0 || profile->vres == 0) {
        ESP_LOGE(TAG, "模拟板型分辨率非法");
        return false;
    }

    /* 模拟视口必须完整落在真实屏内，否则无法验证 */
    if (profile->hres > s_real.hres || profile->vres > s_real.vres) {
        ESP_LOGE(TAG, "模拟板型 %u x %u 超出真实屏 %u x %u", profile->hres, profile->vres, s_real.hres,
                 s_real.vres);
        return false;
    }
    if (profile->name == nullptr) {
        ESP_LOGE(TAG, "模拟板型名无效");
        return false;
    }

    s_active = *profile;
    s_simulated = true;
    derive(s_active);

    ESP_LOGI(TAG, "视口模拟 %s: %u x %u, du=%.2f, 逻辑画布 %d x %d du", s_active.name, s_active.hres,
             s_active.vres, static_cast<double>(s_duX100) / 100.0, s_logicalW, s_logicalH);
    return true;
}

bool UiBoard::isSimulated()
{
    return s_simulated;
}

const UiBoardProfile &UiBoard::profile()
{
    return s_active;
}

const UiBoardProfile &UiBoard::realProfile()
{
    return s_real;
}

int32_t UiBoard::duX100()
{
    return s_duX100;
}

int32_t UiBoard::duX1000()
{
    return s_duX1000;
}

int32_t UiBoard::px(int32_t du)
{
    return (du * s_duX1000 + 500) / 1000;
}

int32_t UiBoard::du(int32_t px)
{
    return static_cast<int32_t>((static_cast<int64_t>(px) * 1000 + s_duX1000 / 2) / s_duX1000);
}

int32_t UiBoard::pxPerDu()
{
    return px(1);
}

int32_t UiBoard::logicalW()
{
    return s_logicalW;
}

int32_t UiBoard::logicalH()
{
    return s_logicalH;
}

bool UiBoard::isPortrait()
{
    return s_active.orientation == 0;
}

void UiBoard::viewport(int32_t *x, int32_t *y, int32_t *w, int32_t *h)
{
    const int32_t vw = s_active.hres;
    const int32_t vh = s_active.vres;
    /* 视口模拟时居中放在真实屏上，四周露出真实屏底色，便于肉眼核对边界 */
    const int32_t ox = s_simulated ? (static_cast<int32_t>(s_real.hres) - vw) / 2 : 0;
    const int32_t oy = s_simulated ? (static_cast<int32_t>(s_real.vres) - vh) / 2 : 0;

    if (x != nullptr) {
        *x = ox;
    }
    if (y != nullptr) {
        *y = oy;
    }
    if (w != nullptr) {
        *w = vw;
    }
    if (h != nullptr) {
        *h = vh;
    }
}
