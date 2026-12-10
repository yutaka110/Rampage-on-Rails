#include <cstdint>
#include "EnemyFormationDefinition.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <utility>

namespace {
std::string Lower(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(),
        [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return value;
}
void SetError(std::string* error, const char* message) {
    if (error != nullptr) *error = message;
}
}

EnemyFormationDefinition EnemyFormationDefinition::CommercialDefault(
    std::string formationId) {
    EnemyFormationDefinition result{};
    result.definitionId = std::move(formationId);
    return result;
}

bool EnemyFormationDefinition::Validate(std::string* errorMessage) const {
    const bool finite = std::isfinite(slotSpacing) &&
        std::isfinite(verticalSpacing) && std::isfinite(cohesionResponse) &&
        std::isfinite(maximumCorrection) &&
        std::isfinite(attackStaggerSeconds) &&
        std::isfinite(entranceDurationSeconds) &&
        std::isfinite(entranceStaggerSeconds) &&
        std::isfinite(entranceForwardDistance) &&
        std::isfinite(entranceSideDistance) &&
        std::isfinite(exitDurationSeconds) &&
        std::isfinite(exitForwardDistance) &&
        std::isfinite(exitSideDistance);
    if (!finite || slotSpacing < 0.0f || verticalSpacing < 0.0f ||
        cohesionResponse < 0.0f || maximumCorrection < 0.0f ||
        attackStaggerSeconds < 0.0f || entranceDurationSeconds < 0.05f ||
        entranceStaggerSeconds < 0.0f || entranceForwardDistance < 0.0f ||
        entranceSideDistance < 0.0f || exitDurationSeconds < 0.05f ||
        exitForwardDistance < 0.0f || exitSideDistance < 0.0f) {
        SetError(errorMessage,
            "EnemyFormationDefinition contains invalid commercial values.");
        return false;
    }
    return true;
}

bool TryParseEnemyFormationPattern(
    const std::string& text, EnemyFormationPattern& pattern) noexcept {
    const std::string value = Lower(text);
    if (value == "authored") pattern = EnemyFormationPattern::kAuthored;
    else if (value == "v") pattern = EnemyFormationPattern::kV;
    else if (value == "line" || value == "line_abreast")
        pattern = EnemyFormationPattern::kLineAbreast;
    else if (value == "column") pattern = EnemyFormationPattern::kColumn;
    else if (value == "echelon_left") pattern = EnemyFormationPattern::kEchelonLeft;
    else if (value == "echelon_right") pattern = EnemyFormationPattern::kEchelonRight;
    else if (value == "ring" || value == "pinwheel")
        pattern = EnemyFormationPattern::kRing;
    else return false;
    return true;
}

bool TryParseEnemyEntranceStyle(
    const std::string& text, EnemyEntranceStyle& style) noexcept {
    const std::string value = Lower(text);
    if (value == "ahead" || value == "from_ahead") style = EnemyEntranceStyle::kFromAhead;
    else if (value == "left" || value == "sweep_left") style = EnemyEntranceStyle::kSweepLeft;
    else if (value == "right" || value == "sweep_right") style = EnemyEntranceStyle::kSweepRight;
    else if (value == "dive") style = EnemyEntranceStyle::kDive;
    else if (value == "rise") style = EnemyEntranceStyle::kRise;
    else if (value == "rear" || value == "rear_chase") style = EnemyEntranceStyle::kRearChase;
    else return false;
    return true;
}

bool TryParseEnemyExitStyle(
    const std::string& text, EnemyExitStyle& style) noexcept {
    const std::string value = Lower(text);
    if (value == "forward" || value == "forward_break") style = EnemyExitStyle::kForwardBreak;
    else if (value == "split" || value == "split_sides") style = EnemyExitStyle::kSplitSides;
    else if (value == "climb") style = EnemyExitStyle::kClimb;
    else if (value == "dive") style = EnemyExitStyle::kDive;
    else if (value == "rear" || value == "rear_retreat") style = EnemyExitStyle::kRearRetreat;
    else return false;
    return true;
}

const char* ToString(EnemyFormationPattern pattern) noexcept {
    switch (pattern) {
    case EnemyFormationPattern::kAuthored: return "Authored";
    case EnemyFormationPattern::kV: return "V";
    case EnemyFormationPattern::kLineAbreast: return "LineAbreast";
    case EnemyFormationPattern::kColumn: return "Column";
    case EnemyFormationPattern::kEchelonLeft: return "EchelonLeft";
    case EnemyFormationPattern::kEchelonRight: return "EchelonRight";
    case EnemyFormationPattern::kRing: return "Ring";
    }
    return "Unknown";
}

const char* ToString(EnemyEntranceStyle style) noexcept {
    switch (style) {
    case EnemyEntranceStyle::kFromAhead: return "FromAhead";
    case EnemyEntranceStyle::kSweepLeft: return "SweepLeft";
    case EnemyEntranceStyle::kSweepRight: return "SweepRight";
    case EnemyEntranceStyle::kDive: return "Dive";
    case EnemyEntranceStyle::kRise: return "Rise";
    case EnemyEntranceStyle::kRearChase: return "RearChase";
    }
    return "Unknown";
}

const char* ToString(EnemyExitStyle style) noexcept {
    switch (style) {
    case EnemyExitStyle::kForwardBreak: return "ForwardBreak";
    case EnemyExitStyle::kSplitSides: return "SplitSides";
    case EnemyExitStyle::kClimb: return "Climb";
    case EnemyExitStyle::kDive: return "Dive";
    case EnemyExitStyle::kRearRetreat: return "RearRetreat";
    }
    return "Unknown";
}
