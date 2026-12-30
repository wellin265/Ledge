#include "ui_tokens.hpp"

#include <cstddef>

namespace ui {

int32_t size(tok::Size id)
{
    return tok::kSize[static_cast<std::size_t>(id)];
}

const char *sizeName(tok::Size id)
{
    return tok::kSizeName[static_cast<std::size_t>(id)];
}

int32_t threshold(tok::Threshold id)
{
    return tok::kThreshold[static_cast<std::size_t>(id)];
}

const char *thresholdName(tok::Threshold id)
{
    return tok::kThresholdName[static_cast<std::size_t>(id)];
}

int32_t motion(tok::Motion id)
{
    return tok::kMotion[static_cast<std::size_t>(id)];
}

const char *motionName(tok::Motion id)
{
    return tok::kMotionName[static_cast<std::size_t>(id)];
}

int32_t workbench(tok::Workbench id)
{
    return tok::kWorkbench[static_cast<std::size_t>(id)];
}

const char *workbenchName(tok::Workbench id)
{
    return tok::kWorkbenchName[static_cast<std::size_t>(id)];
}

int32_t playing(tok::Playing id)
{
    return tok::kPlaying[static_cast<std::size_t>(id)];
}

const char *playingName(tok::Playing id)
{
    return tok::kPlayingName[static_cast<std::size_t>(id)];
}

const tok::TypeLevel &type(tok::Type id)
{
    return tok::kType[static_cast<std::size_t>(id)];
}

uint8_t fillLevel(int32_t infoHeightDu)
{
    for (std::size_t i = 0; i < tok::kFillLadderCount; ++i) {
        const tok::LadderBand &band = tok::kFillLadder[i];
        if (infoHeightDu >= band.min && infoHeightDu <= band.max) {
            return band.level;
        }
    }
    return 1;
}

}  // namespace ui
