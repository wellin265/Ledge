/*
 * UI 检视台：把界面拆成一个个独立样本屏，逐个核对字号、间距与配色。
 * 样本一律用真实令牌、真实字体、真实图标渲染，数值标在样本旁边，
 * 方便按现象直接定位到某个令牌，而不是靠猜。
 *
 * 只做检视，不承载任何产品逻辑；每屏只画一个部分。
 */
#include "page_probe.hpp"

#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "esp_log.h"
#include "lvgl.h"
#include "lcd_lvgl.hpp"
#include "playing_ctl.hpp"
#include "playing_vm.hpp"
#include "playing_view.hpp"
#include "ui_framework.hpp"
#include "ui_material.hpp"
#include "voice_queue.hpp"
#include "workbench_ctl.hpp"
#include "workbench_vm.hpp"
#include "ui_board.hpp"
#include "ui_font.hpp"
#include "ui_frame.hpp"
#include "ui_gesture.hpp"
#include "ui_icon.hpp"
#include "ui_overlay.hpp"
#include "ui_page.hpp"
#include "ui_pager.hpp"
#include "ui_press.hpp"
#include "ui_statusbar.hpp"
#include "ui_theme.hpp"
#include "ui_tokens.hpp"

namespace {

constexpr const char *TAG = "PROBE";

enum class Spec : uint8_t {
    Index = 0,
    Type,
    Space,
    Color,
    Icon,
    Statusbar,
    Cover,
    Lyric,
    Progress,
    Transport,
    Queue,
    States,
    Overlay,
    Volume,
    Count
};

struct SpecInfo {
    const char *title;
    const char *note;
};

const SpecInfo kSpec[] = {
    {"目录", ""},
    {"字号阶梯", "6 级字号 × 3 字重，标注 du 与实际渲染像素"},
    {"间距与圆角", "尺寸令牌按真实长度画出来"},
    {"色板", "全部令牌色"},
    {"图标", "全部图标符号"},
    {"状态栏", "切换真实状态栏数据源，看顶部"},
    {"封面与标题", "正在播放 · 信息区"},
    {"歌词行", "正在播放 · 三档着色 / 提示条 / 无歌词空态"},
    {"进度条", "正在播放 · 静止 / 缓冲 / 拖拽"},
    {"播放控制", "正在播放 · 主键 / 侧键 / 辅助行"},
    {"队列行", "正在播放 · 当前 / 普通 / 云端未下载"},
    {"四态骨架", "正在播放 · 加载 / 空 / 错误"},
    {"覆盖层", "Toast / Banner / Sheet 触发"},
    {"音量 Sheet", "正在播放 · 音量面板"},
};

enum class Test : uint8_t {
    None = 0,
    PlayContinue,
    SheetQueue,
    QueueDrop,
    VoiceLimit,
    DarkMode,
    FrameGeometry,
    PageOrder,
    LyricStable,
    ToastText,
    Resources,
    StatusSource,
    Brightness,
    TickWrap,
    Count
};

struct TestInfo {
    const char *title;
    const char *note;
};

const TestInfo kTest[] = {
    {"", ""},
    {"切页播放不停", "标准：切到工作台时播放不停，切回本页进度立刻同步。"},
    {"Sheet 待开", "标准：上一个 Sheet 收起时开第二个，会待开，收起完成后会打开。"},
    {"队列失败计数", "标准：点「放弃」后失败计数回到 0，后面失败一条会出提示。"},
    {"语音入队超限", "标准：断网录满上限时入队失败，会有提示。"},
    {"模式切换", "标准：切到 Dark 后，框架层与页面都按令牌取色，shadow 会清 0。"},
    {"骨架布局与档位", "标准：信息区高度不会是负数；模拟小屏时夹到 0。"},
    {"按 id 切页", "标准：切页按 id 查下标，不用 navOrder 当下标。"},
    {"歌词句数保持", "标准：切到短条目后切回长条目，句数回到 16。"},
    {"Toast 截断与合并", "标准：超长文案按字符截断，不会有不完整的字符；同一文案不上屏第二次。"},
    {"载入与容量", "标准：字库与图标已载入；手势与按压表未超上限。"},
    {"状态栏数据源", "标准：注入测试数据源后，状态栏按真实数据显示。"},
    {"屏幕明度", "标准：运行时明度可调，不用改初始化序列。"},
    {"时间计数回转", "标准：计数用尽后回到起点，队列不会把未到时间的条目错看成已过时间。"},
};

lv_obj_t *s_root = nullptr;
lv_obj_t *s_header = nullptr;
lv_obj_t *s_body = nullptr;
Spec s_current = Spec::Index;
int32_t s_contentW = 0;
int32_t s_lastContentW = -1;

/* ---------- 基础构件 ---------- */

int32_t px(int32_t du)
{
    return UiBoard::px(du);
}

int32_t szPx(tok::Size id)
{
    return px(ui::size(id));
}

int32_t plPx(tok::Playing id)
{
    return px(ui::playing(id));
}

UiWeight weightOf(int32_t value)
{
    return value >= 600 ? UiWeight::SemiBold : (value >= 500 ? UiWeight::Medium : UiWeight::Regular);
}

lv_obj_t *makeBox(lv_obj_t *parent)
{
    lv_obj_t *obj = lv_obj_create(parent);
    lv_obj_remove_style_all(obj);
    lv_obj_clear_flag(obj, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_opa(obj, LV_OPA_TRANSP, LV_PART_MAIN);
    return obj;
}

lv_obj_t *makeGhost(lv_obj_t *parent)
{
    lv_obj_t *obj = makeBox(parent);
    lv_obj_clear_flag(obj, LV_OBJ_FLAG_CLICKABLE);
    return obj;
}

/* 单行文本：高度锁成一行，超出按省略号收尾 */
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

lv_obj_t *makeIcon(lv_obj_t *parent, UiIconId id, int32_t sizeDu)
{
    const int32_t sizePx = px(sizeDu);
    lv_obj_t *icon = lv_image_create(parent);
    lv_obj_set_style_pad_all(icon, 0, LV_PART_MAIN);
    lv_obj_set_size(icon, sizePx, sizePx);
    UiIcon::apply(icon, id, sizeDu);
    return icon;
}

lv_obj_t *makeSkel(lv_obj_t *parent, int32_t widthDu, int32_t heightDu, int32_t radiusPx)
{
    lv_obj_t *bar = makeGhost(parent);
    lv_obj_set_size(bar, px(widthDu), px(heightDu));
    lv_obj_set_style_radius(bar, radiusPx, LV_PART_MAIN);
    UiTheme::applyBg(bar, tok::Color::Skeleton);
    return bar;
}

/* 纵向堆叠：默认居中，alignStart 时左对齐 */
lv_obj_t *col(lv_obj_t *parent, int32_t gapPx, bool alignStart = false)
{
    lv_obj_t *obj = makeGhost(parent);
    lv_obj_set_size(obj, lv_pct(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(obj, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(obj, LV_FLEX_ALIGN_START, alignStart ? LV_FLEX_ALIGN_START : LV_FLEX_ALIGN_CENTER,
                          alignStart ? LV_FLEX_ALIGN_START : LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(obj, gapPx, LV_PART_MAIN);
    return obj;
}

lv_obj_t *row(lv_obj_t *parent, int32_t gapPx, bool alignStart = false)
{
    lv_obj_t *obj = makeGhost(parent);
    lv_obj_set_size(obj, lv_pct(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(obj, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(obj, alignStart ? LV_FLEX_ALIGN_START : LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(obj, gapPx, LV_PART_MAIN);
    return obj;
}

/* 说明文字：宽度撑满并换行，避免超宽后被父容器裁掉 */
lv_obj_t *note(lv_obj_t *parent, const char *text)
{
    lv_obj_t *label = lv_label_create(parent);
    lv_obj_set_style_pad_all(label, 0, LV_PART_MAIN);
    lv_obj_set_style_text_font(label, UiFont::get(tok::Type::Caption, UiWeight::Regular), LV_PART_MAIN);
    UiTheme::applyTextColor(label, tok::Color::TextTertiary);
    lv_label_set_long_mode(label, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_set_width(label, lv_pct(100));
    lv_label_set_text(label, text);
    return label;
}

/* 网格里的说明文字：宽度锁死并居中，超出按省略号收尾，避免压到邻格 */
lv_obj_t *cellNote(lv_obj_t *parent, const char *text, int32_t widthPx)
{
    lv_obj_t *label = note(parent, text);
    lv_label_set_long_mode(label, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_width(label, widthPx);
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
    return label;
}

lv_obj_t *heading(lv_obj_t *parent, const char *text)
{
    lv_obj_t *label = makeLine(parent, tok::Type::Caption, UiWeight::SemiBold, tok::Color::TextSecondary);
    lv_obj_set_width(label, lv_pct(100));
    lv_label_set_text(label, text);
    return label;
}

lv_obj_t *hairline(lv_obj_t *parent)
{
    lv_obj_t *obj = makeGhost(parent);
    lv_obj_set_width(obj, lv_pct(100));
    lv_obj_set_height(obj, 1);
    UiTheme::applyBg(obj, tok::Color::LineHairline);
    return obj;
}

/* 文本按钮：圆角 + 描边，点击走 LVGL 原生事件 */
lv_obj_t *button(lv_obj_t *parent, const char *text, lv_event_cb_t cb, void *user, bool filled = false)
{
    lv_obj_t *obj = makeBox(parent);
    lv_obj_add_flag(obj, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(obj, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_style_radius(obj, szPx(tok::Size::RadiusControl), LV_PART_MAIN);
    lv_obj_set_style_pad_ver(obj, px(10), LV_PART_MAIN);
    lv_obj_set_style_pad_hor(obj, px(16), LV_PART_MAIN);
    if (filled) {
        UiTheme::applyBg(obj, tok::Color::AccentBase);
    } else {
        UiTheme::applyBg(obj, tok::Color::BgCard);
        UiTheme::applyBorder(obj, tok::Color::LineHairline, 1);
    }
    lv_obj_t *label = makeLine(obj, tok::Type::Body, UiWeight::Medium,
                               filled ? tok::Color::TextOnAccent : tok::Color::TextPrimary);
    lv_label_set_text(label, text);
    lv_obj_add_event_cb(obj, cb, LV_EVENT_CLICKED, user);
    UiPress::attach(obj, UiPressStyle::Scale);
    return obj;
}

/* ---------- 目录 ---------- */

void showSpec(Spec spec);
void onTestClicked(lv_event_t *e);

void onIndexClicked(lv_event_t *e)
{
    if (UiGesture::isSwiping()) {
        return;
    }
    const Spec spec = static_cast<Spec>(reinterpret_cast<intptr_t>(lv_event_get_user_data(e)));
    showSpec(spec);
}

void buildIndex(lv_obj_t *body)
{
    for (uint8_t i = 1; i < static_cast<uint8_t>(Spec::Count); ++i) {
        const Spec spec = static_cast<Spec>(i);
        lv_obj_t *item = makeBox(body);
        lv_obj_add_flag(item, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_size(item, lv_pct(100), LV_SIZE_CONTENT);
        lv_obj_set_style_radius(item, szPx(tok::Size::RadiusControl), LV_PART_MAIN);
        lv_obj_set_style_pad_all(item, px(12), LV_PART_MAIN);
        lv_obj_set_flex_flow(item, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_flex_align(item, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
        lv_obj_set_style_pad_row(item, px(2), LV_PART_MAIN);
        UiTheme::applyBg(item, tok::Color::BgCard);
        UiTheme::applyBorder(item, tok::Color::LineHairline, 1);
        lv_obj_add_event_cb(item, onIndexClicked, LV_EVENT_CLICKED,
                            reinterpret_cast<void *>(static_cast<intptr_t>(spec)));
        UiPress::attach(item, UiPressStyle::ScaleCard);

        char title[48];
        std::snprintf(title, sizeof(title), "%u  %s", static_cast<unsigned>(i), kSpec[i].title);
        lv_obj_t *label = makeLine(item, tok::Type::Body, UiWeight::Medium, tok::Color::TextPrimary);
        lv_obj_set_width(label, lv_pct(100));
        lv_label_set_text(label, title);

        lv_obj_t *sub = lv_label_create(item);
        lv_obj_set_style_pad_all(sub, 0, LV_PART_MAIN);
        lv_obj_set_style_text_font(sub, UiFont::get(tok::Type::Caption, UiWeight::Regular), LV_PART_MAIN);
        UiTheme::applyTextColor(sub, tok::Color::TextSecondary);
        lv_label_set_long_mode(sub, LV_LABEL_LONG_MODE_WRAP);
        lv_obj_set_width(sub, lv_pct(100));
        lv_label_set_text(sub, kSpec[i].note);
    }

    /* 功能测试分组：每屏专测一个功能，结构与判据见 showTest() */
    heading(body, "功能测试");
    for (uint8_t i = 1; i < static_cast<uint8_t>(Test::Count); ++i) {
        const Test test = static_cast<Test>(i);
        lv_obj_t *item = makeBox(body);
        lv_obj_add_flag(item, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_size(item, lv_pct(100), LV_SIZE_CONTENT);
        lv_obj_set_style_radius(item, szPx(tok::Size::RadiusControl), LV_PART_MAIN);
        lv_obj_set_style_pad_all(item, px(12), LV_PART_MAIN);
        lv_obj_set_flex_flow(item, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_flex_align(item, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
        lv_obj_set_style_pad_row(item, px(2), LV_PART_MAIN);
        UiTheme::applyBg(item, tok::Color::BgCard);
        UiTheme::applyBorder(item, tok::Color::LineHairline, 1);
        lv_obj_add_event_cb(item, onTestClicked, LV_EVENT_CLICKED,
                            reinterpret_cast<void *>(static_cast<intptr_t>(test)));
        UiPress::attach(item, UiPressStyle::ScaleCard);

        char title[48];
        std::snprintf(title, sizeof(title), "T%u  %s", static_cast<unsigned>(i), kTest[i].title);
        lv_obj_t *label = makeLine(item, tok::Type::Body, UiWeight::Medium, tok::Color::TextPrimary);
        lv_obj_set_width(label, lv_pct(100));
        lv_label_set_text(label, title);

        lv_obj_t *sub = lv_label_create(item);
        lv_obj_set_style_pad_all(sub, 0, LV_PART_MAIN);
        lv_obj_set_style_text_font(sub, UiFont::get(tok::Type::Caption, UiWeight::Regular), LV_PART_MAIN);
        UiTheme::applyTextColor(sub, tok::Color::TextSecondary);
        lv_label_set_long_mode(sub, LV_LABEL_LONG_MODE_WRAP);
        lv_obj_set_width(sub, lv_pct(100));
        lv_label_set_text(sub, kTest[i].note);
    }
}

/* ---------- 1 字号阶梯 ---------- */

void buildType(lv_obj_t *body)
{
    static const char *kSample = "正在播放 Aa 123";
    static const UiWeight kWeights[] = {UiWeight::Regular, UiWeight::Medium, UiWeight::SemiBold};
    static const char *kWeightName[] = {"400", "500", "600"};

    for (uint8_t i = 0; i < static_cast<uint8_t>(tok::Type::Count); ++i) {
        const tok::Type level = static_cast<tok::Type>(i);
        const tok::TypeLevel &spec = ui::type(level);

        lv_obj_t *block = col(body, px(4), true);
        char text[96];
        std::snprintf(text, sizeof(text), "%s · %udu → %dpx · 令牌字重 %u · 行高 %u%%",
                      tok::kTypeId[i], static_cast<unsigned>(spec.sizeDu),
                      static_cast<int>(UiFont::renderPx(level)), static_cast<unsigned>(spec.weight),
                      static_cast<unsigned>(spec.lineHeightPermille / 10));
        note(block, text);

        lv_obj_t *line = makeLine(block, level, weightOf(spec.weight), tok::Color::TextPrimary);
        lv_label_set_text(line, kSample);

        hairline(block);
    }

    heading(body, "字重对照（body 14du）");
    lv_obj_t *weights = col(body, px(6), true);
    for (std::size_t w = 0; w < 3; ++w) {
        char text[32];
        std::snprintf(text, sizeof(text), "%s  %s", kWeightName[w], kSample);
        lv_obj_t *line = makeLine(weights, tok::Type::Body, kWeights[w], tok::Color::TextPrimary);
        lv_label_set_text(line, text);
    }
}

/* ---------- 2 间距与圆角 ---------- */

void measureRow(lv_obj_t *parent, const char *name, int32_t du)
{
    lv_obj_t *block = col(parent, px(2), true);
    char text[96];
    std::snprintf(text, sizeof(text), "%s  %ddu = %dpx", name, static_cast<int>(du), static_cast<int>(px(du)));
    note(block, text);

    lv_obj_t *bar = makeGhost(block);
    lv_obj_set_size(bar, px(du), px(6));
    lv_obj_set_style_radius(bar, px(3), LV_PART_MAIN);
    UiTheme::applyBg(bar, tok::Color::AccentBase);
}

void buildSpace(lv_obj_t *body)
{
    struct Entry {
        const char *name;
        int32_t du;
    };
    const Entry sizes[] = {
        {"content.inset", ui::size(tok::Size::ContentInset)},
        {"statusBar.portrait", ui::size(tok::Size::StatusBarPortrait)},
        {"touch.min", ui::size(tok::Size::TouchMin)},
        {"touch.gap", ui::size(tok::Size::TouchGap)},
        {"layout.sectionGap", ui::size(tok::Size::LayoutSectionGap)},
        {"lyric.lineHeight", ui::size(tok::Size::LyricLineHeight)},
        {"lyric.lineGap", ui::size(tok::Size::LyricLineGap)},
        {"transport.side", ui::size(tok::Size::TransportSide)},
        {"transport.play", ui::size(tok::Size::TransportPlay)},
        {"transport.gap", ui::size(tok::Size::TransportGap)},
        {"transport.auxRow", ui::size(tok::Size::TransportAuxRow)},
        {"cover.width", ui::size(tok::Size::CoverWidth)},
        {"playing.queueRowHeight", ui::playing(tok::Playing::QueueRowHeight)},
        {"playing.progressHeight", ui::playing(tok::Playing::ProgressHeight)},
        {"playing.progressHitHeight", ui::playing(tok::Playing::ProgressHitHeight)},
        {"sheet.headerHeight", ui::size(tok::Size::SheetHeaderHeight)},
    };

    heading(body, "尺寸");
    lv_obj_t *list = col(body, px(10), true);
    for (const Entry &entry : sizes) {
        measureRow(list, entry.name, entry.du);
    }

    heading(body, "圆角");
    const Entry radii[] = {
        {"radius.control", ui::size(tok::Size::RadiusControl)},
        {"radius.skeleton", ui::size(tok::Size::RadiusSkeleton)},
        {"radius.card", ui::size(tok::Size::RadiusCard)},
        {"radius.screen", ui::size(tok::Size::RadiusScreen)},
    };
    lv_obj_t *radiusRow = row(body, px(6));
    for (const Entry &entry : radii) {
        lv_obj_t *block = col(radiusRow, px(4));
        lv_obj_t *box = makeGhost(block);
        lv_obj_set_size(box, px(44), px(44));
        lv_obj_set_style_radius(box, px(entry.du), LV_PART_MAIN);
        UiTheme::applyBg(box, tok::Color::BgCard);
        UiTheme::applyBorder(box, tok::Color::LineStrong, 1);

        char text[48];
        std::snprintf(text, sizeof(text), "%s %d", entry.name, static_cast<int>(entry.du));
        cellNote(block, text, px(52));
    }
}

/* ---------- 3 色板 ---------- */

void buildColor(lv_obj_t *body)
{
    const int32_t gapPx = px(8);
    const int32_t cellW = (s_contentW - gapPx * 3) / 4;

    lv_obj_t *grid = makeGhost(body);
    lv_obj_set_size(grid, lv_pct(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(grid, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_flex_align(grid, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    lv_obj_set_style_pad_row(grid, gapPx, LV_PART_MAIN);
    lv_obj_set_style_pad_column(grid, gapPx, LV_PART_MAIN);

    for (uint8_t i = 0; i < static_cast<uint8_t>(tok::Color::Count); ++i) {
        const tok::Color id = static_cast<tok::Color>(i);
        lv_obj_t *cell = makeGhost(grid);
        lv_obj_set_size(cell, cellW, LV_SIZE_CONTENT);
        lv_obj_set_flex_flow(cell, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_flex_align(cell, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
        lv_obj_set_style_pad_row(cell, px(2), LV_PART_MAIN);

        lv_obj_t *swatch = makeGhost(cell);
        lv_obj_set_size(swatch, cellW, px(36));
        lv_obj_set_style_radius(swatch, szPx(tok::Size::RadiusControl), LV_PART_MAIN);
        UiTheme::applyBg(swatch, id);
        UiTheme::applyBorder(swatch, tok::Color::LineHairline, 1);

        cellNote(cell, tok::kColorName[i], cellW);
    }
}
/* ---------- 4 图标 ---------- */

/* 图标名直接取 UiIcon::name()，不再在这里维护一份副本——
   副本必然与枚举漂移（新增图标后这里会越界读） */

void buildIcon(lv_obj_t *body)
{
    const int32_t gapPx = px(8);
    const int32_t cellW = (s_contentW - gapPx * 3) / 4;

    lv_obj_t *grid = makeGhost(body);
    lv_obj_set_size(grid, lv_pct(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(grid, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_flex_align(grid, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    lv_obj_set_style_pad_row(grid, px(12), LV_PART_MAIN);
    lv_obj_set_style_pad_column(grid, gapPx, LV_PART_MAIN);

    for (uint8_t i = 0; i < static_cast<uint8_t>(UiIconId::Count); ++i) {
        lv_obj_t *cell = makeGhost(grid);
        lv_obj_set_size(cell, cellW, LV_SIZE_CONTENT);
        lv_obj_set_flex_flow(cell, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_flex_align(cell, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_row(cell, px(2), LV_PART_MAIN);

        lv_obj_t *icon = makeIcon(cell, static_cast<UiIconId>(i), 24);
        UiTheme::applyTextColor(icon, tok::Color::TextPrimary);
        cellNote(cell, UiIcon::name(static_cast<UiIconId>(i)), cellW);
    }
}

/* ---------- 5 状态栏 ---------- */

UiStatusInfo s_status;
UiStatusInfo s_statusPreset[6];

class ProbeStatusProvider : public UiStatusProvider {
public:
    void read(UiStatusInfo *out) override
    {
        *out = s_status;
    }
};

ProbeStatusProvider s_statusProvider;

void applyStatusPreset(int32_t index)
{
    s_status = s_statusPreset[index];
    UiStatusbar::setProvider(&s_statusProvider);
    UiStatusbar::refresh();
}

void onStatusPreset(lv_event_t *e)
{
    applyStatusPreset(static_cast<int32_t>(reinterpret_cast<intptr_t>(lv_event_get_user_data(e))));
}

void buildStatusbar(lv_obj_t *body)
{
    UiStatusInfo &full = s_statusPreset[0];
    full = UiStatusInfo{};
    full.timeSynced = true;
    full.hour = 9;
    full.minute = 41;
    full.rsrp = -78;
    full.wifiConnected = true;
    full.wifiInternet = true;
    full.bluetoothOn = true;
    full.bluetoothConnected = true;
    full.batteryPercent = 92;

    UiStatusInfo &weak = s_statusPreset[1];
    weak = UiStatusInfo{};
    weak.timeSynced = true;
    weak.hour = 9;
    weak.minute = 41;
    weak.rsrp = -113;
    weak.batteryPercent = 64;

    UiStatusInfo &none = s_statusPreset[2];
    none = UiStatusInfo{};
    none.timeSynced = true;
    none.hour = 9;
    none.minute = 41;
    none.hasCellular = false;
    none.rsrp = -140;
    none.batteryPercent = 38;

    UiStatusInfo &charging = s_statusPreset[3];
    charging = UiStatusInfo{};
    charging.timeSynced = true;
    charging.hour = 9;
    charging.minute = 41;
    charging.rsrp = -90;
    charging.batteryPercent = 45;
    charging.charging = true;

    UiStatusInfo &low = s_statusPreset[4];
    low = UiStatusInfo{};
    low.timeSynced = true;
    low.hour = 9;
    low.minute = 41;
    low.rsrp = -96;
    low.batteryPercent = 8;

    UiStatusInfo &hour12 = s_statusPreset[5];
    hour12 = full;
    hour12.hour12 = true;
    hour12.hour = 21;
    hour12.bluetoothConnected = false;

    static const char *kLabel[] = {"满格 · WiFi · 蓝牙 · 92%", "弱信号 −113dBm", "无蜂窝信号",
                                   "充电中 45%",          "低电 8%",         "12 小时制 21:41"};

    note(body, "点按钮切换状态栏数据源，看屏幕顶部");
    lv_obj_t *list = col(body, px(8));
    for (int32_t i = 0; i < 6; ++i) {
        button(list, kLabel[i], onStatusPreset, reinterpret_cast<void *>(static_cast<intptr_t>(i)));
    }
}

/* ---------- 6 封面与标题 ---------- */

void buildCover(lv_obj_t *body)
{
    lv_obj_t *block = col(body, px(ui::playing(tok::Playing::MetaGapTop)));

    lv_obj_t *cover = makeBox(block);
    lv_obj_set_size(cover, szPx(tok::Size::CoverWidth), szPx(tok::Size::CoverWidth));
    lv_obj_set_style_radius(cover, szPx(tok::Size::CoverRadius), LV_PART_MAIN);
    lv_obj_set_style_clip_corner(cover, true, LV_PART_MAIN);
    UiTheme::applyBg(cover, tok::Color::BgCard);
    UiTheme::applyShadow(cover, tok::Shadow::ShadowCard, UiBoard::pxPerDu());
    /* 真实封面已改为程序化生成（渐变 + 波形 + 时长角标），不再有占位图标；
       样本屏跟着去掉，避免展示一个产品里已经不存在的形态。 */

    lv_obj_t *title = makeLine(block, tok::Type::Title, UiWeight::SemiBold, tok::Color::TextPrimary);
    lv_obj_set_style_text_align(title, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
    lv_label_set_text(title, "产品周会 · 第 48 周");

    lv_obj_t *source = makeLine(block, tok::Type::Body, UiWeight::Regular, tok::Color::TextSecondary);
    lv_obj_set_style_text_align(source, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
    lv_label_set_text(source, "会议录音 · 45 分钟");

    hairline(body);
    heading(body, "超长标题（单行截断）");
    lv_obj_t *longTitle = makeLine(body, tok::Type::Title, UiWeight::SemiBold, tok::Color::TextPrimary);
    lv_obj_set_style_text_align(longTitle, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
    lv_obj_set_width(longTitle, lv_pct(100));
    lv_label_set_text(longTitle, "2026 年第四季度产品路线图评审与跨部门对齐会议纪要");

    note(body, "标题 title 22du/600，副标题 body 14du/400，封面 210du 圆角 20du");
}

/* ---------- 7 歌词行 ---------- */

void buildLyric(lv_obj_t *body)
{
    static const char *kLines[] = {
        "我们先看一下这一周的整体进度",
        "目前三个模块都已经进入联调阶段",
        "剩下的问题主要集中在功耗和唤醒速度",
        "下一步需要确认交付时间",
        "下周三之前给出完整的测试报告",
    };
    static const tok::Color kTierColor[] = {tok::Color::TextTertiary, tok::Color::TextPrimary,
                                            tok::Color::TextSecondary};

    const int32_t stepPx = szPx(tok::Size::LyricLineHeight) + szPx(tok::Size::LyricLineGap);

    heading(body, "三档着色");
    lv_obj_t *list = col(body, 0);
    for (std::size_t i = 0; i < 5; ++i) {
        const int32_t tier = i < 1 ? 0 : (i == 1 ? 1 : 2);
        lv_obj_t *line = makeLine(list, tok::Type::Body, UiWeight::Regular, kTierColor[tier]);
        lv_obj_set_style_text_align(line, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
        lv_obj_set_width(line, lv_pct(100));
        lv_obj_set_height(line, stepPx);
        lv_label_set_text(line, kLines[i]);
    }
    note(body, "行步进 = lineHeight 20du + lineGap 6du；三档只换色，不换字号字重");

    hairline(body);
    heading(body, "手动滚动提示条");
    lv_obj_t *hint = makeGhost(body);
    lv_obj_set_size(hint, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_style_pad_ver(hint, px(6), LV_PART_MAIN);
    lv_obj_set_style_pad_hor(hint, px(12), LV_PART_MAIN);
    lv_obj_set_style_radius(hint, szPx(tok::Size::RadiusPill), LV_PART_MAIN);
    UiTheme::applyBg(hint, tok::Color::BgCard);
    UiTheme::applyBorder(hint, tok::Color::LineHairline, 1);
    lv_obj_t *hintText = makeLine(hint, tok::Type::Caption, UiWeight::Regular, tok::Color::TextSecondary);
    lv_label_set_text(hintText, "已暂停跟随 · 点此回到当前句");
    note(body, "提示条 caption 12du/400，浮在渐隐遮罩之上，不占布局高度");

    hairline(body);
    heading(body, "无歌词空态");
    lv_obj_t *empty = col(body, px(ui::playing(tok::Playing::LyricEmptyGap)));
    lv_obj_t *emptyIcon = makeIcon(empty, UiIconId::NoLyrics, ui::playing(tok::Playing::LyricEmptyIcon));
    UiTheme::applyTextColor(emptyIcon, tok::Color::TextTertiary);
    lv_obj_t *emptyMain = makeLine(empty, tok::Type::Body, UiWeight::Regular, tok::Color::TextSecondary);
    lv_obj_set_style_text_align(emptyMain, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
    lv_label_set_text(emptyMain, "暂无转写文本");
    lv_obj_t *emptySub = makeLine(empty, tok::Type::Caption, UiWeight::Regular, tok::Color::TextTertiary);
    lv_obj_set_style_text_align(emptySub, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
    lv_label_set_text(emptySub, "该条录音没有生成转写");
}

/* ---------- 8 进度条 ---------- */

void progressSample(lv_obj_t *parent, const char *label, int32_t fillPermille, int32_t bufferPermille,
                    bool active, const char *elapsed)
{
    heading(parent, label);

    lv_obj_t *hit = makeBox(parent);
    lv_obj_set_width(hit, lv_pct(100));
    lv_obj_set_height(hit, plPx(tok::Playing::ProgressHitHeight));

    lv_obj_t *track = makeGhost(hit);
    lv_obj_set_width(track, lv_pct(100));
    lv_obj_set_height(track, plPx(tok::Playing::ProgressHeight));
    lv_obj_align(track, LV_ALIGN_CENTER, 0, 0);
    lv_obj_set_style_radius(track, plPx(tok::Playing::ProgressRadius), LV_PART_MAIN);
    UiTheme::applyBg(track, tok::Color::Skeleton);

    lv_obj_t *buffer = makeGhost(track);
    lv_obj_set_height(buffer, plPx(tok::Playing::ProgressHeight));
    lv_obj_set_width(buffer, lv_pct(bufferPermille / 10));
    lv_obj_set_style_radius(buffer, plPx(tok::Playing::ProgressRadius), LV_PART_MAIN);
    UiTheme::applyBg(buffer, tok::Color::LineStrong);

    lv_obj_t *fill = makeGhost(track);
    lv_obj_set_height(fill, plPx(tok::Playing::ProgressHeight));
    lv_obj_set_width(fill, lv_pct(fillPermille / 10));
    lv_obj_set_style_radius(fill, plPx(tok::Playing::ProgressRadius), LV_PART_MAIN);
    UiTheme::applyBg(fill, tok::Color::AccentBase);

    const int32_t handlePx = px(active ? ui::playing(tok::Playing::ProgressHandleActive)
                                       : ui::playing(tok::Playing::ProgressHandle));
    lv_obj_t *handle = makeGhost(hit);
    lv_obj_set_size(handle, handlePx, handlePx);
    lv_obj_set_style_radius(handle, LV_RADIUS_CIRCLE, LV_PART_MAIN);
    UiTheme::applyBg(handle, tok::Color::BgElevated);
    UiTheme::applyBorder(handle, tok::Color::LineHairline, 1);
    lv_obj_align(handle, LV_ALIGN_LEFT_MID, s_contentW * fillPermille / 1000 - handlePx / 2, 0);

    lv_obj_t *times = row(parent, 0, true);
    lv_obj_t *left = makeLine(times, tok::Type::Caption, UiWeight::Regular, tok::Color::TextSecondary);
    lv_label_set_text(left, elapsed);
    lv_obj_set_flex_grow(left, 1);
    lv_obj_t *right = makeLine(times, tok::Type::Caption, UiWeight::Regular, tok::Color::TextSecondary);
    lv_obj_set_style_text_align(right, LV_TEXT_ALIGN_RIGHT, LV_PART_MAIN);
    lv_label_set_text(right, "45:12");
}

void buildProgress(lv_obj_t *body)
{
    lv_obj_t *list = col(body, px(20));
    progressSample(list, "静止", 400, 620, false, "18:04");
    progressSample(list, "缓冲中", 120, 480, false, "05:26");
    progressSample(list, "拖拽中（把手 16du）", 700, 820, true, "31:38");
    note(body, "轨道高 progressHeight，命中区 progressHitHeight，时间 caption 12du/400");
}

/* ---------- 9 播放控制 ---------- */

void transportSample(lv_obj_t *parent, const char *label, UiIconId playIcon, bool filled, bool dim)
{
    heading(parent, label);

    lv_obj_t *keys = row(parent, szPx(tok::Size::TransportGap));
    const int32_t sidePx = szPx(tok::Size::TransportSide);
    const int32_t playPx = szPx(tok::Size::TransportPlay);

    const UiIconId sideIcons[2] = {UiIconId::Prev, UiIconId::Next};
    for (std::size_t i = 0; i < 2; ++i) {
        lv_obj_t *key = makeBox(keys);
        lv_obj_set_size(key, sidePx, sidePx);
        lv_obj_set_style_radius(key, LV_RADIUS_CIRCLE, LV_PART_MAIN);
        if (filled) {
            UiTheme::applyBg(key, tok::Color::AccentBase);
        }
        lv_obj_t *icon = makeIcon(key, i == 0 ? sideIcons[0] : sideIcons[1], ui::size(tok::Size::TransportSideIcon));
        lv_obj_align(icon, LV_ALIGN_CENTER, 0, 0);
        UiTheme::applyTextColor(icon, filled ? tok::Color::TextOnAccent : tok::Color::TextPrimary);
        if (dim) {
            lv_obj_set_style_opa_layered(key, LV_OPA_40, LV_PART_MAIN);
        }

        if (i == 0) {
            lv_obj_t *play = makeBox(keys);
            lv_obj_set_size(play, playPx, playPx);
            lv_obj_set_style_radius(play, LV_RADIUS_CIRCLE, LV_PART_MAIN);
            UiTheme::applyBg(play, tok::Color::AccentBase);
            lv_obj_t *playIconLabel = makeIcon(play, playIcon, ui::size(tok::Size::TransportPlayIcon));
            lv_obj_align(playIconLabel, LV_ALIGN_CENTER, 0, 0);
            UiTheme::applyTextColor(playIconLabel, tok::Color::TextOnAccent);
            if (dim) {
                lv_obj_set_style_opa_layered(play, LV_OPA_40, LV_PART_MAIN);
            }
        }
    }

    lv_obj_t *aux = row(parent, 0, true);
    const int32_t auxPx = szPx(tok::Size::TransportAuxRow);
    lv_obj_t *speaker = makeBox(aux);
    lv_obj_set_size(speaker, auxPx, auxPx);
    lv_obj_t *speakerIcon = makeIcon(speaker, UiIconId::Speaker, ui::size(tok::Size::TransportAuxIcon));
    lv_obj_align(speakerIcon, LV_ALIGN_CENTER, 0, 0);
    UiTheme::applyTextColor(speakerIcon, tok::Color::TextSecondary);
    lv_obj_set_flex_grow(speaker, 1);

    lv_obj_t *lyricKey = makeBox(aux);
    lv_obj_set_size(lyricKey, auxPx, auxPx);
    lv_obj_t *lyricIcon = makeIcon(lyricKey, UiIconId::Lyric, ui::size(tok::Size::TransportAuxIcon));
    lv_obj_align(lyricIcon, LV_ALIGN_CENTER, 0, 0);
    UiTheme::applyTextColor(lyricIcon, tok::Color::TextSecondary);
}

void buildTransport(lv_obj_t *body)
{
    lv_obj_t *list = col(body, px(20));
    transportSample(list, "播放态", UiIconId::Pause, false, false);
    transportSample(list, "暂停态", UiIconId::Play, false, false);
    transportSample(list, "缓冲态", UiIconId::Pause, false, false);
    transportSample(list, "禁用态（非 Normal）", UiIconId::Play, false, true);
    note(body, "主键 64du / 图标 28du，侧键 48du / 图标 24du，间距 24du，辅助行 44du");
}

/* ---------- 10 队列行 ---------- */

void queueRowSample(lv_obj_t *parent, const char *title, const char *subtitle, const char *duration, bool current,
                    bool available)
{
    lv_obj_t *rowObj = makeBox(parent);
    lv_obj_set_width(rowObj, lv_pct(100));
    lv_obj_set_height(rowObj, plPx(tok::Playing::QueueRowHeight));
    lv_obj_set_style_radius(rowObj, szPx(tok::Size::RadiusControl), LV_PART_MAIN);
    if (current) {
        UiTheme::applyBg(rowObj, tok::Color::AccentSoft);
    }

    const int32_t thumbPx = plPx(tok::Playing::QueueThumb);
    lv_obj_t *thumb = makeGhost(rowObj);
    lv_obj_set_size(thumb, thumbPx, thumbPx);
    lv_obj_set_style_radius(thumb, plPx(tok::Playing::QueueThumbRadius), LV_PART_MAIN);
    UiTheme::applyBg(thumb, tok::Color::Skeleton);
    lv_obj_align(thumb, LV_ALIGN_LEFT_MID, px(8), 0);

    if (current) {
        lv_obj_t *bar = makeGhost(rowObj);
        lv_obj_set_size(bar, plPx(tok::Playing::QueueCurrentBar), plPx(tok::Playing::QueueCurrentBarHeight));
        UiTheme::applyBg(bar, tok::Color::AccentBase);
        lv_obj_align(bar, LV_ALIGN_LEFT_MID, 0, 0);
    }

    lv_obj_t *texts = col(rowObj, px(2), true);
    const int32_t textLeftPx = px(8) + thumbPx + plPx(tok::Playing::QueueThumbGap);
    const int32_t durationW = plPx(tok::Playing::QueueDurationMinWidth);
    lv_obj_set_width(texts, s_contentW - textLeftPx - durationW - px(8));
    lv_obj_align(texts, LV_ALIGN_LEFT_MID, textLeftPx, 0);

    lv_obj_t *titleLabel = makeLine(texts, tok::Type::Body, UiWeight::Medium,
                                    available ? tok::Color::TextPrimary : tok::Color::TextTertiary);
    lv_label_set_text(titleLabel, title);
    lv_obj_t *subLabel = makeLine(texts, tok::Type::Caption, UiWeight::Regular, tok::Color::TextSecondary);
    lv_label_set_text(subLabel, subtitle);

    lv_obj_t *durationLabel = makeLine(rowObj, tok::Type::Caption, UiWeight::Regular, tok::Color::TextTertiary);
    lv_obj_set_style_text_align(durationLabel, LV_TEXT_ALIGN_RIGHT, LV_PART_MAIN);
    lv_obj_set_width(durationLabel, durationW);
    lv_obj_align(durationLabel, LV_ALIGN_RIGHT_MID, -px(8), 0);
    lv_label_set_text(durationLabel, duration);
}

void buildQueue(lv_obj_t *body)
{
    lv_obj_t *header = row(body, 0, true);
    lv_obj_t *left = makeLine(header, tok::Type::Caption, UiWeight::Medium, tok::Color::TextSecondary);
    lv_label_set_text(left, "接下来播放");
    lv_obj_set_flex_grow(left, 1);
    lv_obj_t *right = makeLine(header, tok::Type::Caption, UiWeight::Regular, tok::Color::TextTertiary);
    lv_obj_set_style_text_align(right, LV_TEXT_ALIGN_RIGHT, LV_PART_MAIN);
    lv_label_set_text(right, "共 6 条");

    lv_obj_t *list = col(body, plPx(tok::Playing::QueueRowGap));
    queueRowSample(list, "产品周会 · 第 48 周", "会议录音 · 45 分钟", "45:12", true, true);
    queueRowSample(list, "客户访谈 · 华东区", "会议录音 · 32 分钟", "32:08", false, true);
    queueRowSample(list, "技术评审 · 功耗优化", "云端 · 联网后可播放", "--:--", false, false);

    lv_obj_t *tail = makeLine(body, tok::Type::Caption, UiWeight::Regular, tok::Color::TextTertiary);
    lv_obj_set_style_text_align(tail, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
    lv_obj_set_width(tail, lv_pct(100));
    lv_label_set_text(tail, "没有更多内容了");

    note(body, "行高 queueRowHeight，缩略图 queueThumb，标题 body/500，副标题与时长 caption/400");
}

/* ---------- 11 四态骨架 ---------- */

void buildStates(lv_obj_t *body)
{
    const int32_t radiusPx = plPx(tok::Playing::SkeletonRadius);

    heading(body, "加载态");
    lv_obj_t *loading = col(body, px(ui::playing(tok::Playing::SkeletonTitleGap)));
    lv_obj_t *cover = makeSkel(loading, ui::playing(tok::Playing::SkeletonCoverW),
                               ui::playing(tok::Playing::SkeletonCoverW), szPx(tok::Size::CoverRadius));
    (void)cover;
    makeSkel(loading, ui::playing(tok::Playing::SkeletonTitleW1), ui::playing(tok::Playing::SkeletonTitleH),
             radiusPx);
    makeSkel(loading, ui::playing(tok::Playing::SkeletonTitleW2), ui::playing(tok::Playing::SkeletonTitleH),
             radiusPx);
    makeSkel(loading, ui::playing(tok::Playing::SkeletonSourceW), ui::playing(tok::Playing::SkeletonSourceH),
             radiusPx);

    hairline(body);
    heading(body, "空态");
    lv_obj_t *empty = col(body, px(ui::playing(tok::Playing::EmptyStateGap)));
    lv_obj_t *emptyIcon = makeIcon(empty, UiIconId::EmptyBox, ui::playing(tok::Playing::EmptyStateIcon));
    UiTheme::applyTextColor(emptyIcon, tok::Color::TextTertiary);
    lv_obj_t *emptyMain = makeLine(empty, tok::Type::Body, UiWeight::Regular, tok::Color::TextSecondary);
    lv_obj_set_style_text_align(emptyMain, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
    lv_label_set_text(emptyMain, "还没有可播放的内容");
    lv_obj_t *emptySub = makeLine(empty, tok::Type::Caption, UiWeight::Regular, tok::Color::TextTertiary);
    lv_obj_set_style_text_align(emptySub, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
    lv_label_set_text(emptySub, "去工作台创建一条录音");
    lv_obj_t *emptyButton = makeBox(empty);
    lv_obj_set_size(emptyButton, plPx(tok::Playing::EmptyStateButtonW), plPx(tok::Playing::EmptyStateButtonH));
    lv_obj_set_style_radius(emptyButton, szPx(tok::Size::RadiusControl), LV_PART_MAIN);
    UiTheme::applyBg(emptyButton, tok::Color::AccentBase);
    lv_obj_t *emptyLabel = makeLine(emptyButton, tok::Type::Body, UiWeight::Medium, tok::Color::TextOnAccent);
    lv_obj_set_style_text_align(emptyLabel, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
    lv_obj_align(emptyLabel, LV_ALIGN_CENTER, 0, 0);
    lv_label_set_text(emptyLabel, "去工作台");

    hairline(body);
    heading(body, "错误态");
    lv_obj_t *error = col(body, px(ui::playing(tok::Playing::ErrorStateGap)));
    lv_obj_t *errorIcon = makeIcon(error, UiIconId::Error, ui::playing(tok::Playing::ErrorStateIcon));
    UiTheme::applyTextColor(errorIcon, tok::Color::StateError);
    lv_obj_t *errorMain = makeLine(error, tok::Type::Body, UiWeight::Regular, tok::Color::TextPrimary);
    lv_obj_set_style_text_align(errorMain, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
    lv_label_set_text(errorMain, "音频加载失败");
    lv_obj_t *errorSub = makeLine(error, tok::Type::Caption, UiWeight::Regular, tok::Color::TextTertiary);
    lv_obj_set_style_text_align(errorSub, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
    lv_label_set_text(errorSub, "云端返回 503，请稍后重试");
    lv_obj_t *errorButton = makeBox(error);
    lv_obj_set_size(errorButton, plPx(tok::Playing::ErrorStateRetryW), plPx(tok::Playing::ErrorStateRetryH));
    lv_obj_set_style_radius(errorButton, szPx(tok::Size::RadiusControl), LV_PART_MAIN);
    UiTheme::applyBg(errorButton, tok::Color::AccentBase);
    lv_obj_t *errorLabel = makeLine(errorButton, tok::Type::Body, UiWeight::Medium, tok::Color::TextOnAccent);
    lv_obj_set_style_text_align(errorLabel, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
    lv_obj_align(errorLabel, LV_ALIGN_CENTER, 0, 0);
    lv_label_set_text(errorLabel, "重试");
}

/* ---------- 12 覆盖层 ---------- */

void onToast(lv_event_t *e)
{
    const int32_t index = static_cast<int32_t>(reinterpret_cast<intptr_t>(lv_event_get_user_data(e)));
    switch (index) {
    case 0:
        UiOverlay::toast(UiToastType::Success, "已保存到云端");
        break;
    case 1:
        UiOverlay::toast(UiToastType::Info, "已经是最后一条");
        break;
    case 2:
        UiOverlay::toast(UiToastType::Warn, "剩余额度不足 10%");
        break;
    case 3:
        UiOverlay::toast(UiToastType::Error, "网络连接已断开，请检查蜂窝模组");
        break;
    default:
        UiOverlay::toast(UiToastType::Info, "录音已上传，转写文本正在生成中，完成后会通知你");
        break;
    }
}

void onBanner(lv_event_t *e)
{
    const int32_t index = static_cast<int32_t>(reinterpret_cast<intptr_t>(lv_event_get_user_data(e)));
    if (index == 0) {
        UiOverlay::banner(UiBannerType::Error, "云端服务不可用", "重试", [](void *) {}, nullptr);
    } else if (index == 1) {
        UiOverlay::banner(UiBannerType::Pending, "等待授权", "查看", [](void *) {}, nullptr);
    } else {
        UiOverlay::clearBanner();
    }
}

void buildSheetContent(lv_obj_t *parent, void *user)
{
    (void)user;
    lv_obj_t *block = col(parent, px(8), true);
    lv_obj_t *line = makeLine(block, tok::Type::Body, UiWeight::Regular, tok::Color::TextSecondary);
    lv_label_set_text(line, "Sheet 内容区：高度由 contentHeightDu 决定");
    lv_obj_t *sub = makeLine(block, tok::Type::Caption, UiWeight::Regular, tok::Color::TextTertiary);
    lv_label_set_text(sub, "关闭只有下拉收起与点遮罩两条路");
}

void onSheet(lv_event_t *e)
{
    (void)e;
    UiSheetConfig cfg;
    cfg.title = "确认删除";
    cfg.info = "不可恢复";
    cfg.infoPill = true;
    cfg.infoPillBg = tok::Color::PillError;
    cfg.infoPillText = tok::Color::StateTextError;
    cfg.infoPillDot = tok::Color::StateError;
    cfg.contentHeightDu = 88;
    cfg.buildContent = buildSheetContent;
    cfg.primaryLabel = "删除";
    cfg.secondaryLabel = "取消";
    cfg.secondaryWidthDu = 105;
    cfg.onPrimary = [](void *) { UiOverlay::closeSheet(); };
    cfg.onSecondary = [](void *) { UiOverlay::closeSheet(); };
    UiOverlay::sheet(cfg);
}

void buildOverlay(lv_obj_t *body)
{
    static const char *kToast[] = {"Toast 成功", "Toast 信息", "Toast 警告", "Toast 错误", "Toast 两行"};
    static const char *kBanner[] = {"Banner 错误", "Banner 待授权", "清除 Banner"};

    heading(body, "Toast");
    lv_obj_t *toasts = col(body, px(8));
    for (int32_t i = 0; i < 5; ++i) {
        button(toasts, kToast[i], onToast, reinterpret_cast<void *>(static_cast<intptr_t>(i)));
    }

    hairline(body);
    heading(body, "StatusBanner");
    lv_obj_t *banners = col(body, px(8));
    for (int32_t i = 0; i < 3; ++i) {
        button(banners, kBanner[i], onBanner, reinterpret_cast<void *>(static_cast<intptr_t>(i)));
    }

    hairline(body);
    heading(body, "Sheet");
    lv_obj_t *sheets = col(body, px(8));
    button(sheets, "打开示例 Sheet", onSheet, nullptr, true);
}

/* ---------- 13 音量 ---------- */

void onVolume(lv_event_t *e)
{
    (void)e;
    playing::openVolumeSheet();
}

void buildVolume(lv_obj_t *body)
{
    note(body, "音量面板由正在播放页提供，这里只是把它打开");
    lv_obj_t *list = col(body, px(8));
    button(list, "打开音量 Sheet", onVolume, nullptr, true);
}

/* ---------- 功能测试：逐项验收走查报告里的修复 ----------
 *
 * 每个测试屏只测一个功能，统一四段：标准（判据）→ 输入示例 → 操作入口 → 读数（正常结果 + 异常状态）。
 * 全部走真实 API 与真实对象，不造假数据；读数每 250ms 同步一次。
 * 文案只用现有 554 字界面档里的字符（源字体不在仓库，字库无法重新生成）。
 */
Test s_test = Test::None;
lv_timer_t *s_testTimer = nullptr;
lv_obj_t *s_readout = nullptr;
/* 功能测试屏在切页后要保留（有些测试本身就要切页），样本屏仍按原样回到目录 */
bool s_keepSpec = false;

/* --- 各测试屏的跨重建状态 --- */
int32_t s_leavePosMs = -1;
uint32_t s_leaveTickMs = 0;
int32_t s_backDeltaPos = 0;
int32_t s_backDeltaMs = 0;
bool s_leftOnce = false;
int32_t s_sheetBBuilt = 0;
uint8_t s_lyricRecorded = 0;
VoiceQueue s_wrapQueue;
uint32_t s_wrapNow = 1000U;
bool s_wrapActive = false;

void showTest(Test test);

/* 读数区：多行文本，卡片底 */
lv_obj_t *makeReadout(lv_obj_t *parent)
{
    lv_obj_t *box = makeBox(parent);
    lv_obj_set_width(box, lv_pct(100));
    lv_obj_set_style_pad_all(box, px(12), LV_PART_MAIN);
    lv_obj_set_style_radius(box, szPx(tok::Size::RadiusControl), LV_PART_MAIN);
    UiTheme::applyBg(box, tok::Color::BgCard);
    UiTheme::applyBorder(box, tok::Color::LineHairline, 1);

    lv_obj_t *label = lv_label_create(box);
    lv_obj_set_style_pad_all(label, 0, LV_PART_MAIN);
    lv_obj_set_style_text_font(label, UiFont::get(tok::Type::Caption, UiWeight::Regular), LV_PART_MAIN);
    UiTheme::applyTextColor(label, tok::Color::TextPrimary);
    lv_label_set_long_mode(label, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_set_width(label, lv_pct(100));
    lv_label_set_text(label, "");
    return label;
}

/* 往读数缓冲里追加一行 */
void appendLine(char *buf, std::size_t size, const char *fmt, ...)
{
    const std::size_t used = std::strlen(buf);
    if (used + 2 >= size) {
        return;
    }
    va_list args;
    va_start(args, fmt);
    std::vsnprintf(buf + used, size - used, fmt, args);
    va_end(args);
    const std::size_t now = std::strlen(buf);
    if (now + 1 < size) {
        buf[now] = '\n';
        buf[now + 1] = '\0';
    }
}

const char *pageIdAt(uint8_t index)
{
    const UiPageContract *page = UiPageRegistry::at(index);
    return page != nullptr && page->id != nullptr ? page->id : "?";
}

bool gotoPage(const char *id)
{
    const int32_t index = UiPageRegistry::indexOf(id);
    if (index < 0) {
        return false;
    }
    UiPager::setActive(static_cast<uint8_t>(index), false);
    return true;
}

/* ---------- 1 切页播放继续 ---------- */
void onTestPlayStart(lv_event_t *e)
{
    (void)e;
    playing_ctl::toggle(); /* 初始是暂停，点一次开始播放 */
}

void onTestPlayLeave(lv_event_t *e)
{
    (void)e;
    s_leavePosMs = playingVm().positionMs;
    s_leaveTickMs = lv_tick_get();
    s_leftOnce = true;
    gotoPage("workbench");
}

void onTestPlayBack(lv_event_t *e)
{
    (void)e;
    if (!s_leftOnce) {
        return;
    }
    const int32_t posNow = playingVm().positionMs;
    s_backDeltaMs = static_cast<int32_t>(lv_tick_get() - s_leaveTickMs);
    s_backDeltaPos = posNow - s_leavePosMs;
    s_leftOnce = false;
    gotoPage("playing");
}

void onTestGoPlaying(lv_event_t *e)
{
    (void)e;
    gotoPage("playing");
}

void onTestGoProbe(lv_event_t *e)
{
    (void)e;
    gotoPage("probe");
}

void buildTestPlayContinue(lv_obj_t *body)
{
    note(body, "输入示例：点「开始播放」→ 点「播放页切到工作台」→ 等 3 秒 → 点「工作台切回播放页」。");
    button(body, "开始播放", onTestPlayStart, nullptr, true);
    button(body, "播放页切到工作台", onTestPlayLeave, nullptr);
    button(body, "工作台切回播放页", onTestPlayBack, nullptr);
    button(body, "去正在播放", onTestGoPlaying, nullptr);
    button(body, "回到本页", onTestGoProbe, nullptr);
}

void tickPlayContinue(char *buf, std::size_t size)
{
    const PlayingVm &vm = playingVm();
    appendLine(buf, size, "当前页：%s", pageIdAt(UiPager::active()));
    appendLine(buf, size, "播放位置：%d ms / %d ms", vm.positionMs, vm.durationMs);
    appendLine(buf, size, "播放状态：%u（0 播放 1 暂停 2 缓冲 3 完）", static_cast<unsigned>(vm.playerState));
    if (s_leavePosMs >= 0) {
        appendLine(buf, size, "离开时位置：%d ms，离开时长：%d ms", s_leavePosMs, s_backDeltaMs);
        appendLine(buf, size, "回来后位置：%d ms", s_backDeltaPos);
    }
    appendLine(buf, size, "标准：回来后位置大于离开时位置");
    appendLine(buf, size, "异常状态：回来后位置等于离开时位置 → 播放停了");
}

/* ---------- 2 Sheet 排队 ---------- */
void buildSheetBContent(lv_obj_t *parent, void *user)
{
    (void)user;
    ++s_sheetBBuilt;
    lv_obj_t *label = makeLine(parent, tok::Type::Body, UiWeight::Medium, tok::Color::TextPrimary);
    lv_label_set_text(label, "这是 B");
    note(parent, "B 已打开：说明待开成功。");
}

void onSheetBButton(lv_event_t *e)
{
    (void)e;
    /* 先收起 A，再请求 B：框架应在收起完成时自动把 B 接上 */
    UiOverlay::closeSheet();
    UiSheetConfig cfg;
    cfg.title = "Sheet B";
    cfg.contentHeightDu = 48;
    cfg.buildContent = buildSheetBContent;
    cfg.primaryLabel = "知道了";
    UiOverlay::sheet(cfg);
}

void buildSheetAContent(lv_obj_t *parent, void *user)
{
    (void)user;
    note(parent, "A 已打开。点下面的按钮：会先收起 A，B 会打开。");
    button(parent, "开 B", onSheetBButton, nullptr, true);
}

void onTestSheetA(lv_event_t *e)
{
    (void)e;
    UiSheetConfig cfg;
    cfg.title = "Sheet A";
    cfg.contentHeightDu = 96;
    cfg.buildContent = buildSheetAContent;
    cfg.primaryLabel = "知道了";
    UiOverlay::sheet(cfg);
}

void onTestSheetB(lv_event_t *e)
{
    (void)e;
    UiSheetConfig cfg;
    cfg.title = "Sheet B";
    cfg.contentHeightDu = 48;
    cfg.buildContent = buildSheetBContent;
    cfg.primaryLabel = "知道了";
    UiOverlay::sheet(cfg);
}

void onTestSheetClose(lv_event_t *e)
{
    (void)e;
    UiOverlay::closeSheet();
}

void buildTestSheetQueue(lv_obj_t *body)
{
    note(body, "输入示例：点「开 A」，点 A 里的「开 B」。");
    button(body, "开 A（内有开 B）", onTestSheetA, nullptr, true);
    button(body, "只开 B", onTestSheetB, nullptr);
    button(body, "关闭当前 Sheet", onTestSheetClose, nullptr);
}

void tickSheetQueue(char *buf, std::size_t size)
{
    appendLine(buf, size, "Sheet 打开：%s", UiOverlay::sheetOpen() ? "是" : "不是");
    appendLine(buf, size, "待开中：%s", UiOverlay::sheetPending() ? "是" : "不是");
    appendLine(buf, size, "B 已生成次数：%d", s_sheetBBuilt);
    appendLine(buf, size, "标准：B 生成次数为 1，收起完成后会打开");
    appendLine(buf, size, "异常状态：A 已打开时点「只开 B」会被忽略");
}

/* ---------- 3 队列失败计数 ---------- */
void onTestQueueDrop(lv_event_t *e)
{
    (void)e;
    workbench_ctl::debugSimulateDrop();
}

void onTestQueueClear(lv_event_t *e)
{
    (void)e;
    workbench_ctl::debugClearQueue();
}

void buildTestQueueDrop(lv_obj_t *body)
{
    note(body, "输入示例：点「模拟失败一条」→ 点「放弃（清空队列）」→ 点「模拟失败一条」。");
    button(body, "模拟失败一条", onTestQueueDrop, nullptr, true);
    button(body, "放弃（清空队列）", onTestQueueClear, nullptr);
}

void tickQueueDrop(char *buf, std::size_t size)
{
    appendLine(buf, size, "队列条数：%u", static_cast<unsigned>(workbench_ctl::debugQueueSize()));
    appendLine(buf, size, "队列失败计数：%u", static_cast<unsigned>(workbench_ctl::debugQueueDropped()));
    appendLine(buf, size, "页面上次看到的失败数：%u", static_cast<unsigned>(workbench_ctl::debugDropSeen()));
    appendLine(buf, size, "标准：放弃后两个计数都是 0，后面失败会出提示");
    appendLine(buf, size, "异常状态：页面上次看到的失败数大于队列失败计数 → 不出提示");
}

/* ---------- 4 语音入队超限 ---------- */
void onTestOffline(lv_event_t *e)
{
    (void)e;
    workbench_ctl::setOnline(false);
}

void onTestOnline(lv_event_t *e)
{
    (void)e;
    workbench_ctl::setOnline(true);
}

void onTestEnqueueNormal(lv_event_t *e)
{
    (void)e;
    workbench_ctl::enqueueVoice(3000U);
}

void onTestEnqueueOver(lv_event_t *e)
{
    (void)e;
    /* 超过 voice.maxMs：必须出提示，不能静默丢 */
    workbench_ctl::enqueueVoice(static_cast<uint32_t>(ui::threshold(tok::Threshold::VoiceMaxMs)) + 500U);
}

void buildTestVoiceLimit(lv_obj_t *body)
{
    note(body, "输入示例：点「断网」→ 点「入队超限时长」→ 看提示。");
    button(body, "断网", onTestOffline, nullptr, true);
    button(body, "恢复联网", onTestOnline, nullptr);
    button(body, "入队正常时长", onTestEnqueueNormal, nullptr);
    button(body, "入队超限时长", onTestEnqueueOver, nullptr);
}

void tickVoiceLimit(char *buf, std::size_t size)
{
    appendLine(buf, size, "联网：%s", workbenchVm().networkOnline ? "是" : "不是");
    appendLine(buf, size, "队列条数：%u", static_cast<unsigned>(workbench_ctl::debugQueueSize()));
    appendLine(buf, size, "上限：%d ms", ui::threshold(tok::Threshold::VoiceMaxMs));
    appendLine(buf, size, "标准：超限时出提示");
    appendLine(buf, size, "异常状态：超限静默失败 → 语音不在了");
}

/* ---------- 5 模式切换 ---------- */
void onTestDark(lv_event_t *e)
{
    (void)e;
    workbench_ctl::setDarkMode(true);
}

void onTestLight(lv_event_t *e)
{
    (void)e;
    workbench_ctl::setDarkMode(false);
}

void buildTestDarkMode(lv_obj_t *body)
{
    note(body, "输入示例：点「切到 Dark」，看整屏与读数；点「切到 Light」。");
    button(body, "切到 Dark", onTestDark, nullptr, true);
    button(body, "切到 Light", onTestLight, nullptr);
}

void tickDarkMode(char *buf, std::size_t size)
{
    const uint32_t root = UiTheme::argb(tok::Color::BgBase);
    appendLine(buf, size, "当前模式：%s", UiTheme::mode() == UiThemeMode::Dark ? "Dark" : "Light");
    appendLine(buf, size, "骨架底色 bg.base：0x%06X", static_cast<unsigned>(root & 0x00FFFFFFU));
    appendLine(buf, size, "标准：模式切换后读数不同，面板 shadow 清 0");
    appendLine(buf, size, "异常状态：框架层不跟随 → 读数一致");
}

/* ---------- 6 骨架几何与档位 ---------- */
void onTestSimSmall(lv_event_t *e)
{
    (void)e;
    UiBoardProfile small;
    small.name = "SIM-240x320";
    small.hres = 240;
    small.vres = 320;
    small.radiusDu = 0;
    small.orientation = 0;
    UiFramework::simulate(&small);
}

void onTestSimOff(lv_event_t *e)
{
    (void)e;
    UiFramework::simulate(nullptr);
}

void onTestRelayout(lv_event_t *e)
{
    (void)e;
    UiFrame::requestLayout();
}

void buildTestFrameGeometry(lv_obj_t *body)
{
    note(body, "输入示例：点「模拟小屏」，看信息区高度与档位；点「恢复真实板型」回到真实板型。");
    button(body, "模拟小屏 240x320", onTestSimSmall, nullptr, true);
    button(body, "恢复真实板型", onTestSimOff, nullptr);
    button(body, "请求布局", onTestRelayout, nullptr);
}

void tickFrameGeometry(char *buf, std::size_t size)
{
    UiPageFrame frame{};
    UiFrame::pageFrame(&frame);
    appendLine(buf, size, "板型：%s %ux%u", UiBoard::profile().name, static_cast<unsigned>(UiBoard::profile().hres),
                static_cast<unsigned>(UiBoard::profile().vres));
    appendLine(buf, size, "内容区：%d x %d px", frame.w, frame.h);
    appendLine(buf, size, "底部区高度：%d du", frame.opHeightDu);
    appendLine(buf, size, "信息区高度：%d du", frame.infoHeightDu);
    appendLine(buf, size, "填充档位：L%u", static_cast<unsigned>(frame.fillLevel));
    appendLine(buf, size, "标准：信息区高度 >= 0");
    appendLine(buf, size, "异常状态：有负数 → 布局异常");
}

/* ---------- 7 按 id 切页 ---------- */
void onTestGoWorkbench(lv_event_t *e)
{
    (void)e;
    gotoPage("workbench");
}

void buildTestPageOrder(lv_obj_t *body)
{
    note(body, "输入示例：点下面的页按钮，看读数里的下标与页名。");
    button(body, "去 workbench", onTestGoWorkbench, nullptr, true);
    button(body, "去 playing", onTestGoPlaying, nullptr);
    button(body, "去 probe", onTestGoProbe, nullptr);
}

void tickPageOrder(char *buf, std::size_t size)
{
    appendLine(buf, size, "注册页数：%u", static_cast<unsigned>(UiPageRegistry::count()));
    appendLine(buf, size, "workbench 下标：%d", UiPageRegistry::indexOf("workbench"));
    appendLine(buf, size, "playing 下标：%d", UiPageRegistry::indexOf("playing"));
    appendLine(buf, size, "probe 下标：%d", UiPageRegistry::indexOf("probe"));
    appendLine(buf, size, "当前页下标：%u（%s）", static_cast<unsigned>(UiPager::active()), pageIdAt(UiPager::active()));
    appendLine(buf, size, "标准：下标与页名一致");
    appendLine(buf, size, "异常状态：下标错位 → 切错页");
}

/* ---------- 8 歌词句数稳定 ---------- */
void onTestLyricRecord(lv_event_t *e)
{
    (void)e;
    s_lyricRecorded = playingVm().lyricCount;
}

void onTestLyricShort(lv_event_t *e)
{
    (void)e;
    /* 把第 1 条的时长临时改成 30 秒：切过去后只应保留前几句 */
    PlayingVm &vm = playingVm();
    std::snprintf(vm.queue[1].duration, sizeof(vm.queue[1].duration), "00:30");
    playing_ctl::queuePlay(1);
}

void onTestLyricRoundTrip(lv_event_t *e)
{
    (void)e;
    /* 切走再切回：修复前 onEnter 会把「已被裁短过的」句数当成完整句数 */
    gotoPage("workbench");
}

void onTestLyricRestore(lv_event_t *e)
{
    (void)e;
    PlayingVm &vm = playingVm();
    std::snprintf(vm.queue[1].duration, sizeof(vm.queue[1].duration), "38:20");
    gotoPage("playing");
    playing_ctl::queuePlay(0);
}

void buildTestLyricStable(lv_obj_t *body)
{
    note(body, "输入示例：点「记录句数」→ 点「切到短条目」→ 点「切走」→ 点「切回并恢复长条目」。");
    button(body, "记录句数", onTestLyricRecord, nullptr, true);
    button(body, "切到短条目", onTestLyricShort, nullptr);
    button(body, "切走", onTestLyricRoundTrip, nullptr);
    button(body, "切回并恢复长条目", onTestLyricRestore, nullptr);
    button(body, "回到本页", onTestGoProbe, nullptr);
}

void tickLyricStable(char *buf, std::size_t size)
{
    const PlayingVm &vm = playingVm();
    appendLine(buf, size, "当前页：%s", pageIdAt(UiPager::active()));
    appendLine(buf, size, "当前句数：%u", static_cast<unsigned>(vm.lyricCount));
    appendLine(buf, size, "记录句数：%u", static_cast<unsigned>(s_lyricRecorded));
    appendLine(buf, size, "条目下标：%u", static_cast<unsigned>(vm.queueIndex));
    appendLine(buf, size, "标准：恢复长条目后句数等于记录句数");
    appendLine(buf, size, "异常状态：句数少了 → 后面的转写句被裁去后回不来");
}

/* ---------- 9 Toast 截断与合并 ---------- */
void onTestToastLong(lv_event_t *e)
{
    (void)e;
    /* 故意超过 95 字节缓冲：应按字符边界截断，不留半个字符 */
    static const char kLong[] = "这是一段很长的提示文案，用来检查截断是不是落在字符位置上，"
                                "截断位置不对时，最后会有不完整的字符，画面上会显示成错字。"
                                "这里写了很长的文案，长过缓冲。";
    UiOverlay::toast(UiToastType::Info, kLong);
}

void onTestToastSame(lv_event_t *e)
{
    (void)e;
    UiOverlay::toast(UiToastType::Info, "同一文案");
    UiOverlay::toast(UiToastType::Info, "同一文案");
}

void onTestToastError(lv_event_t *e)
{
    (void)e;
    UiOverlay::toast(UiToastType::Error, "error 不关闭");
}

void buildTestToastText(lv_obj_t *body)
{
    note(body, "输入示例：点「发超长文案」，看提示最后是不是完整；点「发同一文案两次」，看是不是只上屏一次。");
    button(body, "发超长文案", onTestToastLong, nullptr, true);
    button(body, "发同文案两次", onTestToastSame, nullptr);
    button(body, "发 error（不关闭）", onTestToastError, nullptr);
}

void tickToastText(char *buf, std::size_t size)
{
    appendLine(buf, size, "提示缓冲上限：95 字节");
    appendLine(buf, size, "标准：最后字符完整；同一文案不上屏第二次");
    appendLine(buf, size, "异常状态：有不完整字符 → 渲染异常");
}

/* ---------- 10 资源与容量 ---------- */
void onTestFillGesture(lv_event_t *e)
{
    (void)e;
    /* 连续声明到超限：应记日志并放弃，而不是越界 */
    for (uint8_t i = 0; i < UiGesture::capacity() + 4U; ++i) {
        lv_obj_t *obj = makeGhost(s_body);
        lv_obj_set_size(obj, px(4), px(4));
        UiGesture::declare(obj, UiGestureConsume::Tap);
    }
}

void buildTestResources(lv_obj_t *body)
{
    note(body, "输入示例：点「声明到手势表满」，看读数里的占用与上限。");
    button(body, "声明到手势表满", onTestFillGesture, nullptr, true);
}

void tickResources(char *buf, std::size_t size)
{
    appendLine(buf, size, "外部字库：%s", UiFont::hasExternal() ? "已载入" : "缺失");
    appendLine(buf, size, "字库组合数：%u，已载入：%u", static_cast<unsigned>(UiFont::availableCount()),
               static_cast<unsigned>(UiFont::loadedCount()));
    appendLine(buf, size, "图标库：%s", UiIcon::available() ? "已载入" : "缺失");
    appendLine(buf, size, "手势声明：%u / %u", static_cast<unsigned>(UiGesture::declaredCount()),
               static_cast<unsigned>(UiGesture::capacity()));
    appendLine(buf, size, "按压反馈：%u / %u", static_cast<unsigned>(UiPress::attachedCount()),
               static_cast<unsigned>(UiPress::capacity()));
    appendLine(buf, size, "标准：字库与图标已载入，声明数未超上限");
    appendLine(buf, size, "异常状态：字库缺失 → 中文无法显示");
}

/* ---------- 11 状态栏数据源 ---------- */
class TestStatusProvider : public UiStatusProvider {
public:
    explicit TestStatusProvider(int32_t preset) : m_preset(preset)
    {
    }

    void read(UiStatusInfo *out) override
    {
        out->timeSynced = true;
        out->hour = 9;
        out->minute = 41;
        out->hour12 = m_preset == 2;
        out->hasCellular = m_preset != 0;
        out->rsrp = m_preset == 0 ? -120 : -85;
        out->wifiConnected = m_preset != 0;
        out->wifiInternet = m_preset != 0;
        out->bluetoothOn = true;
        out->bluetoothConnected = false;
        out->batteryPercent = m_preset == 1 ? 5 : 82;
        out->charging = false;
    }

private:
    int32_t m_preset;
};

TestStatusProvider s_statusOffline(0);
TestStatusProvider s_statusLowBattery(1);
TestStatusProvider s_status12h(2);

void onTestStatus(lv_event_t *e)
{
    const int32_t preset = static_cast<int32_t>(reinterpret_cast<intptr_t>(lv_event_get_user_data(e)));
    switch (preset) {
    case 0:
        UiStatusbar::setProvider(&s_statusOffline);
        break;
    case 1:
        UiStatusbar::setProvider(&s_statusLowBattery);
        break;
    case 2:
        UiStatusbar::setProvider(&s_status12h);
        break;
    default:
        UiStatusbar::setProvider(nullptr);
        break;
    }
}

void buildTestStatusSource(lv_obj_t *body)
{
    note(body, "输入示例：点下面的注入按钮，看顶部状态栏；点「回到内置数据源」回到内置数据源。");
    button(body, "注入：离线", onTestStatus, reinterpret_cast<void *>(static_cast<intptr_t>(0)), true);
    button(body, "注入：电量 5%", onTestStatus, reinterpret_cast<void *>(static_cast<intptr_t>(1)));
    button(body, "注入：12 小时制", onTestStatus, reinterpret_cast<void *>(static_cast<intptr_t>(2)));
    button(body, "回到内置数据源", onTestStatus, reinterpret_cast<void *>(static_cast<intptr_t>(3)));
}

void tickStatusSource(char *buf, std::size_t size)
{
    appendLine(buf, size, "使用内置数据源：%s", UiStatusbar::usingMock() ? "是" : "不是");
    appendLine(buf, size, "标准：注入后顶部状态栏不同");
    appendLine(buf, size, "异常状态：未注入 → 显示的是内置数据");
}

/* ---------- 12 屏幕亮度 ---------- */
void onTestBrightness(lv_event_t *e)
{
    const int32_t percent = static_cast<int32_t>(reinterpret_cast<intptr_t>(lv_event_get_user_data(e)));
    s31_set_brightness(static_cast<uint8_t>(percent));
}

void buildTestBrightness(lv_obj_t *body)
{
    note(body, "输入示例：点下面的明度按钮，屏幕会立刻不同。");
    button(body, "明度 10%", onTestBrightness, reinterpret_cast<void *>(static_cast<intptr_t>(10)), true);
    button(body, "明度 50%", onTestBrightness, reinterpret_cast<void *>(static_cast<intptr_t>(50)));
    button(body, "明度 100%", onTestBrightness, reinterpret_cast<void *>(static_cast<intptr_t>(100)));
}

void tickBrightness(char *buf, std::size_t size)
{
    appendLine(buf, size, "标准：屏幕明度立刻不同");
    appendLine(buf, size, "异常状态：初始化序列把明度写定 → 只能改初始化序列");
}

/* ---------- 13 时间计数回转 ---------- */
void onTestWrapPush(lv_event_t *e)
{
    (void)e;
    s_wrapQueue.push(1000U, s_wrapNow);
}

void onTestWrapSimulate(lv_event_t *e)
{
    (void)e;
    /* 模拟 lv_tick_get() 回绕：now 突然比入队时刻小很多 */
    s_wrapNow = 100U;
    s_wrapActive = true;
    s_wrapQueue.pump(s_wrapNow);
}

void onTestWrapNormal(lv_event_t *e)
{
    (void)e;
    s_wrapNow += 500U;
    s_wrapQueue.pump(s_wrapNow);
}

void buildTestTickWrap(lv_obj_t *body)
{
    note(body, "输入示例：点「入队一条」→ 点「模拟回转」，看条目是不是被错放弃。");
    button(body, "入队一条", onTestWrapPush, nullptr, true);
    button(body, "模拟回转（now 回到起点）", onTestWrapSimulate, nullptr);
    button(body, "正常加时间", onTestWrapNormal, nullptr);
}

void tickTickWrap(char *buf, std::size_t size)
{
    appendLine(buf, size, "队列条数：%u", static_cast<unsigned>(s_wrapQueue.size()));
    appendLine(buf, size, "失败计数：%u", static_cast<unsigned>(s_wrapQueue.dropped()));
    appendLine(buf, size, "当前 now：%u", static_cast<unsigned>(s_wrapNow));
    appendLine(buf, size, "标准：回转后条目在队列里");
    appendLine(buf, size, "异常状态：条目被错放弃");
}

/* ---------- 测试屏调度 ---------- */
void buildTest(lv_obj_t *body, Test test)
{
    note(body, kTest[static_cast<std::size_t>(test)].note);
    switch (test) {
    case Test::PlayContinue:
        buildTestPlayContinue(body);
        break;
    case Test::SheetQueue:
        buildTestSheetQueue(body);
        break;
    case Test::QueueDrop:
        buildTestQueueDrop(body);
        break;
    case Test::VoiceLimit:
        buildTestVoiceLimit(body);
        break;
    case Test::DarkMode:
        buildTestDarkMode(body);
        break;
    case Test::FrameGeometry:
        buildTestFrameGeometry(body);
        break;
    case Test::PageOrder:
        buildTestPageOrder(body);
        break;
    case Test::LyricStable:
        buildTestLyricStable(body);
        break;
    case Test::ToastText:
        buildTestToastText(body);
        break;
    case Test::Resources:
        buildTestResources(body);
        break;
    case Test::StatusSource:
        buildTestStatusSource(body);
        break;
    case Test::Brightness:
        buildTestBrightness(body);
        break;
    case Test::TickWrap:
        buildTestTickWrap(body);
        break;
    case Test::None:
    case Test::Count:
        break;
    }

    heading(body, "读数");
    s_readout = makeReadout(body);
}

void onTestTick(lv_timer_t *timer)
{
    (void)timer;
    if (s_readout == nullptr || s_test == Test::None) {
        return;
    }

    char buf[640];
    buf[0] = '\0';
    switch (s_test) {
    case Test::PlayContinue:
        tickPlayContinue(buf, sizeof(buf));
        break;
    case Test::SheetQueue:
        tickSheetQueue(buf, sizeof(buf));
        break;
    case Test::QueueDrop:
        tickQueueDrop(buf, sizeof(buf));
        break;
    case Test::VoiceLimit:
        tickVoiceLimit(buf, sizeof(buf));
        break;
    case Test::DarkMode:
        tickDarkMode(buf, sizeof(buf));
        break;
    case Test::FrameGeometry:
        tickFrameGeometry(buf, sizeof(buf));
        break;
    case Test::PageOrder:
        tickPageOrder(buf, sizeof(buf));
        break;
    case Test::LyricStable:
        tickLyricStable(buf, sizeof(buf));
        break;
    case Test::ToastText:
        tickToastText(buf, sizeof(buf));
        break;
    case Test::Resources:
        tickResources(buf, sizeof(buf));
        break;
    case Test::StatusSource:
        tickStatusSource(buf, sizeof(buf));
        break;
    case Test::Brightness:
        tickBrightness(buf, sizeof(buf));
        break;
    case Test::TickWrap:
        tickTickWrap(buf, sizeof(buf));
        break;
    case Test::None:
    case Test::Count:
        break;
    }
    lv_label_set_text(s_readout, buf);
}

void onTestClicked(lv_event_t *e)
{
    if (UiGesture::isSwiping()) {
        return;
    }
    const Test test = static_cast<Test>(reinterpret_cast<intptr_t>(lv_event_get_user_data(e)));
    showTest(test);
}

/* ---------- 页面骨架 ---------- */

void onBackClicked(lv_event_t *e)
{
    (void)e;
    s_test = Test::None;
    s_keepSpec = false;
    showSpec(Spec::Index);
}

void clearBody()
{
    if (s_testTimer != nullptr) {
        lv_timer_delete(s_testTimer);
        s_testTimer = nullptr;
    }
    s_readout = nullptr;
    if (s_body != nullptr) {
        UiGesture::revoke(s_body);
        lv_obj_delete(s_body);
        s_body = nullptr;
    }
    if (s_header != nullptr) {
        lv_obj_delete(s_header);
        s_header = nullptr;
    }
}

/* 内容区内边距由页面自己吃，样本宽度一律按扣掉内边距后的 s_contentW 算 */
void applyFrame(const UiPageFrame &frame)
{
    if (s_root == nullptr) {
        return;
    }
    lv_obj_set_style_pad_left(s_root, frame.insetLeft, LV_PART_MAIN);
    lv_obj_set_style_pad_right(s_root, frame.insetRight, LV_PART_MAIN);
    s_contentW = frame.w - frame.insetLeft - frame.insetRight;
}

void showTest(Test test)
{
    if (s_root == nullptr) {
        return;
    }
    s_test = test;
    /* 测试屏本身可能要切页（切页播放继续 / 歌词句数稳定），切回来要留在原地 */
    s_keepSpec = true;
    clearBody();

    s_header = row(s_root, px(8), true);
    lv_obj_set_style_pad_bottom(s_header, px(8), LV_PART_MAIN);
    button(s_header, "返回", onBackClicked, nullptr);
    lv_obj_t *title = makeLine(s_header, tok::Type::Headline, UiWeight::SemiBold, tok::Color::TextPrimary);
    lv_label_set_text(title, kTest[static_cast<std::size_t>(test)].title);

    s_body = makeBox(s_root);
    lv_obj_add_flag(s_body, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(s_body, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_scroll_dir(s_body, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(s_body, LV_SCROLLBAR_MODE_OFF);
    lv_obj_set_width(s_body, lv_pct(100));
    lv_obj_set_flex_grow(s_body, 1);
    lv_obj_set_flex_flow(s_body, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(s_body, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    lv_obj_set_style_pad_row(s_body, px(16), LV_PART_MAIN);
    UiGesture::declare(s_body, UiGestureConsume::Vertical);

    buildTest(s_body, test);

    if (s_testTimer == nullptr) {
        s_testTimer = lv_timer_create(onTestTick, 250, nullptr);
    }
    onTestTick(nullptr); /* 立即填一次读数，不用等第一个 250ms */
}

void showSpec(Spec spec)
{
    if (s_root == nullptr) {
        return;
    }
    s_current = spec;
    clearBody();

    if (spec != Spec::Index) {
        s_header = row(s_root, px(8), true);
        lv_obj_set_style_pad_bottom(s_header, px(8), LV_PART_MAIN);
        button(s_header, "返回", onBackClicked, nullptr);
        lv_obj_t *title = makeLine(s_header, tok::Type::Headline, UiWeight::SemiBold, tok::Color::TextPrimary);
        lv_label_set_text(title, kSpec[static_cast<std::size_t>(spec)].title);
    }

    s_body = makeBox(s_root);
    lv_obj_add_flag(s_body, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(s_body, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_scroll_dir(s_body, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(s_body, LV_SCROLLBAR_MODE_OFF);
    lv_obj_set_width(s_body, lv_pct(100));
    lv_obj_set_flex_grow(s_body, 1);
    lv_obj_set_flex_flow(s_body, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(s_body, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    lv_obj_set_style_pad_row(s_body, px(16), LV_PART_MAIN);
    UiGesture::declare(s_body, UiGestureConsume::Vertical);

    switch (spec) {
    case Spec::Index:
        buildIndex(s_body);
        break;
    case Spec::Type:
        buildType(s_body);
        break;
    case Spec::Space:
        buildSpace(s_body);
        break;
    case Spec::Color:
        buildColor(s_body);
        break;
    case Spec::Icon:
        buildIcon(s_body);
        break;
    case Spec::Statusbar:
        buildStatusbar(s_body);
        break;
    case Spec::Cover:
        buildCover(s_body);
        break;
    case Spec::Lyric:
        buildLyric(s_body);
        break;
    case Spec::Progress:
        buildProgress(s_body);
        break;
    case Spec::Transport:
        buildTransport(s_body);
        break;
    case Spec::Queue:
        buildQueue(s_body);
        break;
    case Spec::States:
        buildStates(s_body);
        break;
    case Spec::Overlay:
        buildOverlay(s_body);
        break;
    case Spec::Volume:
        buildVolume(s_body);
        break;
    case Spec::Count:
        break;
    }
}

void build(lv_obj_t *root, void *user)
{
    (void)user;
    s_root = makeBox(root);
    lv_obj_set_size(s_root, lv_pct(100), lv_pct(100));
    lv_obj_set_flex_flow(s_root, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(s_root, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);

    UiPageFrame frame;
    UiFrame::pageFrame(&frame);
    if (frame.w <= 0) {
        /* 骨架还没排过：按逻辑画布兜底，onFrame 到了再按真实内容区重排 */
        frame.w = UiBoard::logicalW();
        frame.insetLeft = px(ui::size(tok::Size::ContentInset));
        frame.insetRight = frame.insetLeft;
    }
    applyFrame(frame);
    s_lastContentW = s_contentW;

    showSpec(Spec::Index);
}

void onFrame(const UiPageFrame &frame, void *user)
{
    (void)user;
    applyFrame(frame);
    if (s_contentW != s_lastContentW) {
        s_lastContentW = s_contentW;
        if (s_test != Test::None) {
            showTest(s_test);
        } else {
            showSpec(s_current);
        }
    }
}

void onEnter(void *user)
{
    (void)user;
    if (s_keepSpec && s_test != Test::None) {
        showTest(s_test);
        return;
    }
    showSpec(Spec::Index);
}

void onExit(void *user)
{
    (void)user;
    if (s_testTimer != nullptr) {
        lv_timer_delete(s_testTimer);
        s_testTimer = nullptr;
    }
    UiStatusbar::setProvider(nullptr);
    UiStatusbar::refresh();
}

int32_t opHeightDu(void *user)
{
    (void)user;
    return 0;
}

}  // namespace

UiPageContract pageProbeContract()
{
    UiPageContract contract;
    contract.id = "probe";
    contract.title = "UI 检视";
    contract.navOrder = 2;
    contract.opHeightDu = opHeightDu;
    contract.build = build;
    contract.onFrame = onFrame;
    contract.onEnter = onEnter;
    contract.onExit = onExit;
    /* 巡检页只画样本，不解码位图；堆预算按 15 个样本屏估 */
    contract.heapBytes = 96U * 1024U;
    contract.imageMaxPx = 0;
    return contract;
}
