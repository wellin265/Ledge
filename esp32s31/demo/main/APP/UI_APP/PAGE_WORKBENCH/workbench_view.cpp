/*
 * 工作台视图（S4 · 状态）。
 * 几何仍按 S3 §3–§5；本文件只回答「同一套几何在每种状态下长什么样、怎么变」。
 * 视图不持有业务状态：全部从 workbench_vm 读，写回由 page_workbench 控制器负责。
 *
 * 分组淡入淡出：每个状态块挂在一个容器上，用 opa_layered 整体淡入淡出，
 * 卡片本身（额度卡 / 日志卡）永远不参与骨架替换，只有错误态才整体淡出。
 */
#include "workbench_view.hpp"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "ui_board.hpp"
#include "ui_font.hpp"
#include "ui_gesture.hpp"
#include "ui_icon.hpp"
#include "ui_press.hpp"
#include "ui_theme.hpp"
#include "ui_tokens.hpp"
#include "workbench_vm.hpp"

namespace workbench {
namespace {

/* 数组容量直接取令牌，页面不出现自由数值 */
constexpr std::size_t kLogRows =
    static_cast<std::size_t>(tok::kWorkbench[static_cast<std::size_t>(tok::Workbench::LogCardRowsMax)]);
constexpr std::size_t kTiles =
    static_cast<std::size_t>(tok::kWorkbench[static_cast<std::size_t>(tok::Workbench::CommandTileMaxCount)]);
constexpr std::size_t kScaleSegs =
    static_cast<std::size_t>(tok::kWorkbench[static_cast<std::size_t>(tok::Workbench::QuotaCardScaleSegments)]);

static_assert(kLogRows == WorkbenchVm::kMaxLogs, "logCard.rowsMax 与视图模型日志容量不一致");
static_assert(kTiles == WorkbenchVm::kMaxCommands, "commandTile.maxCount 与视图模型指令容量不一致");

/* 骨架条总数：标题 2 + 状态句 3 + 额度 4 + 日志标题 1 + 日志行 3 × 行数 */
constexpr std::size_t kMaxSkelBars = 2 + 3 + 4 + 1 + 3 * kLogRows;

/* 圆角矩形虚线描边的路径点数 */
constexpr int32_t kCornerSteps = 8;
constexpr int32_t kPathPoints = 4 * kCornerSteps + 6;

/* ---------- 对象 ---------- */
lv_obj_t *s_root = nullptr;

lv_obj_t *s_titleRow = nullptr;
lv_obj_t *s_title = nullptr;
lv_obj_t *s_pill = nullptr;
lv_obj_t *s_pillDot = nullptr;
lv_obj_t *s_pillText = nullptr;
lv_obj_t *s_titleSkel = nullptr;
lv_obj_t *s_skelTitle = nullptr;
lv_obj_t *s_skelPill = nullptr;

lv_obj_t *s_bodyReal = nullptr;
lv_obj_t *s_statusLine = nullptr;
lv_obj_t *s_statusWord = nullptr;
lv_obj_t *s_statusTask = nullptr;
lv_obj_t *s_progressTrack = nullptr;
lv_obj_t *s_progressFill = nullptr;
lv_obj_t *s_bodySkel = nullptr;
lv_obj_t *s_skelStatus1 = nullptr;
lv_obj_t *s_skelStatus2 = nullptr;
lv_obj_t *s_skelProgress = nullptr;

lv_obj_t *s_quotaCard = nullptr;
lv_obj_t *s_quotaReal = nullptr;
lv_obj_t *s_quotaHeaderRow = nullptr;
lv_obj_t *s_quotaHeaderLeft = nullptr;
lv_obj_t *s_quotaHeaderRight = nullptr;
lv_obj_t *s_quotaPercentRow = nullptr;
lv_obj_t *s_quotaPercent = nullptr;
lv_obj_t *s_quotaScaleRow = nullptr;
lv_obj_t *s_quotaSeg[kScaleSegs] = {};
lv_obj_t *s_quotaDetailRow = nullptr;
lv_obj_t *s_quotaDetail = nullptr;
lv_obj_t *s_quotaSkel = nullptr;
lv_obj_t *s_skelQuota[4] = {};

lv_obj_t *s_logCard = nullptr;
lv_obj_t *s_logReal = nullptr;
lv_obj_t *s_logHeaderRow = nullptr;
lv_obj_t *s_logHeaderLeft = nullptr;
lv_obj_t *s_logHeaderRight = nullptr;
lv_obj_t *s_logRow[kLogRows] = {};
lv_obj_t *s_logIcon[kLogRows] = {};
lv_obj_t *s_logText[kLogRows] = {};
lv_obj_t *s_logTime[kLogRows] = {};
lv_obj_t *s_logSkel = nullptr;
lv_obj_t *s_skelLogHeader = nullptr;
lv_obj_t *s_skelLogRow[kLogRows] = {};
lv_obj_t *s_skelLogIcon[kLogRows] = {};
lv_obj_t *s_skelLogText[kLogRows] = {};
lv_obj_t *s_skelLogTime[kLogRows] = {};
lv_obj_t *s_logEmpty = nullptr;
lv_obj_t *s_emptyIcon = nullptr;
lv_obj_t *s_emptyText = nullptr;

lv_obj_t *s_errorBox = nullptr;
lv_obj_t *s_errorIcon = nullptr;
lv_obj_t *s_errorTitle = nullptr;
lv_obj_t *s_errorReason = nullptr;
lv_obj_t *s_errorRetry = nullptr;
lv_obj_t *s_errorRetryLabel = nullptr;

lv_obj_t *s_tile[kTiles] = {};
lv_obj_t *s_tileText[kTiles] = {};
bool s_tileEmpty[kTiles] = {};
bool s_tileDeclared[kTiles] = {};

lv_obj_t *s_voiceHintRow = nullptr;
lv_obj_t *s_voiceHint = nullptr;
lv_obj_t *s_voiceButton = nullptr;
lv_obj_t *s_voiceIcon = nullptr;
lv_obj_t *s_voiceRing = nullptr;
lv_obj_t *s_voiceWave = nullptr;

/* 骨架条登记：呼吸动效统一改它们的 bg_opa，整页同相位 */
lv_obj_t *s_skelBars[kMaxSkelBars] = {};
std::size_t s_skelBarCount = 0;

/* ---------- 状态缓存 ---------- */
bool s_logRowDeclared[kLogRows] = {};
bool s_pillDeclared = false;
bool s_statusDeclared = false;
bool s_quotaDeclared = false;
bool s_logHeaderDeclared = false;
bool s_retryDeclared = false;

int32_t s_iconDu = -1;
UiIconId s_voiceIconId = UiIconId::Count;
int32_t s_voiceIconScale = 1000;
int32_t s_voiceIconFromScale = 1000;
int32_t s_voiceIconToScale = 1000;
int32_t s_voiceIconFromOpa = 255;
int32_t s_voiceIconToOpa = 255;
int32_t s_lastMode = -1;
int32_t s_lastStatusDu = -1;
int32_t s_trackW = 0;

tok::Color s_pillTo = tok::Color::PillOnline;
uint32_t s_pillFromArgb = 0;
uint32_t s_pillCurArgb = 0;
bool s_pillInit = false;
int32_t s_pillMix = 255;

int32_t s_quotaTier = 0;
int32_t s_quotaFromTier = 0;
int32_t s_quotaToTier = 0;
int32_t s_quotaMix = 255;
int32_t s_quotaUsedSegs = 0;
bool s_quotaInit = false;

int32_t s_progressW = 0;
int32_t s_progressSlide = 0;

int32_t s_ringOpa = 0;
int32_t s_ringAngle = 0;
bool s_ringIndeterminate = false;
int32_t s_waveOpa = 0;
int32_t s_waveRadiusDu = 0;

int32_t s_pillPulse = 0;
int32_t s_skelBreath = 0;

int32_t s_cardOpa = 255;
int32_t s_logCardBg = 255;

UiActionCb s_retryCb = nullptr;
void *s_retryUser = nullptr;
lv_timer_t *s_waveTimer = nullptr;

ActionCb s_actionCb = nullptr;
void *s_actionUser = nullptr;

/* 语音键：按压 0.96 与上滑取消 1.0→0.94 共用一条 scale 通道（S5 §3.3 / §4） */
int32_t s_voiceScale = 1000;
int32_t s_voiceCancelPermille = 0;
bool s_voiceCancelHint = false;
bool s_voiceCancelArmed = false;

/* 指令 tile：按压 0.96 / 长按确认 1.02 / 抬起复原 */
int32_t s_tileScale[kTiles] = {};

/* ---------- 分组 ---------- */
enum Group : std::size_t {
    kGrpTitleReal = 0,
    kGrpTitleSkel,
    kGrpBodyReal,
    kGrpBodySkel,
    kGrpQuotaReal,
    kGrpQuotaSkel,
    kGrpLogReal,
    kGrpLogSkel,
    kGrpLogEmpty,
    kGrpError,
    kGrpCount
};

lv_obj_t *s_groupObj[kGrpCount] = {};
int32_t s_groupOpa[kGrpCount] = {};
bool s_groupWant[kGrpCount] = {};
bool s_groupLive[kGrpCount] = {};

/* ---------- 小工具 ---------- */
int32_t wbDu(tok::Workbench id)
{
    return ui::workbench(id);
}

int32_t wbPx(tok::Workbench id)
{
    return UiBoard::px(ui::workbench(id));
}

int32_t szPx(tok::Size id)
{
    return UiBoard::px(ui::size(id));
}

int32_t clampInt(int32_t value, int32_t lo, int32_t hi)
{
    return value < lo ? lo : (value > hi ? hi : value);
}

/* LVGL 的 transform_scale 以 LV_SCALE_NONE(256) 为 1.0；视图内部一律用千分比 */
int32_t scaleOf(int32_t permille)
{
    return LV_SCALE_NONE * permille / 1000;
}

lv_value_precise_t prec(float value)
{
#if LV_USE_FLOAT
    return value;
#else
    return static_cast<lv_value_precise_t>(std::lround(value));
#endif
}

lv_obj_t *makeBox(lv_obj_t *parent)
{
    lv_obj_t *obj = lv_obj_create(parent);
    lv_obj_remove_style_all(obj);
    lv_obj_clear_flag(obj, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_opa(obj, LV_OPA_TRANSP, LV_PART_MAIN);
    return obj;
}

/* 纯装饰容器：不吃手势，避免挡住下面的控件 */
lv_obj_t *makeGhost(lv_obj_t *parent)
{
    lv_obj_t *obj = makeBox(parent);
    lv_obj_clear_flag(obj, LV_OBJ_FLAG_CLICKABLE);
    return obj;
}

/* 所有文本都是单行：高度锁成一行，超出按省略号收尾（S1 §4.4 禁止半字裁切） */
lv_obj_t *makeText(lv_obj_t *parent, tok::Type level, UiWeight weight, tok::Color color)
{
    const lv_font_t *font = UiFont::get(level, weight);
    lv_obj_t *label = lv_label_create(parent);
    lv_obj_set_style_pad_all(label, 0, LV_PART_MAIN);
    lv_obj_set_style_text_font(label, font, LV_PART_MAIN);
    UiTheme::applyTextColor(label, color);
    lv_label_set_long_mode(label, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_height(label, lv_font_get_line_height(font));
    return label;
}

/* 图标：宽度锁成字号，水平居中，外部好对齐 */
lv_obj_t *makeIcon(lv_obj_t *parent, UiIconId id, tok::Workbench sizeId)
{
    const int32_t sizePx = wbPx(sizeId);
    lv_obj_t *icon = lv_image_create(parent);
    lv_obj_set_style_pad_all(icon, 0, LV_PART_MAIN);
    lv_obj_set_size(icon, sizePx, sizePx);
    UiIcon::apply(icon, id, wbDu(sizeId));
    return icon;
}

lv_obj_t *makeSkel(lv_obj_t *parent, int32_t widthDu, int32_t heightDu, int32_t radiusPx)
{
    lv_obj_t *bar = makeGhost(parent);
    lv_obj_set_size(bar, UiBoard::px(widthDu), UiBoard::px(heightDu));
    lv_obj_set_style_radius(bar, radiusPx, LV_PART_MAIN);
    UiTheme::applyBg(bar, tok::Color::Skeleton);
    if (s_skelBarCount < kMaxSkelBars) {
        s_skelBars[s_skelBarCount++] = bar;
    }
    return bar;
}

/* 文本没变就不重设，避免动画期间反复重排；返回是否真的改了 */
bool setText(lv_obj_t *label, const char *text)
{
    const char *current = lv_label_get_text(label);
    if (current != nullptr && std::strcmp(current, text) == 0) {
        return false;
    }
    lv_label_set_text(label, text);
    return true;
}

/* 按 UTF-8 码点截断，超出补省略号（S1 §4.4：禁止半字裁切） */
void fitChars(const char *text, std::size_t maxChars, char *out, std::size_t outSize)
{
    constexpr std::size_t kMaxFit = 16;
    if (maxChars > kMaxFit) {
        maxChars = kMaxFit;
    }

    std::size_t start[kMaxFit + 1] = {};
    std::size_t count = 0;
    for (std::size_t i = 0; text[i] != '\0'; ++i) {
        if ((static_cast<unsigned char>(text[i]) & 0xC0U) == 0x80U) {
            continue; /* 续字节，不算一个字 */
        }
        if (count <= maxChars) {
            start[count] = i;
        }
        ++count;
    }

    if (count <= maxChars) {
        std::snprintf(out, outSize, "%s", text);
        return;
    }
    std::snprintf(out, outSize, "%.*s…", static_cast<int>(start[maxChars]), text);
}

/* 千分位：4280 -> 4,280 */
void formatGrouped(int32_t value, char *out, std::size_t outSize)
{
    char digits[16];
    std::snprintf(digits, sizeof(digits), "%d", static_cast<int>(value < 0 ? -value : value));

    const std::size_t len = std::strlen(digits);
    std::size_t pos = 0;
    for (std::size_t i = 0; i < len && pos + 1 < outSize; ++i) {
        if (i > 0 && (len - i) % 3 == 0) {
            out[pos++] = ',';
        }
        out[pos++] = digits[i];
    }
    out[pos] = '\0';
}

int32_t measureText(const char *text, const lv_font_t *font)
{
    lv_point_t size{};
    lv_text_get_size(&size, text, font, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    return size.x;
}

/* ARGB 线性混合，mix = 0 取 a，255 取 b */
uint32_t mixArgb(uint32_t a, uint32_t b, int32_t mix)
{
    const auto blend = [mix](uint32_t x, uint32_t y) {
        return static_cast<uint32_t>((x * (255 - mix) + y * mix) / 255);
    };
    return (blend((a >> 24) & 0xFFU, (b >> 24) & 0xFFU) << 24) |
           (blend((a >> 16) & 0xFFU, (b >> 16) & 0xFFU) << 16) |
           (blend((a >> 8) & 0xFFU, (b >> 8) & 0xFFU) << 8) | blend(a & 0xFFU, b & 0xFFU);
}

void applyArgbBg(lv_obj_t *obj, uint32_t argb)
{
    lv_obj_set_style_bg_color(obj, lv_color_hex(argb & 0x00FFFFFFU), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(obj, static_cast<lv_opa_t>((argb >> 24) & 0xFFU), LV_PART_MAIN);
}

void applyArgbText(lv_obj_t *obj, uint32_t argb)
{
    lv_obj_set_style_text_color(obj, lv_color_hex(argb & 0x00FFFFFFU), LV_PART_MAIN);
    lv_obj_set_style_text_opa(obj, static_cast<lv_opa_t>((argb >> 24) & 0xFFU), LV_PART_MAIN);
}

/* ---------- 通用动画步进 ---------- */
void textOpaStep(void *var, int32_t value)
{
    lv_obj_set_style_text_opa(static_cast<lv_obj_t *>(var), static_cast<lv_opa_t>(value), LV_PART_MAIN);
}

/* 文本变化：先落字，再 250ms 淡入（S4 §9） */
void fadeTextIn(lv_obj_t *label)
{
    lv_anim_delete(label, textOpaStep);
    lv_anim_t anim;
    lv_anim_init(&anim);
    lv_anim_set_var(&anim, label);
    lv_anim_set_exec_cb(&anim, textOpaStep);
    lv_anim_set_values(&anim, 0, 255);
    lv_anim_set_duration(&anim, ui::motion(tok::Motion::DurationFade));
    lv_anim_set_path_cb(&anim, lv_anim_path_linear);
    lv_anim_start(&anim);
}

/* y 位移：只在状态句行数变化那一次走 300ms standard，其余直接落位 */
void yStep(void *var, int32_t value)
{
    lv_obj_set_y(static_cast<lv_obj_t *>(var), value);
}

void animY(lv_obj_t *obj, int32_t fromPx, int32_t toPx)
{
    lv_anim_t anim;
    lv_anim_init(&anim);
    lv_anim_set_var(&anim, obj);
    lv_anim_set_exec_cb(&anim, yStep);
    lv_anim_set_values(&anim, fromPx, toPx);
    lv_anim_set_duration(&anim, ui::motion(tok::Motion::DurationStandard));
    lv_anim_set_path_cb(&anim, lv_anim_path_ease_out);
    lv_anim_start(&anim);
}

void placeY(lv_obj_t *obj, int32_t yPx, bool animate)
{
    if (animate) {
        animY(obj, lv_obj_get_y(obj), yPx);
        return;
    }
    /* 动画在跑就别覆盖它，否则框架每帧回调会把插值打回终点 */
    if (lv_anim_get(obj, yStep) == nullptr) {
        lv_obj_set_y(obj, yPx);
    }
}

/* ---------- 分组淡入淡出 ---------- */
std::ptrdiff_t groupIndexOf(const void *var)
{
    const std::ptrdiff_t index = static_cast<const int32_t *>(var) - s_groupOpa;
    return (index < 0 || index >= static_cast<std::ptrdiff_t>(kGrpCount)) ? -1 : index;
}

void groupOpaStep(void *var, int32_t value)
{
    const std::ptrdiff_t index = groupIndexOf(var);
    if (index < 0) {
        return;
    }
    s_groupOpa[index] = value;
    lv_obj_t *obj = s_groupObj[index];
    if (obj == nullptr) {
        return;
    }
    if (value <= 0) {
        lv_obj_add_flag(obj, LV_OBJ_FLAG_HIDDEN);
        return;
    }
    lv_obj_clear_flag(obj, LV_OBJ_FLAG_HIDDEN);
    lv_obj_set_style_opa_layered(obj, static_cast<lv_opa_t>(value), LV_PART_MAIN);
}

void groupReady(lv_anim_t *anim)
{
    const std::ptrdiff_t index = groupIndexOf(anim->var);
    if (index >= 0) {
        s_groupLive[index] = false;
    }
}

void showGroup(Group group, bool visible)
{
    lv_obj_t *obj = s_groupObj[group];
    if (obj == nullptr) {
        return;
    }
    if (s_groupWant[group] == visible && !s_groupLive[group]) {
        return;
    }
    s_groupWant[group] = visible;

    lv_anim_delete(&s_groupOpa[group], groupOpaStep);
    if (visible) {
        lv_obj_clear_flag(obj, LV_OBJ_FLAG_HIDDEN);
    }

    lv_anim_t anim;
    lv_anim_init(&anim);
    lv_anim_set_var(&anim, &s_groupOpa[group]);
    lv_anim_set_exec_cb(&anim, groupOpaStep);
    lv_anim_set_values(&anim, s_groupOpa[group], visible ? 255 : 0);
    lv_anim_set_duration(&anim, ui::motion(tok::Motion::DurationFade));
    lv_anim_set_path_cb(&anim, lv_anim_path_linear);
    lv_anim_set_ready_cb(&anim, groupReady);
    lv_anim_start(&anim);
    s_groupLive[group] = true;
}

/* 额度卡 / 日志卡只在错误态整体淡出，卡片形状在骨架阶段必须留着 */
void applyCardOpa()
{
    const bool hidden = s_cardOpa <= 0;
    lv_obj_t *cards[2] = {s_quotaCard, s_logCard};
    for (lv_obj_t *card : cards) {
        if (card == nullptr) {
            continue;
        }
        if (hidden) {
            lv_obj_add_flag(card, LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_clear_flag(card, LV_OBJ_FLAG_HIDDEN);
            lv_obj_set_style_opa_layered(card, static_cast<lv_opa_t>(s_cardOpa), LV_PART_MAIN);
        }
    }
}

void cardOpaStep(void *var, int32_t value)
{
    (void)var;
    s_cardOpa = value;
    applyCardOpa();
}

void setCardsVisible(bool visible)
{
    const int32_t target = visible ? 255 : 0;
    if (s_cardOpa == target) {
        applyCardOpa();
        return;
    }
    lv_anim_delete(&s_cardOpa, cardOpaStep);
    lv_anim_t anim;
    lv_anim_init(&anim);
    lv_anim_set_var(&anim, &s_cardOpa);
    lv_anim_set_exec_cb(&anim, cardOpaStep);
    lv_anim_set_values(&anim, s_cardOpa, target);
    lv_anim_set_duration(&anim, ui::motion(tok::Motion::DurationFade));
    lv_anim_set_path_cb(&anim, lv_anim_path_linear);
    lv_anim_start(&anim);
}

/* 空态替换日志卡：卡片底色与投影一起淡出 */
void applyLogCardBg()
{
    if (s_logCard == nullptr) {
        return;
    }
    UiTheme::applyBg(s_logCard, tok::Color::BgCard);
    UiTheme::applyShadow(s_logCard, tok::Shadow::ShadowCard, UiBoard::pxPerDu());
    const int32_t bgOpa = static_cast<int32_t>(UiTheme::opa(tok::Color::BgCard)) * s_logCardBg / 255;
    lv_obj_set_style_bg_opa(s_logCard, static_cast<lv_opa_t>(bgOpa), LV_PART_MAIN);
    const int32_t shadowPermille =
        tok::kShadow[static_cast<std::size_t>(tok::Shadow::ShadowCard)].opacityPermille;
    const int32_t shadowOpa = UiTheme::mode() == UiThemeMode::Dark ? 0 : shadowPermille * 255 / 1000;
    lv_obj_set_style_shadow_opa(s_logCard, static_cast<lv_opa_t>(shadowOpa * s_logCardBg / 255), LV_PART_MAIN);
}

void logCardBgStep(void *var, int32_t value)
{
    (void)var;
    s_logCardBg = value;
    applyLogCardBg();
}

void setLogCardSolid(bool solid)
{
    const int32_t target = solid ? 255 : 0;
    if (s_logCardBg == target) {
        applyLogCardBg();
        return;
    }
    lv_anim_delete(&s_logCardBg, logCardBgStep);
    lv_anim_t anim;
    lv_anim_init(&anim);
    lv_anim_set_var(&anim, &s_logCardBg);
    lv_anim_set_exec_cb(&anim, logCardBgStep);
    lv_anim_set_values(&anim, s_logCardBg, target);
    lv_anim_set_duration(&anim, ui::motion(tok::Motion::DurationFade));
    lv_anim_set_path_cb(&anim, lv_anim_path_linear);
    lv_anim_start(&anim);
}

/* ---------- 空槽位虚线描边 ---------- */

/* LVGL 9.4 的矩形与圆弧描边都不支持虚线，只能沿圆角矩形周长自己切段 */
int32_t buildRoundRectPath(const lv_area_t &area, int32_t radius, lv_point_precise_t *pts)
{
    const float left = static_cast<float>(area.x1);
    const float top = static_cast<float>(area.y1);
    const float right = static_cast<float>(area.x2);
    const float bottom = static_cast<float>(area.y2);

    float r = static_cast<float>(radius);
    if (r < 0.0F) {
        r = 0.0F;
    }
    if (r > (right - left) / 2.0F) {
        r = (right - left) / 2.0F;
    }
    if (r > (bottom - top) / 2.0F) {
        r = (bottom - top) / 2.0F;
    }

    int32_t count = 0;
    const auto push = [&pts, &count](float x, float y) {
        if (count < kPathPoints) {
            pts[count].x = prec(x);
            pts[count].y = prec(y);
            ++count;
        }
    };

    const float centerX[4] = {right - r, right - r, left + r, left + r};
    const float centerY[4] = {top + r, bottom - r, bottom - r, top + r};
    const float startDeg[4] = {-90.0F, 0.0F, 90.0F, 180.0F};
    const float edgeX[4] = {right - r, right, left + r, left};
    const float edgeY[4] = {top, bottom - r, bottom, top + r};

    push(left + r, top);
    for (int32_t corner = 0; corner < 4; ++corner) {
        push(edgeX[corner], edgeY[corner]);
        for (int32_t step = 1; step <= kCornerSteps; ++step) {
            const float deg = startDeg[corner] + 90.0F * static_cast<float>(step) / static_cast<float>(kCornerSteps);
            const float rad = deg * 3.14159265358979F / 180.0F;
            push(centerX[corner] + r * std::cos(rad), centerY[corner] + r * std::sin(rad));
        }
    }
    return count;
}

void drawDashedRoundRect(lv_layer_t *layer, const lv_area_t &area, int32_t radius, lv_color_t color, lv_opa_t opa,
                         int32_t widthPx, int32_t dashPx, int32_t gapPx)
{
    if (layer == nullptr || dashPx <= 0 || gapPx <= 0) {
        return;
    }

    lv_point_precise_t pts[kPathPoints];
    const int32_t count = buildRoundRectPath(area, radius, pts);
    if (count < 2) {
        return;
    }

    lv_draw_line_dsc_t dsc;
    lv_draw_line_dsc_init(&dsc);
    dsc.base.layer = layer;
    dsc.color = color;
    dsc.opa = opa;
    dsc.width = widthPx > 0 ? widthPx : 1;

    bool inDash = true;
    float left = static_cast<float>(dashPx);
    for (int32_t i = 0; i + 1 < count; ++i) {
        float sx = static_cast<float>(pts[i].x);
        float sy = static_cast<float>(pts[i].y);
        const float ex = static_cast<float>(pts[i + 1].x);
        const float ey = static_cast<float>(pts[i + 1].y);

        float segLen = std::sqrt((ex - sx) * (ex - sx) + (ey - sy) * (ey - sy));
        if (segLen <= 0.0F) {
            continue;
        }
        const float ux = (ex - sx) / segLen;
        const float uy = (ey - sy) / segLen;

        while (segLen > 0.0F) {
            const float take = left < segLen ? left : segLen;
            if (inDash) {
                dsc.p1.x = prec(sx);
                dsc.p1.y = prec(sy);
                dsc.p2.x = prec(sx + ux * take);
                dsc.p2.y = prec(sy + uy * take);
                lv_draw_line(layer, &dsc);
            }
            sx += ux * take;
            sy += uy * take;
            segLen -= take;
            left -= take;
            if (left <= 0.0F) {
                inDash = !inDash;
                left = static_cast<float>(inDash ? dashPx : gapPx);
            }
        }
    }
}

void onTileDraw(lv_event_t *e)
{
    const intptr_t index = reinterpret_cast<intptr_t>(lv_event_get_user_data(e));
    if (index < 0 || static_cast<std::size_t>(index) >= kTiles || !s_tileEmpty[index]) {
        return;
    }

    lv_obj_t *tile = static_cast<lv_obj_t *>(lv_event_get_current_target_obj(e));
    lv_area_t area{};
    lv_obj_get_coords(tile, &area);

    /* 描边画在对象内侧，避免被对象裁剪区切掉半像素 */
    const int32_t borderPx = ui::workbench(tok::Workbench::CommandTileEmptyBorderPx);
    area.x1 += borderPx;
    area.y1 += borderPx;
    area.x2 -= borderPx;
    area.y2 -= borderPx;

    drawDashedRoundRect(lv_event_get_layer(e), area, szPx(tok::Size::RadiusControl), UiTheme::color(tok::Color::LineStrong),
                        UiTheme::opa(tok::Color::LineStrong), borderPx, wbPx(tok::Workbench::CommandTileEmptyDash),
                        wbPx(tok::Workbench::CommandTileEmptyDashGap));
}

/* ---------- 语音环 ---------- */
lv_point_t centerOf(lv_obj_t *obj)
{
    lv_area_t area{};
    lv_obj_get_coords(obj, &area);
    return {(area.x1 + area.x2) / 2, (area.y1 + area.y2) / 2};
}

/* 内环：轨道 + 填充；理解态是不确定弧段，执行态是确定弧长（S4 §3.1） */
void onVoiceRingDraw(lv_event_t *e)
{
    if (s_ringOpa <= 0) {
        return;
    }
    const WorkbenchVm &vm = workbenchVm();
    lv_obj_t *obj = static_cast<lv_obj_t *>(lv_event_get_current_target_obj(e));
    lv_layer_t *layer = lv_event_get_layer(e);

    lv_draw_arc_dsc_t dsc;
    lv_draw_arc_dsc_init(&dsc);
    dsc.base.layer = layer;
    dsc.center = centerOf(obj);
    dsc.radius = static_cast<uint16_t>(wbPx(tok::Workbench::VoiceRingRadius));
    dsc.width = wbPx(tok::Workbench::VoiceRingLineWidth);
    dsc.rounded = 1;
    /* 语音环：白色，取 text.onAccent（明暗两态都是 #FFFFFF），不写死颜色字面量 */
    dsc.color = UiTheme::color(tok::Color::TextOnAccent);
    dsc.opa = static_cast<lv_opa_t>(wbDu(tok::Workbench::VoiceRingTrackOpacityPermille) * s_ringOpa / 1000);
    dsc.start_angle = 0;
    dsc.end_angle = 360;
    lv_draw_arc(layer, &dsc);

    /* 12 点钟是 270°，角度增大即顺时针 */
    dsc.opa = static_cast<lv_opa_t>(s_ringOpa);
    if (s_ringIndeterminate) {
        const float radiusDu = static_cast<float>(wbDu(tok::Workbench::VoiceRingRadius));
        const float arcDeg = static_cast<float>(wbDu(tok::Workbench::VoiceRingIndeterminateArcDu)) / radiusDu * 57.29578F;
        dsc.start_angle = prec(270.0F + static_cast<float>(s_ringAngle));
        dsc.end_angle = prec(270.0F + static_cast<float>(s_ringAngle) + arcDeg);
        lv_draw_arc(layer, &dsc);
    } else if (vm.voiceRingPermille > 0) {
        dsc.start_angle = 270;
        dsc.end_angle = prec(270.0F + 360.0F * static_cast<float>(vm.voiceRingPermille) / 1000.0F);
        lv_draw_arc(layer, &dsc);
    }
}

/* 外波形环：只有半径跟着音量走，颜色与不透明度恒定（S4 §3.1）；
 * 上滑取消期间半径收到 64du、不透明度线性淡到 0（S5 §3.3） */
void onVoiceWaveDraw(lv_event_t *e)
{
    if (s_waveOpa <= 0) {
        return;
    }
    lv_obj_t *obj = static_cast<lv_obj_t *>(lv_event_get_current_target_obj(e));
    lv_layer_t *layer = lv_event_get_layer(e);

    const int32_t cancel = s_voiceCancelPermille;
    int32_t radiusDu = s_waveRadiusDu;
    int32_t opaPermille = wbDu(tok::Workbench::VoiceWaveOpacityPermille);
    if (cancel > 0) {
        const int32_t restDu = wbDu(tok::Workbench::VoiceWaveRadius);
        const int32_t minDu = wbDu(tok::Workbench::VoiceWaveRadiusMin);
        radiusDu = restDu - (restDu - minDu) * cancel / 1000;
        opaPermille = opaPermille * (1000 - cancel) / 1000;
    }

    lv_draw_arc_dsc_t dsc;
    lv_draw_arc_dsc_init(&dsc);
    dsc.base.layer = layer;
    dsc.center = centerOf(obj);
    dsc.radius = static_cast<uint16_t>(UiBoard::px(radiusDu));
    dsc.width = wbPx(tok::Workbench::VoiceWaveLineWidth);
    dsc.rounded = 1;
    dsc.color = UiTheme::color(tok::Color::AccentBase);
    dsc.opa = static_cast<lv_opa_t>(opaPermille * s_waveOpa / 1000);
    dsc.start_angle = 0;
    dsc.end_angle = 360;
    lv_draw_arc(layer, &dsc);
}

void ringOpaStep(void *var, int32_t value)
{
    (void)var;
    s_ringOpa = value;
    lv_obj_invalidate(s_voiceRing);
}

void ringAngleStep(void *var, int32_t value)
{
    (void)var;
    s_ringAngle = value;
    lv_obj_invalidate(s_voiceRing);
}

void waveOpaStep(void *var, int32_t value)
{
    (void)var;
    s_waveOpa = value;
    lv_obj_invalidate(s_voiceWave);
}

void animRingOpa(bool visible)
{
    const int32_t target = visible ? 255 : 0;
    if (s_ringOpa == target) {
        return;
    }
    lv_anim_delete(&s_ringOpa, ringOpaStep);
    lv_anim_t anim;
    lv_anim_init(&anim);
    lv_anim_set_var(&anim, &s_ringOpa);
    lv_anim_set_exec_cb(&anim, ringOpaStep);
    lv_anim_set_values(&anim, s_ringOpa, target);
    lv_anim_set_duration(&anim, ui::motion(tok::Motion::DurationFade));
    lv_anim_set_path_cb(&anim, lv_anim_path_linear);
    lv_anim_start(&anim);
}

void animWaveOpa(bool visible)
{
    const int32_t target = visible ? 255 : 0;
    if (s_waveOpa == target) {
        return;
    }
    lv_anim_delete(&s_waveOpa, waveOpaStep);
    lv_anim_t anim;
    lv_anim_init(&anim);
    lv_anim_set_var(&anim, &s_waveOpa);
    lv_anim_set_exec_cb(&anim, waveOpaStep);
    lv_anim_set_values(&anim, s_waveOpa, target);
    lv_anim_set_duration(&anim, ui::motion(tok::Motion::DurationFade));
    lv_anim_set_path_cb(&anim, lv_anim_path_linear);
    lv_anim_start(&anim);
}

void startRingSpin()
{
    if (lv_anim_get(&s_ringAngle, ringAngleStep) != nullptr) {
        return;
    }
    lv_anim_t anim;
    lv_anim_init(&anim);
    lv_anim_set_var(&anim, &s_ringAngle);
    lv_anim_set_exec_cb(&anim, ringAngleStep);
    lv_anim_set_values(&anim, 0, 360);
    lv_anim_set_duration(&anim, wbDu(tok::Workbench::VoiceRingIndeterminateMs));
    lv_anim_set_path_cb(&anim, lv_anim_path_linear);
    lv_anim_set_repeat_count(&anim, LV_ANIM_REPEAT_INFINITE);
    lv_anim_start(&anim);
}

void stopRingSpin()
{
    lv_anim_delete(&s_ringAngle, ringAngleStep);
    s_ringAngle = 0;
    lv_obj_invalidate(s_voiceRing);
}

/* 音量采样：≤ 33ms 跟一次半径，静音时回到 68du 不脉动 */
void onWaveTimer(lv_timer_t *timer)
{
    (void)timer;
    const int32_t level = clampInt(workbenchVm().voiceLevelPermille, 0, 1000);
    int32_t radius = wbDu(tok::Workbench::VoiceWaveRadius);
    if (level > 0) {
        const int32_t lo = wbDu(tok::Workbench::VoiceWaveRadiusMin);
        const int32_t hi = wbDu(tok::Workbench::VoiceWaveRadiusMax);
        radius = lo + (hi - lo) * level / 1000;
    }
    if (radius != s_waveRadiusDu) {
        s_waveRadiusDu = radius;
        lv_obj_invalidate(s_voiceWave);
    }
}

/* ---------- 状态胶囊 ---------- */
void pillPulseStep(void *var, int32_t value)
{
    (void)var;
    s_pillPulse = value;
    const int32_t scaleMax = wbDu(tok::Workbench::StatePillPulseScaleMaxPermille);
    const int32_t opaMin = wbDu(tok::Workbench::StatePillPulseOpacityMinPermille);
    const int32_t scale = 1000 + (scaleMax - 1000) * value / 1000;
    const int32_t opa = 255 - (255 - 255 * opaMin / 1000) * value / 1000;
    lv_obj_set_style_transform_scale_x(s_pillDot, scaleOf(scale), LV_PART_MAIN);
    lv_obj_set_style_transform_scale_y(s_pillDot, scaleOf(scale), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(s_pillDot, static_cast<lv_opa_t>(opa), LV_PART_MAIN);
}

void setPillPulsing(bool pulsing)
{
    if (pulsing) {
        if (lv_anim_get(&s_pillPulse, pillPulseStep) != nullptr) {
            return;
        }
        const int32_t half = ui::motion(tok::Motion::LoopPulse) / 2;
        lv_anim_t anim;
        lv_anim_init(&anim);
        lv_anim_set_var(&anim, &s_pillPulse);
        lv_anim_set_exec_cb(&anim, pillPulseStep);
        lv_anim_set_values(&anim, 0, 1000);
        lv_anim_set_duration(&anim, half);
        lv_anim_set_playback_duration(&anim, half);
        lv_anim_set_path_cb(&anim, lv_anim_path_ease_in_out);
        lv_anim_set_repeat_count(&anim, LV_ANIM_REPEAT_INFINITE);
        lv_anim_start(&anim);
        return;
    }

    lv_anim_delete(&s_pillPulse, pillPulseStep);
    s_pillPulse = 0;
    lv_obj_set_style_transform_scale_x(s_pillDot, LV_SCALE_NONE, LV_PART_MAIN);
    lv_obj_set_style_transform_scale_y(s_pillDot, LV_SCALE_NONE, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(s_pillDot, LV_OPA_COVER, LV_PART_MAIN);
}

void pillColorStep(void *var, int32_t value)
{
    (void)var;
    s_pillCurArgb = mixArgb(s_pillFromArgb, UiTheme::argb(s_pillTo), value);
    applyArgbBg(s_pill, s_pillCurArgb);
}

void setPillColor(tok::Color to)
{
    if (!s_pillInit) {
        s_pillInit = true;
        s_pillTo = to;
        s_pillFromArgb = UiTheme::argb(to);
        s_pillCurArgb = s_pillFromArgb;
        applyArgbBg(s_pill, s_pillCurArgb);
        return;
    }
    if (s_pillTo == to) {
        return;
    }
    /* 上一段动画还没走完就从当前混合色接着走，不跳色 */
    s_pillFromArgb = s_pillCurArgb;
    s_pillTo = to;
    lv_anim_delete(&s_pillMix, pillColorStep);
    lv_anim_t anim;
    lv_anim_init(&anim);
    lv_anim_set_var(&anim, &s_pillMix);
    lv_anim_set_exec_cb(&anim, pillColorStep);
    lv_anim_set_values(&anim, 0, 255);
    lv_anim_set_duration(&anim, ui::motion(tok::Motion::DurationFade));
    lv_anim_set_path_cb(&anim, lv_anim_path_linear);
    lv_anim_start(&anim);
}

/* ---------- 进度条 ---------- */
void progressWStep(void *var, int32_t value)
{
    (void)var;
    s_progressW = value;
    lv_obj_set_width(s_progressFill, value);
}

void progressSlideStep(void *var, int32_t value)
{
    (void)var;
    s_progressSlide = value;
    const int32_t blockW = wbPx(tok::Workbench::ProgressBlockWidth);
    const int32_t x = -blockW + (s_trackW + blockW) * value / 1000;
    lv_obj_set_x(s_progressFill, x);
}

/* ---------- 额度三档 ---------- */
struct QuotaColors {
    tok::Color percent;
    tok::Color segment;
    tok::Color remain;
};

QuotaColors quotaColors(int32_t tier)
{
    switch (tier) {
    case 1:
        return {tok::Color::StateTextPending, tok::Color::StatePending, tok::Color::StateTextPending};
    case 2:
        return {tok::Color::StateTextError, tok::Color::StateError, tok::Color::StateTextError};
    default:
        return {tok::Color::TextPrimary, tok::Color::AccentBase, tok::Color::TextTertiary};
    }
}

void applyQuotaColors()
{
    const QuotaColors from = quotaColors(s_quotaFromTier);
    const QuotaColors to = quotaColors(s_quotaToTier);
    applyArgbText(s_quotaPercent, mixArgb(UiTheme::argb(from.percent), UiTheme::argb(to.percent), s_quotaMix));
    applyArgbText(s_quotaHeaderRight, mixArgb(UiTheme::argb(from.remain), UiTheme::argb(to.remain), s_quotaMix));
    const uint32_t segArgb = mixArgb(UiTheme::argb(from.segment), UiTheme::argb(to.segment), s_quotaMix);
    for (std::size_t i = 0; i < kScaleSegs; ++i) {
        if (static_cast<int32_t>(i) < s_quotaUsedSegs) {
            applyArgbBg(s_quotaSeg[i], segArgb);
        } else {
            UiTheme::applyBg(s_quotaSeg[i], tok::Color::Skeleton);
        }
    }
}

void quotaColorStep(void *var, int32_t value)
{
    (void)var;
    s_quotaMix = value;
    applyQuotaColors();
}

void setQuotaTier(int32_t tier)
{
    if (!s_quotaInit || tier < s_quotaTier) {
        /* 首次落位与档位回退都立即恢复，无动效延迟（S4 §6） */
        s_quotaInit = true;
        s_quotaFromTier = tier;
        s_quotaToTier = tier;
        s_quotaMix = 255;
        s_quotaTier = tier;
        lv_anim_delete(&s_quotaMix, quotaColorStep);
        applyQuotaColors();
        return;
    }
    if (tier == s_quotaTier) {
        return;
    }
    s_quotaFromTier = s_quotaTier;
    s_quotaToTier = tier;
    s_quotaTier = tier;
    lv_anim_delete(&s_quotaMix, quotaColorStep);
    lv_anim_t anim;
    lv_anim_init(&anim);
    lv_anim_set_var(&anim, &s_quotaMix);
    lv_anim_set_exec_cb(&anim, quotaColorStep);
    lv_anim_set_values(&anim, 0, 255);
    lv_anim_set_duration(&anim, ui::motion(tok::Motion::DurationStandard));
    lv_anim_set_path_cb(&anim, lv_anim_path_ease_out);
    lv_anim_start(&anim);
}

/* ---------- 骨架呼吸 ---------- */
void skelBreathStep(void *var, int32_t value)
{
    (void)var;
    s_skelBreath = value;
    const int32_t minPermille = wbDu(tok::Workbench::SkeletonBreathMinPermille);
    const int32_t permille = 1000 - (1000 - minPermille) * value / 1000;
    const int32_t base = static_cast<int32_t>(UiTheme::opa(tok::Color::Skeleton));
    const lv_opa_t opa = static_cast<lv_opa_t>(base * permille / 1000);
    for (std::size_t i = 0; i < s_skelBarCount; ++i) {
        lv_obj_set_style_bg_opa(s_skelBars[i], opa, LV_PART_MAIN);
    }
}

void setSkeletonBreathing(bool breathing)
{
    if (breathing) {
        if (lv_anim_get(&s_skelBreath, skelBreathStep) != nullptr) {
            return;
        }
        const int32_t half = ui::motion(tok::Motion::LoopSkeleton) / 2;
        lv_anim_t anim;
        lv_anim_init(&anim);
        lv_anim_set_var(&anim, &s_skelBreath);
        lv_anim_set_exec_cb(&anim, skelBreathStep);
        lv_anim_set_values(&anim, 0, 1000);
        lv_anim_set_duration(&anim, half);
        lv_anim_set_playback_duration(&anim, half);
        lv_anim_set_path_cb(&anim, lv_anim_path_ease_in_out);
        lv_anim_set_repeat_count(&anim, LV_ANIM_REPEAT_INFINITE);
        lv_anim_start(&anim);
        return;
    }

    lv_anim_delete(&s_skelBreath, skelBreathStep);
    s_skelBreath = 0;
    const lv_opa_t base = UiTheme::opa(tok::Color::Skeleton);
    for (std::size_t i = 0; i < s_skelBarCount; ++i) {
        lv_obj_set_style_bg_opa(s_skelBars[i], base, LV_PART_MAIN);
    }
}

/* ---------- 语音图标 40du ↔ 28du ---------- */
void voiceIconStep(void *var, int32_t value)
{
    (void)var;
    const int32_t scale = s_voiceIconFromScale + (s_voiceIconToScale - s_voiceIconFromScale) * value / 1000;
    const int32_t opa = s_voiceIconFromOpa + (s_voiceIconToOpa - s_voiceIconFromOpa) * value / 1000;
    s_voiceIconScale = scale;
    lv_obj_set_style_transform_scale_x(s_voiceIcon, scaleOf(scale), LV_PART_MAIN);
    lv_obj_set_style_transform_scale_y(s_voiceIcon, scaleOf(scale), LV_PART_MAIN);
    lv_obj_set_style_text_opa(s_voiceIcon, static_cast<lv_opa_t>(opa), LV_PART_MAIN);
}

void setVoiceIcon(UiIconId id, int32_t scalePermille)
{
    const bool idChanged = id != s_voiceIconId;
    const bool scaleChanged = scalePermille != s_voiceIconScale;
    if (!idChanged && !scaleChanged) {
        return;
    }

    if (idChanged) {
        UiIcon::apply(s_voiceIcon, id, wbDu(tok::Workbench::VoiceButtonIcon));
        s_voiceIconId = id;
    }

    /* 尺寸切换带 150ms fade + scale；只换图标时补一段淡入 */
    s_voiceIconFromScale = idChanged ? scalePermille * 85 / 100 : s_voiceIconScale;
    s_voiceIconToScale = scalePermille;
    s_voiceIconFromOpa = idChanged ? 0 : 255;
    s_voiceIconToOpa = 255;

    lv_anim_delete(s_voiceIcon, voiceIconStep);
    lv_anim_t anim;
    lv_anim_init(&anim);
    lv_anim_set_var(&anim, s_voiceIcon);
    lv_anim_set_exec_cb(&anim, voiceIconStep);
    lv_anim_set_values(&anim, 0, 1000);
    lv_anim_set_duration(&anim, ui::motion(tok::Motion::DurationToastOut));
    lv_anim_set_path_cb(&anim, lv_anim_path_linear);
    lv_anim_start(&anim);
}

/* ---------- 构建 ---------- */
/* ---------- 交互（S5） ---------- */
WorkbenchVoicePhase effectiveVoicePhase(const WorkbenchVm &vm);
void voiceHintText(const WorkbenchVm &vm, char *out, std::size_t outSize);

/* 滑动末尾的误触点击一律丢弃：手势仲裁已经判过方向 */
bool tapAllowed()
{
    return !UiGesture::isSwiping();
}

void fireAction(Target target, uint8_t index)
{
    if (s_actionCb != nullptr) {
        s_actionCb(target, index, s_actionUser);
    }
}

std::size_t indexOfUser(void *user)
{
    return static_cast<std::size_t>(reinterpret_cast<intptr_t>(user));
}

void onPillClicked(lv_event_t *e)
{
    (void)e;
    if (tapAllowed()) {
        fireAction(Target::Pill, 0);
    }
}

void onStatusClicked(lv_event_t *e)
{
    (void)e;
    if (tapAllowed()) {
        fireAction(Target::StatusLine, 0);
    }
}

void onQuotaClicked(lv_event_t *e)
{
    (void)e;
    if (tapAllowed()) {
        fireAction(Target::QuotaCard, 0);
    }
}

void onLogHeaderClicked(lv_event_t *e)
{
    (void)e;
    if (tapAllowed()) {
        fireAction(Target::LogHeader, 0);
    }
}

void onLogRowClicked(lv_event_t *e)
{
    if (tapAllowed()) {
        fireAction(Target::LogRow, static_cast<uint8_t>(indexOfUser(lv_event_get_user_data(e))));
    }
}

void onTileClicked(lv_event_t *e)
{
    if (tapAllowed()) {
        fireAction(Target::Tile, static_cast<uint8_t>(indexOfUser(lv_event_get_user_data(e))));
    }
}

void tileScaleStep(void *var, int32_t value)
{
    const std::size_t index = static_cast<std::size_t>(static_cast<int32_t *>(var) - s_tileScale);
    if (index >= kTiles || s_tile[index] == nullptr) {
        return;
    }
    s_tileScale[index] = value;
    lv_obj_set_style_transform_scale_x(s_tile[index], scaleOf(value), LV_PART_MAIN);
    lv_obj_set_style_transform_scale_y(s_tile[index], scaleOf(value), LV_PART_MAIN);
}

void animateTileScale(std::size_t index, int32_t to)
{
    lv_anim_delete(&s_tileScale[index], tileScaleStep);
    lv_anim_t anim;
    lv_anim_init(&anim);
    lv_anim_set_var(&anim, &s_tileScale[index]);
    lv_anim_set_exec_cb(&anim, tileScaleStep);
    lv_anim_set_values(&anim, s_tileScale[index], to);
    lv_anim_set_duration(&anim, ui::motion(tok::Motion::DurationPress));
    lv_anim_set_path_cb(&anim, lv_anim_path_linear);
    lv_anim_start(&anim);
}

/* tile 的按压与长按确认共用一条 scale 通道：按下 0.96，长按确认 1.02，抬起复原 */
void onTileTouch(lv_obj_t *obj, UiTouchPhase phase, int32_t dx, int32_t dy, void *user)
{
    (void)obj;
    (void)dx;
    (void)dy;
    const std::size_t index = indexOfUser(user);
    if (index >= kTiles) {
        return;
    }
    switch (phase) {
    case UiTouchPhase::Down:
        animateTileScale(index, ui::motion(tok::Motion::PressScalePermille));
        break;
    case UiTouchPhase::Up:
    case UiTouchPhase::Cancel:
        animateTileScale(index, 1000);
        break;
    case UiTouchPhase::Move:
        break;
    }
}

void onTileLongPress(lv_obj_t *obj, void *user)
{
    (void)obj;
    const std::size_t index = indexOfUser(user);
    if (index >= kTiles) {
        return;
    }
    animateTileScale(index, ui::motion(tok::Motion::LongPressConfirmScalePermille));
    fireAction(Target::TileLongPress, static_cast<uint8_t>(index));
}

void voiceScaleStep(void *var, int32_t value)
{
    (void)var;
    s_voiceScale = value;
    if (s_voiceButton == nullptr) {
        return;
    }
    lv_obj_set_style_transform_scale_x(s_voiceButton, scaleOf(value), LV_PART_MAIN);
    lv_obj_set_style_transform_scale_y(s_voiceButton, scaleOf(value), LV_PART_MAIN);
}

void animateVoiceScale(int32_t to, bool spring)
{
    lv_anim_delete(&s_voiceScale, voiceScaleStep);
    lv_anim_t anim;
    lv_anim_init(&anim);
    lv_anim_set_var(&anim, &s_voiceScale);
    lv_anim_set_exec_cb(&anim, voiceScaleStep);
    lv_anim_set_values(&anim, s_voiceScale, to);
    lv_anim_set_duration(&anim, spring ? ui::motion(tok::Motion::DurationSpring)
                                       : ui::motion(tok::Motion::DurationPress));
    lv_anim_set_path_cb(&anim, spring ? lv_anim_path_overshoot : lv_anim_path_linear);
    lv_anim_start(&anim);
}

/* 上滑取消的跟手反馈：缩放 + 底色 + 波形环 + 提示行，语音键本身不位移（S5 §3.3） */
void applyVoiceCancel(int32_t permille)
{
    s_voiceCancelPermille = permille;
    s_voiceCancelArmed = permille >= 1000;

    lv_anim_delete(&s_voiceScale, voiceScaleStep);
    voiceScaleStep(nullptr, 1000 - (1000 - wbDu(tok::Workbench::VoiceCancelScalePermille)) * permille / 1000);
    applyArgbBg(s_voiceButton, mixArgb(UiTheme::argb(tok::Color::AccentBase), UiTheme::argb(tok::Color::StateError),
                                       permille));

    if (s_voiceCancelArmed != s_voiceCancelHint) {
        s_voiceCancelHint = s_voiceCancelArmed;
        char hint[64];
        voiceHintText(workbenchVm(), hint, sizeof(hint));
        setText(s_voiceHint, hint);
        UiTheme::applyTextColor(s_voiceHint, tok::Color::TextSecondary);
    }
    lv_obj_invalidate(s_voiceWave);
}

void onVoiceTouch(lv_obj_t *obj, UiTouchPhase phase, int32_t dx, int32_t dy, void *user)
{
    (void)obj;
    (void)user;

    const bool listening = effectiveVoicePhase(workbenchVm()) == WorkbenchVoicePhase::Listening;
    const int32_t cancelPx = UiBoard::px(ui::threshold(tok::Threshold::GestureVoiceCancel));
    const int32_t swipePx = UiBoard::px(ui::threshold(tok::Threshold::GestureSwipe));

    switch (phase) {
    case UiTouchPhase::Down:
        s_voiceCancelPermille = 0;
        s_voiceCancelArmed = false;
        animateVoiceScale(ui::motion(tok::Motion::PressScalePermille), false);
        break;
    case UiTouchPhase::Move:
        if (listening && dy < 0) {
            applyVoiceCancel(clampInt(-dy * 1000 / cancelPx, 0, 1000));
        } else if (s_voiceCancelPermille != 0) {
            applyVoiceCancel(0);
        }
        break;
    case UiTouchPhase::Up: {
        const bool wasCancelDrag = s_voiceCancelPermille != 0;
        const bool armed = s_voiceCancelArmed;
        const bool tap = !armed && dx > -swipePx && dx < swipePx && dy > -swipePx && dy < swipePx;
        if (wasCancelDrag) {
            applyVoiceCancel(0);
        }
        animateVoiceScale(1000, wasCancelDrag);
        if (armed) {
            fireAction(Target::VoiceCancel, 0);
        } else if (tap) {
            fireAction(Target::VoiceTap, 0);
        }
        break;
    }
    case UiTouchPhase::Cancel:
        if (s_voiceCancelPermille != 0) {
            applyVoiceCancel(0);
        }
        animateVoiceScale(1000, true);
        break;
    }
}

void buildTitleRow(lv_obj_t *root)
{
    s_titleRow = makeBox(root);

    s_title = makeText(s_titleRow, tok::Type::Title, UiWeight::SemiBold, tok::Color::TextPrimary);
    lv_label_set_text(s_title, "工作台");
    lv_obj_align(s_title, LV_ALIGN_LEFT_MID, 0, 0);

    s_pill = makeBox(s_titleRow);
    lv_obj_add_flag(s_pill, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_radius(s_pill, LV_RADIUS_CIRCLE, LV_PART_MAIN);
    lv_obj_add_event_cb(s_pill, onPillClicked, LV_EVENT_CLICKED, nullptr);
    UiPress::attach(s_pill, UiPressStyle::Scale);

    s_pillDot = makeBox(s_pill);
    lv_obj_set_style_radius(s_pillDot, LV_RADIUS_CIRCLE, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(s_pillDot, LV_OPA_COVER, LV_PART_MAIN);
    /* 脉动缩放以圆点中心为原点 */
    lv_obj_set_style_transform_pivot_x(s_pillDot, LV_PCT(50), LV_PART_MAIN);
    lv_obj_set_style_transform_pivot_y(s_pillDot, LV_PCT(50), LV_PART_MAIN);

    s_pillText = makeText(s_pill, tok::Type::Caption, UiWeight::Medium, tok::Color::TextPrimary);

    s_titleSkel = makeGhost(root);
    s_skelTitle = makeSkel(s_titleSkel, wbDu(tok::Workbench::SkeletonTitleW), wbDu(tok::Workbench::SkeletonTitleH),
                           wbPx(tok::Workbench::SkeletonTitleRadius));
    s_skelPill = makeSkel(s_titleSkel, wbDu(tok::Workbench::SkeletonPillW), wbDu(tok::Workbench::SkeletonPillH),
                          LV_RADIUS_CIRCLE);
}

void buildBody(lv_obj_t *root)
{
    s_bodyReal = makeBox(root);

    s_statusLine = makeBox(s_bodyReal);
    lv_obj_add_flag(s_statusLine, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(s_statusLine, onStatusClicked, LV_EVENT_CLICKED, nullptr);
    UiPress::attach(s_statusLine, UiPressStyle::SoftBg);
    s_statusWord = makeText(s_statusLine, tok::Type::Body, UiWeight::Regular, tok::Color::TextSecondary);
    s_statusTask = makeText(s_statusLine, tok::Type::Body, UiWeight::Regular, tok::Color::TextPrimary);

    s_progressTrack = makeBox(s_bodyReal);
    lv_obj_set_style_radius(s_progressTrack, wbPx(tok::Workbench::ProgressRadius), LV_PART_MAIN);
    UiTheme::applyBg(s_progressTrack, tok::Color::Skeleton);

    s_progressFill = makeGhost(s_progressTrack);
    lv_obj_set_style_radius(s_progressFill, wbPx(tok::Workbench::ProgressRadius), LV_PART_MAIN);
    UiTheme::applyBg(s_progressFill, tok::Color::AccentBase);

    s_bodySkel = makeGhost(root);
    s_skelStatus1 = makeSkel(s_bodySkel, wbDu(tok::Workbench::SkeletonStatusLine1W),
                             wbDu(tok::Workbench::SkeletonStatusLineH), szPx(tok::Size::RadiusSkeleton));
    s_skelStatus2 = makeSkel(s_bodySkel, wbDu(tok::Workbench::SkeletonStatusLine2W),
                             wbDu(tok::Workbench::SkeletonStatusLineH), szPx(tok::Size::RadiusSkeleton));
    s_skelProgress = makeSkel(s_bodySkel, wbDu(tok::Workbench::SkeletonStatusLine1W),
                              wbDu(tok::Workbench::SkeletonProgressH), wbPx(tok::Workbench::ProgressRadius));
}

void buildQuotaCard(lv_obj_t *root)
{
    s_quotaCard = makeBox(root);
    lv_obj_add_flag(s_quotaCard, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_radius(s_quotaCard, szPx(tok::Size::RadiusCard), LV_PART_MAIN);
    UiTheme::applyBg(s_quotaCard, tok::Color::BgCard);
    UiTheme::applyShadow(s_quotaCard, tok::Shadow::ShadowCard, UiBoard::pxPerDu());
    lv_obj_add_event_cb(s_quotaCard, onQuotaClicked, LV_EVENT_CLICKED, nullptr);
    UiPress::attach(s_quotaCard, UiPressStyle::ScaleCard);

    s_quotaReal = makeGhost(s_quotaCard);

    s_quotaHeaderRow = makeBox(s_quotaReal);
    s_quotaHeaderLeft = makeText(s_quotaHeaderRow, tok::Type::Caption, UiWeight::Medium, tok::Color::TextSecondary);
    lv_label_set_text(s_quotaHeaderLeft, "本月额度");
    lv_obj_align(s_quotaHeaderLeft, LV_ALIGN_LEFT_MID, 0, 0);

    s_quotaHeaderRight = makeText(s_quotaHeaderRow, tok::Type::Caption, UiWeight::Regular, tok::Color::TextTertiary);
    lv_obj_align(s_quotaHeaderRight, LV_ALIGN_RIGHT_MID, 0, 0);

    s_quotaPercentRow = makeBox(s_quotaReal);
    s_quotaPercent = makeText(s_quotaPercentRow, tok::Type::Mega, UiWeight::SemiBold, tok::Color::TextPrimary);
    lv_obj_align(s_quotaPercent, LV_ALIGN_LEFT_MID, 0, 0);

    s_quotaScaleRow = makeBox(s_quotaReal);
    for (std::size_t i = 0; i < kScaleSegs; ++i) {
        s_quotaSeg[i] = makeBox(s_quotaScaleRow);
        lv_obj_set_style_radius(s_quotaSeg[i], wbPx(tok::Workbench::QuotaCardScaleSegRadius), LV_PART_MAIN);
        UiTheme::applyBg(s_quotaSeg[i], tok::Color::Skeleton);
    }

    s_quotaDetailRow = makeBox(s_quotaReal);
    s_quotaDetail = makeText(s_quotaDetailRow, tok::Type::Caption, UiWeight::Regular, tok::Color::TextTertiary);
    lv_obj_align(s_quotaDetail, LV_ALIGN_LEFT_MID, 0, 0);

    s_quotaSkel = makeGhost(s_quotaCard);
    s_skelQuota[0] = makeSkel(s_quotaSkel, wbDu(tok::Workbench::SkeletonQuotaRow1W),
                              wbDu(tok::Workbench::SkeletonStatusLineH), szPx(tok::Size::RadiusSkeleton));
    s_skelQuota[1] = makeSkel(s_quotaSkel, wbDu(tok::Workbench::SkeletonQuotaRow2W),
                              wbDu(tok::Workbench::QuotaCardPercentRow), szPx(tok::Size::RadiusSkeleton));
    s_skelQuota[2] = makeSkel(s_quotaSkel, wbDu(tok::Workbench::SkeletonQuotaRow3W),
                              wbDu(tok::Workbench::QuotaCardScaleRow), wbPx(tok::Workbench::QuotaCardScaleSegRadius));
    s_skelQuota[3] = makeSkel(s_quotaSkel, wbDu(tok::Workbench::SkeletonQuotaRow4W),
                              wbDu(tok::Workbench::SkeletonStatusLineH), szPx(tok::Size::RadiusSkeleton));
}

void buildLogCard(lv_obj_t *root)
{
    s_logCard = makeBox(root);
    lv_obj_set_style_radius(s_logCard, szPx(tok::Size::RadiusCard), LV_PART_MAIN);
    UiTheme::applyBg(s_logCard, tok::Color::BgCard);
    UiTheme::applyShadow(s_logCard, tok::Shadow::ShadowCard, UiBoard::pxPerDu());

    s_logReal = makeGhost(s_logCard);

    s_logHeaderRow = makeBox(s_logReal);
    lv_obj_add_flag(s_logHeaderRow, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(s_logHeaderRow, onLogHeaderClicked, LV_EVENT_CLICKED, nullptr);
    UiPress::attach(s_logHeaderRow, UiPressStyle::SoftBg);

    s_logHeaderLeft = makeText(s_logHeaderRow, tok::Type::Caption, UiWeight::Medium, tok::Color::TextSecondary);
    lv_label_set_text(s_logHeaderLeft, "最近活动");
    lv_obj_align(s_logHeaderLeft, LV_ALIGN_LEFT_MID, 0, 0);

    s_logHeaderRight = makeText(s_logHeaderRow, tok::Type::Caption, UiWeight::Regular, tok::Color::AccentBase);
    lv_label_set_text(s_logHeaderRight, "查看全部");
    lv_obj_align(s_logHeaderRight, LV_ALIGN_RIGHT_MID, 0, 0);

    for (std::size_t i = 0; i < kLogRows; ++i) {
        s_logRow[i] = makeBox(s_logReal);
        /* 显式落尺寸：lv_obj_create + remove_style_all 的默认是 130x130，
           布局跑之前这段时间里对象树会显示成方块 */
        lv_obj_set_size(s_logRow[i], LV_SIZE_CONTENT, LV_SIZE_CONTENT);
        lv_obj_add_flag(s_logRow[i], LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(s_logRow[i], onLogRowClicked, LV_EVENT_CLICKED,
                            reinterpret_cast<void *>(static_cast<intptr_t>(i)));
        UiPress::attach(s_logRow[i], UiPressStyle::SoftBg);

        s_logIcon[i] = lv_image_create(s_logRow[i]);
        lv_obj_set_style_pad_all(s_logIcon[i], 0, LV_PART_MAIN);
        UiTheme::applyTextColor(s_logIcon[i], tok::Color::TextTertiary);
        lv_obj_align(s_logIcon[i], LV_ALIGN_LEFT_MID, 0, 0);

        s_logText[i] = makeText(s_logRow[i], tok::Type::Body, UiWeight::Regular, tok::Color::TextPrimary);
        s_logTime[i] = makeText(s_logRow[i], tok::Type::Caption, UiWeight::Regular, tok::Color::TextTertiary);
        lv_obj_set_style_text_align(s_logTime[i], LV_TEXT_ALIGN_RIGHT, LV_PART_MAIN);
    }

    s_logSkel = makeGhost(s_logCard);
    s_skelLogHeader = makeSkel(s_logSkel, wbDu(tok::Workbench::SkeletonLogHeaderW),
                               wbDu(tok::Workbench::SkeletonStatusLineH), szPx(tok::Size::RadiusSkeleton));
    for (std::size_t i = 0; i < kLogRows; ++i) {
        s_skelLogRow[i] = makeGhost(s_logSkel);
        s_skelLogIcon[i] = makeSkel(s_skelLogRow[i], wbDu(tok::Workbench::SkeletonLogIcon),
                                    wbDu(tok::Workbench::SkeletonLogIcon), szPx(tok::Size::RadiusSkeleton));
        s_skelLogText[i] = makeSkel(s_skelLogRow[i], wbDu(tok::Workbench::SkeletonStatusLine1W),
                                    wbDu(tok::Workbench::SkeletonStatusLineH), szPx(tok::Size::RadiusSkeleton));
        s_skelLogTime[i] = makeSkel(s_skelLogRow[i], wbDu(tok::Workbench::SkeletonLogTimeW),
                                    wbDu(tok::Workbench::SkeletonLogIcon), szPx(tok::Size::RadiusSkeleton));
    }

    s_logEmpty = makeGhost(s_logCard);
    s_emptyIcon = makeIcon(s_logEmpty, UiIconId::EmptyBox, tok::Workbench::EmptyStateIcon);
    UiTheme::applyTextColor(s_emptyIcon, tok::Color::TextTertiary);
    s_emptyText = makeText(s_logEmpty, tok::Type::Body, UiWeight::Regular, tok::Color::TextSecondary);
    lv_label_set_text(s_emptyText, "还没有活动");
    lv_obj_set_style_text_align(s_emptyText, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
}

void buildError(lv_obj_t *root)
{
    s_errorBox = makeGhost(root);

    s_errorIcon = makeIcon(s_errorBox, UiIconId::Error, tok::Workbench::ErrorStateIcon);
    UiTheme::applyTextColor(s_errorIcon, tok::Color::StateError);

    s_errorTitle = makeText(s_errorBox, tok::Type::Body, UiWeight::Medium, tok::Color::TextPrimary);
    lv_obj_set_style_text_align(s_errorTitle, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);

    s_errorReason = makeText(s_errorBox, tok::Type::Caption, UiWeight::Regular, tok::Color::TextSecondary);
    lv_obj_set_style_text_align(s_errorReason, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);

    s_errorRetry = makeBox(s_errorBox);
    lv_obj_add_flag(s_errorRetry, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_radius(s_errorRetry, szPx(tok::Size::RadiusControl), LV_PART_MAIN);
    UiTheme::applyBg(s_errorRetry, tok::Color::AccentBase);

    s_errorRetryLabel = makeText(s_errorRetry, tok::Type::Body, UiWeight::Medium, tok::Color::TextOnAccent);
    lv_label_set_text(s_errorRetryLabel, "重试");
    lv_obj_set_style_text_align(s_errorRetryLabel, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
    lv_obj_align(s_errorRetryLabel, LV_ALIGN_CENTER, 0, 0);

    lv_obj_add_event_cb(s_errorRetry, [](lv_event_t *e) {
        (void)e;
        if (s_retryCb != nullptr) {
            s_retryCb(s_retryUser);
        }
    }, LV_EVENT_CLICKED, nullptr);
    UiPress::attach(s_errorRetry, UiPressStyle::Scale);
}

void buildTiles(lv_obj_t *root)
{
    for (std::size_t i = 0; i < kTiles; ++i) {
        s_tile[i] = makeBox(root);
        lv_obj_add_flag(s_tile[i], LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_style_radius(s_tile[i], szPx(tok::Size::RadiusControl), LV_PART_MAIN);
        lv_obj_add_event_cb(s_tile[i], onTileDraw, LV_EVENT_DRAW_MAIN,
                            reinterpret_cast<void *>(static_cast<intptr_t>(i)));
        lv_obj_add_event_cb(s_tile[i], onTileClicked, LV_EVENT_CLICKED,
                            reinterpret_cast<void *>(static_cast<intptr_t>(i)));
        /* 按压 / 长按确认都以 tile 中心为原点 */
        lv_obj_set_style_transform_pivot_x(s_tile[i], LV_PCT(50), LV_PART_MAIN);
        lv_obj_set_style_transform_pivot_y(s_tile[i], LV_PCT(50), LV_PART_MAIN);
        s_tileScale[i] = 1000;

        s_tileText[i] = makeText(s_tile[i], tok::Type::Body, UiWeight::Medium, tok::Color::TextPrimary);
        lv_obj_set_style_text_align(s_tileText[i], LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
        lv_obj_align(s_tileText[i], LV_ALIGN_CENTER, 0, 0);
    }
}

void buildVoice(lv_obj_t *root)
{
    s_voiceHintRow = makeBox(root);
    s_voiceHint = makeText(s_voiceHintRow, tok::Type::Caption, UiWeight::Regular, tok::Color::TextSecondary);
    lv_obj_set_style_text_align(s_voiceHint, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
    lv_obj_align(s_voiceHint, LV_ALIGN_CENTER, 0, 0);

    s_voiceButton = makeBox(root);
    lv_obj_add_flag(s_voiceButton, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_radius(s_voiceButton, LV_RADIUS_CIRCLE, LV_PART_MAIN);
    UiTheme::applyBg(s_voiceButton, tok::Color::AccentBase);
    /* 按压与上滑取消都缩放，圆心不动 */
    lv_obj_set_style_transform_pivot_x(s_voiceButton, LV_PCT(50), LV_PART_MAIN);
    lv_obj_set_style_transform_pivot_y(s_voiceButton, LV_PCT(50), LV_PART_MAIN);

    s_voiceIcon = lv_image_create(s_voiceButton);
    lv_obj_set_style_pad_all(s_voiceIcon, 0, LV_PART_MAIN);
    UiTheme::applyTextColor(s_voiceIcon, tok::Color::TextOnAccent);
    lv_obj_align(s_voiceIcon, LV_ALIGN_CENTER, 0, 0);
    lv_obj_set_style_transform_pivot_x(s_voiceIcon, LV_PCT(50), LV_PART_MAIN);
    lv_obj_set_style_transform_pivot_y(s_voiceIcon, LV_PCT(50), LV_PART_MAIN);

    /* 两个环都建在语音键之后：画在键之上，且都不吃手势 */
    s_voiceRing = makeGhost(root);
    lv_obj_add_event_cb(s_voiceRing, onVoiceRingDraw, LV_EVENT_DRAW_MAIN, nullptr);

    s_voiceWave = makeGhost(root);
    lv_obj_add_event_cb(s_voiceWave, onVoiceWaveDraw, LV_EVENT_DRAW_MAIN, nullptr);
}

/* ---------- 状态派生 ---------- */
struct StateColors {
    tok::Color pill;
    tok::Color text;
    tok::Color dot;
};

StateColors stateColors(WorkbenchAgentState state)
{
    switch (state) {
    case WorkbenchAgentState::Online:
        return {tok::Color::PillOnline, tok::Color::StateTextOnline, tok::Color::StateOnline};
    case WorkbenchAgentState::Thinking:
        return {tok::Color::PillThinking, tok::Color::StateTextThinking, tok::Color::StateThinking};
    case WorkbenchAgentState::Executing:
        return {tok::Color::PillExecuting, tok::Color::StateTextExecuting, tok::Color::StateExecuting};
    case WorkbenchAgentState::PendingAuth:
        return {tok::Color::PillPending, tok::Color::StateTextPending, tok::Color::StatePending};
    default:
        return {tok::Color::PillError, tok::Color::StateTextError, tok::Color::StateError};
    }
}

const char *statusWord(WorkbenchAgentState state)
{
    switch (state) {
    case WorkbenchAgentState::Online:
        return "就绪";
    case WorkbenchAgentState::Thinking:
        return "正在思考";
    case WorkbenchAgentState::Executing:
        return "正在处理";
    case WorkbenchAgentState::PendingAuth:
        return "等待授权";
    default:
        return "执行失败";
    }
}

const char *pillWord(WorkbenchAgentState state)
{
    switch (state) {
    case WorkbenchAgentState::Online:
        return "在线";
    case WorkbenchAgentState::Thinking:
        return "思考中";
    case WorkbenchAgentState::Executing:
        return "执行中";
    case WorkbenchAgentState::PendingAuth:
        return "待授权";
    default:
        return "异常";
    }
}

bool pillPulsing(WorkbenchAgentState state)
{
    return state == WorkbenchAgentState::Thinking || state == WorkbenchAgentState::Executing ||
           state == WorkbenchAgentState::PendingAuth;
}

/* 协同规则（S4 §4.1 / §4.3 / §4.5）：异常强制回待机，待授权冻结在理解 */
WorkbenchVoicePhase effectiveVoicePhase(const WorkbenchVm &vm)
{
    if (vm.agentState == WorkbenchAgentState::Error) {
        return WorkbenchVoicePhase::Idle;
    }
    if (vm.agentState == WorkbenchAgentState::PendingAuth) {
        return WorkbenchVoicePhase::Understanding;
    }
    return vm.voicePhase;
}

/* 提示行文案（S4 §3.2 + §7）；上滑取消越过阈值时换成「松开取消」（S5 §3.3） */
void voiceHintText(const WorkbenchVm &vm, char *out, std::size_t outSize)
{
    if (s_voiceCancelHint) {
        std::snprintf(out, outSize, "松开取消");
        return;
    }

    const WorkbenchVoicePhase phase = effectiveVoicePhase(vm);
    if (vm.agentState == WorkbenchAgentState::PendingAuth) {
        std::snprintf(out, outSize, "等待授权");
        return;
    }
    if (phase == WorkbenchVoicePhase::Idle && vm.queueCount > 0) {
        std::snprintf(out, outSize, "待发送 %d 条", static_cast<int>(vm.queueCount));
        return;
    }
    if (phase == WorkbenchVoicePhase::Idle || phase == WorkbenchVoicePhase::Done) {
        std::snprintf(out, outSize, "点击说话");
        return;
    }
    std::snprintf(out, outSize, "%s", vm.voiceHint);
}

void authSummary(const WorkbenchVm &vm, char *out, std::size_t outSize)
{
    if (vm.authItemCount == 0) {
        std::snprintf(out, outSize, "等待授权");
        return;
    }
    if (vm.authItemCount == 1) {
        std::snprintf(out, outSize, "%s", vm.authItems[0].name);
        return;
    }
    std::snprintf(out, outSize, "%s 等 %d 项", vm.authItems[0].name, static_cast<int>(vm.authItemCount));
}

int32_t quotaPercent(const WorkbenchVm &vm)
{
    if (vm.quotaTotal <= 0) {
        return 0;
    }
    const int32_t used = clampInt(vm.quotaUsed, 0, vm.quotaTotal);
    return used * 100 / vm.quotaTotal;
}

int32_t quotaTier(const WorkbenchVm &vm)
{
    if (vm.quotaTotal <= 0) {
        return 0;
    }
    if (vm.quotaUsed * 100 >= vm.quotaTotal * wbDu(tok::Workbench::QuotaWarnExhaustedPercent)) {
        return 2;
    }
    if (vm.quotaUsed * 100 >= vm.quotaTotal * wbDu(tok::Workbench::QuotaWarnPercent)) {
        return 1;
    }
    return 0;
}

/* 状态句高度：骨架阶段固定 2 行（S4 §5.2），真实内容由任务描述决定 */
int32_t statusHeightDu()
{
    const WorkbenchVm &vm = workbenchVm();
    const int32_t lineDu = ui::workbench(tok::Workbench::StatusLineLineHeight);
    if (vm.pageState == WorkbenchPageState::Loading) {
        return 2 * lineDu;
    }
    return vm.statusTask[0] != '\0' ? 2 * lineDu : lineDu;
}

/* ---------- 视图模型 -> 文本与着色 ---------- */
void applyTheme()
{
    UiTheme::applyTextColor(s_title, tok::Color::TextPrimary);
    UiTheme::applyTextColor(s_statusWord, tok::Color::TextSecondary);
    UiTheme::applyTextColor(s_statusTask, tok::Color::TextPrimary);
    UiTheme::applyBg(s_progressTrack, tok::Color::Skeleton);
    UiTheme::applyBg(s_progressFill, tok::Color::AccentBase);

    UiTheme::applyBg(s_quotaCard, tok::Color::BgCard);
    UiTheme::applyShadow(s_quotaCard, tok::Shadow::ShadowCard, UiBoard::pxPerDu());
    UiTheme::applyTextColor(s_quotaHeaderLeft, tok::Color::TextSecondary);
    UiTheme::applyTextColor(s_quotaDetail, tok::Color::TextTertiary);

    UiTheme::applyTextColor(s_logHeaderLeft, tok::Color::TextSecondary);
    UiTheme::applyTextColor(s_logHeaderRight, tok::Color::AccentBase);
    for (std::size_t i = 0; i < kLogRows; ++i) {
        UiTheme::applyTextColor(s_logIcon[i], tok::Color::TextTertiary);
        UiTheme::applyTextColor(s_logText[i], tok::Color::TextPrimary);
        UiTheme::applyTextColor(s_logTime[i], tok::Color::TextTertiary);
    }

    for (std::size_t i = 0; i < s_skelBarCount; ++i) {
        UiTheme::applyBg(s_skelBars[i], tok::Color::Skeleton);
    }

    UiTheme::applyTextColor(s_emptyIcon, tok::Color::TextTertiary);
    UiTheme::applyTextColor(s_emptyText, tok::Color::TextSecondary);

    UiTheme::applyTextColor(s_errorIcon, tok::Color::StateError);
    UiTheme::applyTextColor(s_errorTitle, tok::Color::TextPrimary);
    UiTheme::applyTextColor(s_errorReason, tok::Color::TextSecondary);
    UiTheme::applyBg(s_errorRetry, tok::Color::AccentBase);
    UiTheme::applyTextColor(s_errorRetryLabel, tok::Color::TextOnAccent);

    UiTheme::applyBg(s_voiceButton, tok::Color::AccentBase);
    UiTheme::applyTextColor(s_voiceIcon, tok::Color::TextOnAccent);
}

void applyAgentState(const WorkbenchVm &vm)
{
    const StateColors colors = stateColors(vm.agentState);

    setPillColor(colors.pill);
    UiTheme::applyTextColor(s_pillText, colors.text);
    lv_obj_set_style_bg_color(s_pillDot, UiTheme::color(colors.dot), LV_PART_MAIN);
    setPillPulsing(pillPulsing(vm.agentState));

    /* 胶囊文字：状态词按令牌字数截断，待授权再拼剩余秒数（≥ 100 显示 99s+） */
    char word[32];
    fitChars(pillWord(vm.agentState), static_cast<std::size_t>(wbDu(tok::Workbench::StatusPillMaxChars)), word,
             sizeof(word));
    char pill[48];
    if (vm.agentState == WorkbenchAgentState::PendingAuth) {
        const int32_t cap = wbDu(tok::Workbench::StatePillCountdownMax);
        const int32_t left = vm.pendingAuthSeconds;
        if (left >= cap + 1) {
            std::snprintf(pill, sizeof(pill), "%s %ds+", word, static_cast<int>(cap));
        } else {
            std::snprintf(pill, sizeof(pill), "%s %ds", word, static_cast<int>(left < 0 ? 0 : left));
        }
    } else {
        std::snprintf(pill, sizeof(pill), "%s", word);
    }
    if (setText(s_pillText, pill)) {
        fadeTextIn(s_pillText);
    }

    /* 状态句：状态词恒为次级色，任务描述恒为主色 */
    char task[96];
    if (vm.agentState == WorkbenchAgentState::PendingAuth) {
        authSummary(vm, task, sizeof(task));
    } else {
        std::snprintf(task, sizeof(task), "%s", vm.statusTask);
    }
    if (setText(s_statusWord, statusWord(vm.agentState))) {
        fadeTextIn(s_statusWord);
    }
    if (setText(s_statusTask, task)) {
        fadeTextIn(s_statusTask);
    }
}

void applyQuota(const WorkbenchVm &vm)
{
    char grouped[16];
    char text[64];

    const int32_t remaining = vm.quotaTotal > vm.quotaUsed ? vm.quotaTotal - vm.quotaUsed : 0;
    formatGrouped(remaining, grouped, sizeof(grouped));
    std::snprintf(text, sizeof(text), "剩余 %s", grouped);
    setText(s_quotaHeaderRight, text);

    std::snprintf(text, sizeof(text), "%d%%", static_cast<int>(quotaPercent(vm)));
    setText(s_quotaPercent, text);

    char used[16];
    char total[16];
    formatGrouped(clampInt(vm.quotaUsed, 0, vm.quotaTotal), used, sizeof(used));
    formatGrouped(vm.quotaTotal, total, sizeof(total));
    std::snprintf(text, sizeof(text), "已用 %s / 总额 %s", used, total);
    setText(s_quotaDetail, text);

    /* 刻度条：12 段，round(比例 × 12)；≥ 80% 时至少 10 段着色 */
    int32_t segs = 0;
    if (vm.quotaTotal > 0) {
        const int32_t clamped = clampInt(vm.quotaUsed, 0, vm.quotaTotal);
        segs = (clamped * static_cast<int32_t>(kScaleSegs) + vm.quotaTotal / 2) / vm.quotaTotal;
        segs = clampInt(segs, 0, static_cast<int32_t>(kScaleSegs));
        if (quotaTier(vm) >= 1) {
            segs = clampInt(segs, wbDu(tok::Workbench::QuotaWarnMinSegmentsAtWarn), static_cast<int32_t>(kScaleSegs));
        }
    }
    s_quotaUsedSegs = segs;
    setQuotaTier(quotaTier(vm));
    applyQuotaColors();
}

void applyLogs(const WorkbenchVm &vm)
{
    for (std::size_t i = 0; i < kLogRows; ++i) {
        const bool has = i < vm.logCount;
        setText(s_logText[i], has ? vm.logs[i].text : "");
        setText(s_logTime[i], has ? vm.logs[i].time : "");
        /* 图标跟内容走，不能只在换板型时刷一次 */
        UiIcon::apply(s_logIcon[i], has ? vm.logs[i].icon : UiIconId::Info, wbDu(tok::Workbench::LogCardIcon));
    }
}

void applyTiles(const WorkbenchVm &vm)
{
    for (std::size_t i = 0; i < kTiles; ++i) {
        const bool filled = i < vm.commandCount && vm.commands[i][0] != '\0';
        const bool changed = s_tileEmpty[i] != !filled;
        s_tileEmpty[i] = !filled;

        if (filled) {
            char buf[32];
            const lv_font_t *font = UiFont::get(tok::Type::Body, UiWeight::Medium);
            fitChars(vm.commands[i], static_cast<std::size_t>(wbDu(tok::Workbench::CommandTileMaxChars)), buf,
                     sizeof(buf));
            setText(s_tileText[i], buf);
            lv_obj_set_style_text_font(s_tileText[i], font, LV_PART_MAIN);
            lv_obj_set_height(s_tileText[i], lv_font_get_line_height(font));
            UiTheme::applyTextColor(s_tileText[i], tok::Color::TextPrimary);
            UiTheme::applyBg(s_tile[i], tok::Color::BgCard);
            UiTheme::applyShadow(s_tile[i], tok::Shadow::ShadowCard, UiBoard::pxPerDu());
        } else {
            /* 空槽位用正文字体的 ASCII '+'：LV_SYMBOL_PLUS 来自内置 Montserrat，
               既是「页面自绘图标」（lint L15），也会与正文字体不一致 */
            const lv_font_t *plusFont = UiFont::get(tok::Type::Body, UiWeight::Medium);
            setText(s_tileText[i], "+");
            lv_obj_set_style_text_font(s_tileText[i], plusFont, LV_PART_MAIN);
            lv_obj_set_height(s_tileText[i], lv_font_get_line_height(plusFont));
            UiTheme::applyTextColor(s_tileText[i], tok::Color::TextTertiary);
            lv_obj_set_style_bg_opa(s_tile[i], LV_OPA_TRANSP, LV_PART_MAIN);
            lv_obj_set_style_shadow_width(s_tile[i], 0, LV_PART_MAIN);
            lv_obj_set_style_shadow_opa(s_tile[i], LV_OPA_TRANSP, LV_PART_MAIN);
        }

        if (changed) {
            lv_obj_invalidate(s_tile[i]);
        }
    }
}

void applyVoice(const WorkbenchVm &vm)
{
    const WorkbenchVoicePhase phase = effectiveVoicePhase(vm);

    /* 图标与环（S4 §3.1） */
    const bool listening = phase == WorkbenchVoicePhase::Listening;
    const bool ringed = phase == WorkbenchVoicePhase::Understanding || phase == WorkbenchVoicePhase::Executing;
    const int32_t ringScale = ringed ? wbDu(tok::Workbench::VoiceRingIconDu) * 1000 / wbDu(tok::Workbench::VoiceButtonIcon)
                                     : 1000;
    setVoiceIcon(listening ? UiIconId::Stop : UiIconId::Mic, ringScale);

    animRingOpa(ringed);
    animWaveOpa(listening);
    s_ringIndeterminate = phase == WorkbenchVoicePhase::Understanding;
    if (s_ringIndeterminate) {
        startRingSpin();
    } else {
        stopRingSpin();
    }

    /* 提示行（S4 §3.2 + §7）；上滑取消期间由 applyVoiceCancel 接管 */
    if (!s_voiceCancelHint) {
        char hint[64];
        voiceHintText(vm, hint, sizeof(hint));
        if (setText(s_voiceHint, hint)) {
            fadeTextIn(s_voiceHint);
        }
        const bool quiet = phase == WorkbenchVoicePhase::Idle || phase == WorkbenchVoicePhase::Done ||
                           vm.agentState == WorkbenchAgentState::PendingAuth;
        UiTheme::applyTextColor(s_voiceHint, quiet ? tok::Color::TextSecondary : tok::Color::TextPrimary);
    }
}

void applyPageState(const WorkbenchVm &vm)
{
    const bool loading = vm.pageState == WorkbenchPageState::Loading;
    const bool error = vm.pageState == WorkbenchPageState::Error;
    const bool empty = !loading && !error && vm.logCount == 0;

    showGroup(kGrpTitleReal, !loading);
    showGroup(kGrpTitleSkel, loading);
    showGroup(kGrpBodyReal, !loading && !error);
    showGroup(kGrpBodySkel, loading);
    showGroup(kGrpQuotaReal, !loading);
    showGroup(kGrpQuotaSkel, loading);
    showGroup(kGrpLogReal, !loading && !empty);
    showGroup(kGrpLogSkel, loading);
    showGroup(kGrpLogEmpty, empty);
    showGroup(kGrpError, error);

    /* 错误态信息区整体替换，卡片随之淡出；其余情况卡片必须留着 */
    setCardsVisible(!error);
    setLogCardSolid(!empty);
    setSkeletonBreathing(loading);

    if (error) {
        setText(s_errorTitle, vm.errorTitle);
        setText(s_errorReason, vm.errorReason);
    }
}

/* ---------- 手势声明（S3 §6 + S4 显隐） ---------- */
void setDeclared(lv_obj_t *obj, bool *flag, bool want, UiGestureConsume consume)
{
    if (*flag == want) {
        return;
    }
    *flag = want;
    if (want) {
        UiGesture::declare(obj, consume);
    } else {
        UiGesture::revoke(obj);
    }
}

void declareRow(std::size_t index, bool visible)
{
    if (s_logRowDeclared[index] == visible) {
        return;
    }
    s_logRowDeclared[index] = visible;
    if (visible) {
        UiGesture::declare(s_logRow[index], UiGestureConsume::Tap);
    } else {
        UiGesture::revoke(s_logRow[index]);
    }
}

void declareTile(std::size_t index, bool visible, bool filled)
{
    if (!visible) {
        if (s_tileDeclared[index]) {
            s_tileDeclared[index] = false;
            UiGesture::revoke(s_tile[index]);
        }
        return;
    }

    /* 有指令的 tile 额外声明长按 500ms（§10.3）；按压缩放走跟手回调 */
    void *user = reinterpret_cast<void *>(static_cast<intptr_t>(index));
    UiGesture::declare(s_tile[index], UiGestureConsume::Tap,
                       filled ? ui::workbench(tok::Workbench::CommandTileLongPressMs) : 0,
                       filled ? onTileLongPress : nullptr, user);
    UiGesture::setTouchHandler(s_tile[index], onTileTouch, user);
    s_tileDeclared[index] = true;
}

void applyGestures(const WorkbenchVm &vm)
{
    const bool loading = vm.pageState == WorkbenchPageState::Loading;
    const bool error = vm.pageState == WorkbenchPageState::Error;
    const bool empty = !loading && !error && vm.logCount == 0;

    setDeclared(s_pill, &s_pillDeclared, !loading, UiGestureConsume::Tap);
    setDeclared(s_statusLine, &s_statusDeclared, !loading && !error, UiGestureConsume::Tap);
    setDeclared(s_quotaCard, &s_quotaDeclared, !loading && !error, UiGestureConsume::Tap);
    setDeclared(s_logHeaderRow, &s_logHeaderDeclared, !loading && !empty, UiGestureConsume::Tap);
    setDeclared(s_errorRetry, &s_retryDeclared, error, UiGestureConsume::Tap);
}

/* ---------- 几何 ---------- */
void placeRow(lv_obj_t *obj, int32_t xPx, int32_t yDu, int32_t widthPx, int32_t heightDu)
{
    lv_obj_set_pos(obj, xPx, UiBoard::px(yDu));
    lv_obj_set_size(obj, widthPx, UiBoard::px(heightDu));
}

void layoutTitleRow(int32_t contentX, int32_t contentW)
{
    lv_obj_set_pos(s_titleRow, contentX, 0);
    lv_obj_set_size(s_titleRow, contentW, wbPx(tok::Workbench::TitleRowHeight));

    const int32_t pillH = wbPx(tok::Workbench::StatusPillHeight);
    const int32_t dotPx = wbPx(tok::Workbench::StatusPillDot);
    const char *pillText = lv_label_get_text(s_pillText);
    const bool pillHasText = pillText != nullptr && pillText[0] != '\0';
    int32_t pillW = pillH;
    if (pillHasText) {
        pillW = 2 * wbPx(tok::Workbench::StatusPillPadX) + dotPx + wbPx(tok::Workbench::StatusPillDotGap) +
                measureText(pillText, UiFont::get(tok::Type::Caption, UiWeight::Medium));
    }
    lv_obj_set_size(s_pill, pillW, pillH);
    lv_obj_align(s_pill, LV_ALIGN_RIGHT_MID, 0, 0);
    lv_obj_set_size(s_pillDot, dotPx, dotPx);
    if (pillHasText) {
        const int32_t padX = wbPx(tok::Workbench::StatusPillPadX);
        lv_obj_align(s_pillDot, LV_ALIGN_LEFT_MID, padX, 0);
        lv_obj_align(s_pillText, LV_ALIGN_LEFT_MID, padX + dotPx + wbPx(tok::Workbench::StatusPillDotGap), 0);
        lv_obj_clear_flag(s_pillText, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_align(s_pillDot, LV_ALIGN_CENTER, 0, 0);
        lv_obj_add_flag(s_pillText, LV_OBJ_FLAG_HIDDEN);
    }

    lv_obj_set_pos(s_titleSkel, contentX, 0);
    lv_obj_set_size(s_titleSkel, contentW, wbPx(tok::Workbench::TitleRowHeight));
    lv_obj_set_pos(s_skelTitle, 0, (wbPx(tok::Workbench::TitleRowHeight) - wbPx(tok::Workbench::SkeletonTitleH)) / 2);
    lv_obj_align(s_skelPill, LV_ALIGN_RIGHT_MID, 0, 0);
}

void layoutBody(int32_t contentX, int32_t contentW, int32_t statusDu, bool animate)
{
    const int32_t lineDu = wbDu(tok::Workbench::StatusLineLineHeight);
    const int32_t topPx = UiBoard::px(wbDu(tok::Workbench::TitleRowHeight) + wbDu(tok::Workbench::StatusLineGapTop));
    /* 容器恒按 2 行算高度，1 行时只是留白，位移只落在进度条与下方卡片上 */
    const int32_t boxH =
        UiBoard::px(2 * lineDu + wbDu(tok::Workbench::ProgressGapTop) + wbDu(tok::Workbench::ProgressHeight));

    lv_obj_set_pos(s_bodyReal, contentX, topPx);
    lv_obj_set_size(s_bodyReal, contentW, boxH);
    lv_obj_set_pos(s_bodySkel, contentX, topPx);
    lv_obj_set_size(s_bodySkel, contentW, boxH);

    lv_obj_set_pos(s_statusLine, 0, 0);
    lv_obj_set_size(s_statusLine, contentW, UiBoard::px(statusDu));
    lv_obj_set_pos(s_statusWord, 0, 0);
    lv_obj_set_width(s_statusWord, contentW);
    lv_obj_set_pos(s_statusTask, 0, UiBoard::px(lineDu));
    lv_obj_set_width(s_statusTask, contentW);

    s_trackW = contentW;
    lv_obj_set_size(s_progressTrack, contentW, wbPx(tok::Workbench::ProgressHeight));
    lv_obj_set_height(s_progressFill, wbPx(tok::Workbench::ProgressHeight));
    placeY(s_progressTrack, UiBoard::px(statusDu + wbDu(tok::Workbench::ProgressGapTop)), animate);

    /* 骨架固定 2 行，与真实 2 行时零跳变 */
    lv_obj_set_pos(s_skelStatus1, 0, 0);
    lv_obj_set_pos(s_skelStatus2, 0, UiBoard::px(lineDu + wbDu(tok::Workbench::SkeletonStatusGap)));
    lv_obj_set_pos(s_skelProgress, 0, UiBoard::px(2 * lineDu + wbDu(tok::Workbench::ProgressGapTop)));
}

void layoutQuotaCard(int32_t contentX, int32_t contentW, int32_t yDu, int32_t extra, bool animate)
{
    const int32_t cardPadPx = wbPx(tok::Workbench::QuotaCardPad);
    const int32_t innerW = contentW - 2 * cardPadPx;
    const int32_t cardH = wbPx(tok::Workbench::QuotaCardBaseHeight) + UiBoard::px(extra);

    lv_obj_set_size(s_quotaCard, contentW, cardH);
    placeY(s_quotaCard, UiBoard::px(yDu), animate);
    lv_obj_set_x(s_quotaCard, contentX);

    const int32_t innerH = cardH - 2 * cardPadPx;
    lv_obj_set_pos(s_quotaReal, cardPadPx, cardPadPx);
    lv_obj_set_size(s_quotaReal, innerW, innerH);
    lv_obj_set_pos(s_quotaSkel, cardPadPx, cardPadPx);
    lv_obj_set_size(s_quotaSkel, innerW, innerH);

    const int32_t slots = wbDu(tok::Workbench::QuotaCardExtraSlots);
    const int32_t share = slots > 0 ? extra / slots : 0;
    const int32_t rest = slots > 0 ? extra % slots : 0;

    int32_t cyDu = 0;
    placeRow(s_quotaHeaderRow, 0, cyDu, innerW, wbDu(tok::Workbench::QuotaCardHeaderRow));
    cyDu += wbDu(tok::Workbench::QuotaCardHeaderRow) + wbDu(tok::Workbench::QuotaCardPercentGap) + share +
            (rest > 0 ? 1 : 0);

    placeRow(s_quotaPercentRow, 0, cyDu, innerW, wbDu(tok::Workbench::QuotaCardPercentRow));
    cyDu += wbDu(tok::Workbench::QuotaCardPercentRow) + wbDu(tok::Workbench::QuotaCardScaleGap) + share +
            (rest > 1 ? 1 : 0);

    placeRow(s_quotaScaleRow, 0, cyDu, innerW, wbDu(tok::Workbench::QuotaCardScaleRow));
    cyDu += wbDu(tok::Workbench::QuotaCardScaleRow) + wbDu(tok::Workbench::QuotaCardDetailGap) + share +
            (rest > 2 ? 1 : 0);

    placeRow(s_quotaDetailRow, 0, cyDu, innerW, wbDu(tok::Workbench::QuotaCardDetailRow));

    const int32_t segW = wbPx(tok::Workbench::QuotaCardScaleSegWidth);
    const int32_t segGap = wbPx(tok::Workbench::QuotaCardScaleSegGap);
    const int32_t segH = wbPx(tok::Workbench::QuotaCardScaleRow);
    for (std::size_t i = 0; i < kScaleSegs; ++i) {
        lv_obj_set_pos(s_quotaSeg[i], static_cast<int32_t>(i) * (segW + segGap), 0);
        lv_obj_set_size(s_quotaSeg[i], segW, segH);
    }

    /* 骨架四行：行位与真实元素一一对应，含 extra 的余数分配 */
    int32_t syDu = 0;
    lv_obj_set_pos(s_skelQuota[0], 0, UiBoard::px(syDu));
    syDu += wbDu(tok::Workbench::QuotaCardHeaderRow) + wbDu(tok::Workbench::QuotaCardPercentGap) + share +
            (rest > 0 ? 1 : 0);
    lv_obj_set_pos(s_skelQuota[1], 0, UiBoard::px(syDu));
    syDu += wbDu(tok::Workbench::QuotaCardPercentRow) + wbDu(tok::Workbench::QuotaCardScaleGap) + share +
            (rest > 1 ? 1 : 0);
    lv_obj_set_pos(s_skelQuota[2], 0, UiBoard::px(syDu));
    syDu += wbDu(tok::Workbench::QuotaCardScaleRow) + wbDu(tok::Workbench::QuotaCardDetailGap) + share +
            (rest > 2 ? 1 : 0);
    lv_obj_set_pos(s_skelQuota[3], 0, UiBoard::px(syDu));
}

void layoutLogCard(int32_t contentX, int32_t contentW, int32_t yDu, int32_t rows, bool animate)
{
    const WorkbenchVm &vm = workbenchVm();
    const int32_t rowStepDu = wbDu(tok::Workbench::LogCardRowHeight) + wbDu(tok::Workbench::LogCardRowGap);
    const int32_t cardH = wbPx(tok::Workbench::LogCardBaseHeight) + UiBoard::px(rowStepDu * rows);

    lv_obj_set_size(s_logCard, contentW, cardH);
    placeY(s_logCard, UiBoard::px(yDu), animate);
    lv_obj_set_x(s_logCard, contentX);

    const int32_t logPadPx = wbPx(tok::Workbench::LogCardPad);
    const int32_t innerW = contentW - 2 * logPadPx;
    const int32_t innerH = cardH - 2 * logPadPx;
    lv_obj_set_pos(s_logReal, logPadPx, logPadPx);
    lv_obj_set_size(s_logReal, innerW, innerH);
    lv_obj_set_pos(s_logSkel, logPadPx, logPadPx);
    lv_obj_set_size(s_logSkel, innerW, innerH);
    lv_obj_set_pos(s_logEmpty, 0, 0);
    lv_obj_set_size(s_logEmpty, contentW, cardH);

    placeRow(s_logHeaderRow, 0, 0, innerW, wbDu(tok::Workbench::LogCardHeaderRow));
    lv_obj_set_pos(s_skelLogHeader, 0, 0);

    const int32_t iconW = wbPx(tok::Workbench::LogCardIcon);
    const int32_t iconGap = wbPx(tok::Workbench::LogCardIconGap);
    const int32_t timeGap = wbPx(tok::Workbench::LogCardTimeGap);
    const int32_t timeMinW = wbPx(tok::Workbench::LogCardTimeMinWidth);
    const int32_t skelTimeW = wbPx(tok::Workbench::SkeletonLogTimeW);
    const int32_t rowH = wbPx(tok::Workbench::LogCardRowHeight);

    int32_t ryDu = wbDu(tok::Workbench::LogCardHeaderRow) + wbDu(tok::Workbench::LogCardRowsGapTop);
    /* 骨架 / 空态 / 错误态下日志行不可点：隐藏对象的注册表项会被几何兜底命中 */
    const bool logInteractive = vm.pageState == WorkbenchPageState::Normal && vm.logCount > 0;
    for (std::size_t i = 0; i < kLogRows; ++i) {
        const bool shown = static_cast<int32_t>(i) < rows;
        lv_obj_t *row = s_logRow[i];
        lv_obj_t *skelRow = s_skelLogRow[i];
        const bool hasEntry = static_cast<int32_t>(i) < vm.logCount;
        declareRow(i, shown && hasEntry && logInteractive);
        if (!shown) {
            /* 隐藏行也要落几何：lv_obj_create + remove_style_all 的默认尺寸是 130x130，
               不摆正的话对象树里会留下一堆 130x130 的方块，排查问题时极具误导性 */
            placeRow(row, 0, ryDu, innerW, wbDu(tok::Workbench::LogCardRowHeight));
            placeRow(skelRow, 0, ryDu, innerW, wbDu(tok::Workbench::LogCardRowHeight));
            lv_obj_add_flag(row, LV_OBJ_FLAG_HIDDEN);
            lv_obj_add_flag(skelRow, LV_OBJ_FLAG_HIDDEN);
            continue;
        }

        placeRow(row, 0, ryDu, innerW, wbDu(tok::Workbench::LogCardRowHeight));
        placeRow(skelRow, 0, ryDu, innerW, wbDu(tok::Workbench::LogCardRowHeight));
        ryDu += rowStepDu;
        lv_obj_clear_flag(row, LV_OBJ_FLAG_HIDDEN);
        lv_obj_clear_flag(skelRow, LV_OBJ_FLAG_HIDDEN);

        /* 骨架行：图标块 + 文字条 + 时间块，条高与真实元素一致 */
        const int32_t skelIconPx = wbPx(tok::Workbench::SkeletonLogIcon);
        lv_obj_set_pos(s_skelLogIcon[i], 0, (rowH - skelIconPx) / 2);
        const int32_t skelTextW = innerW - iconW - iconGap - timeGap - skelTimeW;
        lv_obj_set_pos(s_skelLogText[i], iconW + iconGap, (rowH - skelIconPx) / 2);
        lv_obj_set_width(s_skelLogText[i], skelTextW > 0 ? skelTextW : 0);
        lv_obj_align(s_skelLogTime[i], LV_ALIGN_RIGHT_MID, 0, 0);

        if (!hasEntry) {
            lv_obj_add_flag(s_logIcon[i], LV_OBJ_FLAG_HIDDEN);
            lv_obj_add_flag(s_logText[i], LV_OBJ_FLAG_HIDDEN);
            lv_obj_add_flag(s_logTime[i], LV_OBJ_FLAG_HIDDEN);
            continue;
        }
        lv_obj_clear_flag(s_logIcon[i], LV_OBJ_FLAG_HIDDEN);
        lv_obj_clear_flag(s_logText[i], LV_OBJ_FLAG_HIDDEN);
        lv_obj_clear_flag(s_logTime[i], LV_OBJ_FLAG_HIDDEN);

        const int32_t timeW =
            clampInt(measureText(vm.logs[i].time, UiFont::get(tok::Type::Caption)), timeMinW, innerW);
        lv_obj_set_width(s_logTime[i], timeW);
        lv_obj_align(s_logTime[i], LV_ALIGN_RIGHT_MID, 0, 0);

        const int32_t textW = innerW - iconW - iconGap - timeGap - timeW;
        lv_obj_set_width(s_logText[i], textW > 0 ? textW : 0);
        lv_obj_align(s_logText[i], LV_ALIGN_LEFT_MID, iconW + iconGap, 0);
    }

    /* 空态：48du 图标 + 12du + 20du 文案，整体垂直居中于槽位 */
    const int32_t iconPx = wbPx(tok::Workbench::EmptyStateIcon);
    const int32_t gapPx = wbPx(tok::Workbench::EmptyStateGap);
    const int32_t textH = wbPx(tok::Workbench::EmptyStateTextH);
    const int32_t blockH = iconPx + gapPx + textH;
    int32_t ey = (cardH - blockH) / 2;
    lv_obj_set_pos(s_emptyIcon, (contentW - iconPx) / 2, ey);
    ey += iconPx + gapPx;
    lv_obj_set_pos(s_emptyText, 0, ey);
    lv_obj_set_width(s_emptyText, contentW);
}

void layoutError(int32_t contentX, int32_t contentW, int32_t infoDu)
{
    const int32_t topDu = wbDu(tok::Workbench::TitleRowHeight) + ui::size(tok::Size::LayoutSectionGap);
    const int32_t regionTopPx = UiBoard::px(topDu);
    const int32_t regionHPx = UiBoard::px(infoDu - topDu);

    const int32_t iconPx = wbPx(tok::Workbench::ErrorStateIcon);
    const int32_t gapPx = wbPx(tok::Workbench::ErrorStateGap);
    const int32_t titleH = lv_font_get_line_height(UiFont::get(tok::Type::Body, UiWeight::Medium));
    const int32_t reasonH = lv_font_get_line_height(UiFont::get(tok::Type::Caption, UiWeight::Regular));
    const int32_t retryW = wbPx(tok::Workbench::ErrorStateRetryW);
    const int32_t retryH = wbPx(tok::Workbench::ErrorStateRetryH);
    const int32_t blockH = iconPx + gapPx + titleH + reasonH + gapPx + retryH;

    lv_obj_set_pos(s_errorBox, contentX, regionTopPx);
    lv_obj_set_size(s_errorBox, contentW, regionHPx);

    int32_t y = (regionHPx - blockH) / 2;
    lv_obj_set_pos(s_errorIcon, (contentW - iconPx) / 2, y);
    y += iconPx + gapPx;
    lv_obj_set_pos(s_errorTitle, 0, y);
    lv_obj_set_width(s_errorTitle, contentW);
    y += titleH;
    lv_obj_set_pos(s_errorReason, 0, y);
    lv_obj_set_width(s_errorReason, contentW);
    y += reasonH + gapPx;
    lv_obj_set_pos(s_errorRetry, (contentW - retryW) / 2, y);
    lv_obj_set_size(s_errorRetry, retryW, retryH);
}

void layoutOpArea(const UiPageFrame &frame, int32_t contentX, int32_t contentW)
{
    const WorkbenchVm &vm = workbenchVm();
    const int32_t opTop = frame.h - UiBoard::px(frame.opHeightDu);

    /* 快捷指令网格：2 列，空槽位保留 */
    const int32_t cols = wbDu(tok::Workbench::CommandTileCols);
    const int32_t count = clampInt(vm.commandCount, 0, wbDu(tok::Workbench::CommandTileMaxCount));
    const int32_t gridRows = cols > 0 ? (count + cols - 1) / cols : 0;
    const int32_t tileW = wbPx(tok::Workbench::CommandTileWidth);
    const int32_t tileH = wbPx(tok::Workbench::CommandTileHeight);
    const int32_t colGap = wbPx(tok::Workbench::CommandTileColGap);
    const int32_t rowGap = wbPx(tok::Workbench::CommandTileRowGap);
    const int32_t gridTop = opTop + wbPx(tok::Workbench::OpAreaPadTop);

    for (std::size_t i = 0; i < kTiles; ++i) {
        const int32_t row = static_cast<int32_t>(i) / (cols > 0 ? cols : 1);
        const int32_t col = static_cast<int32_t>(i) % (cols > 0 ? cols : 1);
        if (row >= gridRows) {
            lv_obj_add_flag(s_tile[i], LV_OBJ_FLAG_HIDDEN);
            declareTile(i, false, false);
            continue;
        }

        lv_obj_set_pos(s_tile[i], contentX + col * (tileW + colGap), gridTop + row * (tileH + rowGap));
        lv_obj_set_size(s_tile[i], tileW, tileH);
        lv_obj_clear_flag(s_tile[i], LV_OBJ_FLAG_HIDDEN);
        declareTile(i, true, !s_tileEmpty[i]);
    }

    /* 语音提示行夹在网格与语音键之间，语音键贴操作区底边 */
    const int32_t voiceD = wbPx(tok::Workbench::VoiceButtonDiameter);
    const int32_t hintH = wbPx(tok::Workbench::VoiceHintHeight);

    lv_obj_set_pos(s_voiceHintRow, contentX, frame.h - voiceD - hintH);
    lv_obj_set_size(s_voiceHintRow, contentW, hintH);
    lv_obj_set_width(s_voiceHint, contentW);
    lv_obj_align(s_voiceHint, LV_ALIGN_CENTER, 0, 0);

    const int32_t buttonX = contentX + (contentW - voiceD) / 2;
    const int32_t buttonY = frame.h - voiceD;
    lv_obj_set_pos(s_voiceButton, buttonX, buttonY);
    lv_obj_set_size(s_voiceButton, voiceD, voiceD);

    /* 两个环以语音键圆心为准，尺寸按最大半径留足 */
    const int32_t centerX = buttonX + voiceD / 2;
    const int32_t centerY = buttonY + voiceD / 2;
    const int32_t ringSize = 2 * (wbPx(tok::Workbench::VoiceRingRadius) + wbPx(tok::Workbench::VoiceRingLineWidth));
    lv_obj_set_size(s_voiceRing, ringSize, ringSize);
    lv_obj_set_pos(s_voiceRing, centerX - ringSize / 2, centerY - ringSize / 2);

    const int32_t waveSize =
        2 * (wbPx(tok::Workbench::VoiceWaveRadiusMax) + wbPx(tok::Workbench::VoiceWaveLineWidth));
    lv_obj_set_size(s_voiceWave, waveSize, waveSize);
    lv_obj_set_pos(s_voiceWave, centerX - waveSize / 2, centerY - waveSize / 2);
}

}  // namespace

/* ---------- 对外接口 ---------- */
/* 页面重建（视口模拟切板型）时先把上一轮的动画与定时器收干净 */
void stopAll()
{
    for (std::size_t i = 0; i < kGrpCount; ++i) {
        lv_anim_delete(&s_groupOpa[i], groupOpaStep);
    }
    lv_anim_delete(&s_cardOpa, cardOpaStep);
    lv_anim_delete(&s_logCardBg, logCardBgStep);
    lv_anim_delete(&s_pillMix, pillColorStep);
    lv_anim_delete(&s_pillPulse, pillPulseStep);
    lv_anim_delete(&s_quotaMix, quotaColorStep);
    lv_anim_delete(&s_progressW, progressWStep);
    lv_anim_delete(&s_progressSlide, progressSlideStep);
    lv_anim_delete(&s_ringOpa, ringOpaStep);
    lv_anim_delete(&s_ringAngle, ringAngleStep);
    lv_anim_delete(&s_waveOpa, waveOpaStep);
    lv_anim_delete(&s_skelBreath, skelBreathStep);
    lv_anim_delete(&s_voiceScale, voiceScaleStep);
    for (std::size_t i = 0; i < kTiles; ++i) {
        lv_anim_delete(&s_tileScale[i], tileScaleStep);
    }
    if (s_waveTimer != nullptr) {
        lv_timer_delete(s_waveTimer);
        s_waveTimer = nullptr;
    }
}

void build(lv_obj_t *root)
{
    stopAll();
    s_root = root;
    s_skelBarCount = 0;
    s_pillInit = false;
    s_quotaInit = false;
    s_quotaTier = 0;
    s_lastMode = -1;
    s_lastStatusDu = -1;
    s_iconDu = -1;
    s_voiceIconId = UiIconId::Count;
    s_voiceIconScale = 1000;
    s_progressW = 0;
    s_cardOpa = 255;
    s_logCardBg = 255;
    s_ringOpa = 0;
    s_waveOpa = 0;
    s_ringAngle = 0;
    s_ringIndeterminate = false;
    s_voiceScale = 1000;
    s_voiceCancelPermille = 0;
    s_voiceCancelHint = false;
    s_voiceCancelArmed = false;

    buildTitleRow(root);
    buildBody(root);
    buildQuotaCard(root);
    buildLogCard(root);
    buildError(root);
    buildTiles(root);
    buildVoice(root);

    s_groupObj[kGrpTitleReal] = s_titleRow;
    s_groupObj[kGrpTitleSkel] = s_titleSkel;
    s_groupObj[kGrpBodyReal] = s_bodyReal;
    s_groupObj[kGrpBodySkel] = s_bodySkel;
    s_groupObj[kGrpQuotaReal] = s_quotaReal;
    s_groupObj[kGrpQuotaSkel] = s_quotaSkel;
    s_groupObj[kGrpLogReal] = s_logReal;
    s_groupObj[kGrpLogSkel] = s_logSkel;
    s_groupObj[kGrpLogEmpty] = s_logEmpty;
    s_groupObj[kGrpError] = s_errorBox;

    for (std::size_t i = 0; i < kGrpCount; ++i) {
        s_groupOpa[i] = 0;
        s_groupWant[i] = false;
        s_groupLive[i] = false;
        lv_obj_add_flag(s_groupObj[i], LV_OBJ_FLAG_HIDDEN);
    }

    s_waveRadiusDu = wbDu(tok::Workbench::VoiceWaveRadius);
    s_waveTimer = lv_timer_create(onWaveTimer, wbDu(tok::Workbench::VoiceWaveSampleMs), nullptr);

    /* 语音键在任何状态下都必须可点（S4 §5.1）；手势全部走跟手回调 */
    UiGesture::declare(s_voiceButton, UiGestureConsume::All);
    UiGesture::setTouchHandler(s_voiceButton, onVoiceTouch, nullptr);

    refresh();
}

void refresh()
{
    if (s_root == nullptr) {
        return;
    }
    const WorkbenchVm &vm = workbenchVm();

    const int32_t mode = static_cast<int32_t>(UiTheme::mode());
    if (mode != s_lastMode) {
        s_lastMode = mode;
        applyTheme();
        applyLogCardBg();
    }

    applyAgentState(vm);
    applyQuota(vm);
    applyLogs(vm);
    applyTiles(vm);
    applyVoice(vm);
    applyPageState(vm);
    applyGestures(vm);

    /* 图标字号跟随板型；板型没变时不重复设置 */
    const int32_t du = UiBoard::duX100();
    if (du != s_iconDu) {
        s_iconDu = du;
        for (std::size_t i = 0; i < kLogRows; ++i) {
            /* 图标按事件类型取，applyLogs 里跟内容一起刷；这里只跟板型 */
            UiIcon::apply(s_logIcon[i], i < vm.logCount ? vm.logs[i].icon : UiIconId::Info,
                          wbDu(tok::Workbench::LogCardIcon));
        }
        UiIcon::apply(s_emptyIcon, UiIconId::EmptyBox, wbDu(tok::Workbench::EmptyStateIcon));
        UiIcon::apply(s_errorIcon, UiIconId::Error, wbDu(tok::Workbench::ErrorStateIcon));
    }
}

void layout(const UiPageFrame &frame)
{
    if (s_root == nullptr) {
        return;
    }
    const WorkbenchVm &vm = workbenchVm();

    const int32_t contentX = frame.insetLeft;
    const int32_t contentW = frame.w - frame.insetLeft - frame.insetRight;
    const int32_t infoDu = frame.infoHeightDu;
    const int32_t statusDu = statusHeightDu();

    const int32_t baseDu = ui::workbench(tok::Workbench::TitleRowHeight) +
                           ui::workbench(tok::Workbench::StatusLineGapTop) +
                           ui::workbench(tok::Workbench::ProgressGapTop) +
                           ui::workbench(tok::Workbench::ProgressHeight) +
                           ui::workbench(tok::Workbench::QuotaCardGapTop) +
                           ui::workbench(tok::Workbench::QuotaCardBaseHeight) +
                           ui::workbench(tok::Workbench::LogCardGapTop) +
                           ui::workbench(tok::Workbench::LogCardBaseHeight);
    const int32_t rowStepDu = ui::workbench(tok::Workbench::LogCardRowHeight) +
                              ui::workbench(tok::Workbench::LogCardRowGap);

    /* 弹性（S3 §4.1）：n 由信息区高度决定，extra 只做 ≤ 48du 微调 */
    const int32_t rows =
        clampInt((infoDu - baseDu - statusDu) / rowStepDu, 0, ui::workbench(tok::Workbench::LogCardRowsMax));
    const int32_t extra =
        clampInt(infoDu - (baseDu + statusDu + rowStepDu * rows) - ui::size(tok::Size::LayoutSectionGap), 0,
                 ui::workbench(tok::Workbench::QuotaCardExtraMax));

    const bool animate = s_lastStatusDu >= 0 && s_lastStatusDu != statusDu;
    s_lastStatusDu = statusDu;

    layoutTitleRow(contentX, contentW);
    layoutBody(contentX, contentW, statusDu, animate);

    int32_t yDu = ui::workbench(tok::Workbench::TitleRowHeight) + ui::workbench(tok::Workbench::StatusLineGapTop) +
                  statusDu + ui::workbench(tok::Workbench::ProgressGapTop) +
                  ui::workbench(tok::Workbench::ProgressHeight) + ui::workbench(tok::Workbench::QuotaCardGapTop);
    layoutQuotaCard(contentX, contentW, yDu, extra, animate);
    yDu += ui::workbench(tok::Workbench::QuotaCardBaseHeight) + extra + ui::workbench(tok::Workbench::LogCardGapTop);
    layoutLogCard(contentX, contentW, yDu, rows, animate);

    layoutError(contentX, contentW, infoDu);
    layoutOpArea(frame, contentX, contentW);

    /* 进度条填充：执行态才有；确定进度 300ms 变化，不确定进度 24du 块循环滑动 */
    const bool executing = vm.agentState == WorkbenchAgentState::Executing;
    const int32_t permille = executing ? vm.progressPermille : 0;
    if (permille < 0) {
        const int32_t blockW = wbPx(tok::Workbench::ProgressBlockWidth);
        lv_obj_set_width(s_progressFill, blockW);
        lv_obj_clear_flag(s_progressFill, LV_OBJ_FLAG_HIDDEN);
        if (lv_anim_get(&s_progressSlide, progressSlideStep) == nullptr) {
            lv_anim_t anim;
            lv_anim_init(&anim);
            lv_anim_set_var(&anim, &s_progressSlide);
            lv_anim_set_exec_cb(&anim, progressSlideStep);
            lv_anim_set_values(&anim, 0, 1000);
            lv_anim_set_duration(&anim, ui::motion(tok::Motion::LoopSkeleton));
            lv_anim_set_path_cb(&anim, lv_anim_path_ease_in_out);
            lv_anim_set_repeat_count(&anim, LV_ANIM_REPEAT_INFINITE);
            lv_anim_start(&anim);
        }
    } else {
        lv_anim_delete(&s_progressSlide, progressSlideStep);
        s_progressSlide = 0;
        lv_obj_set_x(s_progressFill, 0);

        const int32_t targetW = permille > 0 ? clampInt(contentW * permille / 1000, 0, contentW) : 0;
        if (targetW != s_progressW) {
            lv_anim_delete(&s_progressW, progressWStep);
            lv_anim_t anim;
            lv_anim_init(&anim);
            lv_anim_set_var(&anim, &s_progressW);
            lv_anim_set_exec_cb(&anim, progressWStep);
            lv_anim_set_values(&anim, s_progressW, targetW);
            lv_anim_set_duration(&anim, ui::motion(tok::Motion::DurationStandard));
            lv_anim_set_path_cb(&anim, lv_anim_path_ease_out);
            lv_anim_start(&anim);
        } else if (lv_anim_get(&s_progressW, progressWStep) == nullptr) {
            lv_obj_set_width(s_progressFill, targetW);
        }
        if (targetW > 0) {
            lv_obj_clear_flag(s_progressFill, LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_add_flag(s_progressFill, LV_OBJ_FLAG_HIDDEN);
        }
    }
}

void setRetryHandler(UiActionCb cb, void *user)
{
    s_retryCb = cb;
    s_retryUser = user;
}

void setActionHandler(ActionCb cb, void *user)
{
    s_actionCb = cb;
    s_actionUser = user;
}

}  // namespace workbench
