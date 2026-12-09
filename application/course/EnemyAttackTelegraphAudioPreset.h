#pragma once

#include <filesystem>
#include <string>

struct EnemyAttackTelegraphFeedbackSettings;

namespace enemy_attack_telegraph_audio_preset {

inline constexpr float kMaximumOffscreenVolumeBoost = 0.5f;

std::filesystem::path PathForMode(bool combatLoop);

bool Load(const std::filesystem::path& path,
    EnemyAttackTelegraphFeedbackSettings& settings, std::string& error);

bool Save(const std::filesystem::path& path,
    const EnemyAttackTelegraphFeedbackSettings& settings, std::string& error);

} // namespace enemy_attack_telegraph_audio_preset
