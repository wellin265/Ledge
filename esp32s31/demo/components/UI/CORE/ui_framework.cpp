#include "ui_framework.hpp"

#include <cstdio>

#include "esp_log.h"
#include "esp_lvgl_port.h"
#include "ui_font.hpp"
#include "ui_frame.hpp"
#include "ui_gesture.hpp"
#include "ui_icon.hpp"
#include "ui_material.hpp"
#include "ui_overlay.hpp"
#include "ui_page.hpp"
#include "ui_pager.hpp"
#include "ui_statusbar.hpp"
#include "ui_theme.hpp"
#include "ui_tokens.hpp"

namespace {
constexpr const char *TAG = "UI_FRAMEWORK";
/* LVGL 锁等待上限：lvgl_port_lock(0) 是无限等待，失败分支永远不会成立；
   这里给一个有限上限，超时按失败处理，避免调用方被永久挂住 */
constexpr uint32_t kLockTimeoutMs = 1000;

/* 操作区高度取当前活动页的契约值：切页后信息区高度与填充档位随之重算 */
int32_t activeOpHeight(void *user)
{
    (void)user;

    const UiPageContract *contract = UiPageRegistry::at(UiPager::active());
    if (contract == nullptr || contract->opHeightDu == nullptr) {
        return 0;
    }
    return contract->opHeightDu(contract->user);
}
}  // namespace

UiFrameworkConfig UiFramework::s_cfg{};
bool UiFramework::s_storageMounted = false;

bool UiFramework::mountStorage()
{
    /* 本工程无 storage 分区：字体与图标均从链接进固件的内嵌资源加载 */
    return true;
}

void UiFramework::unmountStorage()
{
    s_storageMounted = false;
}

esp_err_t UiFramework::init(const UiFrameworkConfig &cfg)
{
    s_cfg = cfg;

    /* 步骤 1：板型与 du 推导 */
    if (!UiBoard::init(cfg.board)) {
        return ESP_ERR_INVALID_ARG;
    }

    /* 步骤 2：字体与图标（内嵌资源，无需挂载分区） */
    UiTheme::setMode(UiThemeMode::Light);

    UiFont::init(nullptr);
    UiIcon::initEmbedded();

    /* 步骤 4：骨架、状态栏、页面容器 */
    return build();
}

namespace {
/* 主题模式变更：框架层自己重刷，页面层走契约的 onThemeChanged（几何不变，不该顺带重排） */
void onThemeChanged(void *user)
{
    (void)user;
    UiFrame::reapplyTheme();
    UiStatusbar::reapplyTheme();
    UiPager::reapplyTheme();
    UiOverlay::reapplyTheme();
    UiPager::notifyThemeChanged();
    /* 主题切换不改骨架，但安全区与档位仍按当前板型重算一次 */
    UiFrame::requestLayout();
}
}  // namespace

esp_err_t UiFramework::buildLocked()
{
    if (UiPageRegistry::count() == 0) {
        ESP_LOGE(TAG, "没有注册任何页面");
        return ESP_ERR_INVALID_STATE;
    }

    UiFrame::setPageCount(UiPageRegistry::count());
    const esp_err_t ret = UiFrame::init(lv_screen_active());
    if (ret != ESP_OK) {
        return ret;
    }

    UiFrame::setOpHeightProvider(activeOpHeight, nullptr);
    UiGesture::init();
    UiStatusbar::init(UiFrame::statusbarRoot());
    if (!UiMaterial::init()) {
        ESP_LOGE(TAG, "磨砂材质不可用：Toast / Sheet 将只有底色，没有模糊背景");
    }
    UiOverlay::init();
    UiPager::init(UiFrame::indicatorRoot(), UiFrame::contentRoot());
    UiTheme::onModeChanged(onThemeChanged, nullptr);

    /* 资源缺失必须让用户看得见：外部字库没了全屏中文会变豆腐块，图标库没了全是空位 */
    if (!UiFont::hasExternal()) {
        UiOverlay::toast(UiToastType::Error, "字库缺失，画面无法显示中文");
    }
    if (!UiIcon::available()) {
        UiOverlay::toast(UiToastType::Error, "图标库缺失，图标无法显示");
    }

    return ESP_OK;
}

esp_err_t UiFramework::build()
{
    if (!lvgl_port_lock(kLockTimeoutMs)) {
        ESP_LOGE(TAG, "获取 LVGL 锁失败");
        return ESP_ERR_TIMEOUT;
    }

    const esp_err_t ret = buildLocked();

    lvgl_port_unlock();
    return ret;
}

void UiFramework::start()
{
    UiStatusbar::start();
}

bool UiFramework::simulate(const UiBoardProfile *profile)
{
    if (!UiBoard::setSimulated(profile)) {
        return false;
    }

    if (!lvgl_port_lock(kLockTimeoutMs)) {
        ESP_LOGE(TAG, "获取 LVGL 锁失败");
        return false;
    }

    UiGesture::destroy();
    UiOverlay::destroy();
    UiPager::destroy();
    UiFrame::destroy();
    /* 磨砂缓冲要在覆盖层对象删除之后才释放，否则重绘会踩到已释放内存 */
    UiMaterial::deinit();
    const esp_err_t ret = buildLocked();

    lvgl_port_unlock();
    return ret == ESP_OK;
}

lv_obj_t *UiFramework::root()
{
    return UiFrame::root();
}

void UiFramework::dump()
{
    UiPageFrame frame{};
    UiFrame::pageFrame(&frame);

    ESP_LOGI(TAG, "板型 %s%u x %u，du %.2f，逻辑画布 %d x %d du", UiBoard::profile().name,
             UiBoard::profile().hres, UiBoard::profile().vres, static_cast<double>(UiBoard::duX100()) / 100.0,
             UiBoard::logicalW(), UiBoard::logicalH());
    ESP_LOGI(TAG, "页面 %u，内容区 %d x %d px（左右内边距 %d），填充档位 L%u",
             static_cast<unsigned>(UiPager::count()), frame.w, frame.h, frame.insetLeft, frame.fillLevel);
}
