#pragma once

#include <cstdint>

enum class LinkState : uint8_t {
    Offline = 0,
    Online,
};

enum class AgentPageState : uint8_t {
    Offline = 0,
    Ready,
    Sending,
    Working,
    Paused,
    Done,
    Error,
};

enum class QuickCommand : uint8_t {
    Yes = 0,
    No,
    Pause,
    Skip,
};

enum class UiAction : uint8_t {
    TalkPress = 0,
    TalkRelease,
    Yes,
    No,
    Pause,
    Skip,
};

constexpr uint8_t kMaxQueuedRequests = 4;
