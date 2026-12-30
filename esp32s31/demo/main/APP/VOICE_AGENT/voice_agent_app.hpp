#pragma once

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief 第一页 Agent 语音交互入口（常驻任务调用，不返回）
 *
 * 启动 LCD/触摸/GSP 与双 Mic，运行第一页本地回环状态机与 UI 刷新循环。
 */
void voice_agent_app(void);

#ifdef __cplusplus
}
#endif
