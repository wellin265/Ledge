/*
 * 正在播放视图（S6 · 布局 + S7 · 状态）。
 * 几何按 S6 §3–§5，状态表现与切换动效按 S7 §2–§10。
 * 视图不持有业务状态：全部从 playing_vm 读，写回由 page_playing 控制器负责。
 */
#include "playing_view.hpp"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <initializer_list>

#include "esp_log.h"
#include "playing_vm.hpp"
#include "ui_board.hpp"
#include "ui_font.hpp"
#include "ui_icon.hpp"
#include "ui_overlay.hpp"
#include "ui_press.hpp"
#include "ui_theme.hpp"
#include "ui_tokens.hpp"

namespace playing {
namespace {

constexpr std::size_t kLyricLines = PlayingVm::kMaxLyricLines;
constexpr std::size_t kQueueItems = PlayingVm::kMaxQueueItems;
constexpr std::size_t kQueueRows =
    static_cast<std::size_t>(tok::kPlaying[static_cast<std::size_t>(tok::Playing::QueueMaxRows)]);
constexpr std::size_t kLyricSkelBars = tok::kPlayingLyricSkeletonLinesCount;

static_assert(kQueueRows <= kQueueItems, "queue.maxRows 超过视图模型队列容量");

/* 骨架条总数：封面 1 + 曲目名 2 + 来源 1 + 歌词 3 */
constexpr std::size_t kMaxSkelBars = 4 + kLyricSkelBars;

/* ---------- 分组：四态只替换信息区，槽位内三选一（S7 §7.1） ---------- */
enum Group : std::size_t {
    kGrpInfoReal = 0,
    kGrpInfoSkel,
    kGrpStateEmpty,
    kGrpStateError,
    kGrpLyricReal,
    kGrpLyricSkel,
    kGrpLyricEmpty,
    kGrpQueue,
    kGrpCount
};

constexpr uint32_t kMaskInfo = (1U << kGrpInfoReal) | (1U << kGrpInfoSkel) | (1U << kGrpStateEmpty) |
                               (1U << kGrpStateError);
constexpr uint32_t kMaskSlot =
    (1U << kGrpLyricReal) | (1U << kGrpLyricSkel) | (1U << kGrpLyricEmpty) | (1U << kGrpQueue);

/* ---------- 对象 ---------- */
lv_obj_t *s_root = nullptr;

/* 信息区 */
lv_obj_t *s_infoGroup = nullptr;
lv_obj_t *s_cover = nullptr;
lv_obj_t *s_coverBadge = nullptr;
lv_obj_t *s_coverBadgeText = nullptr;
lv_obj_t *s_title = nullptr;
lv_obj_t *s_source = nullptr;

lv_obj_t *s_infoSkel = nullptr;
lv_obj_t *s_skelCover = nullptr;
lv_obj_t *s_skelTitle1 = nullptr;
lv_obj_t *s_skelTitle2 = nullptr;
lv_obj_t *s_skelSource = nullptr;

/* 空态 / 错误态共用一套骨架，只有图标、文案、按钮宽度不同（S7 §7.3 / §7.4） */
struct StateBlock {
    lv_obj_t *group = nullptr;
    lv_obj_t *icon = nullptr;
    lv_obj_t *main = nullptr;
    lv_obj_t *sub = nullptr;
    lv_obj_t *button = nullptr;
    lv_obj_t *buttonLabel = nullptr;
};
constexpr std::size_t kStateBlocks = 2;
StateBlock s_state[kStateBlocks];

/* 槽位 */
lv_obj_t *s_slot = nullptr;

lv_obj_t *s_lyricView = nullptr;
lv_obj_t *s_lyricLine[kLyricLines] = {};
lv_obj_t *s_lyricFadeTop = nullptr;
lv_obj_t *s_lyricFadeBottom = nullptr;
lv_obj_t *s_lyricSkel = nullptr;
lv_obj_t *s_lyricSkelBar[kLyricSkelBars] = {};
lv_obj_t *s_lyricEmpty = nullptr;
lv_obj_t *s_lyricEmptyIcon = nullptr;
lv_obj_t *s_lyricEmptyMain = nullptr;
lv_obj_t *s_lyricEmptySub = nullptr;
lv_obj_t *s_lyricHint = nullptr;
lv_obj_t *s_lyricHintText = nullptr;

lv_obj_t *s_queueView = nullptr;
lv_obj_t *s_queueHeaderLeft = nullptr;
lv_obj_t *s_queueHeaderRight = nullptr;
lv_obj_t *s_queueRow[kQueueRows] = {};
lv_obj_t *s_queueBar[kQueueRows] = {};
lv_obj_t *s_queueThumb[kQueueRows] = {};
lv_obj_t *s_queueTitle[kQueueRows] = {};
lv_obj_t *s_queueSubtitle[kQueueRows] = {};
lv_obj_t *s_queueDuration[kQueueRows] = {};
lv_obj_t *s_queueTail = nullptr;

/* 队列行底色缓存：-1 = 未知。renderContent 每 50ms 跑一次，
   只有「期望状态变了」或「该行不在按压中」才写 bg_opa，
   否则会把 playing_input 的 100ms 按压动画盖掉（两者抢同一个属性）。 */
int8_t s_queueRowBg[kQueueRows] = {};
lv_obj_t *s_pressedRow = nullptr;

/* 操作区 */
lv_obj_t *s_op = nullptr;
lv_obj_t *s_progressHit = nullptr;
lv_obj_t *s_progressTrack = nullptr;
lv_obj_t *s_progressBuffer = nullptr;
lv_obj_t *s_progressFill = nullptr;
lv_obj_t *s_progressHandle = nullptr;
lv_obj_t *s_progressRing = nullptr;
lv_obj_t *s_timeElapsed = nullptr;
lv_obj_t *s_timeDuration = nullptr;
lv_obj_t *s_prevButton = nullptr;
lv_obj_t *s_prevIcon = nullptr;
lv_obj_t *s_playButton = nullptr;
lv_obj_t *s_playIcon = nullptr;
UiIconId s_playIconId = UiIconId::Play;
lv_obj_t *s_playRing = nullptr;
lv_obj_t *s_nextButton = nullptr;
lv_obj_t *s_nextIcon = nullptr;
lv_obj_t *s_speakerButton = nullptr;
lv_obj_t *s_speakerIcon = nullptr;
lv_obj_t *s_lyricButton = nullptr;
lv_obj_t *s_lyricButtonIcon = nullptr;

/* 骨架条登记：呼吸动效统一改它们的 bg_opa，整页同相位 */
lv_obj_t *s_skelBars[kMaxSkelBars] = {};
std::size_t s_skelBarCount = 0;

/* 音量 Sheet 内容（S7 §6.1） */
lv_obj_t *s_volTrack = nullptr;
lv_obj_t *s_volFill = nullptr;
lv_obj_t *s_volHandle = nullptr;
lv_obj_t *s_volPercent = nullptr;
lv_obj_t *s_volIcon = nullptr;
/* 音量滑块柄 16du ↔ 20du，100ms linear（S8 §9.2 / §13） */
int32_t s_volHandleMix = 0;

/* ---------- 状态缓存 ---------- */
int32_t s_lastMode = -1;
int32_t s_iconDu = -1;
int32_t s_bufferPermille = 0;
int32_t s_lastInfoDu = 0;

int32_t s_lastQueueIndex = -1;
int32_t s_lastViewMode = -1;
int32_t s_lastPageState = -1;
int32_t s_lastLyricStatus = -1;
int32_t s_lastOffline = -1;
int32_t s_lastLyricCount = -1;
int32_t s_lastPlayerState = -1;
int32_t s_lastManualSeconds = -1;
int32_t s_lastHintVisible = -1;

/* 分组不透明度 */
lv_obj_t *s_groupObj[kGrpCount] = {};
int32_t s_groupOpa[kGrpCount] = {};
bool s_groupWant[kGrpCount] = {};

/* 交叉淡入：淡出 → 落新内容 → 淡入 */
int32_t s_fadeOpa = 255;
uint32_t s_fadeMask = 0;
bool s_crossfading = false;

/* 歌词三档着色 */
int32_t s_lyricTier[kLyricLines] = {};
int32_t s_lyricMix[kLyricLines] = {};
uint32_t s_lyricFromArgb[kLyricLines] = {};
uint32_t s_lyricToArgb[kLyricLines] = {};
/* layoutLyric 上次落到 LVGL 上的几何：没变就不重写，
   否则拖动期间每个 tick 都会让 WRAP 标签重新折行 */
int32_t s_lyricLineW[kLyricLines] = {};
int32_t s_lyricLineH[kLyricLines] = {};
int32_t s_lyricLineY[kLyricLines] = {};
int32_t s_lyricLineSpace[kLyricLines] = {};

/* 播放键 */
int32_t s_playIconOpa = 255;
bool s_playIconAnimating = false;
int32_t s_playScale = 1000;
int32_t s_playRingOpa = 0;
int32_t s_playRingAngle = 0;

/* 结构变化后需要重排：layout() 只在骨架变化时由框架调用，控制器按需补调 */
bool s_layoutDirty = true;
/* 刚切进队列态：当前条目要 300ms 滚到可视区顶部（S7 §5.4） */
bool s_enterQueuePending = false;
/* 刚切回歌词态：交叉淡入结束后再 300ms 回归当前句居中（S7 §3） */
bool s_centerPending = false;

/* 进度条 */
int32_t s_trackW = 0;
int32_t s_fillPermille = 0;
int32_t s_handleCenterPx = 0;
bool s_fillAnimating = false;
int32_t s_handleRingOpa = 0;
int32_t s_handleRingAngle = 0;

/* 手动滚动提示条 */
int32_t s_hintOpa = 0;

/* 歌词 / 队列滚动回归 */
int32_t s_lyricScrollY = 0;
int32_t s_queueScrollY = 0;
/* 自己的滚动与用户滚动都会发 SCROLL_BEGIN / SCROLL_END，靠这个标记区分 */
bool s_programmaticScroll = false;
/* 用户手指正按着歌词 / 队列区拖动：期间 layout() 不得把容器往当前句中心拉 */
bool s_userScrolling = false;

/* 进度条拖拽预览（S8 §5）：跟手期间填充 / 时间行 / 当前句跟手指走，音频不暂停 */
bool s_dragging = false;
int32_t s_dragPermille = 0;
/* 拖拽柄直径：12du ↔ 16du 跟手放大（S8 §5.1） */
int32_t s_handlePx = 0;

/* 侧键回弹（S8 §4.2 / §4.3） */
int32_t s_prevScale = 1000;
int32_t s_nextScale = 1000;

/* 骨架呼吸 */
int32_t s_skelBreath = 0;

/* ---------- 小工具 ---------- */
int32_t plDu(tok::Playing id)
{
    return ui::playing(id);
}

int32_t plPx(tok::Playing id)
{
    return UiBoard::px(ui::playing(id));
}

int32_t szDu(tok::Size id)
{
    return ui::size(id);
}

int32_t szPx(tok::Size id)
{
    return UiBoard::px(ui::size(id));
}

int32_t clampInt(int32_t value, int32_t lo, int32_t hi)
{
    return value < lo ? lo : (value > hi ? hi : value);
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

/* 单行文本：高度锁成一行，超出按省略号收尾（S1 §4.4 禁止半字裁切） */
lv_obj_t *makeLine(lv_obj_t *parent, tok::Type level, UiWeight weight, tok::Color color)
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

/* 换行文本：行距由 layout() 按「行步进 = 行高 + 行间距」设成 pitch − 行高 */
lv_obj_t *makeBlock(lv_obj_t *parent, tok::Type level, UiWeight weight, tok::Color color)
{
    lv_obj_t *label = makeLine(parent, level, weight, color);
    lv_label_set_long_mode(label, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
    return label;
}

lv_obj_t *makeIcon(lv_obj_t *parent, UiIconId id, int32_t sizeDu)
{
    const int32_t sizePx = UiBoard::px(sizeDu);
    lv_obj_t *icon = lv_image_create(parent);
    lv_obj_set_style_pad_all(icon, 0, LV_PART_MAIN);
    lv_obj_set_size(icon, sizePx, sizePx);
    UiIcon::apply(icon, id, sizeDu);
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

/* 文本没变就不重设，避免动画期间反复重排 */
bool setText(lv_obj_t *label, const char *text)
{
    const char *current = lv_label_get_text(label);
    if (current != nullptr && std::strcmp(current, text) == 0) {
        return false;
    }
    lv_label_set_text(label, text);
    return true;
}

int32_t measureText(const char *text, const lv_font_t *font)
{
    lv_point_t size{};
    lv_text_get_size(&size, text, font, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    return size.x;
}

/* 按 maxWidthPx 折行后的行数；lineSpacePx 把行距摆成 pitch = 行高 + lineSpacePx */
int32_t wrapLines(const char *text, const lv_font_t *font, int32_t lineSpacePx, int32_t maxWidthPx)
{
    if (text == nullptr || text[0] == '\0') {
        return 1;
    }
    lv_point_t size{};
    lv_text_get_size(&size, text, font, 0, lineSpacePx, maxWidthPx, LV_TEXT_FLAG_NONE);
    const int32_t pitch = lv_font_get_line_height(font) + lineSpacePx;
    if (pitch <= 0) {
        return 1;
    }
    return (size.y + lineSpacePx + pitch - 1) / pitch;
}

/* 时间格式 mm:ss；≥ 1 小时用 h:mm:ss（S6 §5.2） */
void formatTime(int32_t ms, char *out, std::size_t outSize)
{
    const int32_t total = ms > 0 ? ms / 1000 : 0;
    const int32_t h = total / 3600;
    const int32_t m = (total % 3600) / 60;
    const int32_t s = total % 60;
    if (h > 0) {
        std::snprintf(out, outSize, "%d:%02d:%02d", static_cast<int>(h), static_cast<int>(m), static_cast<int>(s));
    } else {
        std::snprintf(out, outSize, "%02d:%02d", static_cast<int>(m), static_cast<int>(s));
    }
}

int32_t ratioPermille(int32_t value, int32_t total)
{
    if (total <= 0) {
        return 0;
    }
    return clampInt(value * 1000 / total, 0, 1000);
}

void setVisible(lv_obj_t *obj, bool visible)
{
    if (visible) {
        lv_obj_clear_flag(obj, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(obj, LV_OBJ_FLAG_HIDDEN);
    }
}

/* 上下渐隐蒙版：bg.base → 透明，方向由 fromTop 决定（S6 §3.4） */
void applyFade(lv_obj_t *mask, bool fromTop)
{
    const lv_color_t base = UiTheme::color(tok::Color::BgBase);
    lv_obj_set_style_bg_color(mask, base, LV_PART_MAIN);
    lv_obj_set_style_bg_grad_color(mask, base, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(mask, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_bg_grad_dir(mask, LV_GRAD_DIR_VER, LV_PART_MAIN);
    lv_obj_set_style_bg_main_opa(mask, fromTop ? LV_OPA_COVER : LV_OPA_TRANSP, LV_PART_MAIN);
    lv_obj_set_style_bg_grad_opa(mask, fromTop ? LV_OPA_TRANSP : LV_OPA_COVER, LV_PART_MAIN);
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

void applyArgbText(lv_obj_t *obj, uint32_t argb)
{
    const lv_color_t color = lv_color_hex(argb & 0x00FFFFFFU);
    const lv_opa_t opa = static_cast<lv_opa_t>((argb >> 24) & 0xFFU);
    lv_obj_set_style_text_color(obj, color, LV_PART_MAIN);
    lv_obj_set_style_text_opa(obj, opa, LV_PART_MAIN);
    /* 图标是 A8 位图：填充色只认 image_recolor，整体透明度只能走 image_opa（A8 没有 recolor_opa 通道）。
       不写这两条，图标会按默认黑色画，着色动画也对图像完全无效。 */
    lv_obj_set_style_image_recolor(obj, color, LV_PART_MAIN);
    lv_obj_set_style_image_recolor_opa(obj, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_image_opa(obj, opa, LV_PART_MAIN);
}

lv_point_t centerOf(lv_obj_t *obj)
{
    lv_area_t area{};
    lv_obj_get_coords(obj, &area);
    return {(area.x1 + area.x2) / 2, (area.y1 + area.y2) / 2};
}

/* ---------- 通用动画 ---------- */
void startAnim(void *var, lv_anim_exec_xcb_t exec, int32_t from, int32_t to, int32_t ms,
               lv_anim_path_cb_t path = lv_anim_path_linear, lv_anim_ready_cb_t ready = nullptr)
{
    lv_anim_delete(var, exec);
    lv_anim_t anim;
    lv_anim_init(&anim);
    lv_anim_set_var(&anim, var);
    lv_anim_set_exec_cb(&anim, exec);
    lv_anim_set_values(&anim, from, to);
    lv_anim_set_duration(&anim, ms);
    lv_anim_set_path_cb(&anim, path);
    if (ready != nullptr) {
        lv_anim_set_ready_cb(&anim, ready);
    }
    lv_anim_start(&anim);
}

/* 图标着色跟随状态：250ms 线性换色（S7 §3 视图两态 / §6 音量两态） */
struct IconTint {
    lv_obj_t *obj = nullptr;
    int32_t mix = 255;
    uint32_t from = 0;
    uint32_t to = 0;
    tok::Color target = tok::Color::TextSecondary;
};
IconTint s_speakerTint;
IconTint s_lyricButtonTint;
bool s_tintDirty = true;

void tintStep(void *var, int32_t value)
{
    IconTint *tint = static_cast<IconTint *>(var);
    tint->mix = value;
    if (tint->obj != nullptr) {
        applyArgbText(tint->obj, mixArgb(tint->from, tint->to, value));
    }
}

void setIconTint(IconTint &tint, tok::Color target, bool animate)
{
    if (tint.obj == nullptr) {
        return;
    }
    if (!animate) {
        lv_anim_delete(&tint, tintStep);
        tint.target = target;
        tint.from = UiTheme::argb(target);
        tint.to = tint.from;
        tint.mix = 255;
        applyArgbText(tint.obj, tint.from);
        return;
    }
    if (tint.target == target && tint.mix == 255) {
        return;
    }
    tint.from = mixArgb(tint.from, tint.to, tint.mix);
    tint.to = UiTheme::argb(target);
    tint.target = target;
    tint.mix = 0;
    startAnim(&tint, tintStep, 0, 255, ui::motion(tok::Motion::DurationFade));
}

/* ---------- 分组不透明度 ---------- */
void applyGroupOpa(std::size_t group, int32_t value)
{
    s_groupOpa[group] = value;
    lv_obj_t *obj = s_groupObj[group];
    if (obj == nullptr) {
        return;
    }
    if (value <= 0) {
        lv_obj_add_flag(obj, LV_OBJ_FLAG_HIDDEN);
        return;
    }
    lv_obj_clear_flag(obj, LV_OBJ_FLAG_HIDDEN);
    /* 可滚动容器不写 opa_layered：LVGL 会把它升成离屏层（calculate_layer_type），
       与滚动、交叉淡入叠在一起就是残影。歌词行本身已有逐行透明度，容器这层不需要 */
    if (obj != s_lyricView) {
        lv_obj_set_style_opa_layered(obj, static_cast<lv_opa_t>(value), LV_PART_MAIN);
    }
}

void fadeOpaStep(void *var, int32_t value)
{
    (void)var;
    s_fadeOpa = value;
    for (std::size_t g = 0; g < kGrpCount; ++g) {
        if ((s_fadeMask & (1U << g)) != 0U) {
            applyGroupOpa(g, value);
        }
    }
}

void crossfadeInReady(lv_anim_t *anim)
{
    (void)anim;
    s_crossfading = false;
    /* 交叉淡入期间跳过的歌词回归，落到这里补跑 */
    s_centerPending = true;
    s_layoutDirty = true;
}

void crossfadeOutReady(lv_anim_t *anim);

/* ---------- 骨架呼吸（S7 §4.4 / §7.2） ---------- */
void skelBreathStep(void *var, int32_t value)
{
    (void)var;
    s_skelBreath = value;
    const int32_t minPermille = plDu(tok::Playing::SkeletonBreathMinPermille);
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
    lv_anim_delete(&s_speakerTint, tintStep);
    lv_anim_delete(&s_lyricButtonTint, tintStep);
    s_skelBreath = 0;
    const lv_opa_t base = UiTheme::opa(tok::Color::Skeleton);
    for (std::size_t i = 0; i < s_skelBarCount; ++i) {
        lv_obj_set_style_bg_opa(s_skelBars[i], base, LV_PART_MAIN);
    }
}

/* ---------- 播放键（S7 §2.2） ---------- */
/* 缓冲中保持 pause 不闪动；已结束回 play */
UiIconId currentPlayIcon()
{
    const PlayingVm &vm = playingVm();
    return (vm.playerState == PlayingPlayerState::Playing ||
            vm.playerState == PlayingPlayerState::Buffering)
               ? UiIconId::Pause
               : UiIconId::Play;
}

void playIconOpaStep(void *var, int32_t value)
{
    (void)var;
    s_playIconOpa = value;
    /* 图标是 A8 图像，淡入淡出走 image_opa；text_opa 对图像无效 */
    lv_obj_set_style_image_opa(s_playIcon, static_cast<lv_opa_t>(value), LV_PART_MAIN);
}

void playIconOutReady(lv_anim_t *anim);

/* 播放键 / 侧键共用一个 step：三个按钮的 transform_scale 只有这一个写入点 */
void keyScaleStep(void *var, int32_t value)
{
    lv_obj_t *button = nullptr;
    if (var == &s_playScale) {
        s_playScale = value;
        button = s_playButton;
    } else if (var == &s_prevScale) {
        s_prevScale = value;
        button = s_prevButton;
    } else if (var == &s_nextScale) {
        s_nextScale = value;
        button = s_nextButton;
    }
    if (button != nullptr) {
        /* LVGL 的 transform_scale 以 LV_SCALE_NONE(256) 为 1.0，这里统一从千分比换算 */
        lv_obj_set_style_transform_scale_x(button, LV_SCALE_NONE * value / 1000, LV_PART_MAIN);
        lv_obj_set_style_transform_scale_y(button, LV_SCALE_NONE * value / 1000, LV_PART_MAIN);
    }
}

void playRingOpaStep(void *var, int32_t value)
{
    (void)var;
    s_playRingOpa = value;
    lv_obj_invalidate(s_playRing);
}

void playRingAngleStep(void *var, int32_t value)
{
    (void)var;
    s_playRingAngle = value;
    lv_obj_invalidate(s_playRing);
}

/* 缓冲环：半径 18du，在图标外圈，不遮挡图标（S7 §2.2） */
void onPlayRingDraw(lv_event_t *e)
{
    if (s_playRingOpa <= 0) {
        return;
    }
    lv_obj_t *obj = static_cast<lv_obj_t *>(lv_event_get_current_target_obj(e));
    lv_layer_t *layer = lv_event_get_layer(e);

    lv_draw_arc_dsc_t dsc;
    lv_draw_arc_dsc_init(&dsc);
    dsc.base.layer = layer;
    dsc.center = centerOf(obj);
    dsc.radius = static_cast<uint16_t>(plPx(tok::Playing::PlayKeyBufferRingRadius));
    dsc.width = plPx(tok::Playing::PlayKeyBufferRingStroke);
    dsc.rounded = 1;
    dsc.color = UiTheme::color(tok::Color::TextOnAccent);
    dsc.opa = static_cast<lv_opa_t>(s_playRingOpa);
    dsc.start_angle = prec(270.0F + static_cast<float>(s_playRingAngle));
    dsc.end_angle = prec(270.0F + static_cast<float>(s_playRingAngle) +
                         static_cast<float>(plDu(tok::Playing::PlayKeyBufferRingArcDeg)));
    lv_draw_arc(layer, &dsc);
}

void setPlayRing(bool visible)
{
    const int32_t target = visible ? 255 : 0;
    if (s_playRingOpa == target) {
        return;
    }
    startAnim(&s_playRingOpa, playRingOpaStep, s_playRingOpa, target, ui::motion(tok::Motion::DurationFade));

    if (visible && lv_anim_get(&s_playRingAngle, playRingAngleStep) == nullptr) {
        lv_anim_t anim;
        lv_anim_init(&anim);
        lv_anim_set_var(&anim, &s_playRingAngle);
        lv_anim_set_exec_cb(&anim, playRingAngleStep);
        lv_anim_set_values(&anim, 0, 360);
        lv_anim_set_duration(&anim, ui::motion(tok::Motion::LoopIndeterminate));
        lv_anim_set_path_cb(&anim, lv_anim_path_linear);
        lv_anim_set_repeat_count(&anim, LV_ANIM_REPEAT_INFINITE);
        lv_anim_start(&anim);
    }
    if (!visible) {
        lv_anim_delete(&s_playRingAngle, playRingAngleStep);
    }
}

/* ---------- 侧键边界回弹（S8 §4.2 / §4.3） ---------- */
void sideKeySpringStart(lv_anim_t *anim)
{
    int32_t *var = static_cast<int32_t *>(anim->var);
    if (var == nullptr) {
        return;
    }
    lv_anim_t back;
    lv_anim_init(&back);
    lv_anim_set_var(&back, var);
    lv_anim_set_exec_cb(&back, keyScaleStep);
    lv_anim_set_values(&back, *var, 1000);
    lv_anim_set_duration(&back, ui::motion(tok::Motion::DurationSpring));
    lv_anim_set_path_cb(&back, lv_anim_path_overshoot);
    lv_anim_start(&back);
}

/* ---------- 进度条（S7 §2.3） ---------- */
void placeHandle()
{
    if (s_trackW <= 0 || s_handlePx <= 0) {
        return;
    }
    const int32_t hitPx = plPx(tok::Playing::ProgressHitHeight);
    const int32_t fillPx = s_trackW * s_fillPermille / 1000;
    /* 手柄中心夹在轨道内，两端不出界 */
    const int32_t centerPx = clampInt(fillPx, s_handlePx / 2, s_trackW - s_handlePx / 2);
    lv_obj_set_pos(s_progressHandle, centerPx - s_handlePx / 2, (hitPx - s_handlePx) / 2);
    lv_obj_set_size(s_progressHandle, s_handlePx, s_handlePx);
    s_handleCenterPx = centerPx;
}

void applyProgressFill(int32_t permille)
{
    s_fillPermille = permille;
    if (s_trackW <= 0) {
        return;
    }
    const int32_t fillPx = s_trackW * permille / 1000;
    const int32_t ringPx = plPx(tok::Playing::ProgressRingDiameter) + 2 * plPx(tok::Playing::ProgressRingStroke);
    lv_obj_set_width(s_progressFill, fillPx);
    placeHandle();
    lv_obj_set_x(s_progressRing, clampInt(s_handleCenterPx - ringPx / 2, 0, s_trackW - ringPx));
}

void applyProgressBuffer(int32_t permille)
{
    s_bufferPermille = permille;
    if (s_trackW <= 0) {
        return;
    }
    lv_obj_set_width(s_progressBuffer, s_trackW * permille / 1000);
}

void fillStep(void *var, int32_t value)
{
    (void)var;
    applyProgressFill(value);
}

void handleSizeStep(void *var, int32_t value)
{
    (void)var;
    s_handlePx = value;
    placeHandle();
}

/* 跟手放大 12du → 16du，松手回弹到 12du（S8 §5.1） */
void setHandleActive(bool active)
{
    const int32_t target = plPx(active ? tok::Playing::ProgressHandleActive : tok::Playing::ProgressHandle);
    if (s_handlePx == target) {
        return;
    }
    startAnim(&s_handlePx, handleSizeStep, s_handlePx, target, ui::motion(tok::Motion::DurationPress),
              lv_anim_path_ease_out);
}

void fillReady(lv_anim_t *anim)
{
    (void)anim;
    s_fillAnimating = false;
}

void animFillTo(int32_t permille, int32_t ms)
{
    s_fillAnimating = true;
    startAnim(&s_fillPermille, fillStep, s_fillPermille, permille, ms, lv_anim_path_ease_out, fillReady);
}

void handleRingOpaStep(void *var, int32_t value)
{
    (void)var;
    s_handleRingOpa = value;
    lv_obj_invalidate(s_progressRing);
}

void handleRingAngleStep(void *var, int32_t value)
{
    (void)var;
    s_handleRingAngle = value;
    lv_obj_invalidate(s_progressRing);
}

/* 缓冲中：拖拽柄外圈的不确定环（S7 §2.3） */
void onHandleRingDraw(lv_event_t *e)
{
    if (s_handleRingOpa <= 0) {
        return;
    }
    lv_obj_t *obj = static_cast<lv_obj_t *>(lv_event_get_current_target_obj(e));
    lv_layer_t *layer = lv_event_get_layer(e);

    lv_draw_arc_dsc_t dsc;
    lv_draw_arc_dsc_init(&dsc);
    dsc.base.layer = layer;
    dsc.center = centerOf(obj);
    dsc.radius = static_cast<uint16_t>(plPx(tok::Playing::ProgressRingDiameter) / 2);
    dsc.width = plPx(tok::Playing::ProgressRingStroke);
    dsc.rounded = 1;
    dsc.color = UiTheme::color(tok::Color::AccentBase);
    dsc.opa = static_cast<lv_opa_t>(s_handleRingOpa);
    dsc.start_angle = prec(270.0F + static_cast<float>(s_handleRingAngle));
    dsc.end_angle = prec(270.0F + static_cast<float>(s_handleRingAngle) +
                         static_cast<float>(plDu(tok::Playing::PlayKeyBufferRingArcDeg)));
    lv_draw_arc(layer, &dsc);
}

void setHandleRing(bool visible)
{
    const int32_t target = visible ? 255 : 0;
    if (s_handleRingOpa == target) {
        return;
    }
    startAnim(&s_handleRingOpa, handleRingOpaStep, s_handleRingOpa, target, ui::motion(tok::Motion::DurationFade));

    if (visible && lv_anim_get(&s_handleRingAngle, handleRingAngleStep) == nullptr) {
        lv_anim_t anim;
        lv_anim_init(&anim);
        lv_anim_set_var(&anim, &s_handleRingAngle);
        lv_anim_set_exec_cb(&anim, handleRingAngleStep);
        lv_anim_set_values(&anim, 0, 360);
        lv_anim_set_duration(&anim, ui::motion(tok::Motion::LoopIndeterminate));
        lv_anim_set_path_cb(&anim, lv_anim_path_linear);
        lv_anim_set_repeat_count(&anim, LV_ANIM_REPEAT_INFINITE);
        lv_anim_start(&anim);
    }
    if (!visible) {
        lv_anim_delete(&s_handleRingAngle, handleRingAngleStep);
    }
}

/* ---------- 歌词三档着色（S7 §4.1） ---------- */
void lyricMixStep(void *var, int32_t value)
{
    const std::ptrdiff_t index = static_cast<const int32_t *>(var) - s_lyricMix;
    if (index < 0 || index >= static_cast<std::ptrdiff_t>(kLyricLines)) {
        return;
    }
    s_lyricMix[index] = value;
    applyArgbText(s_lyricLine[index],
                  mixArgb(s_lyricFromArgb[index], s_lyricToArgb[index], value));
}

void applyLyricTier(std::size_t index, int32_t tier, bool animate)
{
    if (s_lyricTier[index] == tier) {
        return;
    }
    s_lyricTier[index] = tier;
    const tok::Color target = tier == 0 ? tok::Color::TextTertiary
                                        : (tier == 1 ? tok::Color::TextPrimary : tok::Color::TextSecondary);
    const uint32_t toArgb = UiTheme::argb(target);
    if (!animate) {
        lv_anim_delete(&s_lyricMix[index], lyricMixStep);
        s_lyricMix[index] = 255;
        s_lyricFromArgb[index] = toArgb;
        s_lyricToArgb[index] = toArgb;
        applyArgbText(s_lyricLine[index], toArgb);
        return;
    }
    s_lyricFromArgb[index] = mixArgb(s_lyricFromArgb[index], s_lyricToArgb[index], s_lyricMix[index]);
    s_lyricToArgb[index] = toArgb;
    s_lyricMix[index] = 0;
    startAnim(&s_lyricMix[index], lyricMixStep, 0, 255, ui::motion(tok::Motion::DurationFade));
}

/* ---------- 手动滚动提示条（S7 §4.2） ---------- */
void hintOpaStep(void *var, int32_t value)
{
    (void)var;
    s_hintOpa = value;
    if (value <= 0) {
        lv_obj_add_flag(s_lyricHint, LV_OBJ_FLAG_HIDDEN);
        return;
    }
    lv_obj_clear_flag(s_lyricHint, LV_OBJ_FLAG_HIDDEN);
    lv_obj_set_style_opa_layered(s_lyricHint, static_cast<lv_opa_t>(value), LV_PART_MAIN);
}

void setHintVisible(bool visible)
{
    const int32_t target = visible ? 255 : 0;
    if (s_hintOpa == target) {
        return;
    }
    startAnim(&s_hintOpa, hintOpaStep, s_hintOpa, target, ui::motion(tok::Motion::DurationFade));
}

/* ---------- 滚动回归（S7 §3 / §4.2 / §5.4） ---------- */
void scrollToY(lv_obj_t *obj, int32_t yPx)
{
    s_programmaticScroll = true;
    lv_obj_scroll_to_y(obj, yPx, LV_ANIM_OFF);
    s_programmaticScroll = false;
}

void lyricScrollStep(void *var, int32_t value)
{
    (void)var;
    s_lyricScrollY = value;
    scrollToY(s_lyricView, value);
}

void queueScrollStep(void *var, int32_t value)
{
    (void)var;
    s_queueScrollY = value;
    scrollToY(s_queueView, value);
}

void animLyricScrollTo(int32_t yPx, bool animate)
{
    lv_anim_delete(&s_lyricScrollY, lyricScrollStep);
    const int32_t from = lv_obj_get_scroll_y(s_lyricView);
    if (!animate) {
        s_lyricScrollY = yPx;
        scrollToY(s_lyricView, yPx);
        return;
    }
    startAnim(&s_lyricScrollY, lyricScrollStep, from, yPx, ui::motion(tok::Motion::DurationStandard),
              lv_anim_path_ease_out);
}

void animQueueScrollTo(int32_t yPx, bool animate)
{
    lv_anim_delete(&s_queueScrollY, queueScrollStep);
    const int32_t from = lv_obj_get_scroll_y(s_queueView);
    if (!animate) {
        s_queueScrollY = yPx;
        scrollToY(s_queueView, yPx);
        return;
    }
    startAnim(&s_queueScrollY, queueScrollStep, from, yPx, ui::motion(tok::Motion::DurationStandard),
              lv_anim_path_ease_out);
}

/* 当前句居中所需的滚动位置；歌词总高不足时停在顶部 */
int32_t lyricCenterScrollY(int32_t slotPx, int32_t contentW)
{
    const PlayingVm &vm = playingVm();
    const lv_font_t *font = UiFont::get(tok::Type::Body, UiWeight::Regular);
    const int32_t stepPx = UiBoard::px(szDu(tok::Size::LyricLineHeight) + szDu(tok::Size::LyricLineGap));
    const int32_t lineSpacePx = clampInt(stepPx - lv_font_get_line_height(font), 0, stepPx);
    const int32_t current = static_cast<int32_t>(playingCurrentLyric(vm));

    int32_t yPx = 0;
    for (std::size_t i = 0; i < kLyricLines && i < vm.lyricCount; ++i) {
        const int32_t heightPx = stepPx * wrapLines(vm.lyrics[i].text, font, lineSpacePx, contentW);
        if (static_cast<int32_t>(i) == current) {
            return yPx - (slotPx - heightPx) / 2;
        }
        yPx += heightPx;
    }
    return 0;
}

/* ---------- 程序化封面 ---------- */

/* 波形条数与高度分布：用固定种子生成，保证每条内容封面稳定可复现，
   不会每次重绘都变。高度按 0.25~1.0 归一化，中间高两边低，像一段真实录音电平。 */
constexpr int32_t kCoverBars = 24;

int32_t coverBarHeight(int32_t index, int32_t seed)
{
    /* 三角包络：中间高、两端低 */
    const int32_t mid = (kCoverBars - 1) / 2;
    const int32_t dist = index > mid ? index - mid : mid - index;
    const int32_t envelope = 1000 - (dist * 1000 / (mid + 1)) * 7 / 10;

    /* 伪随机：线性同余，避免引入 rand() 的全局状态 */
    uint32_t h = static_cast<uint32_t>(index * 2654435761U + seed * 40503U);
    h ^= h >> 15;
    h *= 2246822519U;
    h ^= h >> 13;
    const int32_t jitter = static_cast<int32_t>(h % 550U);

    int32_t v = envelope * (450 + jitter) / 1000;
    if (v < 180) {
        v = 180;
    }
    if (v > 1000) {
        v = 1000;
    }
    return v;
}

/* 封面内容种子：同一场会议封面不变，换条内容就换一张 */
int32_t coverSeed(const PlayingVm &vm)
{
    uint32_t h = 2166136261U;
    for (const char *p = vm.trackTitle; *p != '\0'; ++p) {
        h = (h ^ static_cast<uint32_t>(static_cast<unsigned char>(*p))) * 16777619U;
    }
    return static_cast<int32_t>(h & 0xFFFFU);
}

void onCoverDraw(lv_event_t *e)
{
    lv_obj_t *obj = static_cast<lv_obj_t *>(lv_event_get_current_target_obj(e));
    lv_layer_t *layer = lv_event_get_layer(e);
    const PlayingVm &vm = playingVm();

    lv_area_t area{};
    lv_obj_get_coords(obj, &area);
    const int32_t w = lv_area_get_width(&area);
    const int32_t h = lv_area_get_height(&area);
    if (w <= 0 || h <= 0) {
        return;
    }

    /* 波形：居中一排圆角竖条，白色半透明，压在渐变底上 */
    const int32_t barW = plPx(tok::Playing::CoverWaveBarWidth);
    const int32_t gap = plPx(tok::Playing::CoverWaveBarGap);
    const int32_t totalW = kCoverBars * barW + (kCoverBars - 1) * gap;
    const int32_t x0 = area.x1 + (w - totalW) / 2;
    const int32_t cy = area.y1 + h / 2;
    const int32_t maxH = h * 46 / 100;
    const int32_t seed = coverSeed(vm);

    lv_draw_rect_dsc_t dsc;
    lv_draw_rect_dsc_init(&dsc);
    dsc.base.layer = layer;
    /* 波形条：白色半透明，取 text.onAccent（明暗两态都是 #FFFFFF），不写死颜色字面量 */
    dsc.bg_color = UiTheme::color(tok::Color::TextOnAccent);
    dsc.bg_opa = LV_OPA_60;
    dsc.radius = barW / 2;

    for (int32_t i = 0; i < kCoverBars; ++i) {
        const int32_t bh = maxH * coverBarHeight(i, seed) / 1000;
        lv_area_t bar{};
        bar.x1 = x0 + i * (barW + gap);
        bar.x2 = bar.x1 + barW - 1;
        bar.y1 = cy - bh / 2;
        bar.y2 = cy + bh / 2;
        lv_draw_rect(layer, &dsc, &bar);
    }
}

/* ---------- 构建 ---------- */
void buildInfo(lv_obj_t *root)
{
    s_infoGroup = makeGhost(root);
    s_groupObj[kGrpInfoReal] = s_infoGroup;

    s_cover = makeBox(s_infoGroup);
    lv_obj_set_style_radius(s_cover, szPx(tok::Size::CoverRadius), LV_PART_MAIN);
    lv_obj_set_style_clip_corner(s_cover, true, LV_PART_MAIN);
    /* 程序化封面：渐变底 + 波形 + 时长角标，全部由 LVGL 现场画（S6 §3.2）。
       不解码任何位图，所以不占那 88 KB 封面缓冲，也不可能露白。
       波形在 DRAW_MAIN 里画，裁剪由 clip_corner 保证。 */
    lv_obj_add_event_cb(s_cover, onCoverDraw, LV_EVENT_DRAW_MAIN, nullptr);

    /* 时长角标：右下角胶囊，tabular 数字 */
    s_coverBadge = lv_obj_create(s_cover);
    lv_obj_remove_style_all(s_coverBadge);
    lv_obj_clear_flag(s_coverBadge, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_clear_flag(s_coverBadge, LV_OBJ_FLAG_CLICKABLE);
    /* 用 applyBg：bg.scrim 的 alpha 在令牌里，写死 LV_OPA_COVER 会把角标变成纯黑块 */
    UiTheme::applyBg(s_coverBadge, tok::Color::BgScrim);
    lv_obj_set_style_radius(s_coverBadge, UiBoard::px(ui::size(tok::Size::RadiusPill)), LV_PART_MAIN);
    lv_obj_set_style_pad_hor(s_coverBadge, plPx(tok::Playing::CoverBadgePadX), LV_PART_MAIN);
    lv_obj_set_style_pad_ver(s_coverBadge, plPx(tok::Playing::CoverBadgePadY), LV_PART_MAIN);

    s_coverBadgeText = lv_label_create(s_coverBadge);
    lv_obj_set_style_pad_all(s_coverBadgeText, 0, LV_PART_MAIN);
    lv_obj_set_style_text_font(s_coverBadgeText, UiFont::get(tok::Type::Caption, UiWeight::Medium), LV_PART_MAIN);
    UiTheme::applyTextColor(s_coverBadgeText, tok::Color::TextOnAccent);
    lv_label_set_text(s_coverBadgeText, "");

    s_title = makeLine(s_infoGroup, tok::Type::Title, UiWeight::SemiBold, tok::Color::TextPrimary);
    lv_obj_set_style_text_align(s_title, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);

    s_source = makeLine(s_infoGroup, tok::Type::Body, UiWeight::Regular, tok::Color::TextSecondary);
    lv_obj_set_style_text_align(s_source, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);

    s_infoSkel = makeGhost(root);
    s_groupObj[kGrpInfoSkel] = s_infoSkel;
    const int32_t radiusPx = plPx(tok::Playing::SkeletonRadius);
    s_skelCover = makeSkel(s_infoSkel, plDu(tok::Playing::SkeletonCoverW), plDu(tok::Playing::SkeletonCoverW),
                           szPx(tok::Size::CoverRadius));
    s_skelTitle1 = makeSkel(s_infoSkel, plDu(tok::Playing::SkeletonTitleW1), plDu(tok::Playing::SkeletonTitleH),
                            radiusPx);
    s_skelTitle2 = makeSkel(s_infoSkel, plDu(tok::Playing::SkeletonTitleW2), plDu(tok::Playing::SkeletonTitleH),
                            radiusPx);
    s_skelSource = makeSkel(s_infoSkel, plDu(tok::Playing::SkeletonSourceW), plDu(tok::Playing::SkeletonSourceH),
                            radiusPx);
}

/* 空态 / 错误态共用一套骨架，只有图标、文案、按钮宽度不同（S7 §7.3 / §7.4） */
void buildStateBlock(lv_obj_t *root, std::size_t group, UiIconId icon)
{
    StateBlock &block = s_state[group - kGrpStateEmpty];

    block.group = makeGhost(root);
    s_groupObj[group] = block.group;

    block.icon = makeIcon(block.group, icon, plDu(tok::Playing::EmptyStateIcon));
    block.main = makeLine(block.group, tok::Type::Body, UiWeight::Regular, tok::Color::TextSecondary);
    lv_obj_set_style_text_align(block.main, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
    block.sub = makeBlock(block.group, tok::Type::Caption, UiWeight::Regular, tok::Color::TextTertiary);

    block.button = makeBox(block.group);
    lv_obj_add_flag(block.button, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_radius(block.button, szPx(tok::Size::RadiusControl), LV_PART_MAIN);
    UiTheme::applyBg(block.button, tok::Color::AccentBase);
    UiPress::attach(block.button, UiPressStyle::Scale);
    block.buttonLabel = makeLine(block.button, tok::Type::Body, UiWeight::Medium, tok::Color::TextOnAccent);
    lv_obj_set_style_text_align(block.buttonLabel, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
    lv_obj_align(block.buttonLabel, LV_ALIGN_CENTER, 0, 0);
}

void buildSlot(lv_obj_t *root)
{
    s_slot = makeBox(root);

    /* 歌词区：纵向可滚动视口，滚动条不显示。
     * 必须同时开 CLICKABLE：lv_obj_hit_test 只认 CLICKABLE 的对象，
     * 不开的话原生跟手 / 惯性滚动根本不会启动。 */
    s_lyricView = makeBox(s_slot);
    lv_obj_add_flag(s_lyricView, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(s_lyricView, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_scroll_dir(s_lyricView, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(s_lyricView, LV_SCROLLBAR_MODE_OFF);
    s_groupObj[kGrpLyricReal] = s_lyricView;
    for (std::size_t i = 0; i < kLyricLines; ++i) {
        s_lyricLine[i] = makeBlock(s_lyricView, tok::Type::Body, UiWeight::Regular, tok::Color::TextSecondary);
        s_lyricTier[i] = 2;
        s_lyricMix[i] = 255;
        s_lyricFromArgb[i] = UiTheme::argb(tok::Color::TextSecondary);
        s_lyricToArgb[i] = s_lyricFromArgb[i];
    }

    s_lyricSkel = makeGhost(s_slot);
    s_groupObj[kGrpLyricSkel] = s_lyricSkel;
    for (std::size_t i = 0; i < kLyricSkelBars; ++i) {
        s_lyricSkelBar[i] = makeSkel(s_lyricSkel, tok::kPlayingLyricSkeletonLines[i],
                                     plDu(tok::Playing::LyricSkeletonHeight),
                                     plPx(tok::Playing::LyricSkeletonRadius));
    }

    s_lyricEmpty = makeGhost(s_slot);
    s_groupObj[kGrpLyricEmpty] = s_lyricEmpty;
    s_lyricEmptyIcon = makeIcon(s_lyricEmpty, UiIconId::NoLyrics, plDu(tok::Playing::LyricEmptyIcon));
    s_lyricEmptyMain = makeLine(s_lyricEmpty, tok::Type::Body, UiWeight::Regular, tok::Color::TextSecondary);
    lv_obj_set_style_text_align(s_lyricEmptyMain, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
    s_lyricEmptySub = makeLine(s_lyricEmpty, tok::Type::Caption, UiWeight::Regular, tok::Color::TextTertiary);
    lv_obj_set_style_text_align(s_lyricEmptySub, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);

    s_queueView = makeBox(s_slot);
    lv_obj_add_flag(s_queueView, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(s_queueView, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_scroll_dir(s_queueView, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(s_queueView, LV_SCROLLBAR_MODE_OFF);
    s_groupObj[kGrpQueue] = s_queueView;

    s_queueHeaderLeft = makeLine(s_queueView, tok::Type::Caption, UiWeight::Medium, tok::Color::TextSecondary);
    s_queueHeaderRight = makeLine(s_queueView, tok::Type::Caption, UiWeight::Regular, tok::Color::TextTertiary);
    lv_obj_set_style_text_align(s_queueHeaderRight, LV_TEXT_ALIGN_RIGHT, LV_PART_MAIN);

    for (std::size_t i = 0; i < kQueueRows; ++i) {
        s_queueRow[i] = makeBox(s_queueView);

        s_queueBar[i] = makeGhost(s_queueRow[i]);
        UiTheme::applyBg(s_queueBar[i], tok::Color::AccentBase);

        s_queueThumb[i] = makeGhost(s_queueRow[i]);
        lv_obj_set_style_radius(s_queueThumb[i], plPx(tok::Playing::QueueThumbRadius), LV_PART_MAIN);
        UiTheme::applyBg(s_queueThumb[i], tok::Color::Skeleton);

        s_queueTitle[i] = makeLine(s_queueRow[i], tok::Type::Body, UiWeight::Medium, tok::Color::TextPrimary);
        s_queueSubtitle[i] = makeLine(s_queueRow[i], tok::Type::Caption, UiWeight::Regular, tok::Color::TextSecondary);
        s_queueDuration[i] = makeLine(s_queueRow[i], tok::Type::Caption, UiWeight::Regular, tok::Color::TextTertiary);
        lv_obj_set_style_text_align(s_queueDuration[i], LV_TEXT_ALIGN_RIGHT, LV_PART_MAIN);
    }

    s_queueTail = makeLine(s_queueView, tok::Type::Caption, UiWeight::Regular, tok::Color::TextTertiary);
    lv_obj_set_style_text_align(s_queueTail, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
    lv_label_set_text(s_queueTail, "没有更多内容了");

    /* 蒙版后建，盖在歌词区之上；队列态不显示 */
    s_lyricFadeTop = makeGhost(s_slot);
    s_lyricFadeBottom = makeGhost(s_slot);

    /* 提示条浮在渐隐遮罩之上，不占布局高度（S7 §4.2）。
     * 不吃手势：纵向滑动仍归歌词区、横向仍归导航器，点击由 S8 在歌词区命中测试里分辨。 */
    s_lyricHint = makeGhost(s_slot);
    s_lyricHintText = makeLine(s_lyricHint, tok::Type::Caption, UiWeight::Regular, tok::Color::TextSecondary);
    lv_obj_add_flag(s_lyricHint, LV_OBJ_FLAG_HIDDEN);
}

void buildOp(lv_obj_t *root)
{
    s_op = makeBox(root);

    s_progressHit = makeBox(s_op);
    lv_obj_add_flag(s_progressHit, LV_OBJ_FLAG_CLICKABLE);

    s_progressTrack = makeGhost(s_progressHit);
    lv_obj_set_style_radius(s_progressTrack, plPx(tok::Playing::ProgressRadius), LV_PART_MAIN);
    UiTheme::applyBg(s_progressTrack, tok::Color::Skeleton);

    s_progressBuffer = makeGhost(s_progressTrack);
    lv_obj_set_style_radius(s_progressBuffer, plPx(tok::Playing::ProgressRadius), LV_PART_MAIN);
    UiTheme::applyBg(s_progressBuffer, tok::Color::LineStrong);

    /* 已播放段后建，叠在缓冲段之上（S6 §5.1：已播放段优先） */
    s_progressFill = makeGhost(s_progressTrack);
    lv_obj_set_style_radius(s_progressFill, plPx(tok::Playing::ProgressRadius), LV_PART_MAIN);
    UiTheme::applyBg(s_progressFill, tok::Color::AccentBase);

    s_progressRing = makeGhost(s_progressHit);
    lv_obj_add_event_cb(s_progressRing, onHandleRingDraw, LV_EVENT_DRAW_MAIN, nullptr);

    s_progressHandle = makeGhost(s_progressHit);
    lv_obj_set_style_radius(s_progressHandle, LV_RADIUS_CIRCLE, LV_PART_MAIN);
    UiTheme::applyBg(s_progressHandle, tok::Color::BgElevated);
    UiTheme::applyBorder(s_progressHandle, tok::Color::LineHairline, 1);

    s_timeElapsed = makeLine(s_op, tok::Type::Caption, UiWeight::Regular, tok::Color::TextSecondary);
    s_timeDuration = makeLine(s_op, tok::Type::Caption, UiWeight::Regular, tok::Color::TextSecondary);
    lv_obj_set_style_text_align(s_timeDuration, LV_TEXT_ALIGN_RIGHT, LV_PART_MAIN);

    /* 侧键：命中区纵向铺满整行，背景透明（S6 §5.3） */
    s_prevButton = makeBox(s_op);
    lv_obj_add_flag(s_prevButton, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_transform_pivot_x(s_prevButton, LV_PCT(50), LV_PART_MAIN);
    lv_obj_set_style_transform_pivot_y(s_prevButton, LV_PCT(50), LV_PART_MAIN);
    s_prevIcon = makeIcon(s_prevButton, UiIconId::Prev, szDu(tok::Size::TransportSideIcon));
    lv_obj_align(s_prevIcon, LV_ALIGN_CENTER, 0, 0);

    s_playButton = makeBox(s_op);
    lv_obj_add_flag(s_playButton, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_radius(s_playButton, LV_RADIUS_CIRCLE, LV_PART_MAIN);
    lv_obj_set_style_transform_pivot_x(s_playButton, LV_PCT(50), LV_PART_MAIN);
    lv_obj_set_style_transform_pivot_y(s_playButton, LV_PCT(50), LV_PART_MAIN);
    UiTheme::applyBg(s_playButton, tok::Color::AccentBase);
    s_playRing = makeGhost(s_playButton);
    lv_obj_add_event_cb(s_playRing, onPlayRingDraw, LV_EVENT_DRAW_MAIN, nullptr);
    s_playIcon = makeIcon(s_playButton, UiIconId::Play, szDu(tok::Size::TransportPlayIcon));
    lv_obj_align(s_playIcon, LV_ALIGN_CENTER, 0, 0);

    s_nextButton = makeBox(s_op);
    lv_obj_add_flag(s_nextButton, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_transform_pivot_x(s_nextButton, LV_PCT(50), LV_PART_MAIN);
    lv_obj_set_style_transform_pivot_y(s_nextButton, LV_PCT(50), LV_PART_MAIN);
    s_nextIcon = makeIcon(s_nextButton, UiIconId::Next, szDu(tok::Size::TransportSideIcon));
    lv_obj_align(s_nextIcon, LV_ALIGN_CENTER, 0, 0);

    s_speakerButton = makeBox(s_op);
    lv_obj_add_flag(s_speakerButton, LV_OBJ_FLAG_CLICKABLE);
    s_speakerIcon = makeIcon(s_speakerButton, UiIconId::Speaker, szDu(tok::Size::TransportAuxIcon));
    lv_obj_align(s_speakerIcon, LV_ALIGN_CENTER, 0, 0);

    s_lyricButton = makeBox(s_op);
    lv_obj_add_flag(s_lyricButton, LV_OBJ_FLAG_CLICKABLE);
    s_lyricButtonIcon = makeIcon(s_lyricButton, UiIconId::Lyric, szDu(tok::Size::TransportAuxIcon));
    lv_obj_align(s_lyricButtonIcon, LV_ALIGN_CENTER, 0, 0);
}

/* ---------- 主题 ---------- */
void applyTheme()
{
    const bool dark = UiTheme::mode() == UiThemeMode::Dark;

    /* 封面：程序化生成，底色是 accent.base -> accent.pressed 的纵向渐变（S6 §3.2）。
       不解码位图，所以不占那 88 KB 封面缓冲，也不会露白。
       浅色用 shadow.card；深色投影不生效，改用 line.hairline 描边（S7 §9）。 */
    UiTheme::applyBg(s_cover, tok::Color::AccentBase);
    lv_obj_set_style_bg_grad_color(s_cover, UiTheme::color(tok::Color::AccentPressed), LV_PART_MAIN);
    lv_obj_set_style_bg_grad_dir(s_cover, LV_GRAD_DIR_VER, LV_PART_MAIN);
    lv_obj_set_style_bg_grad_opa(s_cover, LV_OPA_COVER, LV_PART_MAIN);
    if (dark) {
        lv_obj_set_style_shadow_opa(s_cover, LV_OPA_TRANSP, LV_PART_MAIN);
        UiTheme::applyBorder(s_cover, tok::Color::LineHairline, 1);
    } else {
        lv_obj_set_style_border_width(s_cover, 0, LV_PART_MAIN);
        lv_obj_set_style_border_opa(s_cover, LV_OPA_TRANSP, LV_PART_MAIN);
        UiTheme::applyShadow(s_cover, tok::Shadow::ShadowCard, UiBoard::pxPerDu());
    }
    UiTheme::applyBg(s_coverBadge, tok::Color::BgScrim);

    UiTheme::applyTextColor(s_title, tok::Color::TextPrimary);
    UiTheme::applyTextColor(s_source, tok::Color::TextSecondary);

    const lv_opa_t skelOpa = UiTheme::opa(tok::Color::Skeleton);
    for (std::size_t i = 0; i < s_skelBarCount; ++i) {
        lv_obj_set_style_bg_opa(s_skelBars[i], skelOpa, LV_PART_MAIN);
    }

    /* 空态用 text.tertiary / text.secondary，错误态用 state.error / text.primary（S7 §7.3 / §7.4） */
    for (std::size_t i = 0; i < kStateBlocks; ++i) {
        const bool error = (i + kGrpStateEmpty) == kGrpStateError;
        UiTheme::applyTextColor(s_state[i].icon, error ? tok::Color::StateError : tok::Color::TextTertiary);
        UiTheme::applyTextColor(s_state[i].main, error ? tok::Color::TextPrimary : tok::Color::TextSecondary);
        UiTheme::applyTextColor(s_state[i].sub, tok::Color::TextTertiary);
        UiTheme::applyBg(s_state[i].button, tok::Color::AccentBase);
        UiTheme::applyTextColor(s_state[i].buttonLabel, tok::Color::TextOnAccent);
    }

    /* 歌词三档着色跟着主题走：清掉缓存让 refresh 重新落色 */
    for (std::size_t i = 0; i < kLyricLines; ++i) {
        s_lyricTier[i] = -1;
    }

    UiTheme::applyTextColor(s_lyricEmptyIcon, tok::Color::TextTertiary);
    UiTheme::applyTextColor(s_lyricEmptyMain, tok::Color::TextSecondary);
    UiTheme::applyTextColor(s_lyricEmptySub, tok::Color::TextTertiary);
    UiTheme::applyTextColor(s_lyricHintText, tok::Color::TextSecondary);

    applyFade(s_lyricFadeTop, true);
    applyFade(s_lyricFadeBottom, false);

    UiTheme::applyTextColor(s_queueHeaderLeft, tok::Color::TextSecondary);
    UiTheme::applyTextColor(s_queueHeaderRight, tok::Color::TextTertiary);
    UiTheme::applyTextColor(s_queueTail, tok::Color::TextTertiary);
    for (std::size_t i = 0; i < kQueueRows; ++i) {
        UiTheme::applyBg(s_queueThumb[i], tok::Color::Skeleton);
        UiTheme::applyBg(s_queueBar[i], tok::Color::AccentBase);
    }

    UiTheme::applyBg(s_progressTrack, tok::Color::Skeleton);
    UiTheme::applyBg(s_progressBuffer, tok::Color::LineStrong);
    UiTheme::applyBg(s_progressFill, tok::Color::AccentBase);
    UiTheme::applyBg(s_progressHandle, tok::Color::BgElevated);
    UiTheme::applyBorder(s_progressHandle, tok::Color::LineHairline, 1);
    UiTheme::applyTextColor(s_timeElapsed, tok::Color::TextSecondary);
    UiTheme::applyTextColor(s_timeDuration, tok::Color::TextSecondary);
    UiTheme::applyBg(s_playButton, tok::Color::AccentBase);
    UiTheme::applyTextColor(s_playIcon, tok::Color::TextOnAccent);
    UiTheme::applyTextColor(s_prevIcon, tok::Color::TextPrimary);
    UiTheme::applyTextColor(s_nextIcon, tok::Color::TextPrimary);

    /* 静音态用着色表达：v1 无 speakerOff 图标（S6 §5.4 / S7 §6） */
    s_speakerTint.obj = s_speakerIcon;
    s_lyricButtonTint.obj = s_lyricButtonIcon;
    s_tintDirty = true;
}

/* ---------- 内容落位 ---------- */
void renderContent()
{
    const PlayingVm &vm = playingVm();

    const bool normal = vm.pageState == PlayingPageState::Normal;
    const bool loading = vm.pageState == PlayingPageState::Loading;
    const bool empty = vm.pageState == PlayingPageState::Empty;
    const bool error = vm.pageState == PlayingPageState::Error;

    s_groupWant[kGrpInfoReal] = normal;
    s_groupWant[kGrpInfoSkel] = loading;
    s_groupWant[kGrpStateEmpty] = empty;
    s_groupWant[kGrpStateError] = error;

    setText(s_title, vm.trackTitle);
    setText(s_source, vm.trackSource);
    /* 封面现在恒有内容（程序化生成），占位图标不再需要 */
    /* 时长角标：与进度条总时长同源，tabular 数字 */
    {
        char badge[16];
        formatTime(vm.durationMs, badge, sizeof(badge));
        setText(s_coverBadgeText, badge);
    }

    if (empty) {
        StateBlock &block = s_state[kGrpStateEmpty - kGrpStateEmpty];
        setText(block.main, "还没有可播放的内容");
        setText(block.sub, "去工作台创建一条录音");
        setText(block.buttonLabel, "去工作台");
    } else if (error) {
        StateBlock &block = s_state[kGrpStateError - kGrpStateEmpty];
        setText(block.main, "音频加载失败");
        setText(block.sub, vm.errorReason);
        setText(block.buttonLabel, "重试");
    }

    /* 槽位：歌词四态 / 队列态 */
    const bool lyricMode = vm.viewMode == PlayingViewMode::Lyric;
    const bool noLyrics = vm.lyricStatus == PlayingLyricStatus::None || vm.offline || vm.lyricCount == 0;
    s_groupWant[kGrpLyricReal] = normal && lyricMode && !noLyrics && vm.lyricStatus != PlayingLyricStatus::Loading;
    s_groupWant[kGrpLyricSkel] = normal && lyricMode && vm.lyricStatus == PlayingLyricStatus::Loading;
    s_groupWant[kGrpLyricEmpty] = normal && lyricMode && noLyrics;
    s_groupWant[kGrpQueue] = normal && !lyricMode;

    if (noLyrics) {
        setText(s_lyricEmptyMain, "暂无转写文本");
        setText(s_lyricEmptySub, vm.offline ? "离线，转写文本不可用" : "该条录音没有生成转写");
    }

    /* 拖拽预览期间当前句跟手指走，音频位置不动（S8 §5.1） */
    const int32_t shownMs = s_dragging ? vm.durationMs * s_dragPermille / 1000 : vm.positionMs;
    const uint8_t current = playingLyricIndexAt(vm, shownMs);
    for (std::size_t i = 0; i < kLyricLines; ++i) {
        if (i < vm.lyricCount) {
            setText(s_lyricLine[i], vm.lyrics[i].text);
            const int32_t tier = static_cast<int32_t>(i) < current ? 0 : (static_cast<int32_t>(i) == current ? 1 : 2);
            applyLyricTier(i, tier, true);
        }
    }

    char text[32];
    std::snprintf(text, sizeof(text), "共 %u 条", static_cast<unsigned>(vm.queueCount));
    setText(s_queueHeaderLeft, "接下来播放");
    setText(s_queueHeaderRight, text);

    for (std::size_t i = 0; i < kQueueRows; ++i) {
        if (i >= vm.queueCount) {
            continue;
        }
        const PlayingQueueItem &item = vm.queue[i];
        const bool current2 = static_cast<int32_t>(i) == vm.queueIndex;
        setText(s_queueTitle[i], item.title);
        setText(s_queueSubtitle[i], item.subtitle);
        /* 不可用条目：置灰且时长显示「云端」（S7 §5.1） */
        setText(s_queueDuration[i], item.available ? item.duration : "云端");
        UiTheme::applyTextColor(s_queueTitle[i], item.available ? tok::Color::TextPrimary : tok::Color::TextTertiary);
        UiTheme::applyTextColor(s_queueSubtitle[i],
                                item.available ? tok::Color::TextSecondary : tok::Color::TextTertiary);
        UiTheme::applyTextColor(s_queueDuration[i], tok::Color::TextTertiary);
        const int8_t wantBg = current2 ? 1 : 0;
        if (s_queueRow[i] != s_pressedRow && s_queueRowBg[i] != wantBg) {
            if (current2) {
                UiTheme::applyBg(s_queueRow[i], tok::Color::AccentSoft);
            } else {
                lv_obj_set_style_bg_opa(s_queueRow[i], LV_OPA_TRANSP, LV_PART_MAIN);
            }
            s_queueRowBg[i] = wantBg;
        }
        setVisible(s_queueBar[i], current2);
    }

    /* 操作区：四态下只置灰，不移动不隐藏（S7 §7.1） */
    const bool opEnabled = normal;
    for (lv_obj_t *obj : {s_prevButton, s_playButton, s_nextButton, s_lyricButton}) {
        lv_obj_set_style_opa(obj, opEnabled ? LV_OPA_COVER : LV_OPA_40, LV_PART_MAIN);
        if (opEnabled) {
            lv_obj_add_flag(obj, LV_OBJ_FLAG_CLICKABLE);
        } else {
            lv_obj_clear_flag(obj, LV_OBJ_FLAG_CLICKABLE);
        }
    }

    if (normal) {
        const int32_t fill = s_dragging
                                 ? s_dragPermille
                                 : (vm.playerState == PlayingPlayerState::Ended
                                        ? 1000
                                        : ratioPermille(vm.positionMs, vm.durationMs));
        applyProgressBuffer(vm.playerState == PlayingPlayerState::Ended
                                ? 1000
                                : ratioPermille(vm.bufferedMs, vm.durationMs));
        if (!s_fillAnimating || s_dragging) {
            applyProgressFill(fill);
        }
        formatTime(s_dragging || vm.playerState != PlayingPlayerState::Ended ? shownMs : vm.durationMs, text,
                   sizeof(text));
        setText(s_timeElapsed, text);
        formatTime(vm.durationMs, text, sizeof(text));
        setText(s_timeDuration, text);
    } else {
        applyProgressBuffer(0);
        if (!s_fillAnimating) {
            applyProgressFill(0);
        }
        setText(s_timeElapsed, "--:--");
        setText(s_timeDuration, "--:--");
    }

    /* 播放键图标由 250ms 交叉淡入换，动画期间不直接改图标 */
    if (!s_playIconAnimating && s_playIconId != currentPlayIcon()) {
        s_playIconId = currentPlayIcon();
        UiIcon::apply(s_playIcon, s_playIconId, szDu(tok::Size::TransportPlayIcon));
    }

    const bool buffering = normal && vm.playerState == PlayingPlayerState::Buffering;
    setPlayRing(buffering);
    setHandleRing(buffering);

    /* 手动滚动提示条：倒计时文字每秒更新一次（S7 §4.2） */
    const bool hintVisible = normal && lyricMode && vm.lyricStatus == PlayingLyricStatus::ManualScroll;
    if (hintVisible) {
        const int32_t seconds =
            (vm.manualScrollMs + plDu(tok::Playing::LyricManualHintTickMs) - 1) / plDu(tok::Playing::LyricManualHintTickMs);
        if (seconds != s_lastManualSeconds) {
            s_lastManualSeconds = seconds;
            /* 提示条只放文案：LV_SYMBOL_LEFT 属于页面自绘图标（lint L15） */
            std::snprintf(text, sizeof(text), "%d 秒后回到当前句", static_cast<int>(seconds));
            setText(s_lyricHintText, text);
        }
    } else {
        s_lastManualSeconds = -1;
    }
    if (hintVisible != (s_lastHintVisible == 1)) {
        s_lastHintVisible = hintVisible ? 1 : 0;
        setHintVisible(hintVisible);
    }

    /* 图标字号跟随板型；板型没变时不重复设置 */
    const int32_t du = UiBoard::duX100();
    if (du != s_iconDu) {
        s_iconDu = du;
        UiIcon::apply(s_state[kGrpStateEmpty - kGrpStateEmpty].icon, UiIconId::EmptyBox,
                      plDu(tok::Playing::EmptyStateIcon));
        UiIcon::apply(s_state[kGrpStateError - kGrpStateEmpty].icon, UiIconId::Error,
                      plDu(tok::Playing::ErrorStateIcon));
        UiIcon::apply(s_lyricEmptyIcon, UiIconId::NoLyrics, plDu(tok::Playing::LyricEmptyIcon));
        UiIcon::apply(s_prevIcon, UiIconId::Prev, szDu(tok::Size::TransportSideIcon));
        UiIcon::apply(s_nextIcon, UiIconId::Next, szDu(tok::Size::TransportSideIcon));
        UiIcon::apply(s_speakerIcon, UiIconId::Speaker, szDu(tok::Size::TransportAuxIcon));
        UiIcon::apply(s_lyricButtonIcon, UiIconId::Lyric, szDu(tok::Size::TransportAuxIcon));
        if (!s_playIconAnimating) {
            UiIcon::apply(s_playIcon, currentPlayIcon(), szDu(tok::Size::TransportPlayIcon));
        }
    }

    /* 图标着色：主题切换直接落色，状态变化走 250ms 换色 */
    setIconTint(s_speakerTint, vm.muted ? tok::Color::TextTertiary : tok::Color::TextSecondary, !s_tintDirty);
    setIconTint(s_lyricButtonTint,
                vm.viewMode == PlayingViewMode::Lyric ? tok::Color::AccentBase : tok::Color::TextSecondary,
                !s_tintDirty);
    s_tintDirty = false;

    setSkeletonBreathing(loading || s_groupWant[kGrpLyricSkel]);
}

/* 交叉淡入：旧内容淡出 → 落新内容 → 新内容淡入（S7 §2.5 / §3） */
void startCrossfade(uint32_t mask)
{
    s_crossfading = true;
    s_fadeMask = mask;
    startAnim(&s_fadeOpa, fadeOpaStep, 255, 0, ui::motion(tok::Motion::DurationFade) / 2, lv_anim_path_linear,
              crossfadeOutReady);
}

void crossfadeOutReady(lv_anim_t *anim)
{
    (void)anim;
    renderContent();

    /* 只把该出现的组淡入，其余直接落 0 */
    uint32_t mask = 0;
    for (std::size_t g = 0; g < kGrpCount; ++g) {
        if ((s_fadeMask & (1U << g)) == 0U) {
            continue;
        }
        if (s_groupWant[g]) {
            mask |= (1U << g);
        } else {
            applyGroupOpa(g, 0);
        }
    }
    s_fadeMask = mask;
    if (mask == 0U) {
        s_crossfading = false;
        return;
    }
    startAnim(&s_fadeOpa, fadeOpaStep, 0, 255, ui::motion(tok::Motion::DurationFade) / 2, lv_anim_path_linear,
              crossfadeInReady);
}

void playIconOutReady(lv_anim_t *anim)
{
    (void)anim;
    UiIcon::apply(s_playIcon, currentPlayIcon(), szDu(tok::Size::TransportPlayIcon));
    s_playIconAnimating = false;
    startAnim(&s_playIconOpa, playIconOpaStep, 0, 255, ui::motion(tok::Motion::DurationFade) / 2);
}

/* ---------- 布局 ---------- */
void layoutInfo(int32_t contentX, int32_t contentW, int32_t coverDu, int32_t titleLines)
{
    const int32_t coverPx = UiBoard::px(coverDu);
    const int32_t coverTopPx = szPx(tok::Size::CoverGapTop);
    const int32_t titleTopPx = coverTopPx + coverPx + plPx(tok::Playing::MetaGapTop);
    const int32_t titlePitchPx = plPx(tok::Playing::MetaTitleLineHeight);
    const int32_t sourceTopPx = titleTopPx + titlePitchPx * titleLines + plPx(tok::Playing::MetaSourceGap);
    const int32_t sourceH = plPx(tok::Playing::MetaSourceHeight);

    /* 组高必须盖住标题与来源行，否则子对象会被父容器裁掉 */
    lv_obj_set_pos(s_infoGroup, 0, 0);
    lv_obj_set_size(s_infoGroup, contentX + contentW, sourceTopPx + sourceH);
    lv_obj_set_pos(s_cover, contentX + (contentW - coverPx) / 2, coverTopPx);
    lv_obj_set_size(s_cover, coverPx, coverPx);

    /* 时长角标贴右下角，留 10du 内边距 */
    lv_obj_update_layout(s_coverBadge);
    const int32_t badgeInset = plPx(tok::Playing::CoverBadgeInset);
    lv_obj_align(s_coverBadge, LV_ALIGN_BOTTOM_RIGHT, -badgeInset, -badgeInset);

    /* 曲目名：行距摆成 pitch = 28du，框高 = 28du × t，超出由 DOTS 在末行收尾 */
    const lv_font_t *titleFont = UiFont::get(tok::Type::Title, UiWeight::SemiBold);
    lv_obj_set_style_text_line_space(s_title, clampInt(titlePitchPx - lv_font_get_line_height(titleFont), 0,
                                                       titlePitchPx),
                                     LV_PART_MAIN);
    lv_obj_set_pos(s_title, contentX, titleTopPx);
    lv_obj_set_size(s_title, contentW, titlePitchPx * titleLines);

    lv_obj_set_pos(s_source, contentX, sourceTopPx);
    lv_obj_set_size(s_source, contentW, sourceH);

    /* 加载态骨架：与真实版式同位，占位不塌陷（S7 §7.2） */
    lv_obj_set_pos(s_infoSkel, 0, 0);
    lv_obj_set_size(s_infoSkel, contentX + contentW, sourceTopPx + sourceH);
    lv_obj_set_pos(s_skelCover, contentX + (contentW - coverPx) / 2, coverTopPx);
    lv_obj_set_size(s_skelCover, coverPx, coverPx);
    lv_obj_set_pos(s_skelTitle1, contentX + (contentW - plPx(tok::Playing::SkeletonTitleW1)) / 2, titleTopPx);
    lv_obj_set_pos(s_skelTitle2, contentX + (contentW - plPx(tok::Playing::SkeletonTitleW2)) / 2,
                   titleTopPx + plPx(tok::Playing::SkeletonTitleH) + plPx(tok::Playing::SkeletonTitleGap));
    lv_obj_set_pos(s_skelSource, contentX + (contentW - plPx(tok::Playing::SkeletonSourceW)) / 2, sourceTopPx);

    /* 空态 / 错误态：保留 210du 封面位，整块在剩余信息区内垂直居中（S7 §7.3 / §7.4） */
    const int32_t reservedPx = coverTopPx + coverPx;
    const int32_t iconPx = plPx(tok::Playing::EmptyStateIcon);
    const int32_t gapPx = plPx(tok::Playing::EmptyStateGap);
    const int32_t mainPx = lv_font_get_line_height(UiFont::get(tok::Type::Body, UiWeight::Regular));
    const int32_t subLinePx = lv_font_get_line_height(UiFont::get(tok::Type::Caption, UiWeight::Regular));
    const int32_t sectionPx = szPx(tok::Size::LayoutSectionGap);

    for (std::size_t i = 0; i < kStateBlocks; ++i) {
        const bool error = (i + kGrpStateEmpty) == kGrpStateError;
        StateBlock &block = s_state[i];

        const int32_t buttonW = error ? plPx(tok::Playing::ErrorStateRetryW) : plPx(tok::Playing::EmptyStateButtonW);
        const int32_t buttonH = error ? plPx(tok::Playing::ErrorStateRetryH) : plPx(tok::Playing::EmptyStateButtonH);
        const int32_t subPx = subLinePx * (error ? plDu(tok::Playing::ErrorStateMaxLines) : 1);
        const int32_t blockPx = iconPx + gapPx + mainPx + gapPx + subPx + sectionPx + buttonH;
        const int32_t blockTopPx = reservedPx + (UiBoard::px(s_lastInfoDu) - reservedPx - blockPx) / 2;

        lv_obj_set_pos(block.group, 0, 0);
        lv_obj_set_size(block.group, contentX + contentW, UiBoard::px(s_lastInfoDu));
        lv_obj_set_pos(block.icon, contentX + (contentW - iconPx) / 2, blockTopPx);
        lv_obj_set_pos(block.main, contentX, blockTopPx + iconPx + gapPx);
        lv_obj_set_size(block.main, contentW, mainPx);
        lv_obj_set_pos(block.sub, contentX, blockTopPx + iconPx + gapPx + mainPx + gapPx);
        lv_obj_set_size(block.sub, contentW, subPx);
        lv_obj_set_pos(block.button, contentX + (contentW - buttonW) / 2,
                       blockTopPx + iconPx + gapPx + mainPx + gapPx + subPx + sectionPx);
        lv_obj_set_size(block.button, buttonW, buttonH);
    }
}

void layoutLyric(int32_t contentW, int32_t slotDu)
{
    const PlayingVm &vm = playingVm();
    const lv_font_t *font = UiFont::get(tok::Type::Body, UiWeight::Regular);

    const int32_t stepDu = szDu(tok::Size::LyricLineHeight) + szDu(tok::Size::LyricLineGap);
    const int32_t stepPx = UiBoard::px(stepDu);
    const int32_t lineSpacePx = clampInt(stepPx - lv_font_get_line_height(font), 0, stepPx);
    const int32_t slotPx = UiBoard::px(slotDu);

    lv_obj_set_pos(s_lyricView, 0, 0);
    lv_obj_set_size(s_lyricView, contentW, slotPx);

    int32_t yPx = 0;
    for (std::size_t i = 0; i < kLyricLines; ++i) {
        if (i >= vm.lyricCount) {
            setVisible(s_lyricLine[i], false);
            continue;
        }
        const int32_t heightPx = stepPx * wrapLines(vm.lyrics[i].text, font, lineSpacePx, contentW);
        if (s_lyricLineW[i] == contentW && s_lyricLineH[i] == heightPx && s_lyricLineY[i] == yPx &&
            s_lyricLineSpace[i] == lineSpacePx) {
            yPx += heightPx;
            continue;
        }
        s_lyricLineW[i] = contentW;
        s_lyricLineH[i] = heightPx;
        s_lyricLineY[i] = yPx;
        s_lyricLineSpace[i] = lineSpacePx;
        lv_obj_set_style_text_line_space(s_lyricLine[i], lineSpacePx, LV_PART_MAIN);
        lv_obj_set_pos(s_lyricLine[i], 0, yPx);
        lv_obj_set_size(s_lyricLine[i], contentW, heightPx);
        setVisible(s_lyricLine[i], true);
        yPx += heightPx;
    }

    lv_obj_set_pos(s_lyricSkel, 0, 0);
    lv_obj_set_size(s_lyricSkel, contentW, slotPx);
    for (std::size_t i = 0; i < kLyricSkelBars; ++i) {
        lv_obj_set_pos(s_lyricSkelBar[i], 0, stepPx * static_cast<int32_t>(i));
    }

    /* 无歌词空态：整块在歌词区内垂直居中（S7 §4.3） */
    const int32_t iconPx = plPx(tok::Playing::LyricEmptyIcon);
    const int32_t gapPx = plPx(tok::Playing::LyricEmptyGap);
    const int32_t mainPx = lv_font_get_line_height(UiFont::get(tok::Type::Body, UiWeight::Regular));
    const int32_t subPx = lv_font_get_line_height(UiFont::get(tok::Type::Caption, UiWeight::Regular));
    const int32_t blockPx = iconPx + gapPx + mainPx + gapPx + subPx;
    const int32_t blockTopPx = (slotPx - blockPx) / 2;
    lv_obj_set_pos(s_lyricEmpty, 0, 0);
    lv_obj_set_size(s_lyricEmpty, contentW, slotPx);
    lv_obj_set_pos(s_lyricEmptyIcon, (contentW - iconPx) / 2, blockTopPx);
    lv_obj_set_pos(s_lyricEmptyMain, 0, blockTopPx + iconPx + gapPx);
    lv_obj_set_size(s_lyricEmptyMain, contentW, mainPx);
    lv_obj_set_pos(s_lyricEmptySub, 0, blockTopPx + iconPx + gapPx + mainPx + gapPx);
    lv_obj_set_size(s_lyricEmptySub, contentW, subPx);

    const int32_t fadePx = szPx(tok::Size::LyricFadeMask);
    lv_obj_set_pos(s_lyricFadeTop, 0, 0);
    lv_obj_set_size(s_lyricFadeTop, contentW, fadePx);
    lv_obj_set_pos(s_lyricFadeBottom, 0, slotPx - fadePx);
    lv_obj_set_size(s_lyricFadeBottom, contentW, fadePx);

    /* 提示条浮在歌词区顶部、渐隐遮罩之上，不占布局高度 */
    lv_obj_set_pos(s_lyricHint, 0, 0);
    lv_obj_set_size(s_lyricHint, contentW, plPx(tok::Playing::LyricManualHintHeight));
    lv_obj_set_pos(s_lyricHintText, 0, (plPx(tok::Playing::LyricManualHintHeight) -
                                       lv_font_get_line_height(UiFont::get(tok::Type::Caption, UiWeight::Regular))) /
                                          2);
    lv_obj_set_size(s_lyricHintText, contentW, lv_font_get_line_height(UiFont::get(tok::Type::Caption, UiWeight::Regular)));
}

void layoutQueue(int32_t contentW, int32_t slotDu)
{
    const PlayingVm &vm = playingVm();
    const lv_font_t *durationFont = UiFont::get(tok::Type::Caption, UiWeight::Regular);

    const int32_t headerPx = plPx(tok::Playing::QueueHeaderHeight);
    const int32_t headerGapPx = plPx(tok::Playing::QueueHeaderGap);
    const int32_t slotPx = UiBoard::px(slotDu);

    lv_obj_set_pos(s_queueView, 0, 0);
    lv_obj_set_size(s_queueView, contentW, slotPx);
    lv_obj_set_pos(s_queueHeaderLeft, 0, 0);
    lv_obj_set_size(s_queueHeaderLeft, contentW, headerPx);
    lv_obj_set_pos(s_queueHeaderRight, 0, 0);
    lv_obj_set_size(s_queueHeaderRight, contentW, headerPx);

    /* §4.1：avail / Qmax / Q / base / extra，全部在 du 上算，再统一换算 */
    const int32_t availDu = slotDu - plDu(tok::Playing::QueueHeaderHeight) - plDu(tok::Playing::QueueHeaderGap);
    const int32_t stepDu = plDu(tok::Playing::QueueRowHeight) + plDu(tok::Playing::QueueRowGap);
    const int32_t qMaxDu = stepDu > 0 ? (availDu + plDu(tok::Playing::QueueRowGap)) / stepDu : 0;
    const int32_t q = clampInt(vm.queueCount, 0,
                               qMaxDu < 0 ? 0 : (qMaxDu > static_cast<int32_t>(kQueueRows)
                                                     ? static_cast<int32_t>(kQueueRows)
                                                     : qMaxDu));

    const int32_t baseDu = plDu(tok::Playing::QueueRowHeight) * q + plDu(tok::Playing::QueueRowGap) * (q > 0 ? q - 1 : 0);
    const int32_t extraDu = availDu - baseDu;

    int32_t rowDu = plDu(tok::Playing::QueueRowHeight);
    int32_t gapDu = plDu(tok::Playing::QueueRowGap);
    if (q >= 2 && q == qMaxDu) {
        /* 队列足够长：均分到 Q−1 个行间距 */
        gapDu = clampInt(gapDu + extraDu / (q - 1), plDu(tok::Playing::QueueRowGap),
                         plDu(tok::Playing::QueueRowGapMax));
    } else if (q > 0 && q < qMaxDu) {
        /* 队列不足：先在 48–72du 内放大条目，仍不足则保留底部留白（§4.5 例外） */
        rowDu = clampInt(rowDu + extraDu / q, plDu(tok::Playing::QueueRowHeight),
                         plDu(tok::Playing::QueueRowHeightMax));
    }

    const int32_t rowPx = UiBoard::px(rowDu);
    const int32_t gapPx = UiBoard::px(gapDu);

    const int32_t barPx = plPx(tok::Playing::QueueCurrentBar);
    const int32_t thumbPx = plPx(tok::Playing::QueueThumb);
    const int32_t thumbGapPx = plPx(tok::Playing::QueueThumbGap);
    const int32_t durationGapPx = plPx(tok::Playing::QueueDurationGap);
    const int32_t durationMinPx = plPx(tok::Playing::QueueDurationMinWidth);
    const int32_t textGapPx = plPx(tok::Playing::QueueRowTextGap);
    const int32_t titleHeightPx = lv_font_get_line_height(UiFont::get(tok::Type::Body, UiWeight::Medium));
    const int32_t subtitleHeightPx = lv_font_get_line_height(UiFont::get(tok::Type::Caption, UiWeight::Regular));

    int32_t yPx = headerPx + headerGapPx;
    int32_t currentTopPx = 0;
    for (std::size_t i = 0; i < kQueueRows; ++i) {
        if (static_cast<int32_t>(i) >= q) {
            setVisible(s_queueRow[i], false);
            continue;
        }
        lv_obj_set_pos(s_queueRow[i], 0, yPx);
        lv_obj_set_size(s_queueRow[i], contentW, rowPx);
        if (static_cast<int32_t>(i) == vm.queueIndex) {
            currentTopPx = yPx;
        }

        lv_obj_set_pos(s_queueBar[i], 0, (rowPx - plPx(tok::Playing::QueueCurrentBarHeight)) / 2);
        lv_obj_set_size(s_queueBar[i], barPx, plPx(tok::Playing::QueueCurrentBarHeight));

        /* 竖条位恒定占位，当前 / 非当前条目的文字不随高亮左右位移 */
        lv_obj_set_pos(s_queueThumb[i], barPx, (rowPx - thumbPx) / 2);
        lv_obj_set_size(s_queueThumb[i], thumbPx, thumbPx);

        const char *durationText = vm.queue[i].available ? vm.queue[i].duration : "云端";
        const int32_t durationPx = clampInt(measureText(durationText, durationFont), durationMinPx, contentW / 2);
        lv_obj_set_size(s_queueDuration[i], durationPx, subtitleHeightPx);
        lv_obj_set_pos(s_queueDuration[i], contentW - durationPx, (rowPx - subtitleHeightPx) / 2);

        const int32_t textX = barPx + thumbPx + thumbGapPx;
        const int32_t textW = contentW - textX - durationGapPx - durationPx;
        const int32_t blockPx = titleHeightPx + textGapPx + subtitleHeightPx;
        const int32_t textY = (rowPx - blockPx) / 2;
        lv_obj_set_pos(s_queueTitle[i], textX, textY);
        lv_obj_set_size(s_queueTitle[i], textW > 0 ? textW : 0, titleHeightPx);
        lv_obj_set_pos(s_queueSubtitle[i], textX, textY + titleHeightPx + textGapPx);
        lv_obj_set_size(s_queueSubtitle[i], textW > 0 ? textW : 0, subtitleHeightPx);

        setVisible(s_queueRow[i], true);
        yPx += rowPx + gapPx;
    }

    /* 尾部提示：队列已全部显示且底部确实还有留白时才出现（§4.5） */
    const int32_t usedPx = q > 0 ? rowPx * q + gapPx * (q - 1) : 0;
    const int32_t availPx = UiBoard::px(availDu);
    const int32_t tailPx = plPx(tok::Playing::QueueTailHeight);
    const int32_t tailGapPx = plPx(tok::Playing::QueueTailGap);
    const bool showTail = static_cast<int32_t>(q) == vm.queueCount && availPx - usedPx >= tailGapPx + tailPx;
    lv_obj_set_pos(s_queueTail, 0, headerPx + headerGapPx + usedPx + tailGapPx);
    lv_obj_set_size(s_queueTail, contentW, tailPx);
    setVisible(s_queueTail, showTail);

    /* 进入队列态时当前条目滚到可视区顶部（S7 §5.4） */
    animQueueScrollTo(currentTopPx - headerPx, s_enterQueuePending);
    s_enterQueuePending = false;
}

void layoutOp(int32_t contentX, int32_t contentW, int32_t opDu, int32_t contentH)
{
    const int32_t opPx = UiBoard::px(opDu);
    lv_obj_set_pos(s_op, 0, contentH - opPx);
    lv_obj_set_size(s_op, contentW + 2 * contentX, opPx);

    const int32_t rowPx = plPx(tok::Playing::ProgressRowHeight);
    const int32_t trackPx = plPx(tok::Playing::ProgressHeight);
    const int32_t hitPx = plPx(tok::Playing::ProgressHitHeight);
    const int32_t handlePx = plPx(tok::Playing::ProgressHandle);
    const int32_t hitExpandPx = (hitPx - rowPx) / 2;

    /* 1 上内边距 24 + 2 进度条 12；命中区上下各外扩到 44du */
    const int32_t rowTopPx = plPx(tok::Playing::OpPadTop);
    lv_obj_set_pos(s_progressHit, contentX, rowTopPx - hitExpandPx);
    lv_obj_set_size(s_progressHit, contentW, hitPx);

    lv_obj_set_pos(s_progressTrack, 0, (hitPx - trackPx) / 2);
    lv_obj_set_size(s_progressTrack, contentW, trackPx);

    s_trackW = contentW;
    lv_obj_set_pos(s_progressBuffer, 0, 0);
    lv_obj_set_height(s_progressBuffer, trackPx);
    lv_obj_set_pos(s_progressFill, 0, 0);
    lv_obj_set_height(s_progressFill, trackPx);
    applyProgressBuffer(s_bufferPermille);
    if (!s_fillAnimating) {
        applyProgressFill(s_fillPermille);
    }

    if (s_handlePx <= 0) {
        s_handlePx = handlePx;
    }
    placeHandle();

    const int32_t ringPx = plPx(tok::Playing::ProgressRingDiameter) + 2 * plPx(tok::Playing::ProgressRingStroke);
    lv_obj_set_pos(s_progressRing, 0, (hitPx - ringPx) / 2);
    lv_obj_set_size(s_progressRing, ringPx, ringPx);

    /* 3 时间行 16，各占内容宽的一半 */
    const int32_t timePx = plPx(tok::Playing::TimeRow);
    const int32_t timeTopPx = rowTopPx + rowPx + plPx(tok::Playing::TimeRowGapTop);
    lv_obj_set_pos(s_timeElapsed, contentX, timeTopPx);
    lv_obj_set_size(s_timeElapsed, contentW / 2, timePx);
    lv_obj_set_pos(s_timeDuration, contentX + contentW / 2, timeTopPx);
    lv_obj_set_size(s_timeDuration, contentW - contentW / 2, timePx);

    /* 4 TransportBar 64：48 + 24 + 64 + 24 + 48 = 208du，在内容宽内居中 */
    const int32_t playPx = szPx(tok::Size::TransportPlay);
    const int32_t sidePx = szPx(tok::Size::TransportSide);
    const int32_t transportGapPx = szPx(tok::Size::TransportGap);
    const int32_t transportTopPx = timeTopPx + timePx + plPx(tok::Playing::TransportGapTop);
    const int32_t transportW = sidePx + transportGapPx + playPx + transportGapPx + sidePx;
    const int32_t transportX = contentX + (contentW - transportW) / 2;

    lv_obj_set_pos(s_prevButton, transportX, transportTopPx);
    lv_obj_set_size(s_prevButton, sidePx, playPx);
    lv_obj_set_pos(s_playButton, transportX + sidePx + transportGapPx, transportTopPx);
    lv_obj_set_size(s_playButton, playPx, playPx);
    lv_obj_set_pos(s_nextButton, transportX + sidePx + transportGapPx + playPx + transportGapPx, transportTopPx);
    lv_obj_set_size(s_nextButton, sidePx, playPx);

    /* 缓冲环画在播放键外圈：半径 18du + 描边 4du */
    const int32_t playRingPx =
        2 * (plPx(tok::Playing::PlayKeyBufferRingRadius) + plPx(tok::Playing::PlayKeyBufferRingStroke));
    lv_obj_set_pos(s_playRing, (playPx - playRingPx) / 2, (playPx - playRingPx) / 2);
    lv_obj_set_size(s_playRing, playRingPx, playRingPx);

    /* 5 辅助行 44：speaker 左、lyric 右 */
    const int32_t auxPx = szPx(tok::Size::TransportAuxRow);
    const int32_t auxTopPx = transportTopPx + playPx + plPx(tok::Playing::AuxRowGapTop);
    lv_obj_set_pos(s_speakerButton, contentX, auxTopPx);
    lv_obj_set_size(s_speakerButton, auxPx, auxPx);
    lv_obj_set_pos(s_lyricButton, contentX + contentW - auxPx, auxTopPx);
    lv_obj_set_size(s_lyricButton, auxPx, auxPx);
}

/* ---------- 音量 Sheet（S7 §6.1） ---------- */
void applyVolume()
{
    if (s_volTrack == nullptr) {
        return;
    }
    PlayingVm &vm = playingVm();
    const int32_t trackW = plPx(tok::Playing::VolumeTrackWidth);
    const int32_t trackH = plPx(tok::Playing::VolumeTrackHeight);
    const int32_t idlePx = plPx(tok::Playing::VolumeHandle);
    const int32_t activePx = plPx(tok::Playing::VolumeHandleActive);
    const int32_t handlePx = idlePx + (activePx - idlePx) * s_volHandleMix / 1000;
    const int32_t fillPx = trackW * clampInt(vm.volumePermille, 0, 1000) / 1000;

    lv_obj_set_size(s_volFill, fillPx, trackH);
    lv_obj_set_size(s_volHandle, handlePx, handlePx);
    lv_obj_set_pos(s_volHandle, fillPx - handlePx / 2, (plPx(tok::Playing::ProgressHitHeight) - handlePx) / 2);

    char text[16];
    std::snprintf(text, sizeof(text), "%d%%", static_cast<int>(vm.volumePermille / 10));
    setText(s_volPercent, text);
    UiTheme::applyTextColor(s_volIcon, vm.muted ? tok::Color::TextTertiary : tok::Color::TextSecondary);
}

void volHandleMixStep(void *var, int32_t value)
{
    (void)var;
    s_volHandleMix = value;
    applyVolume();
}

void setVolHandleActive(bool active)
{
    const int32_t target = active ? 1000 : 0;
    if (s_volHandleMix == target) {
        return;
    }
    startAnim(&s_volHandleMix, volHandleMixStep, s_volHandleMix, target, ui::motion(tok::Motion::DurationPress),
              lv_anim_path_linear);
}

void onVolumeEvent(lv_event_t *e)
{
    const lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_PRESSED) {
        setVolHandleActive(true);
    } else if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) {
        setVolHandleActive(false);
        return;
    }

    lv_indev_t *indev = lv_indev_active();
    if (indev == nullptr) {
        return;
    }
    lv_point_t point{};
    lv_indev_get_point(indev, &point);

    lv_area_t area{};
    lv_obj_get_coords(s_volTrack, &area);
    const int32_t trackW = area.x2 - area.x1 + 1;
    if (trackW <= 0) {
        return;
    }

    PlayingVm &vm = playingVm();
    vm.volumePermille = clampInt((point.x - area.x1) * 1000 / trackW, 0, 1000);
    /* 拖到 0 即静音，从 0 拖起解除静音；不设独立静音键（S8 §9.2 / §9.3） */
    vm.muted = vm.volumePermille == 0;
    applyVolume();
}

void buildVolumeContent(lv_obj_t *parent, void *user)
{
    (void)user;
    const int32_t iconPx = plPx(tok::Playing::VolumeIcon);
    const int32_t iconGapPx = plPx(tok::Playing::VolumeIconGap);
    const int32_t trackW = plPx(tok::Playing::VolumeTrackWidth);
    const int32_t trackH = plPx(tok::Playing::VolumeTrackHeight);
    const int32_t hitH = plPx(tok::Playing::ProgressHitHeight);
    const int32_t percentW = plPx(tok::Playing::VolumePercentWidth);
    const int32_t rowW = iconPx + iconGapPx + trackW + iconGapPx + percentW;
    const int32_t rowX = (lv_obj_get_content_width(parent) - rowW) / 2;
    const int32_t trackX = rowX + iconPx + iconGapPx;

    s_volIcon = makeIcon(parent, UiIconId::Speaker, plDu(tok::Playing::VolumeIcon));
    lv_obj_set_pos(s_volIcon, rowX, (hitH - iconPx) / 2);

    /* 命中区 146×44du 盖住轨道，轨道本身不吃手势 */
    lv_obj_t *hit = makeBox(parent);
    lv_obj_add_flag(hit, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_pos(hit, trackX, 0);
    lv_obj_set_size(hit, trackW, hitH);
    lv_obj_add_event_cb(hit, onVolumeEvent, LV_EVENT_PRESSED, nullptr);
    lv_obj_add_event_cb(hit, onVolumeEvent, LV_EVENT_PRESSING, nullptr);
    lv_obj_add_event_cb(hit, onVolumeEvent, LV_EVENT_RELEASED, nullptr);
    lv_obj_add_event_cb(hit, onVolumeEvent, LV_EVENT_PRESS_LOST, nullptr);

    s_volTrack = makeGhost(hit);
    lv_obj_set_style_radius(s_volTrack, plPx(tok::Playing::VolumeTrackRadius), LV_PART_MAIN);
    UiTheme::applyBg(s_volTrack, tok::Color::Skeleton);
    lv_obj_set_pos(s_volTrack, 0, (hitH - trackH) / 2);
    lv_obj_set_size(s_volTrack, trackW, trackH);

    s_volFill = makeGhost(s_volTrack);
    lv_obj_set_style_radius(s_volFill, plPx(tok::Playing::VolumeTrackRadius), LV_PART_MAIN);
    UiTheme::applyBg(s_volFill, tok::Color::AccentBase);

    s_volHandle = makeGhost(hit);
    lv_obj_set_style_radius(s_volHandle, LV_RADIUS_CIRCLE, LV_PART_MAIN);
    UiTheme::applyBg(s_volHandle, tok::Color::BgElevated);
    UiTheme::applyBorder(s_volHandle, tok::Color::LineHairline, 1);

    /* 百分比固定宽 40du 右对齐，数值跳动时右侧不抖 */
    s_volPercent = makeLine(parent, tok::Type::Caption, UiWeight::Regular, tok::Color::TextSecondary);
    lv_obj_set_style_text_align(s_volPercent, LV_TEXT_ALIGN_RIGHT, LV_PART_MAIN);
    lv_obj_set_pos(s_volPercent, trackX + trackW + iconGapPx, 0);
    lv_obj_set_size(s_volPercent, percentW, hitH);

    s_volHandleMix = 0;
    applyVolume();
}

void onVolumeDone(void *user)
{
    (void)user;
    s_volTrack = nullptr;
    s_volFill = nullptr;
    s_volHandle = nullptr;
    s_volPercent = nullptr;
    s_volIcon = nullptr;
    UiOverlay::closeSheet();
}

void stopAll()
{
    for (std::size_t g = 0; g < kGrpCount; ++g) {
        applyGroupOpa(g, 255);
    }
    lv_anim_delete(&s_fadeOpa, fadeOpaStep);
    lv_anim_delete(&s_playIconOpa, playIconOpaStep);
    lv_anim_delete(&s_playScale, keyScaleStep);
    lv_anim_delete(&s_playRingOpa, playRingOpaStep);
    lv_anim_delete(&s_playRingAngle, playRingAngleStep);
    lv_anim_delete(&s_fillPermille, fillStep);
    lv_anim_delete(&s_handleRingOpa, handleRingOpaStep);
    lv_anim_delete(&s_handleRingAngle, handleRingAngleStep);
    lv_anim_delete(&s_hintOpa, hintOpaStep);
    lv_anim_delete(&s_lyricScrollY, lyricScrollStep);
    lv_anim_delete(&s_queueScrollY, queueScrollStep);
    lv_anim_delete(&s_skelBreath, skelBreathStep);
    lv_anim_delete(&s_speakerTint, tintStep);
    lv_anim_delete(&s_lyricButtonTint, tintStep);
    lv_anim_delete(&s_handlePx, handleSizeStep);
    lv_anim_delete(&s_volHandleMix, volHandleMixStep);
    lv_anim_delete(&s_prevScale, keyScaleStep);
    lv_anim_delete(&s_nextScale, keyScaleStep);
    for (std::size_t i = 0; i < kLyricLines; ++i) {
        lv_anim_delete(&s_lyricMix[i], lyricMixStep);
    }
}

}  // namespace

void build(lv_obj_t *root)
{
    stopAll();
    s_root = root;
    s_skelBarCount = 0;
    s_lastMode = -1;
    s_iconDu = -1;
    s_lastQueueIndex = -1;
    s_lastViewMode = -1;
    s_lastPageState = -1;
    s_lastLyricStatus = -1;
    s_lastOffline = -1;
    s_lastLyricCount = -1;
    s_lastPlayerState = -1;
    s_lastManualSeconds = -1;
    s_lastHintVisible = -1;
    /* 底色缓存与按压行作废：重建后必须重新断言一遍 */
    for (std::size_t i = 0; i < kQueueRows; ++i) {
        s_queueRowBg[i] = -1;
    }
    s_pressedRow = nullptr;
    s_crossfading = false;
    s_playIconAnimating = false;
    s_layoutDirty = true;
    s_enterQueuePending = false;
    s_centerPending = false;
    s_fadeMask = 0;
    s_fadeOpa = 255;
    s_playIconOpa = 255;
    s_playScale = 1000;
    s_playRingOpa = 0;
    s_handleRingOpa = 0;
    s_hintOpa = 0;
    s_fillPermille = 0;
    s_fillAnimating = false;
    s_trackW = 0;
    s_handlePx = 0;
    s_dragging = false;
    s_dragPermille = 0;
    s_prevScale = 1000;
    s_nextScale = 1000;
    for (std::size_t i = 0; i < kLyricLines; ++i) {
        s_lyricTier[i] = 2;
        s_lyricMix[i] = 255;
        s_lyricFromArgb[i] = UiTheme::argb(tok::Color::TextSecondary);
        s_lyricToArgb[i] = s_lyricFromArgb[i];
    }

    buildInfo(root);
    buildStateBlock(root, kGrpStateEmpty, UiIconId::EmptyBox);
    buildStateBlock(root, kGrpStateError, UiIconId::Error);
    buildSlot(root);
    buildOp(root);

    for (std::size_t g = 0; g < kGrpCount; ++g) {
        applyGroupOpa(g, 0);
    }
}

void refresh()
{
    if (s_root == nullptr) {
        return;
    }
    const PlayingVm &vm = playingVm();

    const int32_t mode = static_cast<int32_t>(UiTheme::mode());
    if (mode != s_lastMode) {
        s_lastMode = mode;
        applyTheme();
    }

    const int32_t pageState = static_cast<int32_t>(vm.pageState);
    const int32_t viewMode = static_cast<int32_t>(vm.viewMode);
    const int32_t lyricStatus = static_cast<int32_t>(vm.lyricStatus);
    const int32_t offline = vm.offline ? 1 : 0;
    const int32_t queueIndex = static_cast<int32_t>(vm.queueIndex);
    const int32_t lyricCount = static_cast<int32_t>(vm.lyricCount);

    /* 几何依赖这些量：任一变化都要重排，layout() 只在骨架变化时由框架调用 */
    if (pageState != s_lastPageState || viewMode != s_lastViewMode || lyricStatus != s_lastLyricStatus ||
        offline != s_lastOffline || queueIndex != s_lastQueueIndex || lyricCount != s_lastLyricCount) {
        s_layoutDirty = true;
    }
    if (s_lastViewMode >= 0 && viewMode != s_lastViewMode) {
        if (viewMode == static_cast<int32_t>(PlayingViewMode::Queue)) {
            s_enterQueuePending = true;
        } else {
            s_centerPending = true;
        }
    }
    /* 手动滚动倒计时归零 → 回到同步态：300ms 回归当前句居中（S8 §6.4） */
    if (s_lastLyricStatus == static_cast<int32_t>(PlayingLyricStatus::ManualScroll) &&
        lyricStatus == static_cast<int32_t>(PlayingLyricStatus::Synced)) {
        s_centerPending = true;
    }

    /* 切条 / 切视图 / 换状态 / 断网切换：一律走 250ms 交叉淡入（S7 §10） */
    uint32_t mask = 0;
    if (pageState != s_lastPageState || queueIndex != s_lastQueueIndex) {
        mask |= kMaskInfo | kMaskSlot;
    }
    if (viewMode != s_lastViewMode || lyricStatus != s_lastLyricStatus || offline != s_lastOffline) {
        mask |= kMaskSlot;
    }

    const bool trackChanged = queueIndex != s_lastQueueIndex;
    const bool playerToggled = s_lastPlayerState >= 0 && static_cast<int32_t>(vm.playerState) != s_lastPlayerState;

    s_lastPageState = pageState;
    s_lastViewMode = viewMode;
    s_lastLyricStatus = lyricStatus;
    s_lastOffline = offline;
    s_lastQueueIndex = queueIndex;
    s_lastLyricCount = lyricCount;
    s_lastPlayerState = static_cast<int32_t>(vm.playerState);

    /* 切条：进度条填充 300ms standard 回退到 0（S7 §2.5） */
    if (trackChanged && s_fillPermille > 0) {
        animFillTo(0, ui::motion(tok::Motion::DurationStandard));
    }

    /* 播放键：图标交叉淡入 + 键体 1.0 → 0.94 → 1.0（S7 §2.2） */
    if (playerToggled) {
        s_playIconAnimating = true;
        startAnim(&s_playIconOpa, playIconOpaStep, 255, 0, ui::motion(tok::Motion::DurationFade) / 2,
                  lv_anim_path_linear, playIconOutReady);
        const int32_t press = ui::motion(tok::Motion::DurationPress);
        lv_anim_delete(&s_playScale, keyScaleStep);
        lv_anim_t anim;
        lv_anim_init(&anim);
        lv_anim_set_var(&anim, &s_playScale);
        lv_anim_set_exec_cb(&anim, keyScaleStep);
        lv_anim_set_values(&anim, 1000, plDu(tok::Playing::PlayKeyPulseScalePermille));
        lv_anim_set_duration(&anim, press);
        lv_anim_set_playback_duration(&anim, press);
        lv_anim_set_path_cb(&anim, lv_anim_path_linear);
        lv_anim_start(&anim);
    }

    if (mask != 0U && !s_crossfading) {
        startCrossfade(mask);
        return;
    }

    renderContent();
}

void layout(const UiPageFrame &frame)
{
    if (s_root == nullptr) {
        return;
    }
    s_layoutDirty = false;
    const PlayingVm &vm = playingVm();

    const int32_t contentX = frame.insetLeft;
    const int32_t contentW = frame.w - frame.insetLeft - frame.insetRight;
    const int32_t infoDu = frame.infoHeightDu;
    s_lastInfoDu = infoDu;

    /* §4.1：曲目名行数 t → metaH → 封面降档 → slotH */
    const lv_font_t *titleFont = UiFont::get(tok::Type::Title, UiWeight::SemiBold);
    const int32_t titlePitchPx = plPx(tok::Playing::MetaTitleLineHeight);
    const int32_t titleLineSpacePx =
        clampInt(titlePitchPx - lv_font_get_line_height(titleFont), 0, titlePitchPx);
    const int32_t titleLines =
        clampInt(wrapLines(vm.trackTitle, titleFont, titleLineSpacePx, contentW), 1,
                 plDu(tok::Playing::MetaMaxTitleLines));

    const int32_t metaDu = plDu(tok::Playing::MetaGapTop) + plDu(tok::Playing::MetaTitleLineHeight) * titleLines +
                           plDu(tok::Playing::MetaSourceGap) + plDu(tok::Playing::MetaSourceHeight);

    const int32_t coverGapTopDu = szDu(tok::Size::CoverGapTop);
    const int32_t slotGapTopDu = plDu(tok::Playing::MetaGapTop);
    const int32_t stepDu = szDu(tok::Size::LyricLineHeight) + szDu(tok::Size::LyricLineGap);
    const int32_t minLinesDu = szDu(tok::Size::LyricMinLines);

    const auto slotDuFor = [&](int32_t coverDu) {
        return infoDu - coverGapTopDu - coverDu - metaDu - slotGapTopDu;
    };
    const auto linesFor = [&](int32_t slotDu) {
        return stepDu > 0 ? (slotDu + szDu(tok::Size::LyricLineGap)) / stepDu : 0;
    };

    /* 封面降档：L 必须 ≥ 4，不足时逐级下调到 96du 下界（S6 §4.1） */
    int32_t coverDu = szDu(tok::Size::CoverWidth);
    for (std::size_t i = 1; i < tok::kSizeCoverLadderCount && linesFor(slotDuFor(coverDu)) < minLinesDu; ++i) {
        coverDu = tok::kSizeCoverLadder[i];
    }
    /* §4.4 兜底：v1 全部配置落在 L5，不会为负；出现负值时按「裁剪」处理，避免负尺寸 */
    const int32_t slotDu = slotDuFor(coverDu) > 0 ? slotDuFor(coverDu) : 0;

    layoutInfo(contentX, contentW, coverDu, titleLines);

    const int32_t slotTopPx = szPx(tok::Size::CoverGapTop) + UiBoard::px(coverDu) + UiBoard::px(metaDu);
    lv_obj_set_pos(s_slot, contentX, slotTopPx);
    lv_obj_set_size(s_slot, contentW, UiBoard::px(slotDu));

    layoutLyric(contentW, slotDu);
    layoutQueue(contentW, slotDu);
    layoutOp(contentX, contentW, frame.opHeightDu, frame.h);

    /* 当前句保持在歌词区垂直中心（S6 §3.4）；自动回归走 300ms standard（S7 §4.2） */
    /* manual 要等 SCROLL_END（松手 + 惯性结束）才置位，s_dragging 是进度条拖拽；
       手指还按着歌词时两者都不成立，必须靠 userScrolling 挡住，否则每个 tick 都在跟手指
       抢容器位置，还会顺手砍掉 LVGL 自己的滚动 / 回弹动画 */
    const bool manual = vm.lyricStatus == PlayingLyricStatus::ManualScroll;
    const int32_t centerY = lyricCenterScrollY(UiBoard::px(slotDu), contentW);
    if (!manual && !s_crossfading && !s_dragging && !s_userScrolling) {
        animLyricScrollTo(centerY, s_centerPending);
        s_centerPending = false;
    }
}

void stopScrollAnim()
{
    lv_anim_delete(&s_lyricScrollY, lyricScrollStep);
    lv_anim_delete(&s_queueScrollY, queueScrollStep);
}

bool layoutDirty()
{
    return s_layoutDirty;
}

void requestCenter()
{
    s_centerPending = true;
    s_layoutDirty = true;
}

void setPressedRow(lv_obj_t *row)
{
    if (s_pressedRow == row) {
        return;
    }
    /* 上一行结束按压：作废它的缓存，让下一拍把底色重新断言成期望值 */
    if (s_pressedRow != nullptr) {
        for (std::size_t i = 0; i < kQueueRows; ++i) {
            if (s_queueRow[i] == s_pressedRow) {
                s_queueRowBg[i] = -1;
            }
        }
    }
    s_pressedRow = row;
}

void openVolumeSheet()
{
    if (UiOverlay::sheetOpen()) {
        return;
    }
    UiSheetConfig cfg;
    cfg.title = "音量";
    cfg.contentHeightDu = ui::playing(tok::Playing::ProgressHitHeight);
    cfg.buildContent = buildVolumeContent;
    cfg.primaryLabel = "完成";
    cfg.onPrimary = onVolumeDone;
    UiOverlay::sheet(cfg);
}

bool volumeSheetOpen()
{
    return UiOverlay::sheetOpen() && s_volTrack != nullptr;
}

void input(PlayingInput &out)
{
    out.lyricView = s_lyricView;
    for (std::size_t i = 0; i < PlayingInput::kLyricLines; ++i) {
        out.lyricLine[i] = i < kLyricLines ? s_lyricLine[i] : nullptr;
    }
    out.queueView = s_queueView;
    for (std::size_t i = 0; i < PlayingInput::kQueueRows; ++i) {
        out.queueRow[i] = i < kQueueRows ? s_queueRow[i] : nullptr;
    }
    out.progressHit = s_progressHit;
    out.progressTrack = s_progressTrack;
    out.lyricHint = s_lyricHint;
    out.playButton = s_playButton;
    out.prevButton = s_prevButton;
    out.nextButton = s_nextButton;
    out.speakerButton = s_speakerButton;
    out.lyricButton = s_lyricButton;
    out.stateButton[0] = s_state[0].button;
    out.stateButton[1] = s_state[1].button;
}

void setProgressPreview(bool active, int32_t permille)
{
    if (!active) {
        if (!s_dragging) {
            return;
        }
        s_dragging = false;
        s_dragPermille = 0;
        setHandleActive(false);
        renderContent();
        return;
    }

    if (!s_dragging) {
        s_dragging = true;
        /* 跟手期间填充直接跟手指，不再跑 300ms 回退动画 */
        lv_anim_delete(&s_fillPermille, fillStep);
        s_fillAnimating = false;
        setHandleActive(true);
    }
    s_dragPermille = clampInt(permille, 0, 1000);
    applyProgressFill(s_dragPermille);

    const PlayingVm &vm = playingVm();
    const int32_t previewMs = vm.durationMs * s_dragPermille / 1000;
    char text[16];
    formatTime(previewMs, text, sizeof(text));
    setText(s_timeElapsed, text);

    const uint8_t current = playingLyricIndexAt(vm, previewMs);
    for (std::size_t i = 0; i < vm.lyricCount && i < kLyricLines; ++i) {
        const int32_t tier = static_cast<int32_t>(i) < current ? 0 : (static_cast<int32_t>(i) == current ? 1 : 2);
        applyLyricTier(i, tier, true);
    }
}

/* 按压缩放：0.96 ↔ 1.0，100ms linear（S8 §13） */
void pressKey(PlayingKey key, bool down)
{
    int32_t *var = key == PlayingKey::Play ? &s_playScale
                                           : (key == PlayingKey::Prev ? &s_prevScale : &s_nextScale);
    const int32_t target = down ? ui::motion(tok::Motion::PressScalePermille) : 1000;
    if (*var == target) {
        return;
    }
    startAnim(var, keyScaleStep, *var, target, ui::motion(tok::Motion::DurationPress), lv_anim_path_linear);
}

/* 边界被拒：100ms 压到 0.96，再 300ms spring 回弹 */
void bounceSideKey(bool next)
{
    int32_t *var = next ? &s_nextScale : &s_prevScale;
    if ((next ? s_nextButton : s_prevButton) == nullptr) {
        return;
    }
    startAnim(var, keyScaleStep, *var, ui::motion(tok::Motion::PressScalePermille),
              ui::motion(tok::Motion::DurationPress), lv_anim_path_linear, sideKeySpringStart);
}

bool programmaticScroll()
{
    return s_programmaticScroll;
}

void setUserScrolling(bool on)
{
    s_userScrolling = on;
}

bool userScrolling()
{
    return s_userScrolling;
}

}  // namespace playing
