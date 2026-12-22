#include <cstdint>
#include "RailShooterHudRenderer.h"
#include "RailShortCourse.h"
#include "RailGameOverScene.h"
#include "RailEnemyEnergyPalette.h"
#include <cmath>

#include <algorithm>
#include <string_view>

namespace {
std::string Utf8(std::u8string_view text) {
    return {
        reinterpret_cast<const char*>(text.data()),
        reinterpret_cast<const char*>(text.data() + text.size())};
}

ge3::Vector4 WithOpacity(ge3::Vector4 color, float opacity) {
    color.w *= (std::clamp)(opacity, 0.0f, 1.0f);
    return color;
}

float Reveal(float age,float start,float duration) {
    const float t=(std::clamp)((age-start)/duration,0.0f,1.0f);
    return t*t*(3.0f-2.0f*t);
}

std::string FormatClearTime(float elapsedSeconds) {
    const std::int32_t seconds=std::int32_t((std::max)(0.0f,elapsedSeconds));
    const std::int32_t minutes=seconds/60;
    const std::int32_t remainder=seconds%60;
    return (minutes<10?"0":"")+std::to_string(minutes)+":"+
        (remainder<10?"0":"")+std::to_string(remainder);
}
} // namespace

void RailShooterHudRenderer::Reset() {
    frame_ = {};
    revision_ = 0;
}

void RailShooterHudRenderer::Update(const RailShooterHudRenderInput& input) {
    Update(input, false);
}

void RailShooterHudRenderer::Update(const RailShooterHudRenderInput& input, bool rearPursuitCombat) {
    Update(input, rearPursuitCombat, false);
}

void RailShooterHudRenderer::Update(const RailShooterHudRenderInput& input, bool rearPursuitCombat, bool compactReady) {
    Update(input, rearPursuitCombat, compactReady, nullptr);
}

void RailShooterHudRenderer::Update(const RailShooterHudRenderInput& input, bool rearPursuitCombat, bool compactReady,
        const RailShooterShieldGauge* shieldGauge) {
    RailShooterHudRenderFrame next{};
    next.viewportWidth = input.viewportWidth;
    next.viewportHeight = input.viewportHeight;
    next.revision = ++revision_;
    const bool gameOver=input.gameOver && input.gameOver->active && !input.showTitleScreen;
    const bool victory=input.shortRun && input.resultSession &&
        !input.showTitleScreen && IsRunVictory(*input.resultSession);
    if (input.definition == nullptr || input.presentation == nullptr ||
        (!input.showTitleScreen && !gameOver && !victory &&
         (!input.definition->enabled || !input.presentation->visible)) ||
        input.viewportWidth < 320 || input.viewportHeight < 180) {
        frame_ = std::move(next);
        return;
    }

    const RailShooterHudDefinitionAsset& definition = *input.definition;
    const RailShooterHudPresentationFrame& hud = *input.presentation;
    const float width = static_cast<float>(input.viewportWidth);
    const float height = static_cast<float>(input.viewportHeight);
    const float responsive = (std::clamp)(
        (std::min)(width / 1600.0f, height / 900.0f), 0.20f, 1.35f);
    const float scale = responsive * definition.scale;
    const float safe = definition.safeAreaPixels * responsive;
    const float opacity = definition.opacity;
    const bool pad = input.gamepadHints;
    const uint32_t budget = definition.maximumDrawCommands;
    next.commands.reserve((std::min)(budget, 96u));

    const auto push = [&next, budget](RailShooterHudDrawCommand command) {
        if (next.commands.size() < budget) {
            next.commands.push_back(std::move(command));
        }
    };
    const auto rect = [&push](float x, float y, float w, float h, ge3::Vector4 color) {
        if (w <= 0.0f || h <= 0.0f || color.w <= 0.0f) return;
        RailShooterHudDrawCommand command{};
        command.x = x; command.y = y; command.width = w; command.height = h;
        command.color = color;
        push(std::move(command));
    };
    const auto text = [&push](
        std::string value,
        float x,
        float y,
        float fontScale,
        ge3::Vector4 color,
        RailShooterHudTextAlignment alignment = RailShooterHudTextAlignment::kLeft,
        RailShooterHudTextStyle style = RailShooterHudTextStyle::kBody) {
        if (value.empty() || color.w <= 0.0f) return;
        RailShooterHudDrawCommand command{};
        command.kind = RailShooterHudDrawCommandKind::kText;
        command.textAlignment = alignment;
        command.textStyle = style;
        command.x = x; command.y = y; command.fontScale = fontScale;
        command.color = color; command.text = std::move(value);
        push(std::move(command));
    };
    const auto bar = [&rect](
        float x, float y, float w, float h, float value, ge3::Vector4 color,
        ge3::Vector4 background, float trail = -1.0f) {
        rect(x, y, w, h, background);
        if(trail>value) rect(x+w*value,y,w*((std::min)(trail,1.0f)-value),h,{1.0f,0.72f,0.32f,color.w*0.85f});
        rect(x, y, w * (std::clamp)(value, 0.0f, 1.0f), h, color);
    };

    if(gameOver && input.resultSession) {
        const auto& scene=*input.gameOver;
        const auto& result=*input.resultSession;
        const auto layout=GameOverLayout(width,height);
        const float s=layout.scale,cx=layout.menuCenterX,cy=layout.centerY;
        const auto center=RailShooterHudTextAlignment::kCenter;
        if(scene.wreck && scene.hudOpacity>0 && definition.enabled && hud.visible) {
            // Reuse the normal layout while the gameplay camera is held.
            // Show the fatal health value immediately, then fade the HUD with
            // the dolly instead of replacing it with a result card in one frame.
            auto faultHud=hud;
            faultHud.playerHealthNormalized=faultHud.playerHealthTrail=0;
            faultHud.playerHealthCritical=true;
            faultHud.healthText=Utf8(u8"体力 0/")+std::to_string(std::int32_t(result.maximumPlayerHealth));
            const auto hpDivider=faultHud.vehicleHpText.find('/');
            if(hpDivider!=std::string::npos)faultHud.vehicleHpText.replace(0,hpDivider,"0");
            faultHud.vehicleIntegrityNormalized=faultHud.vehicleIntegrityTrail=0;
            faultHud.vehicleHitFrom=faultHud.vehicleHitFlash=0;
            faultHud.showBanner=faultHud.showDamageNotice=false;
            auto faultSession=result;
            faultSession.phase=GameSessionPhase::kPlaying;faultSession.outcome=GameSessionOutcome::kNone;
            auto faultInput=input;
            faultInput.gameOver=nullptr;faultInput.presentation=&faultHud;faultInput.resultSession=&faultSession;
            RailShooterHudRenderer faultLayout;faultLayout.Update(faultInput, false, compactReady, shieldGauge);
            for(auto command:faultLayout.Frame().commands) {
                command.color.w*=scene.hudOpacity;
                push(std::move(command));
            }
        }
        if(scene.impactFlash>0) {
            rect(0,0,width,height,{0.65f,0.16f,0.025f,scene.impactFlash*0.18f});
            rect(0,0,width,9*s,{1.0f,0.38f,0.08f,scene.impactFlash});
            rect(0,height-9*s,width,9*s,{1.0f,0.38f,0.08f,scene.impactFlash});
        }
        // A fully opaque black texel closes the wreck before any menu glyphs.
        rect(0,0,width,height,{0.006f,0.006f,0.008f,scene.blackout});
        const float a=scene.titleOpacity,m=scene.menuOpacity;
        if(scene.wreck && a>0) {
            RailShooterHudDrawCommand stillLife;
            stillLife.kind=RailShooterHudDrawCommandKind::kGameOverDiorama;
            stillLife.x=layout.preview.x;stillLife.y=layout.preview.y;
            stillLife.width=layout.preview.width;stillLife.height=layout.preview.height;
            stillLife.color={1,1,1,a};stillLife.transitionProgress=scene.elapsed;
            push(std::move(stillLife));
        }
        const ge3::Vector4 amber{0.94f,0.72f,0.40f,a},white{1,0.96f,0.88f,m},muted{0.60f,0.57f,0.52f,m};
        text("R U N  T E R M I N A T E D",cx,cy-170*s,0.62f*s,{0.60f,0.48f,0.35f,a},center);
        RailShooterHudDrawCommand headline;
        headline.kind=RailShooterHudDrawCommandKind::kText;headline.textAlignment=center;
        headline.textStyle=RailShooterHudTextStyle::kStartCue;headline.text="GAME OVER";
        headline.x=cx;headline.y=cy-88*s;headline.fontScale=3.6f*s;headline.color=amber;
        if(a>0) push(std::move(headline));
        rect(cx-32*s,cy-56*s,64*s,2*s,amber);
        text(result.endReason==GameSessionEndReason::kTimeExpired?Utf8(u8"制限時間を過ぎました"):
            result.endReason==GameSessionEndReason::kPlayerDestroyed?Utf8(u8"トロッコが大破しました"):Utf8(u8"任務を継続できません"),
            cx,cy-22*s,0.82f*s,{0.74f,0.68f,0.58f,a},center);
        if(!input.shortRun)text("SCORE  "+std::to_string(result.score)+"    /    MAX CHAIN  "+std::to_string(result.maximumCombo),
            cx,cy+20*s,0.72f*s,muted,center);
        for(std::int32_t i=0;i<2;++i) {
            const auto button=GameOverButton(width,height,i);
            const bool enabled=i==1 || input.checkpointRetryAvailable;
            const bool selected=scene.selection==i && enabled;
            rect(button.x,button.y,button.width,button.height,selected?ge3::Vector4{0.17f,0.12f,0.065f,m}:ge3::Vector4{0.035f,0.03f,0.025f,m});
            if(selected) {
                rect(button.x,button.y,3*s,button.height,{0.94f,0.72f,0.40f,m});
                text(">",button.x+20*s,button.y+39*s,0.90f*s,{0.94f,0.72f,0.40f,m});
            }
            text(i==0?Utf8(u8"リトライ"):Utf8(u8"タイトルに戻る"),cx,button.y+38*s,1.05f*s,enabled?white:muted,center);
        }
        text(input.checkpointRetryAvailable?Utf8(u8"リトライ：最後のチェックポイントから再開"):
            Utf8(u8"チェックポイントからの再開は利用できません"),cx,cy+239*s,0.65f*s,muted,center);
        text(Utf8(pad?u8"十字キー：選択    A：決定":u8"↑ / ↓・W / S：選択    ENTER：決定"),cx,cy+278*s,0.60f*s,muted,center);
        if(!pad) text(Utf8(u8"マウス：選択 / 決定"),cx,cy+304*s,0.60f*s,muted,center);
        next.visible=!next.commands.empty();frame_=std::move(next);return;
    }

    if(victory) {
        const auto& result=*input.resultSession;
        const float s=(std::min)(width/1600.0f,height/900.0f);
        const float left=(width-1600.0f*s)*.5f;
        const float x=left+128*s,cy=height*.5f;
        const float age=IsRunResult(result)?kShortRunResultDelaySeconds:result.phaseElapsedSeconds;
        const float headline=Reveal(age,0.0f,.28f);
        const ge3::Vector4 mint{.62f,.95f,.86f,1},ivory{.99f,.97f,.90f,1},muted{.78f,.85f,.83f,1};

        rect(0,0,width,height,{.020f,.037f,.044f,.20f*headline});
        // Shade the text side while leaving the rail and the open valley visible.
        RailShooterHudDrawCommand scrim;
        scrim.kind=RailShooterHudDrawCommandKind::kHorizontalFade;
        scrim.width=left+750*s;
        scrim.height=height;
        scrim.color={.013f,.024f,.031f,.72f*headline};
        if(headline>0)push(std::move(scrim));
        text(Utf8(u8"任務完了"),x,cy-132*s,1.72f*s,WithOpacity(mint,headline));
        rect(x,cy-110*s,58*s*headline,2*s,WithOpacity(mint,.8f*headline));

        if(RailVictoryTimeRevealed(result)) {
            const float reveal=Reveal(age,kRailVictoryTimeRevealSeconds,.16f);
            const float alpha=.72f+.28f*reveal;
            const float settle=(1-reveal)*4*s;
            text(Utf8(u8"クリアタイム"),x,cy-68*s+settle,.82f*s,WithOpacity(muted,alpha));
            text(FormatClearTime(result.gameplayElapsedSeconds),x,cy+36*s+settle,5.4f*s,WithOpacity(ivory,alpha),
                RailShooterHudTextAlignment::kLeft,RailShooterHudTextStyle::kClearTime);
            const float hp=Reveal(age,.62f,.23f);
            text(Utf8(u8"残りHP  ")+std::to_string(std::int32_t(std::ceil(result.playerHealth))),
                x,cy+93*s,.73f*s,WithOpacity(muted,hp));
        }

        const float menu=Reveal(age,kRailVictoryActionsRevealSeconds,
            kShortRunResultDelaySeconds-kRailVictoryActionsRevealSeconds);
        if(menu>0) {
            for(std::int32_t i:{0,2}) {
                const bool restart=i==0;
                const auto button=RunResultButton(width,height,i,true);
                rect(button.x,button.y,button.width,button.height,
                    WithOpacity(restart?ge3::Vector4{.10f,.22f,.22f,.92f}:ge3::Vector4{.035f,.07f,.085f,.84f},menu));
                rect(button.x,button.y,button.width,s,WithOpacity(restart?mint:muted,(restart?.62f:.25f)*menu));
                text(restart?Utf8(u8"再挑戦"):Utf8(u8"タイトルに戻る"),
                    button.x+14*s,button.y+31*s,.80f*s,WithOpacity(ivory,menu));
                text(restart?(pad?"A":"ENTER"):(pad?"B":"T"),button.x+(restart?156:185)*s,button.y+31*s,.61f*s,WithOpacity(muted,menu));
            }
        }
        next.visible=!next.commands.empty(); frame_=std::move(next); return;
    }

    if(!input.showTitleScreen && input.resultSession && IsRunResult(*input.resultSession)) {
        const auto& result=*input.resultSession;
        const float s=(std::min)(width/1600.0f,height/900.0f);
        const float cx=width*0.5f,cy=height*0.5f;
        const auto center=RailShooterHudTextAlignment::kCenter;
        const ge3::Vector4 accent=result.outcome==GameSessionOutcome::kVictory ?
            ge3::Vector4{0.35f,0.94f,0.80f,1}:ge3::Vector4{1.0f,0.47f,0.28f,1};
        const ge3::Vector4 white{1,0.98f,0.93f,1},muted{0.75f,0.79f,0.80f,1};
        // Put essential actions first in the draw budget; no combat HUD or
        // startup opacity can suppress the result screen's navigation.
        rect(0,0,width,height,{0.012f,0.018f,0.025f,0.65f});
        rect(cx-320*s,cy-250*s,640*s,500*s,{0.018f,0.026f,0.033f,0.96f});
        rect(cx-320*s,cy-250*s,640*s,3*s,accent);
        for(std::int32_t i=0;i<3;++i) {
            const bool enabled=i!=1 || result.canRetry;
            const auto button=RunResultButton(width,height,i);
            rect(button.x,button.y,button.width,button.height,
                enabled?ge3::Vector4{0.075f,0.11f,0.13f,1}:ge3::Vector4{0.035f,0.045f,0.05f,1});
            const std::string labels[]={Utf8(pad?u8"最初から再挑戦  [ A ]":u8"最初から再挑戦  [ ENTER / R ]"),
                result.canRetry?Utf8(pad?u8"区間から再開  [ X ]":u8"区間から再開  [ C ]"):Utf8(u8"区間から再開できません"),
                Utf8(pad?u8"タイトルに戻る  [ B ]":u8"タイトルに戻る  [ T ]")};
            text(labels[i],cx,button.y+33*s,0.90f*s,enabled?white:muted,center);
        }
        text(result.outcome==GameSessionOutcome::kVictory?Utf8(u8"任務完了"):Utf8(u8"任務失敗"),
            cx,cy-181*s,1.75f*s,accent,center);
        std::string reason=result.outcome==GameSessionOutcome::kVictory?Utf8(u8"包囲を突破しました"):
            (result.endReason==GameSessionEndReason::kTimeExpired?Utf8(u8"制限時間を過ぎました"):Utf8(u8"車体の耐久がなくなりました"));
        text(reason,cx,cy-144*s,0.78f*s,muted,center);
        if(!input.shortRun) {
            text("SCORE   "+std::to_string(result.score),cx,cy-82*s,1.18f*s,white,center);
            text("MAX CHAIN   "+std::to_string(result.maximumCombo),cx,cy-43*s,0.86f*s,white,center);
        }
        const std::int32_t seconds=std::int32_t((std::max)(0.0f,result.gameplayElapsedSeconds));
        text("RUN TIME   "+std::to_string(seconds/60)+":"+(seconds%60<10?"0":"")+std::to_string(seconds%60)+
            "    HP   "+std::to_string(std::int32_t(std::ceil(result.playerHealth))),cx,cy-(input.shortRun?62:6)*s,0.80f*s,muted,center);
        next.visible=!next.commands.empty(); frame_=std::move(next); return;
    }

    if (input.showTitleScreen) {
        const float s = (std::min)(width / 1600.0f, height / 900.0f);
        const float left = (width-1600.0f*s)*0.5f;
        const float top = (height-900.0f*s)*0.5f;
        const ge3::Vector4 accent{0.94f,0.76f,0.43f,1};
        const ge3::Vector4 white{1.0f,0.98f,0.91f,1};
        const ge3::Vector4 muted{0.83f,0.81f,0.75f,1};
        // Adjacent bands form a broad, quiet scrim. Overlapping all bands at
        // the left edge made an opaque strip beside the old card-style menu.
        // Leave room for the logo, menu/help and the final transition blackout
        // even with a smaller authored HUD draw budget.
        const std::int32_t scrimBands = std::int32_t((std::min)(80u, budget > 24u ? budget-20u : 4u));
        for (std::int32_t i=0;i<scrimBands;++i) {
            const float t = float(i)/float(scrimBands-1);
            const float bandWidth = (left+720*s)/float(scrimBands);
            const float fade = 1.0f-t*t*(3.0f-2.0f*t);
            rect(i*bandWidth,0,bandWidth,height,{0.035f,0.045f,0.065f,0.62f*fade});
        }
        const float x = left+96*s;
        if (input.titleLogoAvailable) {
            RailShooterHudDrawCommand logo{};
            logo.kind = RailShooterHudDrawCommandKind::kTitleLogo;
            logo.x = left+60*s;
            logo.y = top+80*s;
            logo.width = 560*s;
            logo.height = (560.0f*2.0f/3.0f)*s;
            logo.color = {1,1,1,1};
            // A restrained screen-space shadow keeps the flat white lettering
            // readable without baking thick extrusion into every character.
            auto shadow = logo;
            shadow.x += 1.5f*s;
            shadow.y += 2.5f*s;
            shadow.color = {0.08f,0.06f,0.04f,0.22f};
            push(std::move(shadow));
            push(std::move(logo));
        } else {
            // Retain a readable title if a packaged image is missing/corrupt.
            text(Utf8(u8"レールで"),x,top+279*s,3.3f*s,white);
            text(Utf8(u8"あばレール"),x,top+370*s,3.3f*s,white);
        }
        if (!input.titleControlsVisible) {
            const std::u8string_view labels[]{u8"ゲーム開始",u8"操作説明",u8"終了"};
            const float underlineWidths[]{180,144,72};
            const float center = x+232*s;
            for (std::int32_t i=0;i<3;++i) {
                const float y=top+(480+i*82)*s;
                const bool selected=i==input.titleMenuSelection;
                // Keep the original generous mouse targets and row baselines;
                // the visual menu is lettering, not a stack of panels.
                text(Utf8(labels[i]),center+1.5f*s,y+46.5f*s,1.70f*s, {0.025f,0.02f,0.015f,0.65f},RailShooterHudTextAlignment::kCenter);
                text(Utf8(labels[i]),center,y+45*s,1.70f*s,
                    selected?white:muted,RailShooterHudTextAlignment::kCenter);
                if(selected) {
                    text(">",center-(underlineWidths[i]*0.5f+28)*s,y+42*s,1.20f*s,accent);
                    rect(center-underlineWidths[i]*0.5f*s,y+59*s,
                        underlineWidths[i]*s,2*s,{accent.x,accent.y,accent.z,0.80f});
                }
            }
            text(Utf8(pad?u8"十字キー : 選択    A : 決定":u8"W / S : 選択    ENTER : 決定"),center,top+778*s,0.76f*s,
                muted,RailShooterHudTextAlignment::kCenter);
            if(!pad) text(Utf8(u8"マウス : 選択 / 決定"),center,top+810*s,0.76f*s,
                muted,RailShooterHudTextAlignment::kCenter);
        } else {
            rect(x-16*s,top+456*s,654*s,377*s,{0.075f,0.06f,0.045f,0.95f});
            text(Utf8(u8"操作説明"),x,top+496*s,1.12f*s,accent);
            constexpr std::u8string_view keyboardLines[]{
                u8"マウス : 照準    左クリック : 射撃",
                u8"右クリック長押し : ロックオン",
                u8"右クリックを離す : 一斉発射",
                u8"WASD : 移動    SHIFT / SPACE : 回避",
                u8"E : 加速    Q : ブレーキ    P : 一時停止"};
            constexpr std::u8string_view padLines[]{u8"左スティック : 移動    右スティック : 照準",
                u8"RT : 射撃    LT長押し : ロックオン", u8"LTを離す : 一斉発射    B : 回避",
                u8"LB : 減速    RB : 加速    X : シールド", u8"MENU : 一時停止"};
            const auto& lines=pad?padLines:keyboardLines;
            for(std::int32_t i=0;i<5;++i) text(Utf8(lines[i]),x,top+(546+i*46)*s,0.80f*s,white);
            text(Utf8(pad?u8"A / B : 戻る":u8"ENTER / ESC / CLICK : 戻る"),x,top+809*s,0.77f*s,accent);
        }
        for(auto& command:next.commands) command.color.w *= (std::clamp)(input.titleOpacity,0.0f,1.0f);
        if(input.titleBlackout>0.0f) {
            RailShooterHudDrawCommand transition;
            transition.kind=RailShooterHudDrawCommandKind::kTunnelTransition;
            transition.width=width; transition.height=height;
            transition.color={0.022f,0.017f,0.012f,1.0f};
            transition.transitionProgress=(std::clamp)(input.titleBlackout,0.0f,1.0f);
            transition.transitionFocus=input.titleTransitionFocus;
            // The world switch must be concealed even with a small UI budget.
            if(budget>0 && next.commands.size()>=budget) next.commands.pop_back();
            push(std::move(transition));
        }
        next.visible = !next.commands.empty();
        frame_ = std::move(next);
        return;
    }

    enum class TutorialControl { kLeftMouse, kRightMouse, kRightMouseRelease, kBrake, kBoost, kShield };
    const auto tutorialCard = [&](const char8_t* title, const char8_t* instruction, const char8_t* detail,
                                  TutorialControl control, ge3::Vector4 accent, std::string status = {},
                                  float progress = -1.0f) {
        constexpr float kCardWidth = 640.0f;
        constexpr float kCardHeight = 136.0f;
        const float s = (std::min)({scale, width * .80f / kCardWidth, height * .16f / kCardHeight});
        const float w = kCardWidth * s, h = kCardHeight * s, x = (width - w) * .5f, y = height * .18f;
        const float alpha = accent.w;
        const ge3::Vector4 ink{.012f, .025f, .037f, alpha};
        const ge3::Vector4 edge = WithOpacity(accent, .34f);
        rect(x - 3*s, y + 4*s, w + 6*s, h + 3*s, {.003f, .008f, .012f, .60f * alpha});
        rect(x, y, w, h, ink);
        rect(x, y, w, 3*s, accent);
        rect(x, y + 3*s, 5*s, h - 3*s, accent);
        rect(x + 5*s, y + h - 2*s, w - 5*s, 2*s, edge);
        rect(x + w - 2*s, y + 3*s, 2*s, h - 5*s, edge);

        const float iconX = x + 22*s, iconY = y + 24*s;
        rect(iconX, iconY, 88*s, 88*s, {.045f, .105f, .14f, alpha});
        const bool rightMouse = control == TutorialControl::kRightMouse || control == TutorialControl::kRightMouseRelease;
        if (!pad && (control == TutorialControl::kLeftMouse || rightMouse)) {
            const float mouseX = iconX + 22*s, mouseY = iconY + 12*s;
            rect(mouseX, mouseY, 44*s, 64*s, {.35f, .50f, .58f, alpha});
            rect(mouseX + 2*s, mouseY + 2*s, 40*s, 60*s, ink);
            const float buttonX = mouseX + (rightMouse ? 23 : 2)*s;
            rect(buttonX, mouseY + 2*s, 19*s, 25*s, accent);
            if (control == TutorialControl::kRightMouseRelease)
                rect(buttonX + 2*s, mouseY + 4*s, 15*s, 21*s, ink);
            rect(mouseX, mouseY + 27*s, 44*s, 2*s, {.35f, .50f, .58f, alpha});
        } else {
            const bool shield = control == TutorialControl::kShield;
            const char* key = pad ? (shield?"X":control==TutorialControl::kBrake?"LB":
                control==TutorialControl::kBoost?"RB":rightMouse?"LT":"RT") :
                (shield?"SPACE":control==TutorialControl::kBrake?"Q":"E");
            const float keyScale=pad && !shield?1.60f:!pad && shield?1.08f:2.0f;
            rect(iconX + 6*s, iconY + 12*s, 76*s, 64*s, accent);
            rect(iconX + 8*s, iconY + 14*s, 72*s, 58*s, ink);
            text(key, iconX + 44*s, iconY + (!pad && shield ? 51 : 57)*s, keyScale*s,
                accent, RailShooterHudTextAlignment::kCenter);
        }

        const float textX = x + 132*s;
        text(Utf8(title), textX, y + 33*s, .88f*s, accent);
        text(Utf8(instruction), textX, y + 75*s, 1.48f*s, {.98f, .99f, 1.0f, alpha});
        text(Utf8(detail), textX, y + 103*s, .83f*s, {.74f, .84f, .89f, alpha});
        text(std::move(status), x + w - 88*s, y + 33*s, .82f*s, accent);
        if (progress >= 0.0f) {
            const float trackWidth = w - 156*s;
            rect(textX, y + 118*s, trackWidth, 4*s, {.12f, .22f, .27f, alpha});
            rect(textX, y + 118*s, trackWidth * progress, 4*s, accent);
        }
    };

    if (rearPursuitCombat && input.veilDodgeGuide != RailVeilDodgeGuide::kNone && !input.startCueActive) {
        const bool lightning = input.veilDodgeGuide == RailVeilDodgeGuide::kLightning;
        constexpr float kGuideScale = 1.25f;
        const float s = (std::min)(scale, responsive) * kGuideScale;
        const float w = 188.0f * s;
        const float x = (std::max)(safe, width * .18f - w * .5f);
        const float y = height * .755f;
        const ge3::Vector4 accent = lightning ? ge3::Vector4{1.0f, .65f, .53f, .92f * opacity} :
            ge3::Vector4{.84f, .73f, 1.0f, .92f * opacity};
        rect(x, y, w, 46.0f * s, {.016f, .024f, .036f, .75f * opacity});
        rect(x + 6.0f * s, y + 5.0f * s, 36.0f * s, 36.0f * s, WithOpacity(accent, .75f));
        rect(x + 7.5f * s, y + 6.5f * s, 33.0f * s, 33.0f * s, {.045f, .052f, .068f, opacity});
        text(pad ? (lightning ? "LB" : "RB") : (lightning ? "Q" : "E"),
            x + 24.0f * s, y + (pad ? 29.0f : 31.0f) * s, (pad ? 1.0f : 1.28f) * s, accent,
            RailShooterHudTextAlignment::kCenter);
        text(Utf8(lightning ? u8"長押しで減速" : u8"長押しで加速"), x + 51.0f * s, y + 26.0f * s, .88f * s,
            {.96f, .97f, 1.0f, opacity});
        bar(x + 51.0f * s, y + 34.0f * s, 125.0f * s, 2.0f * s, input.veilDodgeGuideCharge,
            WithOpacity(accent, .75f), {.32f, .36f, .43f, .45f * opacity});
    }
    else if (input.cavernShieldTutorial && !input.startCueActive) {
        tutorialCard(u8"シールド", u8"押すたびに展開・収納", u8"ガトリング砲の弾を防ぐ",
            TutorialControl::kShield, {.37f, .91f, 1, opacity});
    }
    else if(input.basicTutorial && input.basicTutorial->Visible() && !input.bossVisible && !rearPursuitCombat && !input.startCueActive) {
        const auto& guide=*input.basicTutorial;
        using Lesson=RailBasicTutorial::Lesson;using LockStep=RailBasicTutorial::LockStep;
        const auto lesson=guide.Current();const bool success=guide.Success();
        const float fade=(std::min)(1.0f,guide.Age()*4+.86f)*opacity;
        const ge3::Vector4 accent=WithOpacity(success?ge3::Vector4{.48f,1,.72f,1}:ge3::Vector4{.37f,.91f,1,1},fade);
        if(guide.WaitingForRewardBoost()) {
            const float x=safe,y=height-130*responsive;
            rect(x,y,315*responsive,26*responsive,{.008f,.018f,.028f,.83f*fade});
            text(Utf8(u8"撃破ブースト終了後に加速を練習"),x+10*responsive,y+18*responsive,.68f*responsive, {.62f,.73f,.80f,fade});
        } else {
            const char8_t* title;
            const char8_t* instruction;
            const char8_t* detail;
            TutorialControl control;
            std::string status;
            switch(lesson) {
            case Lesson::kBrake:
                control=TutorialControl::kBrake;
                title=u8"03 / 04   ブレーキ";
                instruction=success?u8"減速を確認":u8"長押しで減速";
                detail=u8"狙う時間を作る";
                break;
            case Lesson::kBoost:
                control=TutorialControl::kBoost;
                title=u8"04 / 04   アクセル";
                instruction=success?u8"加速を確認":u8"長押しで加速";
                detail=u8"危険区間を早く抜ける";
                break;
            case Lesson::kLock:
                control=TutorialControl::kRightMouse;
                title=u8"02 / 04   ロックオン";
                if(success) {
                    instruction=u8"ロックオン発射！";
                    detail=u8"複数の敵をまとめて攻撃できる";
                } else {
                    status="LOCK "+std::to_string(guide.Locks());
                    switch(guide.LockPhase()) {
                    default:
                        instruction=pad?u8"LTを長押し":u8"右クリックを長押し";
                        detail=u8"押したまま敵に照準を合わせる";
                        break;
                    case LockStep::kSweep:
                        instruction=u8"押したまま敵をなぞる";
                        detail=u8"複数の敵をロックできる";
                        break;
                    case LockStep::kRelease:
                        control=TutorialControl::kRightMouseRelease;
                        instruction=pad?u8"LTを離す":u8"右クリックを離す";
                        detail=u8"ロックした敵に一斉発射";
                        break;
                    }
                }
                break;
            default:
                control=TutorialControl::kLeftMouse;
                title=u8"01 / 04   通常攻撃";
                instruction=success?u8"通常攻撃を確認":pad?u8"RTを長押し":u8"左クリックを長押し";
                detail=u8"照準を合わせて連射";
                break;
            }
            tutorialCard(title,instruction,detail,control,accent,std::move(status),guide.Progress());
        }
    }
    else if(input.lockIntro && input.lockIntro->Visible() && !input.bossVisible && !input.startCueActive) {
        const auto& intro=*input.lockIntro;
        const float w=820*scale,x=(width-w)*.5f,y=height*.19f;
        rect(x,y,w,86*scale,{.009f,.021f,.032f,.88f});
        rect(x,y,w,2*scale,{.42f,.92f,1,1});
        text(Utf8(intro.Completed()?u8"ロックオン発射！":pad?u8"LT長押し → 敵をなぞる → 離して発射":u8"右クリック長押し → 敵をなぞる → 離して発射"),
            width*.5f,y+35*scale,.94f*scale,{.85f,.97f,1,1},RailShooterHudTextAlignment::kCenter);
        text(intro.Completed()?Utf8(u8"複数の敵をまとめて攻撃できる"):
            Utf8(u8"複数ロックオン  ")+std::to_string(intro.Locks()),width*.5f,y+65*scale,.72f*scale, {.42f,.92f,1,1},RailShooterHudTextAlignment::kCenter);
    }

    if(input.bossVisible && input.miniBossParts && !input.startCueActive) {
        const float w=540*scale,x=(width-w)*0.5f,y=height-158*scale;
        const auto center=RailShooterHudTextAlignment::kCenter;
        const std::int32_t left=std::int32_t(input.miniBossPartHealth[0]>0)+std::int32_t(input.miniBossPartHealth[1]>0);
        text(Utf8(u8"母艦の武装を破壊  残り ")+std::to_string(left)+"/2",width*0.5f,y,
            0.70f*scale,{1,0.88f,0.62f,opacity},center);
        const bool counter=input.miniBossCounterRemaining>0 && input.miniBossCounterDuration>0 &&
            input.miniBossCounterPart>=0 && input.miniBossCounterPart<2 &&
            input.miniBossPartHealth[input.miniBossCounterPart]>0;
        const float counterProgress=counter?(std::clamp)(input.miniBossCounterRemaining/input.miniBossCounterDuration,0.0f,1.0f):0.0f;
        const float urgency=counter?1.0f-(std::clamp)(input.miniBossCounterRemaining/.58f,0.0f,1.0f):0.0f;
        const ge3::Vector4 counterInk{1.0f,.77f-.36f*urgency,.35f-.18f*urgency,opacity};
        if(counter && input.miniBossCounterInstruction) {
            const bool gatling=input.miniBossCounterPart==0;
            const float cardWidth=(std::min)((gatling?172.0f:182.0f)*scale,width-2*safe);
            const float cardHeight=26*scale;
            const auto target=input.miniBossCounterScreen;
            const float radius=input.miniBossCounterMarkerRadius;
            const bool anchored=radius>0;
            const float cx=anchored?(std::clamp)(target.x,safe+cardWidth*.5f,width-safe-cardWidth*.5f):width*.5f;
            const float gap=8*scale;
            const bool above=target.y-radius-gap-cardHeight>=safe;
            const float nearY=above?target.y-radius-gap-cardHeight:target.y+radius+gap;
            const float cardY=anchored?(std::clamp)(nearY,safe,height-safe-cardHeight):y-cardHeight-11*scale;
            const float cardX=cx-cardWidth*.5f;
            rect(cardX,cardY,cardWidth,cardHeight,{.025f,.019f,.010f,.80f*opacity});
            rect(cardX,cardY,2*scale,cardHeight,counterInk);
            rect(cardX+cardWidth-2*scale,cardY,2*scale,cardHeight,counterInk);
            text(Utf8(gatling?u8"通常弾で反撃":u8"ロックオンで反撃"),
                cx,cardY+18*scale,.85f*scale,{1,.88f,.53f,opacity},center);
        } else if(!counter && input.miniBossGatlingFiring) {
            const float cardWidth=370*scale;
            const float cardY=y-87*scale,cardX=safe;
            const float cardCenter=cardX+cardWidth*.5f;
            const ge3::Vector4 accent{.30f,.92f,1,opacity};
            rect(cardX,cardY,cardWidth,76*scale,{.012f,.025f,.032f,.90f*opacity});
            rect(cardX,cardY,cardWidth,2*scale,accent);
            text(Utf8(u8"弾の相殺  ")+std::to_string(input.miniBossGatlingIntercepts)+" / 24",
                cardCenter,cardY+25*scale,.80f*scale,accent,center);
            text(Utf8(u8"通常弾を撃ち続けて相殺"),cardCenter,cardY+48*scale,.62f*scale,{.82f,.94f,1,opacity},center);
            const float cell=(cardWidth-40*scale)/24;
            for(std::uint32_t round=0;round<24;++round)
                rect(cardX+20*scale+round*cell,cardY+62*scale,cell*.84f,4*scale,
                    round<input.miniBossGatlingIntercepts?accent:ge3::Vector4{.09f,.18f,.22f,opacity});
        }
        if(input.miniBossCounterFeedbackRemaining>0 && input.miniBossCounterDamage>0) {
            const float alpha=(std::clamp)(input.miniBossCounterFeedbackRemaining/.22f,0.0f,1.0f)*opacity;
            const auto label=Utf8(u8"反撃命中  ")+std::to_string(std::int32_t(std::round(input.miniBossCounterDamage)));
            if(input.miniBossCounterFeedbackOnscreen) {
                const auto target=input.miniBossCounterFeedbackScreen;
                const float cardWidth=158*scale,cardHeight=28*scale;
                const float gap=58*scale;
                const float preferred=target.x+gap+cardWidth<=width-safe ? target.x+gap : target.x-gap-cardWidth;
                const float cardX=(std::clamp)(preferred,safe,(std::max)(safe,width-safe-cardWidth));
                const float cardY=(std::clamp)(target.y+20*scale,safe,(std::max)(safe,y-cardHeight-10*scale));
                rect(cardX,cardY,cardWidth,cardHeight,{.035f,.024f,.012f,.88f*alpha});
                text(label,cardX+cardWidth*.5f,cardY+20*scale,.80f*scale,{1,.95f,.76f,alpha},center);
            } else {
                text(label+" DAMAGE",width*.5f,y-103*scale,.82f*scale,{1,.95f,.76f,alpha},center);
            }
        }
        for(std::int32_t i=0;i<2;++i) {
            const float px=x+i*280*scale;
            const bool alive=input.miniBossPartHealth[i]>0;
            const bool exposed=counter && alive && input.miniBossCounterPart==i;
            const bool counterHit=input.miniBossCounterFeedbackPart==i && input.miniBossCounterFeedbackRemaining>0 && input.miniBossCounterDamage>0;
            const float trail=counterHit ? input.miniBossPartHealth[i]+input.miniBossCounterDamageRatio*
                (std::clamp)(input.miniBossCounterFeedbackRemaining/.9f,0.0f,1.0f) : -1;
            text((i==0?Utf8(u8"ガトリング"):Utf8(u8"重砲"))+
                (alive?(exposed?Utf8(u8" 弱点開放"):Utf8(u8" 装甲")):Utf8(u8" 破壊済み")),
                px,y+22*scale,0.65f*scale,alive?ge3::Vector4{0.85f,0.93f,1,opacity}:ge3::Vector4{0.5f,0.6f,0.6f,opacity});
            bar(px,y+29*scale,250*scale,6*scale,input.miniBossPartHealth[i],
                counterHit && input.miniBossCounterHitPulse>0?ge3::Vector4{1,.96f,.80f,opacity}:
                    exposed?ge3::Vector4{1,.88f,.45f,opacity}:
                    RailEnemyEnergy::Alpha(i==0?RailEnemyEnergy::kGatling.ink:RailEnemyEnergy::kHeavy.ink,opacity),{0.1f,0.12f,0.14f,opacity},trail);
            if(alive) {
                const auto& thermal=input.miniBossThermal[i];
                if(thermal.valid) {
                    using Phase=RailBatteryThermalPhase;const auto phase=exposed?Phase::kCounter:thermal.phase;
                    const bool charge=phase==Phase::kCharging || phase==Phase::kImminent;
                    const auto& palette=i==0?RailEnemyEnergy::kGatling:RailEnemyEnergy::kHeavy;
                    const auto color=RailEnemyEnergy::Alpha(phase==Phase::kCounter?counterInk:
                        phase==Phase::kImminent?palette.hotInk:phase==Phase::kCooling?ge3::Vector4{.60f,.72f,.78f,1}:palette.ink,opacity);
                    float fill=phase==Phase::kCounter?counterProgress:charge?thermal.charge:phase==Phase::kCooling?thermal.coolingProgress:phase==Phase::kFiring?1-thermal.firingProgress:
                        phase==Phase::kStandby?1-thermal.remainingSeconds/(std::max)(.01f,thermal.durationSeconds):1;
                    fill=(std::clamp)(fill,0.0f,1.0f);
                    const std::int32_t segments=charge && i==0?3:1;
                    for(std::int32_t segment=0;segment<segments;++segment) {
                        const float sw=(250.0f-4*(segments-1))/segments;
                        bar(px+segment*(sw+4)*scale,y+40*scale,sw*scale,phase==Phase::kImminent?5*scale:3*scale,
                            (std::clamp)(fill*segments-segment,0.0f,1.0f),color,{.06f,.09f,.11f,opacity});
                    }
                    std::string label;
                    switch(phase) {
                    case Phase::kCharging:label=i==0?Utf8(u8"回転上昇"):Utf8(u8"蓄積中");break;
                    case Phase::kImminent:label=i==0?Utf8(u8"まもなく連射"):Utf8(u8"まもなく発射");break;
                    case Phase::kFiring:label=i==0?Utf8(u8"連射中"):Utf8(u8"発射");break;
                    case Phase::kCooling:label=i==0?Utf8(u8"放熱中"):Utf8(u8"排熱中");break;
                    case Phase::kCounter:label=Utf8(u8"反撃チャンス");break;
                    default:label=thermal.remainingSeconds>0?Utf8(u8"準備中"):Utf8(u8"待機");break;
                    }
                    if((charge || phase==Phase::kCooling) && thermal.remainingSeconds>0) {
                        auto tenths=std::to_string(std::int32_t(std::ceil(thermal.remainingSeconds*10)));
                        if(tenths.size()==1)tenths="0"+tenths;
                        tenths.insert(tenths.size()-1,".");label+="  "+tenths+"s";
                    }
                    text(label,px,y+56*scale,.5f*scale,color);continue;
                }
                const float charge=input.miniBossPartCharge[i],cooldown=input.miniBossCooldownRemaining[i];
                const bool charging=charge>0 && !counter;
                const float fill=charging?charge:cooldown>0?1-cooldown/(std::max)(.01f,input.miniBossCooldownDuration[i]):1;
                const ge3::Vector4 color=charging?ge3::Vector4{1,.68f,.2f,opacity}:ge3::Vector4{.42f,.61f,.68f,opacity*.75f};
                bar(px,y+40*scale,250*scale,3*scale,(std::clamp)(fill,0.0f,1.0f),color,{.06f,.09f,.11f,opacity});
                text(charging?Utf8(u8"チャージ"):cooldown>0?Utf8(u8"冷却中"):Utf8(u8"待機"),
                    px,y+56*scale,.5f*scale,color);
            }
        }
    } else if(input.bossVisible && !input.startCueActive) {
        const float w=580*scale,x=(width-w)*0.5f,y=height-110*scale;
        rect(x-12*scale,y-28*scale,w+24*scale,61*scale,{0.012f,0.018f,0.024f,0.86f*opacity});
        text("CARRIER / REACTOR",width*0.5f,y-6*scale,0.68f*scale,{1,0.82f,0.56f,opacity},RailShooterHudTextAlignment::kCenter);
        bar(x,y+5*scale,w,8*scale,input.bossHealth,{1,0.43f,0.16f,opacity},{0.16f,0.12f,0.10f,opacity});
    }
    const ge3::Vector4 panel = WithOpacity(definition.panelColor, opacity);
    const ge3::Vector4 textColor = WithOpacity(definition.textColor, opacity);
    const ge3::Vector4 muted = WithOpacity(definition.mutedColor, opacity);
    const ge3::Vector4 primary = WithOpacity(definition.primaryColor, opacity);
    const ge3::Vector4 healthy = WithOpacity(definition.healthyColor, opacity);
    const ge3::Vector4 warning = WithOpacity(definition.warningColor, opacity);
    const float criticalOpacity = opacity * (0.65f + 0.35f * hud.warningPulse);
    const ge3::Vector4 critical = WithOpacity(definition.criticalColor, criticalOpacity);
    const ge3::Vector4 barBackground{0.04f, 0.075f, 0.09f, opacity * 0.92f};

    // Thin stepped markers leave the aiming area clear.
    for(size_t direction=0;direction<4;++direction) {
        const float alpha=hud.damageDirectionAlpha[direction]*opacity;
        if(alpha<=0) continue;
        for(std::int32_t band=0;band<3;++band) {
            const float inset=(8+band*5)*responsive;
            const float length=(88-band*18)*responsive;
            const ge3::Vector4 color{1.0f,0.28f+band*0.07f,0.12f,alpha*(1-band*0.24f)};
            if(direction<2) rect(direction==0?inset:width-inset-3*responsive,
                height*0.5f-length*0.5f,3*responsive,length,color);
            else rect(width*0.5f-length*0.5f,direction==2?inset:height-inset-3*responsive,
                length,3*responsive,color);
        }
    }


    const auto plate = [&](float x,float y,float w,float h,ge3::Vector4 color) {
        RailShooterHudDrawCommand command{};
        command.kind=RailShooterHudDrawCommandKind::kPlate;
        command.x=x; command.y=y; command.width=w; command.height=h; command.color=color;
        push(std::move(command));
    };
    const auto ink = [&](const std::string& value,float x,float y,float size,ge3::Vector4 color,
                         RailShooterHudTextAlignment align=RailShooterHudTextAlignment::kLeft) {
        text(value,x+1.5f*scale,y+2*scale,size,{0.015f,0.02f,0.025f,color.w*0.8f},align);
        text(value,x,y,size,color,align);
    };
    const auto center=RailShooterHudTextAlignment::kCenter;
    const float gaugeWidth=definition.leftPanelWidth*scale;
    const float startupGauge=(std::clamp)(input.startupGaugeProgress,0.0f,1.0f);
    const auto flashLostSegment=[&](float y,float w,float height,float value,float trail) {
        if(input.damageGaugePulse>0 && trail>value)
            rect(safe+w*value*startupGauge,y,w*(trail-value)*startupGauge,height, {1.0f,.38f,.14f,opacity*input.damageGaugePulse*.78f});
    };
    const size_t gaugeBegin=next.commands.size();
    float healthBottom=safe;
    // Vehicle survival leads the mounted HUD.
    if(definition.showVehicleIntegrity) {
        const float y=safe;
        const ge3::Vector4 color=hud.vehicleIntegrityCritical?critical:hud.vehicleIntegrityNormalized<=.30f?warning:primary;
        // Small original cart silhouette; no external UI artwork.
        plate(safe,y+7*scale,32*scale,19*scale,color);
        rect(safe+6*scale,y+29*scale,6*scale,6*scale,textColor);
        rect(safe+23*scale,y+29*scale,6*scale,6*scale,textColor);
        ink(hud.vehicleText,safe+45*scale,y+28*scale,0.95f*scale,textColor);
        bar(safe,y+42*scale,gaugeWidth,18*scale,hud.vehicleIntegrityNormalized*startupGauge,
            color,barBackground);
        // Tick marks aid estimating remaining durability without reading digits.
        for(std::int32_t i=1;i<5;++i) rect(safe+gaugeWidth*i/5.0f,y+42*scale,2*scale,18*scale,panel);
        const float lost=hud.vehicleHitFrom-hud.vehicleIntegrityNormalized;
        if(lost>0.0f && hud.vehicleHitFlash>0.0f) {
            const float x=safe+gaugeWidth*hud.vehicleIntegrityNormalized*startupGauge;
            const float w=gaugeWidth*lost*startupGauge;
            rect(x,y+42*scale,w,18*scale,{1.0f,.64f,.28f,opacity*hud.vehicleHitFlash});
            rect(x,y+43*scale,w,3*scale,{1.0f,.93f,.73f,opacity*hud.vehicleHitFlash});
        }
        ink(hud.vehicleHpText,safe+gaugeWidth+13*scale,y+57*scale,.88f*scale,textColor);
        healthBottom=y+60*scale;
    }
    if (shieldGauge) {
        using Phase = RailShooterShieldGaugePhase;
        const auto& shield = *shieldGauge;
        const float y = healthBottom + (definition.showVehicleIntegrity ? 19.0f : 0.0f) * scale;
        const float shieldWidth = gaugeWidth * .90f;
        const float gaugeY = y + 29.0f * scale;
        const float thickness = 10.0f * scale;
        const float fill = shield.fill * startupGauge;
        const bool charging = shield.phase == Phase::kRecharging;
        const bool locked = shield.phase == Phase::kLocked;
        const bool broken = shield.phase == Phase::kBroken;
        const bool ready = shield.phase == Phase::kReady;
        const bool showHealth = shield.phase == Phase::kDeployed || broken || (ready && shield.health < shield.maximumHealth);
        std::string label = Utf8(u8"シールド");
        if (showHealth) label += "  " + std::to_string(shield.health) + "/" + std::to_string(shield.maximumHealth);
        const auto status = ready ? (pad?u8"X 展開":u8"SPACE 展開") : charging ? u8"再充填" : broken ? u8"破壊" :
            locked ? u8"未解禁" : (pad?u8"X 収納":u8"SPACE 収納");
        const ge3::Vector4 accent = locked ? muted : ge3::Vector4{.58f, .85f, 1.0f, opacity};
        ink(label, safe, y + 19.0f * scale, .69f * scale, accent);
        ink(Utf8(status), safe + shieldWidth * .78f, y + 19.0f * scale, .63f * scale, accent, center);

        const ge3::Vector4 frameColor{.19f, .45f, .65f, opacity * (locked ? .28f : .72f)};
        const ge3::Vector4 fillColor = charging ? ge3::Vector4{.11f, .38f, .69f, opacity} : ge3::Vector4{.15f, .66f, .98f, opacity};
        rect(safe - scale, gaugeY - scale, shieldWidth + 2.0f * scale, thickness + 2.0f * scale, frameColor);
        bar(safe, gaugeY, shieldWidth, thickness, fill, fillColor, {.015f, .045f, .09f, opacity});
        if (!locked && fill > 0.0f) {
            const ge3::Vector4 glow{.32f, .77f, 1.0f, opacity * (charging ? .14f : .28f)};
            rect(safe, gaugeY - 2.0f * scale, shieldWidth * fill, thickness + 4.0f * scale, glow);
            rect(safe, gaugeY + scale, shieldWidth * fill, 2.0f * scale, {.58f, .88f, 1.0f, opacity * (charging ? .48f : .94f)});
        }
        const float flash = opacity * shield.flash;
        if (ready || broken) {
            rect(safe, gaugeY - 2.0f * scale, shieldWidth, thickness + 4.0f * scale, {.42f, .82f, 1.0f, flash * .42f});
            rect(safe, gaugeY, shieldWidth, thickness, {.76f, .94f, 1.0f, flash * .86f});
        } else if (!charging && shield.preHitFill > shield.fill) {
            rect(safe + shieldWidth * fill, gaugeY, shieldWidth * (shield.preHitFill - shield.fill) * startupGauge,
                thickness, {.72f, .92f, 1.0f, flash});
        }
        healthBottom = gaugeY + thickness;
    } else if(definition.showPlayerHealth) {
        const float y=healthBottom+(definition.showVehicleIntegrity?24:0)*scale;
        ink(hud.healthText,safe,y+19*scale,0.68f*scale,textColor);
        bar(safe,y+29*scale,gaugeWidth*0.72f,8*scale,hud.playerHealthNormalized*startupGauge,
            hud.playerHealthCritical?critical:healthy,barBackground,hud.playerHealthTrail*startupGauge);
        flashLostSegment(y+29*scale,gaugeWidth*.72f,8*scale,hud.playerHealthNormalized,hud.playerHealthTrail);
        healthBottom=y+37*scale;
    }
    const size_t gaugeEnd=next.commands.size();
    if((shieldGauge || definition.showPlayerHealth || definition.showVehicleIntegrity) &&
        !input.unlimitedCheckpointRetries) {
        text(Utf8(u8"残機 ")+std::to_string(hud.retriesRemaining),safe,
            healthBottom+23*scale,0.54f*scale,muted);
    }
    if(!rearPursuitCombat && hud.showDamageNotice && hud.damageNoticeAlpha>0) {
        const float y=healthBottom+39*scale;
        const float a=opacity*hud.damageNoticeAlpha;
        // Event card sits alongside the health display, never over the reticle.
        plate(safe,y,365*scale,66*scale,{0.10f,0.025f,0.018f,a*0.85f});
        text(hud.damageNoticeText,safe+14*scale,y+26*scale,0.73f*scale,{1,0.64f,0.39f,a});
        text(hud.damageHealthText,safe+14*scale,y+51*scale,0.65f*scale,{1,0.97f,0.9f,a});
    }
    if(definition.showWaveObjective && !rearPursuitCombat) {
        const float w=definition.topCenterWidth*0.64f*scale;
        ink(hud.waveText,width*0.5f,safe+19*scale,0.66f*scale,muted,center);
        bar(width*0.5f-w*0.5f,safe+31*scale,w,4*scale,
            hud.courseProgressNormalized,primary,barBackground);
    }
    if(definition.showScore && !input.shortRun) {
        const float x=width-safe-definition.rightPanelWidth*scale*0.5f;
        text(Utf8(u8"得点"),x,safe+16*scale,0.57f*scale,muted,center);
        const std::string digits=std::to_string(hud.score);
        const float numberSize=digits.size()>8?1.14f:1.75f;
        ink(digits,x,safe+60*scale,numberSize*scale,textColor,center);
        if(hud.combo>1) {
            plate(x-83*scale,safe+76*scale,166*scale,33*scale,warning);
            text(hud.comboText,x,safe+100*scale,0.90f*scale, {0.075f,0.055f,0.025f,opacity},center);
        }
        if(!hud.scoreGainText.empty() && hud.scoreGainAlpha>0) {
            const float a=(std::clamp)(hud.scoreGainAlpha,0.0f,1.0f);
            ink(hud.scoreGainText,x,safe+(146-8*(1-a))*scale,
                (1.04f+0.16f*a)*scale,{warning.x,warning.y,warning.z,opacity*a},center);
        }
        if(hud.grazeChain>0) text(hud.grazeText,x,safe+174*scale,
            0.58f*scale,primary,center);
    }
    if(definition.showWeapon) {
        // Lock readiness is anchored below combat, separate from enemy markers.
        const float y=height-safe-67*scale;
        const uint32_t slots=(std::min)(hud.maximumLocks,8u);
        if(slots>0) {
            ink(Utf8(u8"ロック ")+std::to_string(hud.lockCount)+" / "+std::to_string(hud.maximumLocks),
                width*0.5f,y+21*scale,0.80f*scale,textColor,center);
            const float total=slots*22.0f*scale;
            if(hud.maximumLocks>slots) {
                bar(width*0.5f-total*0.5f,y+33*scale,total,10*scale,
                    static_cast<float>(hud.lockCount)/hud.maximumLocks,primary,barBackground);
            } else for(uint32_t i=0;i<slots;++i) {
                plate(width*0.5f-total*0.5f+i*22*scale,y+33*scale,17*scale,10*scale,
                    i<hud.lockCount?primary:ge3::Vector4{0.12f,0.15f,0.15f,opacity});
            }
        }
        const float x=width-safe-220*scale;
        if(!hud.primaryWeapon.unlimitedAmmo)
            ink(hud.weaponText,x,height-safe-48*scale,0.78f*scale,textColor);
        if(hud.primaryWeapon.overheated || hud.primaryWeapon.reloading ||
           !hud.primaryWeapon.unlimitedAmmo) {
            text(hud.weaponStatusText,x,height-safe-24*scale,0.64f*scale,
                hud.primaryWeapon.overheated?critical:warning);
        }
        if(hud.primaryWeapon.available && hud.primaryWeapon.heatNormalized>0.01f) {
            bar(x,height-safe-12*scale,210*scale,6*scale,hud.primaryWeapon.heatNormalized,
                hud.primaryWeapon.overheated?critical:warning,barBackground);
        }
    }
    if(definition.showSpeed) {
        text(hud.speedText,safe,height-safe-15*scale,0.60f*scale,muted);
    }
    if(hud.showObstacleWarning) {
        const float w=(std::min)(450*scale,width-2*safe);
        const float y=safe+63*scale;
        plate(width*0.5f-w*0.5f,y,w,67*scale,{0.10f,0.065f,0.025f,opacity*0.88f});
        text(hud.obstacleWarningText,width*0.5f,y+27*scale,0.78f*scale,warning,center);
        text(hud.obstacleActionText,width*0.5f,y+53*scale,0.72f*scale,textColor,center);
    } else if(definition.showThreat && hud.threatWarning) {
        ink(hud.threatText,width*0.5f,safe+76*scale,0.80f*scale,critical,center);
    }
    if(definition.showSessionBanner && !input.startCueActive && hud.showBanner && hud.bannerAlpha>0) {
        const float a=opacity*hud.bannerAlpha;
        const float y=height*0.27f;
        const float w=(std::min)(560*scale,width-2*safe);
        plate(width*0.5f-w*0.5f,y-39*scale,w,60*scale,{0.035f,0.045f,0.05f,a*0.86f});
        ink(hud.bannerHeadline,width*0.5f,y+6*scale,1.34f*scale, {hud.bannerColor.x,hud.bannerColor.y,hud.bannerColor.z,a},center);
        if(!hud.bannerDetail.empty()) ink(hud.bannerDetail,width*0.5f,y+50*scale,
            0.69f*scale,{1,0.98f,0.91f,a},center);
    }
    if(input.shortRun && input.resultSession && !input.startCueActive &&
        input.resultSession->phase==GameSessionPhase::kPlaying) {
        const float distance=input.resultSession->courseDistance;
        if(distance>=input.resultSession->courseLength-2.0f && !input.resultSession->combatClearConfirmed && !input.miniBossParts)
            text("CLEAR REMAINING HOSTILES",width*0.5f,height*0.24f,0.85f*responsive,warning,center);
    }
    if(input.gateClearPulse>0 && !input.startCueActive)
        text("STONE GATE CLEAR",width*.5f,height*.20f,1.15f*responsive, {1.0f,.83f,.48f,(std::min)(1.0f,input.gateClearPulse*4)},center);
    struct ControlHint {
        std::u8string_view key,action;
        float width,keyWidth;
    };
    constexpr ControlHint kKeyboardControls[]{
        {u8"左クリック",u8"通常攻撃",166,76}, {u8"右クリック",u8"長押しでロックオン／離して発射",334,76}, {u8"Q",u8"長押しでブレーキ",147,24}, {u8"E",u8"長押しで加速",116,24},
    };
    constexpr ControlHint kPadControls[]{
        {u8"RT",u8"通常攻撃",116,29}, {u8"LT",u8"長押しでロックオン／離して発射",288,29},
        {u8"LB",u8"長押しでブレーキ",152,29}, {u8"RB",u8"長押しで加速",121,29},
    };
    const auto& controls=pad?kPadControls:kKeyboardControls;
    constexpr float kHintPadding=8.0f;
    float hintWidth=kHintPadding*2;
    for(const auto& control:controls)hintWidth+=control.width;
    const float hintX=(width-hintWidth*responsive)*.5f;
    const float hintY=height-42*responsive;
    rect(hintX,hintY,hintWidth*responsive,29*responsive,{.008f,.018f,.028f,.86f*opacity});
    float hintCursor=hintX+kHintPadding*responsive;
    for(const auto& control:controls) {
        const float keyWidth=control.keyWidth*responsive;
        rect(hintCursor,hintY+4*responsive,keyWidth,21*responsive,{.12f,.24f,.29f,opacity});
        text(Utf8(control.key),hintCursor+keyWidth*.5f,hintY+20*responsive,.72f*responsive, {.60f,.94f,1,opacity},center);
        text(Utf8(control.action),hintCursor+keyWidth+8*responsive,hintY+20*responsive,.72f*responsive,textColor);
        hintCursor+=control.width*responsive;
    }
    for(size_t index=0;index<next.commands.size();++index) {
        auto& command=next.commands[index];
        if(index>=gaugeBegin && index<gaugeEnd) {
            command.color.w*=startupGauge;
            command.x-=(1.0f-startupGauge)*8.0f*scale;
        } else command.color.w*=(std::clamp)(input.startupInformationOpacity,0.0f,1.0f);
    }
    // The start cue has its own opacity, independent from ordinary HUD boot.
    // Keep the start cue and its small progress bar above the aiming area.
    const float readyAlpha = (std::clamp)(input.readyOpacity,0.0f,1.0f)*opacity;
    const float goAlpha = (std::clamp)(input.goOpacity,0.0f,1.0f)*opacity;
    const float cueY = height * (compactReady ? .38f : .25f);
    const float cueScale = (compactReady ? 2.0f : 4.8f) * scale;
    const auto startCue = [&](const char* word, float alpha, ge3::Vector4 color) {
        if(alpha<=0.0f) return;
        const size_t begin=next.commands.size();
        // One close, opaque shadow separates the face from both pale sky and
        // dark rock without a glow or a heavy extruded edge.
        text(word,width*0.5f+2.0f*scale,cueY+3.0f*scale,cueScale, {0.025f,0.020f,0.015f,alpha*0.95f},center);
        color.w=alpha;
        text(word,width*0.5f,cueY,cueScale,color,center);
        if (!compactReady) {
            for(size_t i=begin;i<next.commands.size();++i)
                next.commands[i].textStyle=RailShooterHudTextStyle::kStartCue;
        }
    };
    startCue("READY",readyAlpha,compactReady ? ge3::Vector4{.82f,.94f,1.0f,1.0f} : ge3::Vector4{1.0f,.98f,.94f,1.0f});
    if (!compactReady) startCue("GO",goAlpha,{0.79f,1.0f,0.91f,1.0f});
    const float cueAlpha=(std::max)(readyAlpha,goAlpha);
    if(!compactReady && cueAlpha>0.0f) {
        // Use the shared cinematic clock: focus pause freezes the fill, and
        // GO completes it only after the camera and drone are in position.
        const float progress=goAlpha>0.0f ? 1.0f : (std::clamp)(input.readyProgress,0.0f,1.0f);
        const float w=240.0f*scale,h=6.0f*scale;
        const float x=width*0.5f-w*0.5f,y=cueY+24.0f*scale;
        const ge3::Vector4 fill=goAlpha>0.0f ? ge3::Vector4{0.60f,1.0f,0.80f,cueAlpha} :
            ge3::Vector4{0.96f,0.77f,0.43f,cueAlpha};
        rect(x-3*scale,y-3*scale,w+6*scale,h+6*scale, {0.018f,0.016f,0.013f,cueAlpha*0.78f});
        rect(x,y,w,h,{0.34f,0.31f,0.25f,cueAlpha*0.60f});
        rect(x,y,w*progress,h,fill);
        rect(x,y,w*progress,1.0f*scale,{1.0f,0.98f,0.88f,cueAlpha*0.65f});
        rect(x-5*scale,y-3*scale,1.0f*scale,h+6*scale, {0.92f,0.86f,0.72f,cueAlpha*0.85f});
        rect(x+w+4*scale,y-3*scale,1.0f*scale,h+6*scale, {0.92f,0.86f,0.72f,cueAlpha*0.85f});
    }
    std::erase_if(next.commands,[](const auto& command){return command.color.w<=0.0f;});
    next.visible = !next.commands.empty();
    frame_ = std::move(next);
}
