/*
 * 工作台五个 Sheet 的内容与动作（S5 §5.2–§5.6）。
 * 行高、内边距、图标尺寸一律取令牌；行用绝对定位，Sheet 内容区本身可滚动。
 */
#include "workbench_sheets.hpp"

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "lvgl.h"
#include "ui_board.hpp"
#include "ui_font.hpp"
#include "ui_icon.hpp"
#include "ui_overlay.hpp"
#include "ui_press.hpp"
#include "ui_theme.hpp"
#include "ui_tokens.hpp"
#include "workbench_ctl.hpp"
#include "workbench_vm.hpp"

namespace workbench_sheets {
namespace {

int32_t shDu(tok::Workbench id)
{
    return ui::workbench(id);
}

lv_obj_t *makeRow(lv_obj_t *parent, int32_t yDu, int32_t heightDu)
{
    lv_obj_t *row = lv_obj_create(parent);
    lv_obj_remove_style_all(row);
    lv_obj_clear_flag(row, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_opa(row, LV_OPA_TRANSP, LV_PART_MAIN);
    lv_obj_set_pos(row, 0, UiBoard::px(yDu));
    lv_obj_set_size(row, lv_obj_get_width(parent), UiBoard::px(heightDu));
    return row;
}

lv_obj_t *makeLabel(lv_obj_t *parent, tok::Type level, UiWeight weight, tok::Color color)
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

lv_obj_t *makeRowIcon(lv_obj_t *row, UiIconId id, tok::Color color, int32_t padXDu, int32_t iconDu)
{
    lv_obj_t *icon = lv_image_create(row);
    lv_obj_set_style_pad_all(icon, 0, LV_PART_MAIN);
    UiTheme::applyTextColor(icon, color);
    UiIcon::apply(icon, id, iconDu);
    lv_obj_align(icon, LV_ALIGN_LEFT_MID, UiBoard::px(padXDu), 0);
    return icon;
}

/* 千分位分组：额度数字超过 4 位时必须有分隔符 */
void formatGrouped(int32_t value, char *out, std::size_t outSize)
{
    char digits[16];
    std::snprintf(digits, sizeof(digits), "%d", static_cast<int>(value < 0 ? -value : value));
    const std::size_t len = std::strlen(digits);
    std::size_t pos = 0;
    if (value < 0 && pos + 1 < outSize) {
        out[pos++] = '-';
    }
    for (std::size_t i = 0; i < len && pos + 1 < outSize; ++i) {
        if (i > 0 && (len - i) % 3 == 0) {
            out[pos++] = ',';
        }
        out[pos++] = digits[i];
    }
    out[pos] = '\0';
}

int32_t quotaTier(const WorkbenchVm &vm)
{
    if (vm.quotaTotal <= 0) {
        return 0;
    }
    if (vm.quotaUsed * 100 >= vm.quotaTotal * ui::workbench(tok::Workbench::QuotaWarnExhaustedPercent)) {
        return 2;
    }
    if (vm.quotaUsed * 100 >= vm.quotaTotal * ui::workbench(tok::Workbench::QuotaWarnPercent)) {
        return 1;
    }
    return 0;
}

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
    case WorkbenchAgentState::Error:
    default:
        return {tok::Color::PillError, tok::Color::StateTextError, tok::Color::StateError};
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
    case WorkbenchAgentState::Error:
    default:
        return "异常";
    }
}

/* 「取消任务」只在任务进行中的三态可用（S5 §5.2） */
bool cancellable(WorkbenchAgentState state)
{
    return state == WorkbenchAgentState::Thinking || state == WorkbenchAgentState::Executing ||
           state == WorkbenchAgentState::PendingAuth;
}

uint8_t clampSteps(const WorkbenchVm &vm)
{
    return vm.stepCount > WorkbenchVm::kMaxSteps ? WorkbenchVm::kMaxSteps : vm.stepCount;
}

uint8_t clampDays(const WorkbenchVm &vm)
{
    return vm.quotaDayCount > WorkbenchVm::kMaxQuotaDays ? WorkbenchVm::kMaxQuotaDays : vm.quotaDayCount;
}

/* ---------- Agent 状态 Sheet ---------- */
void buildAgentContent(lv_obj_t *parent, void *user)
{
    (void)user;
    const WorkbenchVm &vm = workbenchVm();

    const int32_t rowDu = shDu(tok::Workbench::SheetsRowHeight);
    const int32_t padX = shDu(tok::Workbench::SheetsRowPadX);
    const int32_t iconDu = shDu(tok::Workbench::SheetsRowIcon);
    const int32_t gapDu = shDu(tok::Workbench::SheetsRowIconGap);
    const int32_t parentW = lv_obj_get_width(parent);
    const int32_t textX = UiBoard::px(padX + iconDu + gapDu);
    const int32_t costW = UiBoard::px(shDu(tok::Workbench::SheetsCostWidth));
    const int32_t nameW = parentW - textX - costW - UiBoard::px(padX);

    /* 当前任务名 */
    lv_obj_t *taskRow = makeRow(parent, 0, rowDu);
    lv_obj_t *task = makeLabel(taskRow, tok::Type::Body, UiWeight::Medium, tok::Color::TextPrimary);
    lv_label_set_text(task, vm.statusTask);
    lv_obj_set_width(task, parentW - UiBoard::px(2 * padX));
    lv_obj_align(task, LV_ALIGN_LEFT_MID, UiBoard::px(padX), 0);

    const uint8_t steps = clampSteps(vm);
    for (uint8_t i = 0; i < steps; ++i) {
        lv_obj_t *row = makeRow(parent, rowDu * static_cast<int32_t>(i + 1), rowDu);

        makeRowIcon(row, vm.steps[i].icon,
                    vm.steps[i].icon == UiIconId::Check ? tok::Color::StateOnline : tok::Color::TextTertiary, padX,
                    iconDu);

        lv_obj_t *name = makeLabel(row, tok::Type::Body, UiWeight::Regular, tok::Color::TextPrimary);
        lv_label_set_text(name, vm.steps[i].name);
        lv_obj_set_width(name, nameW > 0 ? nameW : 0);
        lv_obj_align(name, LV_ALIGN_LEFT_MID, textX, 0);

        lv_obj_t *cost = makeLabel(row, tok::Type::Caption, UiWeight::Regular, tok::Color::TextTertiary);
        lv_label_set_text(cost, vm.steps[i].cost);
        lv_obj_set_style_text_align(cost, LV_TEXT_ALIGN_RIGHT, LV_PART_MAIN);
        lv_obj_set_width(cost, costW);
        lv_obj_align(cost, LV_ALIGN_RIGHT_MID, -UiBoard::px(padX), 0);
    }

    if (vm.stepTotal > steps) {
        lv_obj_t *row = makeRow(parent, rowDu * static_cast<int32_t>(steps + 1),
                                shDu(tok::Workbench::SheetsAgentStatusOverflowHeight));
        lv_obj_t *more = makeLabel(row, tok::Type::Caption, UiWeight::Regular, tok::Color::TextTertiary);
        char text[32];
        std::snprintf(text, sizeof(text), "…还有 %d 步", static_cast<int>(vm.stepTotal - steps));
        lv_label_set_text(more, text);
        lv_obj_align(more, LV_ALIGN_LEFT_MID, UiBoard::px(padX), 0);
    }
}

void onCancelTask(void *user)
{
    (void)user;
    workbench_ctl::cancelTask();
}

/* ---------- 额度明细 Sheet ---------- */
void buildQuotaContent(lv_obj_t *parent, void *user)
{
    (void)user;
    const WorkbenchVm &vm = workbenchVm();

    const int32_t headerDu = shDu(tok::Workbench::SheetsQuotaHeaderHeight);
    const int32_t rowDu = shDu(tok::Workbench::SheetsRowHeight);
    const int32_t padX = shDu(tok::Workbench::SheetsRowPadX);
    const int32_t parentW = lv_obj_get_width(parent);

    lv_obj_t *header = makeRow(parent, 0, headerDu);
    const int32_t percent = vm.quotaTotal > 0 ? vm.quotaUsed * 100 / vm.quotaTotal : 0;
    tok::Color percentColor = tok::Color::TextPrimary;
    if (quotaTier(vm) == 1) {
        percentColor = tok::Color::StateTextPending;
    } else if (quotaTier(vm) >= 2) {
        percentColor = tok::Color::StateTextError;
    }

    lv_obj_t *percentLabel = makeLabel(header, tok::Type::Mega, UiWeight::SemiBold, percentColor);
    char percentText[16];
    std::snprintf(percentText, sizeof(percentText), "%d%%", static_cast<int>(percent));
    lv_label_set_text(percentLabel, percentText);
    lv_obj_align(percentLabel, LV_ALIGN_LEFT_MID, UiBoard::px(padX), 0);

    char remain[24];
    char total[24];
    formatGrouped(vm.quotaTotal - vm.quotaUsed, remain, sizeof(remain));
    formatGrouped(vm.quotaTotal, total, sizeof(total));
    char summary[64];
    std::snprintf(summary, sizeof(summary), "剩余 %s / 总额 %s", remain, total);
    lv_obj_t *summaryLabel = makeLabel(header, tok::Type::Caption, UiWeight::Regular, tok::Color::TextSecondary);
    lv_label_set_text(summaryLabel, summary);
    lv_obj_set_style_text_align(summaryLabel, LV_TEXT_ALIGN_RIGHT, LV_PART_MAIN);
    lv_obj_set_width(summaryLabel, parentW - UiBoard::px(2 * padX));
    lv_obj_align(summaryLabel, LV_ALIGN_RIGHT_MID, -UiBoard::px(padX), 0);

    const int32_t listTopDu = headerDu + shDu(tok::Workbench::SheetsQuotaHeaderGap);
    const uint8_t days = clampDays(vm);
    for (uint8_t i = 0; i < days; ++i) {
        lv_obj_t *row = makeRow(parent, listTopDu + rowDu * static_cast<int32_t>(i), rowDu);

        lv_obj_t *date = makeLabel(row, tok::Type::Body, UiWeight::Regular, tok::Color::TextPrimary);
        lv_label_set_text(date, vm.quotaDays[i].date);
        lv_obj_align(date, LV_ALIGN_LEFT_MID, UiBoard::px(padX), 0);

        char points[24];
        formatGrouped(vm.quotaDays[i].points, points, sizeof(points));
        lv_obj_t *value = makeLabel(row, tok::Type::Body, UiWeight::Medium, tok::Color::TextPrimary);
        lv_label_set_text(value, points);
        lv_obj_set_style_text_align(value, LV_TEXT_ALIGN_RIGHT, LV_PART_MAIN);
        lv_obj_set_width(value, parentW - UiBoard::px(2 * padX));
        lv_obj_align(value, LV_ALIGN_RIGHT_MID, -UiBoard::px(padX), 0);
    }
}

/* ---------- 活动详情 Sheet ---------- */
uint8_t s_detailIndex = 0;

uint8_t measureLines(const char *text, int32_t maxWidthPx)
{
    const lv_font_t *font = UiFont::get(tok::Type::Body, UiWeight::Regular);
    const int32_t lineHeight = lv_font_get_line_height(font);
    if (maxWidthPx <= 0 || lineHeight <= 0) {
        return 1;
    }

    lv_point_t size{};
    lv_text_get_size(&size, text, font, 0, 0, maxWidthPx, LV_TEXT_FLAG_NONE);
    int32_t lines = (size.y + lineHeight - 1) / lineHeight;
    if (lines < 1) {
        lines = 1;
    }
    const int32_t maxLines = shDu(tok::Workbench::SheetsDetailMaxLines);
    return static_cast<uint8_t>(lines > maxLines ? maxLines : lines);
}

void buildDetailContent(lv_obj_t *parent, void *user)
{
    (void)user;
    const WorkbenchVm &vm = workbenchVm();
    if (s_detailIndex >= vm.logCount) {
        return;
    }
    const WorkbenchLogEntry &entry = vm.logs[s_detailIndex];

    const int32_t padX = shDu(tok::Workbench::SheetsRowPadX);
    const int32_t metaDu = shDu(tok::Workbench::SheetsDetailMetaHeight);
    const int32_t lineDu = shDu(tok::Workbench::SheetsDetailLineHeight);
    const int32_t parentW = lv_obj_get_width(parent);
    const int32_t textW = parentW - UiBoard::px(2 * padX);

    lv_obj_t *metaRow = makeRow(parent, 0, metaDu);
    char meta[64];
    if (entry.cost > 0) {
        std::snprintf(meta, sizeof(meta), "%s · 额度消耗 %d 点", entry.time, static_cast<int>(entry.cost));
    } else {
        std::snprintf(meta, sizeof(meta), "%s", entry.time);
    }
    lv_obj_t *metaLabel = makeLabel(metaRow, tok::Type::Caption, UiWeight::Regular, tok::Color::TextSecondary);
    lv_label_set_text(metaLabel, meta);
    lv_obj_align(metaLabel, LV_ALIGN_LEFT_MID, UiBoard::px(padX), 0);

    const lv_font_t *font = UiFont::get(tok::Type::Body, UiWeight::Regular);
    const int32_t lines = measureLines(entry.desc, textW);
    const int32_t lineHeightPx = lv_font_get_line_height(font);

    lv_obj_t *desc = lv_label_create(parent);
    lv_obj_set_style_pad_all(desc, 0, LV_PART_MAIN);
    lv_obj_set_style_text_font(desc, font, LV_PART_MAIN);
    UiTheme::applyTextColor(desc, tok::Color::TextPrimary);
    lv_label_set_long_mode(desc, LV_LABEL_LONG_MODE_DOTS);
    lv_label_set_text(desc, entry.desc);
    lv_obj_set_width(desc, textW);
    lv_obj_set_height(desc, UiBoard::px(lineDu) * lines);
    lv_obj_set_style_text_line_space(desc, UiBoard::px(lineDu) - lineHeightPx, LV_PART_MAIN);
    lv_obj_set_pos(desc, UiBoard::px(padX), UiBoard::px(metaDu));
}

/* ---------- 全部活动 Sheet ---------- */
void onActivityRowClicked(lv_event_t *e)
{
    const uint8_t index = static_cast<uint8_t>(reinterpret_cast<intptr_t>(lv_event_get_user_data(e)));
    /* 同一时刻只能有 1 个 Sheet：先收起，收完再开详情 */
    UiOverlay::closeSheet();
    workbench_ctl::openActivityDetailLater(index);
}

void buildAllActivityContent(lv_obj_t *parent, void *user)
{
    (void)user;
    const WorkbenchVm &vm = workbenchVm();

    const int32_t rowDu = shDu(tok::Workbench::SheetsRowHeight);
    const int32_t padX = shDu(tok::Workbench::SheetsRowPadX);
    const int32_t iconDu = shDu(tok::Workbench::SheetsRowIcon);
    const int32_t gapDu = shDu(tok::Workbench::SheetsRowIconGap);
    const int32_t parentW = lv_obj_get_width(parent);
    const int32_t textX = UiBoard::px(padX + iconDu + gapDu);
    const int32_t timeW = UiBoard::px(shDu(tok::Workbench::SheetsTimeWidth));
    const int32_t textW = parentW - textX - timeW - UiBoard::px(padX);

    for (uint8_t i = 0; i < vm.logCount && i < WorkbenchVm::kMaxLogs; ++i) {
        lv_obj_t *row = makeRow(parent, rowDu * static_cast<int32_t>(i), rowDu);
        lv_obj_add_flag(row, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(row, onActivityRowClicked, LV_EVENT_CLICKED,
                            reinterpret_cast<void *>(static_cast<intptr_t>(i)));
        UiPress::attach(row, UiPressStyle::SoftBg);

        /* 图标按事件类型区分，与工作台「最近活动」主列表保持一致 */
        makeRowIcon(row, vm.logs[i].icon, tok::Color::TextTertiary, padX, iconDu);

        lv_obj_t *text = makeLabel(row, tok::Type::Body, UiWeight::Regular, tok::Color::TextPrimary);
        lv_label_set_text(text, vm.logs[i].text);
        lv_obj_set_width(text, textW > 0 ? textW : 0);
        lv_obj_align(text, LV_ALIGN_LEFT_MID, textX, 0);

        lv_obj_t *time = makeLabel(row, tok::Type::Caption, UiWeight::Regular, tok::Color::TextTertiary);
        lv_label_set_text(time, vm.logs[i].time);
        lv_obj_set_style_text_align(time, LV_TEXT_ALIGN_RIGHT, LV_PART_MAIN);
        lv_obj_set_width(time, timeW);
        lv_obj_align(time, LV_ALIGN_RIGHT_MID, -UiBoard::px(padX), 0);
    }
}

/* ---------- 指令配置 Sheet ---------- */
lv_obj_t *s_slotName[WorkbenchVm::kMaxCommands] = {};
lv_obj_t *s_slotAction[WorkbenchVm::kMaxCommands] = {};

void refreshCommandSlots()
{
    const WorkbenchVm &vm = workbenchVm();
    for (uint8_t i = 0; i < WorkbenchVm::kMaxCommands; ++i) {
        if (s_slotName[i] == nullptr || s_slotAction[i] == nullptr) {
            continue;
        }
        if (i < vm.commandCount) {
            lv_label_set_text(s_slotName[i], vm.commands[i]);
            UiTheme::applyTextColor(s_slotName[i], tok::Color::TextPrimary);
            lv_label_set_text(s_slotAction[i], "删除");
        } else {
            lv_label_set_text(s_slotName[i], "＋ 添加指令");
            UiTheme::applyTextColor(s_slotName[i], tok::Color::TextTertiary);
            lv_label_set_text(s_slotAction[i], "添加");
        }
    }
}

void onCommandRowClicked(lv_event_t *e)
{
    const uint8_t index = static_cast<uint8_t>(reinterpret_cast<intptr_t>(lv_event_get_user_data(e)));
    if (workbench_ctl::toggleCommandSlot(index)) {
        refreshCommandSlots();
        UiOverlay::refreshSheetMaterial();
    }
}

void buildCommandContent(lv_obj_t *parent, void *user)
{
    (void)user;

    const int32_t rowDu = shDu(tok::Workbench::SheetsRowHeight);
    const int32_t padX = shDu(tok::Workbench::SheetsRowPadX);
    const int32_t indexW = shDu(tok::Workbench::SheetsCommandIndexWidth);
    const int32_t indexGap = shDu(tok::Workbench::SheetsCommandIndexGap);
    const int32_t parentW = lv_obj_get_width(parent);
    const int32_t actionW = UiBoard::px(shDu(tok::Workbench::SheetsActionWidth));
    const int32_t textX = UiBoard::px(padX + indexW + indexGap);
    const int32_t nameW = parentW - textX - actionW - UiBoard::px(padX);

    for (uint8_t i = 0; i < WorkbenchVm::kMaxCommands; ++i) {
        lv_obj_t *row = makeRow(parent, rowDu * static_cast<int32_t>(i), rowDu);
        lv_obj_add_flag(row, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(row, onCommandRowClicked, LV_EVENT_CLICKED,
                            reinterpret_cast<void *>(static_cast<intptr_t>(i)));
        UiPress::attach(row, UiPressStyle::SoftBg);

        char indexText[8];
        std::snprintf(indexText, sizeof(indexText), "%d", static_cast<int>(i + 1));
        lv_obj_t *index = makeLabel(row, tok::Type::Caption, UiWeight::Medium, tok::Color::TextTertiary);
        lv_label_set_text(index, indexText);
        lv_obj_set_width(index, UiBoard::px(indexW));
        lv_obj_align(index, LV_ALIGN_LEFT_MID, UiBoard::px(padX), 0);

        s_slotName[i] = makeLabel(row, tok::Type::Body, UiWeight::Medium, tok::Color::TextPrimary);
        lv_obj_set_width(s_slotName[i], nameW > 0 ? nameW : 0);
        lv_obj_align(s_slotName[i], LV_ALIGN_LEFT_MID, textX, 0);

        s_slotAction[i] = makeLabel(row, tok::Type::Caption, UiWeight::Regular, tok::Color::AccentBase);
        lv_obj_set_style_text_align(s_slotAction[i], LV_TEXT_ALIGN_RIGHT, LV_PART_MAIN);
        lv_obj_set_width(s_slotAction[i], actionW);
        lv_obj_align(s_slotAction[i], LV_ALIGN_RIGHT_MID, -UiBoard::px(padX), 0);
    }

    refreshCommandSlots();
}

}  // namespace

void openAgentStatus()
{
    /* 同一时刻最多 1 个 Sheet：正在收起时由 UiOverlay 排队，已打开时由它忽略并记日志 */
    const WorkbenchVm &vm = workbenchVm();

    const int32_t rowDu = shDu(tok::Workbench::SheetsRowHeight);
    const uint8_t steps = clampSteps(vm);
    const int32_t overflowDu = vm.stepTotal > steps ? shDu(tok::Workbench::SheetsAgentStatusOverflowHeight) : 0;
    const StateColors colors = stateColors(vm.agentState);

    UiSheetConfig cfg;
    cfg.title = "Agent 状态";
    cfg.info = pillWord(vm.agentState);
    cfg.infoPill = true;
    cfg.infoPillBg = colors.pill;
    cfg.infoPillText = colors.text;
    cfg.infoPillDot = colors.dot;
    cfg.contentHeightDu = rowDu * static_cast<int32_t>(steps + 1) + overflowDu;
    cfg.buildContent = buildAgentContent;
    cfg.secondaryLabel = "取消任务";
    cfg.secondaryWidthDu = 105;
    cfg.secondaryEnabled = cancellable(vm.agentState);
    cfg.onSecondary = onCancelTask;
    UiOverlay::sheet(cfg);
}

void openQuota()
{
    /* 同一时刻最多 1 个 Sheet：正在收起时由 UiOverlay 排队，已打开时由它忽略并记日志 */

    UiSheetConfig cfg;
    cfg.title = "本月额度";
    cfg.contentHeightDu = shDu(tok::Workbench::SheetsQuotaHeaderHeight) + shDu(tok::Workbench::SheetsQuotaHeaderGap) +
                          shDu(tok::Workbench::SheetsRowHeight) * static_cast<int32_t>(clampDays(workbenchVm()));
    cfg.buildContent = buildQuotaContent;
    cfg.primaryLabel = "知道了";
    UiOverlay::sheet(cfg);
}

void openActivityDetail(uint8_t logIndex)
{
    const WorkbenchVm &vm = workbenchVm();
    if (logIndex >= vm.logCount) {
        return;
    }
    s_detailIndex = logIndex;

    const int32_t padX = shDu(tok::Workbench::SheetsRowPadX);
    const int32_t textW = UiBoard::px(UiBoard::logicalW() - 2 * padX);
    const uint8_t lines = measureLines(vm.logs[logIndex].desc, textW);

    UiSheetConfig cfg;
    cfg.title = vm.logs[logIndex].text;
    cfg.contentHeightDu = shDu(tok::Workbench::SheetsDetailMetaHeight) +
                          shDu(tok::Workbench::SheetsDetailLineHeight) * static_cast<int32_t>(lines);
    cfg.buildContent = buildDetailContent;
    cfg.primaryLabel = "知道了";
    UiOverlay::sheet(cfg);
}

void openAllActivity()
{
    /* 同一时刻最多 1 个 Sheet：正在收起时由 UiOverlay 排队，已打开时由它忽略并记日志 */
    const WorkbenchVm &vm = workbenchVm();

    char info[24];
    std::snprintf(info, sizeof(info), "共 %d 条", static_cast<int>(vm.logCount));

    UiSheetConfig cfg;
    cfg.title = "全部活动";
    cfg.info = info;
    cfg.contentHeightDu = shDu(tok::Workbench::SheetsRowHeight) * static_cast<int32_t>(vm.logCount);
    cfg.buildContent = buildAllActivityContent;
    UiOverlay::sheet(cfg);
}

void openCommandConfig()
{
    /* 同一时刻最多 1 个 Sheet：正在收起时由 UiOverlay 排队，已打开时由它忽略并记日志 */
    for (uint8_t i = 0; i < WorkbenchVm::kMaxCommands; ++i) {
        s_slotName[i] = nullptr;
        s_slotAction[i] = nullptr;
    }

    UiSheetConfig cfg;
    cfg.title = "快捷指令";
    cfg.contentHeightDu = shDu(tok::Workbench::SheetsRowHeight) * static_cast<int32_t>(WorkbenchVm::kMaxCommands);
    cfg.buildContent = buildCommandContent;
    cfg.primaryLabel = "完成";
    UiOverlay::sheet(cfg);
}

}  // namespace workbench_sheets
