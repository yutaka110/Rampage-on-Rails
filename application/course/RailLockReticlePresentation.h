#pragma once

#include <cstdint>

#include "RailLockOnTypes.h"
#include "RailLockVolley.h"
#include <algorithm>
#include <array>
#include <cstddef>
#include <cmath>
#include <optional>
#include <span>

// HUD と回帰テストで共有する画面上の描画データ。白点は照準、色付きの枠と番号は確定ロックを表す。
struct RailReticleSegment final {
    ge3::Vector2 start{},end{};
    float opacity=1.0f,strokeScale=1.0f,highlight=0.0f;
};
struct RailLockReticleVisual final {
    static constexpr float kCaptureDuration=0.15f, kReleaseDuration=0.12f;
    std::array<RailReticleSegment,40> segments{};
    size_t segmentCount=0;
    ge3::Vector2 center{},halfExtent{},ordinalPosition{};
    ge3::Vector4 ink{},edge{};
    float stroke=0,edgeWidth=0,dotSize=0,capture=0;
    bool visible=false;
};

// 発光、暗い輪郭、前景線の順に出力する。各層の線をまとめて描き、継ぎ目の前景線を輪郭で覆わない。
template <class DrawLine, class DrawSoftLine>
void DrawRailReticleFrame(
    const RailLockReticleVisual& visual,
    DrawLine&& drawLine,
    DrawSoftLine&& drawSoftLine) {
    if (!visual.visible) {
        return;
    }
    for (std::size_t i = 0; i < visual.segmentCount; ++i) {
        const auto& segment = visual.segments[i];
        if (segment.highlight > 0.001f) {
            drawSoftLine(segment.start, segment.end, visual.stroke * 3.0f,
                ge3::Vector4{0.12f, 0.78f, 1.0f, visual.ink.w * segment.highlight * 0.32f});
        }
    }
    for (std::size_t i = 0; i < visual.segmentCount; ++i) {
        const auto& segment = visual.segments[i];
        auto color = visual.edge;
        color.w *= segment.opacity;
        drawLine(segment.start, segment.end, visual.stroke * segment.strokeScale + 2 * visual.edgeWidth, color);
    }
    for (std::size_t i = 0; i < visual.segmentCount; ++i) {
        const auto& segment = visual.segments[i];
        auto color = visual.ink;
        color.w *= segment.opacity;
        color.x += (0.95f - color.x) * segment.highlight;
        color.y += (1.0f - color.y) * segment.highlight;
        drawLine(segment.start, segment.end, visual.stroke * segment.strokeScale, color);
    }
}

// 指定した中心と大きさから、照準枠の四隅を作る。
inline RailLockReticleVisual BuildRailReticleCorners(ge3::Vector2 center,ge3::Vector2 extent,
        float length,float scale,float opacity) {
    RailLockReticleVisual result;
    if(!std::isfinite(center.x) || !std::isfinite(center.y) || !std::isfinite(scale) ||
        !std::isfinite(opacity) || opacity<=0 || scale<=0 ||
        !std::isfinite(extent.x) || !std::isfinite(extent.y)) return result;
    result.visible=true;result.center=center;result.halfExtent=extent;
    result.stroke=1.6f*scale;result.edgeWidth=1.0f*scale;
    result.edge={0.008f,0.014f,0.022f,0.98f*(std::clamp)(opacity,0.0f,1.0f)};
    for(float sx:{-1.0f,1.0f}) for(float sy:{-1.0f,1.0f}) {
        const ge3::Vector2 corner{center.x+sx*extent.x,center.y+sy*extent.y};
        result.segments[result.segmentCount++]={corner,{corner.x-sx*length,corner.y}};
        result.segments[result.segmentCount++]={corner,{corner.x,corner.y-sy*length}};
    }
    return result;
}

// プレイヤーの照準位置に白い照準枠を作り、押下状態と開始演出に合わせて広げる。
inline RailLockReticleVisual BuildRailAimReticleVisual(ge3::Vector2 center,bool lockHeld,
        float scale,float opacity,float startupSpread=0) {
    if(!std::isfinite(scale) || !std::isfinite(startupSpread)) return {};
    scale=(std::clamp)(scale,0.5f,2.0f);
    const float radius=((lockHeld?19.0f:13.0f)+(std::clamp)(startupSpread,0.0f,1.0f)*9.0f)*scale;
    auto result=BuildRailReticleCorners(center,{radius,radius},5.0f*scale,scale,opacity);
    result.ink={0.96f,0.98f,1.0f,(std::clamp)(opacity,0.0f,1.0f)};
    result.dotSize=2.6f*scale;
    return result;
}

// 対象に追従する表示位置と取得時刻から、確定枠のアニメーションを作る。
inline RailLockReticleVisual BuildRailConfirmedReticleVisual(const RailLockToken& token,
        float elapsed,float scale,float opacity,float bodyRadiusPixels=0) {
    if(!std::isfinite(elapsed) || !std::isfinite(token.acquiredTime) ||
        !std::isfinite(scale) || !std::isfinite(bodyRadiusPixels)) return {};
    scale=(std::clamp)(scale,0.5f,2.0f);
    const float age=(std::max)(0.0f,elapsed-token.acquiredTime);
    const float pulse=(std::max)(0.0f,1.0f-age/RailLockReticleVisual::kCaptureDuration);
    const float settle=pulse*pulse*pulse;
    const float rest=(std::clamp)((std::max)(23.0f*scale,bodyRadiusPixels*1.12f+5.0f*scale),23.0f*scale,60.0f*scale);
    auto result=BuildRailReticleCorners(token.acquiredScreenPosition,{rest*1.12f+14.0f*scale*settle,rest+3.0f*scale*settle},
        8.0f*scale,scale,opacity);
    if(!result.visible) return result;
    result.segmentCount=0;
    const auto append=[&](ge3::Vector2 a,ge3::Vector2 b,float alpha=1.0f,float width=1.0f,float highlight=0.0f) {
        if(result.segmentCount<result.segments.size())
            result.segments[result.segmentCount++]={a,b,alpha,width,highlight};
    };
    const float rx=result.halfExtent.x,ry=result.halfExtent.y;
    // 左右の枠を別々に回転させながら閉じ、機体の中央を覆わない形にする。
    for(float side:{-1.0f,1.0f}) {
        const float angle=side*0.16f*settle,c=std::cos(angle),s=std::sin(angle);
        const auto point=[&](float x,float y) {
            const float dx=side*x;
            return ge3::Vector2{result.center.x+side*rx+c*dx-s*y,result.center.y+s*dx+c*y};
        };
        const std::array<ge3::Vector2,10> jaw{{{-10*scale,-ry},{-4*scale,-ry},{0,-ry+4*scale}, {0,-6*scale},{-3*scale,-3*scale},{-3*scale,3*scale},{0,6*scale}, {0,ry-4*scale},{-4*scale,ry},{-10*scale,ry}}};
        for(size_t i=1;i<jaw.size();++i) {
            float highlight=0;
            if(age>=0.035f && age<0.12f) {
                const float sweep=-1+2*(age-0.035f)/0.085f;
                const float delta=(jaw[i-1].y+jaw[i].y)/(2*ry)-sweep;
                highlight=std::exp(-delta*delta/0.055f)*std::sin((age-0.035f)/0.085f*3.14159265f);
            }
            append(point(jaw[i-1].x,jaw[i-1].y),point(jaw[i].x,jaw[i].y),1,1,highlight);
        }
        append(point(4*scale,-ry*0.38f),point(4*scale,ry*0.38f),0.38f,0.75f);
        // 確定時は短い山形の線を枠へ寄せて、取得の瞬間を示す。
        if(pulse>0) {
            const float snap=(1.0f-settle)*4.0f*scale;
            const auto tip=point(snap,0);
            append(point(snap+6*scale,-5*scale),tip,pulse*.84f,.85f,pulse);
            append(tip,point(snap+6*scale,5*scale),pulse*.84f,.85f,pulse);
        }
    }
    result.capture=pulse;
    result.ink={0.20f+0.70f*pulse,0.94f+0.05f*pulse,1.0f,
        (0.88f+0.12f*pulse)*(std::clamp)(opacity,0.0f,1.0f)};
    result.stroke=(1.6f+0.4f*pulse)*scale;
    result.ordinalPosition={result.center.x+result.halfExtent.x-4.0f*scale,
        result.center.y-result.halfExtent.y-10.0f*scale};
    return result;
}

struct RailConfirmedLockMarkerInput {
    std::span<const RailLockToken> tokens{};
    float elapsedTime = 0.0f;
    uint32_t viewportWidth = 0;
    uint32_t viewportHeight = 0;
    float hudScale = 1.0f;
    float opacity = 1.0f;
};

// 取得順に枠と番号を描く。画面外の枠を省いても、後続には元の取得番号を使う。
template <class EnemyBodyRadius, class DrawFrame, class DrawBackground, class DrawGlyph>
void DrawRailConfirmedLockMarkers(
    const RailConfirmedLockMarkerInput& input,
    EnemyBodyRadius&& enemyBodyRadius,
    DrawFrame&& drawFrame,
    DrawBackground&& drawBackground,
    DrawGlyph&& drawGlyph) {
    const float margin = 120.0f * input.hudScale;
    for (std::size_t index = 0; index < input.tokens.size(); ++index) {
        const RailLockToken& token = input.tokens[index];
        const ge3::Vector2 position = token.acquiredScreenPosition;
        if (!std::isfinite(position.x) || !std::isfinite(position.y) ||
            position.x < -margin || position.y < -margin ||
            position.x > static_cast<float>(input.viewportWidth) + margin ||
            position.y > static_cast<float>(input.viewportHeight) + margin) {
            continue;
        }
        const float bodyRadius = token.target.kind == RailLockTargetKind::kEnemy
            ? enemyBodyRadius(token.target.actorId)
            : 0.0f;
        const auto visual = BuildRailConfirmedReticleVisual(
            token, input.elapsedTime, input.hudScale, input.opacity, bodyRadius);
        if (!visual.visible) {
            continue;
        }
        drawFrame(visual);

        // 番号は敵の中央を避け、背景、文字の縁取り、前景の文字の順に描く。
        drawBackground(visual.ordinalPosition, 20.0f * input.hudScale, 13.0f * input.hudScale,
            ge3::Vector4{0.008f, 0.014f, 0.022f, input.opacity * 0.72f});
        const float scale = 0.54f * input.hudScale;
        const auto ordinal = (std::min)(index + 1, std::size_t{99});
        const auto drawOrdinal = [&](ge3::Vector2 center, const ge3::Vector4& color) {
            drawGlyph(static_cast<char>('0' + ordinal / 10), center.x - 12 * scale, center.y - 9 * scale, scale, color);
            drawGlyph(static_cast<char>('0' + ordinal % 10), center.x, center.y - 9 * scale, scale, color);
        };
        for (const ge3::Vector2 offset : {ge3::Vector2{-input.hudScale, 0}, ge3::Vector2{input.hudScale, 0},
                 ge3::Vector2{0, -input.hudScale}, ge3::Vector2{0, input.hudScale}}) {
            drawOrdinal({visual.ordinalPosition.x + offset.x, visual.ordinalPosition.y + offset.y}, visual.edge);
        }
        drawOrdinal(visual.ordinalPosition, visual.ink);
    }
}

// 登録済みレーザーの経過時間に合わせて、解除枠を開きながら消す。
inline RailLockReticleVisual BuildRailReleasedReticleVisual(const RailLockToken& token,
        float age,float scale,float opacity,float bodyRadiusPixels=0) {
    if(!std::isfinite(age) || age<0 || age>=RailLockReticleVisual::kReleaseDuration) return {};
    auto result=BuildRailConfirmedReticleVisual(token,token.acquiredTime+RailLockReticleVisual::kCaptureDuration,
        scale,opacity,bodyRadiusPixels);
    if(!result.visible) return result;
    scale=(std::clamp)(scale,0.5f,2.0f);
    const float t=age/RailLockReticleVisual::kReleaseDuration,ease=1-(1-t)*(1-t);
    const auto open=[&](ge3::Vector2 point,float side) {
        const ge3::Vector2 pivot{result.center.x+side*result.halfExtent.x,result.center.y};
        const float angle=-side*0.10f*ease,c=std::cos(angle),s=std::sin(angle);
        const float dx=point.x-pivot.x,dy=point.y-pivot.y;
        return ge3::Vector2{pivot.x+side*6*scale*ease+c*dx-s*dy,pivot.y+s*dx+c*dy};
    };
    for(size_t i=0;i<result.segmentCount;++i) {
        auto& segment=result.segments[i];
        const float side=(segment.start.x+segment.end.x)*0.5f<result.center.x?-1.0f:1.0f;
        segment.start=open(segment.start,side);segment.end=open(segment.end,side);segment.highlight=0;
    }
    result.capture=0;result.ink.w*=(1-t)*(1-t);result.edge.w*=(1-t)*(1-t);
    result.halfExtent.x+=6*scale*ease;
    return result;
}

// レーザーの並び順に調べ、画面内にある解除枠を最大16件描画側に渡す。
template <class ProjectEndpoint, class EnemyBodyRadius, class DrawFrame>
void DrawRailReleasedLockMarkers(
    std::span<const RailLockLaser> lasers,
    float hudScale,
    float opacity,
    ProjectEndpoint&& projectEndpoint,
    EnemyBodyRadius&& enemyBodyRadius,
    DrawFrame&& drawFrame) {
    constexpr std::size_t kMaxReleasedMarkers = 16;
    std::size_t markerCount = 0;
    for (const RailLockLaser& laser : lasers) {
        if (laser.age >= RailLockReticleVisual::kReleaseDuration || (laser.resolved && !laser.hit)) {
            continue;
        }
        const std::optional<ge3::Vector2> screenPosition = projectEndpoint(laser.end);
        if (!screenPosition) {
            continue;
        }

        RailLockToken token{};
        token.target = laser.target;
        token.acquiredScreenPosition = *screenPosition;
        const float bodyRadius = laser.target.kind == RailLockTargetKind::kEnemy
            ? enemyBodyRadius(laser.target.actorId)
            : 0.0f;
        drawFrame(BuildRailReleasedReticleVisual(token, laser.age, hudScale, opacity, bodyRadius));
        if (++markerCount >= kMaxReleasedMarkers) {
            break;
        }
    }
}

struct RailLockCaptureSound final {
    bool play=false,full=false;
    float volume=0,pitch=1,pan=0;
};

// 新規取得位置と保持中のロック数から、取得音または上限到達音を決める。
inline RailLockCaptureSound BuildRailLockCaptureSound(
    std::optional<ge3::Vector2> acquiredScreenPosition,
    std::size_t lockCount,
    std::int32_t maximumLocks,
    uint32_t viewportWidth,
    float gameplayDeltaTime) {
    RailLockCaptureSound result;
    if (!std::isfinite(gameplayDeltaTime) || gameplayDeltaTime <= 0.0f || viewportWidth == 0 ||
        !acquiredScreenPosition) {
        return result;
    }
    const ge3::Vector2 point = *acquiredScreenPosition;
    if (!std::isfinite(point.x) || !std::isfinite(point.y)) {
        return result;
    }
    const std::int32_t count = static_cast<std::int32_t>(lockCount);
    result.play = true;
    result.full = count >= (std::max)(1, maximumLocks);
    result.volume = result.full ? 0.30f : 0.25f;
    // 通常の取得音は8件まで1件につき半音上がる。上限に達したときは専用音を使う。
    result.pitch = result.full ? 1.0f : std::pow(2.0f, float((std::clamp)(count, 1, 8) - 1) / 12.0f);
    result.pan = (std::clamp)(point.x / float(viewportWidth) * 2 - 1, -0.65f, 0.65f);
    return result;
}
