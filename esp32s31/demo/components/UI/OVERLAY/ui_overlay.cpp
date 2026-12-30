#include "ui_overlay.hpp"

#include "ui_board.hpp"
#include "ui_frame.hpp"
#include "ui_icon.hpp"
#include "ui_theme.hpp"
#include "ui_tokens.hpp"

lv_obj_t *UiOverlay::s_bannerCapsule = nullptr;
lv_obj_t *UiOverlay::s_bannerRow = nullptr;
lv_obj_t *UiOverlay::s_bannerIcon = nullptr;
lv_obj_t *UiOverlay::s_bannerText = nullptr;
lv_obj_t *UiOverlay::s_bannerAction = nullptr;
lv_obj_t *UiOverlay::s_bannerActionLabel = nullptr;
lv_timer_t *UiOverlay::s_bannerHideTimer = nullptr;
bool UiOverlay::s_bannerShown = false;
UiBannerType UiOverlay::s_bannerType = UiBannerType::Pending;
UiActionCb UiOverlay::s_bannerCb = nullptr;
void *UiOverlay::s_bannerUser = nullptr;
int32_t UiOverlay::s_bannerOpa = 0;

lv_obj_t *UiOverlay::s_toastCapsule = nullptr;
lv_obj_t *UiOverlay::s_toastRow = nullptr;
lv_obj_t *UiOverlay::s_toastIcon = nullptr;
lv_obj_t *UiOverlay::s_toastText = nullptr;
lv_obj_t *UiOverlay::s_toastAction = nullptr;
lv_obj_t *UiOverlay::s_toastActionLabel = nullptr;
lv_timer_t *UiOverlay::s_toastTimer = nullptr;
bool UiOverlay::s_toastShown = false;
bool UiOverlay::s_toastPending = false;
UiToastType UiOverlay::s_toastType = UiToastType::Info;
UiToastType UiOverlay::s_pendingToastType = UiToastType::Info;
char UiOverlay::s_toastTextBuf[96] = {};
char UiOverlay::s_pendingToastText[96] = {};
int32_t UiOverlay::s_toastOpa = 255;
int32_t UiOverlay::s_toastY = 0;

void UiOverlay::init()
{
    buildBanner();
    buildToast();
}

void UiOverlay::destroy()
{
    destroySheet();
    /* 骨架重建时排队的 Sheet 一并作废：它引用的页面对象可能已经没了 */
    s_hasPendingSheet = false;
    s_pendingCfg = UiSheetConfig{};

    lv_anim_delete(&s_bannerOpa, bannerOpaStep);
    lv_anim_delete(&s_toastOpa, toastOpaStep);
    lv_anim_delete(&s_toastY, toastYStep);
    if (s_bannerHideTimer != nullptr) {
        lv_timer_delete(s_bannerHideTimer);
        s_bannerHideTimer = nullptr;
    }
    if (s_toastTimer != nullptr) {
        lv_timer_delete(s_toastTimer);
        s_toastTimer = nullptr;
    }

    s_bannerCapsule = nullptr;
    s_bannerRow = nullptr;
    s_bannerIcon = nullptr;
    s_bannerText = nullptr;
    s_bannerAction = nullptr;
    s_bannerActionLabel = nullptr;
    s_bannerShown = false;
    s_bannerType = UiBannerType::Pending;
    s_bannerCb = nullptr;
    s_bannerUser = nullptr;
    s_bannerOpa = 0;

    s_toastCapsule = nullptr;
    s_toastRow = nullptr;
    s_toastIcon = nullptr;
    s_toastText = nullptr;
    s_toastAction = nullptr;
    s_toastActionLabel = nullptr;
    s_toastShown = false;
    s_toastPending = false;
    s_toastTextBuf[0] = '\0';
    s_pendingToastText[0] = '\0';
    s_toastOpa = 255;
    s_toastY = 0;
}

void UiOverlay::reapplyTheme()
{
    /* Banner / Toast 的底色与文字色都按类型取令牌，模式变了要重取；
       阴影在深色模式必须清零（UiTheme::applyShadow 已处理）。 */
    if (s_bannerCapsule != nullptr) {
        applyBannerLook();
    }
    if (s_toastCapsule != nullptr) {
        applyToastLook();
    }
    if (s_sheetPanel != nullptr) {
        UiTheme::applyBg(s_sheetPanel, tok::Color::BgFrosted);
        UiTheme::applyShadow(s_sheetPanel, tok::Shadow::ShadowSheet, UiBoard::pxPerDu());
        if (s_sheetScrim != nullptr) {
            UiTheme::applyBg(s_sheetScrim, tok::Color::BgScrim);
        }
        if (s_sheetOpen) {
            /* 磨砂是快照出来的：底色换了必须重取，否则模糊层还停在旧画面上 */
            refreshSheetMaterial();
        }
    }
}
