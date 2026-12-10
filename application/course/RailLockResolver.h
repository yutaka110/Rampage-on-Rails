#pragma once

#include <cstdint>

#include <cstddef>
#include <optional>
#include <vector>

#include "RailLockOnTypes.h"

struct RailLockResolverFrameInput {
    const std::vector<RailLockAnchor>* anchors = nullptr;
    const RailReticleState* reticle = nullptr;
    const ge3::Matrix4x4* viewProjection = nullptr;
    uint32_t viewportWidth = 0;
    uint32_t viewportHeight = 0;
    float elapsedTime = 0.0f;
    RailLockSettings settings{};
};

class RailLockResolver {
public:
    void Reset();
    void Update(const RailLockResolverFrameInput& input);
    std::vector<RailLockToken> ConsumeTokens();
    void LimitTokenCapacity(size_t capacity);

    const std::vector<RailLockToken>& Tokens() const { return tokens_; }
    const std::vector<RailLockCandidate>& Candidates() const { return candidates_; }
    const std::vector<RailLockToken>& AcceptedTokensThisFrame() const { return acceptedTokensThisFrame_; }
    std::int32_t AcceptedThisFrame() const { return acceptedThisFrame_; }

    // この更新で取得したロックの画面座標（px）。新規取得がなければ空を返す。
    std::optional<ge3::Vector2> AcquiredScreenPositionThisFrame() const {
        if (acceptedTokensThisFrame_.empty()) {
            return std::nullopt;
        }
        return acceptedTokensThisFrame_.back().acquiredScreenPosition;
    }

private:
    bool HasToken(const RailLockAnchor& anchor) const;
    std::int32_t StackCount(const RailLockAnchor& anchor) const;
    void TryAcceptCandidate(const RailLockCandidate& candidate, float elapsedTime);

    std::vector<RailLockToken> tokens_;
    std::vector<RailLockCandidate> candidates_;
    std::vector<RailLockToken> acceptedTokensThisFrame_;
    std::int32_t acceptedThisFrame_ = 0;
};
