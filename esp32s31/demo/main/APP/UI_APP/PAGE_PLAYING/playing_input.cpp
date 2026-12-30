#include "playing_input.hpp"

#include <cstdint>

#include "playing_ctl.hpp"
#include "playing_view.hpp"
#include "ui_board.hpp"
#include "ui_gesture.hpp"
#include "ui_overlay.hpp"
#include "ui_press.hpp"
#include "ui_theme.hpp"
#include "ui_tokens.hpp"

/*
 * S8 · 正在播放 · 交互。
 *
 * 手势声明表容量有限（UiGesture 32 条 / UiPress 48 条），所以歌词行与队列条目
 * 不逐个声明：第三段整块声明 CONSUME_VERTICAL，行级点击靠命中测试分辨，
 * 行级按压反馈（accent.soft，100ms）在这里手动做。
 */
namespace playing_input {
namespace {

PlayingInput s_in;
bool s_attached = false;

/* 声明状态：sync() 里按需声明 / 撤销，避免重复入表 */
bool s_playDeclared = false;
bool s_prevDeclared = false;
bool s_nextDeclared = false;
bool s_speakerDeclared = false;
bool s_lyricButtonDeclared = false;
bool s_progressDeclared = false;
bool s_lyricViewDeclared = false;
bool s_queueViewDeclared = false;
bool s_stateDeclared[2] = {false, false};

/* 连点保护：播放键 200ms、lyric 按钮 250ms（S8 §4.1 / §8） */
int32_t s_lastPlayTapMs = -100000;
int32_t s_lastViewToggleMs = -100000;

/* 行级按压 */
lv_obj_t *s_pressedRow = nullptr;
int32_t s_pressedIndex = -1;

/* 按下时的触点：点击判定用它，而不是抬起时的位置 */
lv_point_t s_pressPoint{};

/* 本次触摸里出现过用户滚动：滑动末尾的误触点击一律丢弃 */
bool s_discardClick = false;

/* 进度条拖拽 */
bool s_dragging = false;

int32_t clampInt(int32_t v, int32_t lo, int32_t hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

bool tapAllowed()
{
    return !UiGesture::isSwiping();
}

bool dedupe(int32_t &lastMs, tok::Threshold id)
{
    const int32_t now = static_cast<int32_t>(lv_tick_get());
    if (now - lastMs < ui::threshold(id)) {
        return false;
    }
    lastMs = now;
    return true;
}

lv_point_t pressPoint()
{
    lv_point_t point{};
    lv_indev_t *indev = lv_indev_active();
    if (indev != nullptr) {
        lv_indev_get_point(indev, &point);
    }
    return point;
}

/* TransportBar 的按压缩放由视图独占：三个键还要跑状态脉冲与边界回弹，
 * 和 UiPress 抢同一个 transform_scale 会被动画链表顺序盖掉。 */
void onKeyPressed(lv_event_t *e)
{
    const playing::PlayingKey key = static_cast<playing::PlayingKey>(reinterpret_cast<intptr_t>(lv_event_get_user_data(e)));
    playing::pressKey(key, true);
}

void onKeyReleased(lv_event_t *e)
{
    const playing::PlayingKey key = static_cast<playing::PlayingKey>(reinterpret_cast<intptr_t>(lv_event_get_user_data(e)));
    playing::pressKey(key, false);
}

bool inside(lv_obj_t *obj, const lv_point_t &point)
{
    if (obj == nullptr || lv_obj_has_flag(obj, LV_OBJ_FLAG_HIDDEN)) {
        return false;
    }
    lv_area_t area{};
    lv_obj_get_coords(obj, &area);
    return point.x >= area.x1 && point.x <= area.x2 && point.y >= area.y1 && point.y <= area.y2;
}

std::size_t indexOfUser(void *user)
{
    return static_cast<std::size_t>(reinterpret_cast<intptr_t>(user));
}

/* ---------- 行级按压反馈：只换底色，不缩放（缩放会改变命中区） ---------- */
int32_t s_rowOpa = 0;
lv_obj_t *s_rowTarget = nullptr;
/* 当前目标行的静止不透明度：换行时用它把上一行落回正确状态。
   队列「当前条目」的静止态是 accent.soft 而不是透明，写死 TRANSP 会把高亮抹掉。 */
int32_t s_rowRestOpa = 0;

void rowOpaStep(void *var, int32_t value)
{
    (void)var;
    s_rowOpa = value;
    if (s_rowTarget != nullptr) {
        lv_obj_set_style_bg_opa(s_rowTarget, static_cast<lv_opa_t>(value), LV_PART_MAIN);
    }
}

/* 同一时刻只有一行在按压：换行时上一行直接落到它自己的静止态 */
void animRowOpa(lv_obj_t *row, int32_t to)
{
    if (row == nullptr) {
        return;
    }
    if (s_rowTarget != row) {
        if (s_rowTarget != nullptr) {
            lv_anim_delete(&s_rowOpa, rowOpaStep);
            lv_obj_set_style_bg_opa(s_rowTarget, static_cast<lv_opa_t>(s_rowRestOpa), LV_PART_MAIN);
        }
        s_rowTarget = row;
        s_rowOpa = 0;
    }

    lv_anim_delete(&s_rowOpa, rowOpaStep);
    lv_anim_t anim;
    lv_anim_init(&anim);
    lv_anim_set_var(&anim, &s_rowOpa);
    lv_anim_set_exec_cb(&anim, rowOpaStep);
    lv_anim_set_values(&anim, s_rowOpa, to);
    lv_anim_set_duration(&anim, ui::motion(tok::Motion::DurationPress));
    lv_anim_set_path_cb(&anim, lv_anim_path_linear);
    lv_anim_start(&anim);
}

void pressRow(lv_obj_t *row)
{
    if (row == nullptr) {
        return;
    }
    /* 按下时才取色：深浅色切换后不依赖 attach 时的旧值（S8 §13） */
    UiTheme::applyBg(row, tok::Color::AccentSoft);
    /* 告诉视图这一行正在被按压：它每 50ms 会重画队列行底色，不打招呼就会把动画盖掉 */
    playing::setPressedRow(row);
    animRowOpa(row, UiTheme::opa(tok::Color::AccentSoft));
}

void releaseRow(lv_obj_t *row, int32_t restOpa)
{
    if (row == nullptr) {
        return;
    }
    UiTheme::applyBg(row, tok::Color::AccentSoft);
    playing::setPressedRow(nullptr);
    s_rowRestOpa = restOpa; /* 记住这一行的静止态：换行时用它复原 */
    animRowOpa(row, restOpa);
}

/* 行级底色统一圆角，按下时与「当前条目」高亮同一套形状 */
void applyRowRadius(lv_obj_t *row)
{
    if (row != nullptr) {
        lv_obj_set_style_radius(row, UiBoard::px(ui::size(tok::Size::RadiusControl)), LV_PART_MAIN);
    }
}

/* 队列行的底色有「当前条目」这一层语义，抬起后要还原成正确的那一层 */
int32_t queueRowRestOpa(std::size_t index)
{
    const PlayingVm &vm = playingVm();
    return static_cast<int32_t>(index) == vm.queueIndex ? UiTheme::opa(tok::Color::AccentSoft) : 0;
}

void releasePressedRow()
{
    if (s_pressedRow == nullptr) {
        return;
    }
    const bool isQueueRow = s_pressedIndex >= 0 && s_pressedIndex < static_cast<int32_t>(PlayingInput::kQueueRows) &&
                            s_pressedRow == s_in.queueRow[s_pressedIndex];
    releaseRow(s_pressedRow, isQueueRow ? queueRowRestOpa(static_cast<std::size_t>(s_pressedIndex)) : 0);
    s_pressedRow = nullptr;
    s_pressedIndex = -1;
}

int32_t hitLyricLine(const lv_point_t &point)
{
    for (std::size_t i = 0; i < PlayingInput::kLyricLines; ++i) {
        if (inside(s_in.lyricLine[i], point)) {
            return static_cast<int32_t>(i);
        }
    }
    return -1;
}

/* ---------- 进度条：按下即跳位 + 跟手预览 + 松手提交（S8 §5） ---------- */
int32_t permilleAt(lv_obj_t *hit, int32_t xPx)
{
    lv_area_t area{};
    lv_obj_get_coords(hit, &area);
    const int32_t width = area.x2 - area.x1 + 1;
    if (width <= 0) {
        return 0;
    }
    /* 两端钳制到边界，不做阻尼：0% / 100% 是真实数据边界（S8 §5.3） */
    return clampInt((xPx - area.x1) * 1000 / width, 0, 1000);
}

void onProgressTouch(lv_obj_t *obj, UiTouchPhase phase, int32_t dx, int32_t dy, void *user)
{
    (void)dx;
    (void)dy;
    (void)user;

    const lv_point_t point = pressPoint();
    switch (phase) {
    case UiTouchPhase::Down:
        s_dragging = true;
        playing::setProgressPreview(true, permilleAt(obj, point.x));
        break;
    case UiTouchPhase::Move:
        if (s_dragging) {
            playing::setProgressPreview(true, permilleAt(obj, point.x));
        }
        break;
    case UiTouchPhase::Up:
        if (s_dragging) {
            s_dragging = false;
            /* 先提交 seek，再收预览：收预览时视图按新位置重绘 */
            playing_ctl::seek(playingVm().durationMs * permilleAt(obj, point.x) / 1000);
            playing::setProgressPreview(false, 0);
        }
        break;
    case UiTouchPhase::Cancel:
        if (s_dragging) {
            s_dragging = false;
            playing::setProgressPreview(false, 0);
        }
        break;
    }
}

/* ---------- 歌词区 ---------- */
void onLyricPressed(lv_event_t *e)
{
    (void)e;
    /* SCROLL_END 异常缺失时在这里兜底清零，否则歌词会永久停住不居中 */
    playing::setUserScrolling(false);
    s_discardClick = false;
    releasePressedRow();
    s_pressPoint = pressPoint();
    if (inside(s_in.lyricHint, s_pressPoint)) {
        s_pressedRow = s_in.lyricHint;
        s_pressedIndex = -1;
        pressRow(s_in.lyricHint);
        return;
    }
    const int32_t index = hitLyricLine(s_pressPoint);
    if (index >= 0) {
        s_pressedRow = s_in.lyricLine[index];
        s_pressedIndex = index;
        pressRow(s_pressedRow);
    }
}

void onLyricReleased(lv_event_t *e)
{
    (void)e;
    releasePressedRow();
}

void onLyricClicked(lv_event_t *e)
{
    (void)e;
    if (s_discardClick || !tapAllowed()) {
        return;
    }
    if (inside(s_in.lyricHint, s_pressPoint)) {
        playing_ctl::lyricReturnNow();
        return;
    }
    const int32_t index = hitLyricLine(s_pressPoint);
    if (index < 0) {
        return;
    }
    playing_ctl::lyricSeek(static_cast<uint8_t>(index));
}

void onLyricScrollBegin(lv_event_t *e)
{
    (void)e;
    if (playing::programmaticScroll()) {
        return;
    }
    /* 用户开始滚：打断回归动画，本次触摸末尾的点击作废 */
    s_discardClick = true;
    playing::stopScrollAnim();
    playing::setUserScrolling(true);
}

void onLyricScrollEnd(lv_event_t *e)
{
    (void)e;
    if (playing::programmaticScroll()) {
        return;
    }
    playing::setUserScrolling(false);
    /* 松手即进入「手动滚动中」，提示条浮出、5 秒后自动回归（S8 §6.4） */
    playing_ctl::onLyricManualScroll();
}

/* ---------- 队列区 ---------- */
void onQueueRowPressed(lv_event_t *e)
{
    /* 标记与歌词区共用，队列这边也要兜底清零 */
    playing::setUserScrolling(false);
    s_discardClick = false;
    releasePressedRow();
    s_pressPoint = pressPoint();
    const std::size_t index = indexOfUser(lv_event_get_user_data(e));
    if (index >= PlayingInput::kQueueRows) {
        return;
    }
    s_pressedRow = s_in.queueRow[index];
    s_pressedIndex = static_cast<int32_t>(index);
    pressRow(s_pressedRow);
}

void onQueueRowReleased(lv_event_t *e)
{
    (void)e;
    releasePressedRow();
}

void onQueueRowClicked(lv_event_t *e)
{
    if (s_discardClick || !tapAllowed()) {
        return;
    }
    const std::size_t index = indexOfUser(lv_event_get_user_data(e));
    if (index >= PlayingInput::kQueueRows) {
        return;
    }
    playing_ctl::queueTap(static_cast<uint8_t>(index));
}

void onQueueScrollBegin(lv_event_t *e)
{
    (void)e;
    if (playing::programmaticScroll()) {
        return;
    }
    s_discardClick = true;
    playing::stopScrollAnim();
    playing::setUserScrolling(true);
}

void onQueueScrollEnd(lv_event_t *e)
{
    (void)e;
    if (playing::programmaticScroll()) {
        return;
    }
    playing::setUserScrolling(false);
    /* 队列没有「当前句」，滚动位置不自动复位（S8 §7.2） */
    playing_ctl::onQueueManualScroll();
}

/* ---------- TransportBar / 辅助行 / 四态按钮 ---------- */
void onPlayClicked(lv_event_t *e)
{
    (void)e;
    if (!tapAllowed() || !dedupe(s_lastPlayTapMs, tok::Threshold::PlayingDedupeTapMs)) {
        return;
    }
    playing_ctl::toggle();
}

void onPrevClicked(lv_event_t *e)
{
    (void)e;
    if (!tapAllowed()) {
        return;
    }
    if (!playing_ctl::prev()) {
        playing::bounceSideKey(false);
    }
}

void onNextClicked(lv_event_t *e)
{
    (void)e;
    if (!tapAllowed()) {
        return;
    }
    if (!playing_ctl::next()) {
        playing::bounceSideKey(true);
    }
}

void onSpeakerClicked(lv_event_t *e)
{
    (void)e;
    if (tapAllowed()) {
        playing_ctl::openVolume();
    }
}

void onLyricButtonClicked(lv_event_t *e)
{
    (void)e;
    if (!tapAllowed() || !dedupe(s_lastViewToggleMs, tok::Threshold::PlayingDedupeViewToggleMs)) {
        return;
    }
    playing_ctl::viewToggle();
}

void onStateClicked(lv_event_t *e)
{
    if (!tapAllowed()) {
        return;
    }
    if (indexOfUser(lv_event_get_user_data(e)) == 0) {
        playing_ctl::gotoWorkbench();
    } else {
        playing_ctl::retry();
    }
}

/* ---------- 声明表 ---------- */
void setDeclared(lv_obj_t *obj, bool *flag, bool want, UiGestureConsume consume)
{
    if (obj == nullptr || *flag == want) {
        return;
    }
    *flag = want;
    if (want) {
        UiGesture::declare(obj, consume);
    } else {
        UiGesture::revoke(obj);
    }
}

void setClickable(lv_obj_t *obj, bool clickable)
{
    if (obj == nullptr) {
        return;
    }
    if (clickable) {
        lv_obj_add_flag(obj, LV_OBJ_FLAG_CLICKABLE);
    } else {
        lv_obj_clear_flag(obj, LV_OBJ_FLAG_CLICKABLE);
    }
}

void resetState()
{
    s_playDeclared = false;
    s_prevDeclared = false;
    s_nextDeclared = false;
    s_speakerDeclared = false;
    s_lyricButtonDeclared = false;
    s_progressDeclared = false;
    s_lyricViewDeclared = false;
    s_queueViewDeclared = false;
    s_stateDeclared[0] = false;
    s_stateDeclared[1] = false;
    s_lastPlayTapMs = -100000;
    s_lastViewToggleMs = -100000;
    s_pressedRow = nullptr;
    s_pressedIndex = -1;
    s_discardClick = false;
    s_dragging = false;
    s_pressPoint = lv_point_t{};
    lv_anim_delete(&s_rowOpa, rowOpaStep);
    s_rowOpa = 0;
    s_rowTarget = nullptr;
    s_rowRestOpa = 0;
}

}  // namespace

void attach(const PlayingInput &in)
{
    detach();
    s_in = in;
    resetState();

    struct KeyBinding {
        lv_obj_t *obj;
        playing::PlayingKey key;
        lv_event_cb_t onClicked;
    };
    const KeyBinding keys[] = {
        {s_in.playButton, playing::PlayingKey::Play, onPlayClicked},
        {s_in.prevButton, playing::PlayingKey::Prev, onPrevClicked},
        {s_in.nextButton, playing::PlayingKey::Next, onNextClicked},
    };
    for (const KeyBinding &binding : keys) {
        if (binding.obj == nullptr) {
            continue;
        }
        void *user = reinterpret_cast<void *>(static_cast<intptr_t>(binding.key));
        lv_obj_add_event_cb(binding.obj, onKeyPressed, LV_EVENT_PRESSED, user);
        lv_obj_add_event_cb(binding.obj, onKeyReleased, LV_EVENT_RELEASED, user);
        lv_obj_add_event_cb(binding.obj, onKeyReleased, LV_EVENT_PRESS_LOST, user);
        lv_obj_add_event_cb(binding.obj, binding.onClicked, LV_EVENT_CLICKED, nullptr);
    }
    if (s_in.speakerButton != nullptr) {
        UiPress::attach(s_in.speakerButton, UiPressStyle::Scale);
        lv_obj_add_event_cb(s_in.speakerButton, onSpeakerClicked, LV_EVENT_CLICKED, nullptr);
    }
    if (s_in.lyricButton != nullptr) {
        UiPress::attach(s_in.lyricButton, UiPressStyle::Scale);
        lv_obj_add_event_cb(s_in.lyricButton, onLyricButtonClicked, LV_EVENT_CLICKED, nullptr);
    }
    for (std::size_t i = 0; i < 2; ++i) {
        if (s_in.stateButton[i] != nullptr) {
            lv_obj_add_event_cb(s_in.stateButton[i], onStateClicked, LV_EVENT_CLICKED,
                                reinterpret_cast<void *>(static_cast<intptr_t>(i)));
        }
    }

    if (s_in.lyricView != nullptr) {
        lv_obj_add_event_cb(s_in.lyricView, onLyricPressed, LV_EVENT_PRESSED, nullptr);
        lv_obj_add_event_cb(s_in.lyricView, onLyricReleased, LV_EVENT_RELEASED, nullptr);
        lv_obj_add_event_cb(s_in.lyricView, onLyricReleased, LV_EVENT_PRESS_LOST, nullptr);
        lv_obj_add_event_cb(s_in.lyricView, onLyricClicked, LV_EVENT_CLICKED, nullptr);
        lv_obj_add_event_cb(s_in.lyricView, onLyricScrollBegin, LV_EVENT_SCROLL_BEGIN, nullptr);
        lv_obj_add_event_cb(s_in.lyricView, onLyricScrollEnd, LV_EVENT_SCROLL_END, nullptr);
    }
    for (std::size_t i = 0; i < PlayingInput::kLyricLines; ++i) {
        applyRowRadius(s_in.lyricLine[i]);
    }
    applyRowRadius(s_in.lyricHint);

    if (s_in.queueView != nullptr) {
        lv_obj_add_event_cb(s_in.queueView, onQueueScrollBegin, LV_EVENT_SCROLL_BEGIN, nullptr);
        lv_obj_add_event_cb(s_in.queueView, onQueueScrollEnd, LV_EVENT_SCROLL_END, nullptr);
    }
    for (std::size_t i = 0; i < PlayingInput::kQueueRows; ++i) {
        lv_obj_t *row = s_in.queueRow[i];
        if (row == nullptr) {
            continue;
        }
        applyRowRadius(row);
        void *user = reinterpret_cast<void *>(static_cast<intptr_t>(i));
        lv_obj_add_event_cb(row, onQueueRowPressed, LV_EVENT_PRESSED, user);
        lv_obj_add_event_cb(row, onQueueRowReleased, LV_EVENT_RELEASED, user);
        lv_obj_add_event_cb(row, onQueueRowReleased, LV_EVENT_PRESS_LOST, user);
        lv_obj_add_event_cb(row, onQueueRowClicked, LV_EVENT_CLICKED, user);
    }

    s_attached = true;
    sync(playingVm());
}

void detach()
{
    if (!s_attached) {
        return;
    }
    s_attached = false;

    UiGesture::revoke(s_in.playButton);
    UiGesture::revoke(s_in.prevButton);
    UiGesture::revoke(s_in.nextButton);
    UiGesture::revoke(s_in.speakerButton);
    UiGesture::revoke(s_in.lyricButton);
    UiGesture::revoke(s_in.progressHit);
    UiGesture::revoke(s_in.lyricView);
    UiGesture::revoke(s_in.queueView);
    UiGesture::revoke(s_in.stateButton[0]);
    UiGesture::revoke(s_in.stateButton[1]);

    UiPress::detach(s_in.speakerButton);
    UiPress::detach(s_in.lyricButton);

    lv_obj_remove_event_cb(s_in.playButton, onKeyPressed);
    lv_obj_remove_event_cb(s_in.playButton, onKeyReleased);
    lv_obj_remove_event_cb(s_in.playButton, onPlayClicked);
    lv_obj_remove_event_cb(s_in.prevButton, onKeyPressed);
    lv_obj_remove_event_cb(s_in.prevButton, onKeyReleased);
    lv_obj_remove_event_cb(s_in.prevButton, onPrevClicked);
    lv_obj_remove_event_cb(s_in.nextButton, onKeyPressed);
    lv_obj_remove_event_cb(s_in.nextButton, onKeyReleased);
    lv_obj_remove_event_cb(s_in.nextButton, onNextClicked);
    lv_obj_remove_event_cb(s_in.speakerButton, onSpeakerClicked);
    lv_obj_remove_event_cb(s_in.lyricButton, onLyricButtonClicked);
    for (std::size_t i = 0; i < 2; ++i) {
        if (s_in.stateButton[i] != nullptr) {
            lv_obj_remove_event_cb(s_in.stateButton[i], onStateClicked);
        }
    }

    if (s_in.lyricView != nullptr) {
        lv_obj_remove_event_cb(s_in.lyricView, onLyricPressed);
        lv_obj_remove_event_cb(s_in.lyricView, onLyricReleased);
        lv_obj_remove_event_cb(s_in.lyricView, onLyricClicked);
        lv_obj_remove_event_cb(s_in.lyricView, onLyricScrollBegin);
        lv_obj_remove_event_cb(s_in.lyricView, onLyricScrollEnd);
    }
    if (s_in.queueView != nullptr) {
        lv_obj_remove_event_cb(s_in.queueView, onQueueScrollBegin);
        lv_obj_remove_event_cb(s_in.queueView, onQueueScrollEnd);
    }
    for (std::size_t i = 0; i < PlayingInput::kQueueRows; ++i) {
        if (s_in.queueRow[i] == nullptr) {
            continue;
        }
        lv_obj_remove_event_cb(s_in.queueRow[i], onQueueRowPressed);
        lv_obj_remove_event_cb(s_in.queueRow[i], onQueueRowReleased);
        lv_obj_remove_event_cb(s_in.queueRow[i], onQueueRowClicked);
    }

    s_in = PlayingInput{};
    resetState();
}

void sync(const PlayingVm &vm)
{
    if (!s_attached) {
        return;
    }

    const bool normal = vm.pageState == PlayingPageState::Normal;
    const bool empty = vm.pageState == PlayingPageState::Empty;
    const bool error = vm.pageState == PlayingPageState::Error;
    const bool lyricMode = vm.viewMode == PlayingViewMode::Lyric;

    setDeclared(s_in.playButton, &s_playDeclared, normal, UiGestureConsume::Tap);
    setDeclared(s_in.prevButton, &s_prevDeclared, normal, UiGestureConsume::Tap);
    setDeclared(s_in.nextButton, &s_nextDeclared, normal, UiGestureConsume::Tap);
    /* speaker 与页面状态正交：四态下始终可点（S8 §4.5） */
    setDeclared(s_in.speakerButton, &s_speakerDeclared, true, UiGestureConsume::Tap);
    setDeclared(s_in.lyricButton, &s_lyricButtonDeclared, normal, UiGestureConsume::Tap);
    setDeclared(s_in.stateButton[0], &s_stateDeclared[0], empty, UiGestureConsume::Tap);
    setDeclared(s_in.stateButton[1], &s_stateDeclared[1], error, UiGestureConsume::Tap);

    /* 进度条 CONSUME_ALL：横向拖拽永远不切页（S8 §5.4） */
    setDeclared(s_in.progressHit, &s_progressDeclared, normal, UiGestureConsume::All);
    setClickable(s_in.progressHit, normal);
    if (normal) {
        UiGesture::setTouchHandler(s_in.progressHit, onProgressTouch, nullptr);
    }

    /* 第三段只消费 vertical；同一时刻只有一个视图可见，只声明可见的那个 */
    setDeclared(s_in.lyricView, &s_lyricViewDeclared, normal && lyricMode, UiGestureConsume::Vertical);
    setDeclared(s_in.queueView, &s_queueViewDeclared, normal && !lyricMode, UiGestureConsume::Vertical);
}

}  // namespace playing_input
