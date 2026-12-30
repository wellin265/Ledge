#pragma once

#include "ui_board.hpp"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief UI 框架业务入口：注册页面并装配框架
 * @param board 板型（分辨率 / 圆角 / 方向），由板级入口传入，UI 层不自带板级常量
 * @return ESP_OK 成功；否则为框架初始化错误码
 */
int ui_app_init(const UiBoardProfile *board);

#ifdef __cplusplus
}
#endif
