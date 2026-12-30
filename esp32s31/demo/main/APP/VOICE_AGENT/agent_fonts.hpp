#pragma once

#include <cstdint>

#include "lvgl.h"

enum class AgentFont : uint8_t {
    Body12Full = 0,
    Medium12,
    Medium14,
    SemiBold14,
    SemiBold16,
    SemiBold22,
    Count,
};

bool agentFontsInit();
const lv_font_t *agentFont(AgentFont role);
