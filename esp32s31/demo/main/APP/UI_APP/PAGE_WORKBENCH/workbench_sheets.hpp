#pragma once

#include <cstdint>

/*
 * 工作台五个 Sheet（S5 §5.2–§5.6）。同一时刻最多 1 个，框架保证。
 */
namespace workbench_sheets {

void openAgentStatus();
void openQuota();
void openActivityDetail(uint8_t logIndex);
void openAllActivity();
void openCommandConfig();

}  // namespace workbench_sheets
