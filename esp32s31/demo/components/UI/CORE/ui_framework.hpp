#pragma once

#include <cstdint>

#include "esp_err.h"
#include "lvgl.h"
#include "ui_board.hpp"

/*
 * UI 框架装配入口。
 *
 * 初始化顺序：板型 -> 存储（字体） -> 主题 -> 字号轨道 -> 骨架 -> 状态栏 -> 页面容器。
 * 框架不持有显示与输入设备，由业务层创建后传入 LVGL；框架只在活动屏幕上建骨架。
 */
struct UiFrameworkConfig {
    UiBoardProfile board;
    bool mountStorage = true;          /* 挂载 storage 分区以读取外部字体 */
    const char *storagePath = "/storage";
    const char *fontDir = nullptr;     /* 默认为 <storagePath>/fonts */
};

class UiFramework {
public:
    /* 页面需先通过 UiPageRegistry::add() 注册 */
    static esp_err_t init(const UiFrameworkConfig &cfg);

    /* 启动状态栏采样任务 */
    static void start();

    /* 视口模拟：用另一块屏的板型渲染，用于在现有屏上验证换屏适配；传 nullptr 关闭 */
    static bool simulate(const UiBoardProfile *profile);

    static lv_obj_t *root();
    static void dump();

private:
    static esp_err_t build();        /* 加锁后装配 */
    static esp_err_t buildLocked();  /* 调用方已持锁 */
    static bool mountStorage();
    static void unmountStorage();

    static UiFrameworkConfig s_cfg;
    static bool s_storageMounted;
};
