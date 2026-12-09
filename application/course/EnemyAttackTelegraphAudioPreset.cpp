#include "EnemyAttackTelegraphAudioPreset.h"

#include "CourseAssetParsing.h"
#include "EnemyAttackTelegraphFeedbackBridge.h"
#include "../editor/io/EditorFileTransaction.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <fstream>
#include <string_view>
#include <utility>

namespace enemy_attack_telegraph_audio_preset {
namespace {

struct Field {
    std::string_view key;
    float EnemyAttackTelegraphFeedbackSettings::* member;
    float maximum;
};

constexpr std::array kFields{
    Field{"masterVolume", &EnemyAttackTelegraphFeedbackSettings::masterVolume, 1.0f},
    Field{"stereoPanStrength", &EnemyAttackTelegraphFeedbackSettings::stereoPanStrength, 1.0f},
    Field{"offscreenVolumeBoost", &EnemyAttackTelegraphFeedbackSettings::offscreenVolumeBoost, kMaximumOffscreenVolumeBoost},
};

bool IsValidValue(const Field& field, float value) {
    return std::isfinite(value) && value >= 0.0f && value <= field.maximum;
}

} // namespace

std::filesystem::path PathForMode(bool combatLoop) {
    return std::filesystem::path{"Resources"} / "audio" / "telegraph" /
        (combatLoop ? "combat_loop.telegraphaudio" : "default.telegraphaudio");
}

bool Load(const std::filesystem::path& path,
    EnemyAttackTelegraphFeedbackSettings& settings, std::string& error) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        error = "Could not open telegraph audio preset: " + path.generic_string();
        return false;
    }

    auto candidate = settings;
    std::array<bool, kFields.size()> seen{};
    std::string line;
    size_t lineNumber = 0;
    const auto rejectLine = [&](std::string reason) {
        error = path.generic_string() + ":" + std::to_string(lineNumber) + ": " + reason;
        return false;
    };
    while (std::getline(file, line)) {
        ++lineNumber;
        if (lineNumber == 1 && line.starts_with("\xEF\xBB\xBF")) line.erase(0, 3);
        line = course_asset_parsing::Trim(std::move(line));
        if (line.empty() || line.front() == '#') continue;

        const auto separator = line.find('=');
        if (separator == std::string::npos) return rejectLine("Expected key=value");
        const auto key = course_asset_parsing::Trim(line.substr(0, separator));
        const auto field = std::ranges::find(kFields, std::string_view{key}, &Field::key);
        if (field == kFields.end()) return rejectLine("Unknown setting: " + key);
        const auto index = static_cast<size_t>(field - kFields.begin());
        if (seen[index]) return rejectLine("Duplicate setting: " + key);

        const auto text = course_asset_parsing::Trim(line.substr(separator + 1));
        float value{};
        const auto end = text.data() + text.size();
        const auto parsed = std::from_chars(text.data(), end, value);
        if (parsed.ec != std::errc{} || parsed.ptr != end || !IsValidValue(*field, value)) {
            return rejectLine("Invalid value for " + key);
        }
        candidate.*(field->member) = value;
        seen[index] = true;
    }
    if (file.bad()) {
        error = "Could not read telegraph audio preset: " + path.generic_string();
        return false;
    }
    for (size_t index = 0; index < kFields.size(); ++index) {
        if (!seen[index]) {
            error = "Missing setting " + std::string{kFields[index].key} + " in " + path.generic_string();
            return false;
        }
    }
    settings = candidate;
    error.clear();
    return true;
}

bool Save(const std::filesystem::path& path,
    const EnemyAttackTelegraphFeedbackSettings& settings, std::string& error) {
    std::string text = "# Enemy attack telegraph audio\n";
    for (const Field& field : kFields) {
        const float value = settings.*(field.member);
        if (!IsValidValue(field, value)) {
            error = "Invalid value for " + std::string{field.key};
            return false;
        }
        std::array<char, 64> buffer{};
        const auto written = std::to_chars(buffer.data(), buffer.data() + buffer.size(), value);
        if (written.ec != std::errc{}) {
            error = "Could not format " + std::string{field.key};
            return false;
        }
        text += field.key;
        text += '=';
        text.append(buffer.data(), written.ptr);
        text += '\n';
    }

    editor::EditorFileTransaction transaction;
    const auto validate = [](const std::filesystem::path& staged, std::string* validationError) {
        EnemyAttackTelegraphFeedbackSettings candidate{};
        std::string reason;
        const bool valid = Load(staged, candidate, reason);
        if (validationError != nullptr) *validationError = std::move(reason);
        return valid;
    };
    if (!transaction.StageTextWrite(path, std::move(text), validate, &error) ||
        !transaction.Execute(nullptr, &error)) {
        return false;
    }
    error.clear();
    return true;
}

} // namespace enemy_attack_telegraph_audio_preset
