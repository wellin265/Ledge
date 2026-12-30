/*
 * 业务层：注册页面并装配 UI 框架
 * 板型 profile 集中在本文件；框架内部不出现任何板级常量
 */
#include "ui_app.hpp"

#include "esp_err.h"
#include "esp_log.h"

#include "page_playing.hpp"
#include "page_probe.hpp"
#include "page_workbench.hpp"
#include "ui_board.hpp"
#include "ui_framework.hpp"
#include "ui_page.hpp"

namespace {
constexpr const char *TAG = "UI_APP";
}  // namespace

extern "C" int ui_app_init(const UiBoardProfile *board)
{
    if (board == nullptr) {
        ESP_LOGE(TAG, "板型为空");
        return static_cast<int>(ESP_ERR_INVALID_ARG);
    }

    /* 步骤 1：注册页面，页序由 navOrder 决定 */
    if (!UiPageRegistry::add(pageWorkbenchContract()) || !UiPageRegistry::add(pagePlayingContract()) ||
        !UiPageRegistry::add(pageProbeContract())) {
        ESP_LOGE(TAG, "页面注册失败");
        return static_cast<int>(ESP_ERR_INVALID_STATE);
    }

    /* 步骤 2：装配框架（板型由板级入口传入，这里不再自带板级常量） */
    UiFrameworkConfig cfg;
    cfg.board = *board;
    const esp_err_t ret = UiFramework::init(cfg);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "UI 框架初始化失败: %s", esp_err_to_name(ret));
        return static_cast<int>(ret);
    }

    UiFramework::start();
    UiFramework::dump();
    return static_cast<int>(ESP_OK);
}
