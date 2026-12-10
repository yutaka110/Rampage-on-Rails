#pragma once

#include <cstdint>

#include "CourseRailTrackMeshBakePipeline.h"
#include "RailVehicleRenderer.h"
#include "RailVehicleWheelContactPresentationBridge.h"
#include "TwinShieldDronePose.h"
#include <array>
#include <functional>
#include <span>

// A presentation-only world: it never advances the playable course or combat.
struct RailTitleColors final {
    ge3::Vector4 light{1.15f,0.89f,0.72f,1.0f};
    ge3::Vector3 background{0.30f,0.38f,0.46f};
    float transition = 0.0f;
};

struct RailTitleShot final {
    uint32_t id = 0;
    ge3::Vector3 origin{}, position{}, target{};
    float age = 0.0f;
    float duration = 0.78f;
    bool railStrike = false;
    bool nearMissNotified = false;
};
enum class RailTitleAttackCueKind { kMuzzle, kGroundImpact, kNearMiss, kRailImpact, kWallImpact };
struct RailTitleAttackCue final {
    RailTitleAttackCueKind kind = RailTitleAttackCueKind::kMuzzle;
    ge3::Vector3 position{};
};
struct RailTitleDustCloud final {
    static constexpr float kLifetime = 2.15f;
    ge3::Vector3 origin{};
    float age = 0.0f;
    uint32_t seed = 0;
};
struct RailTitleSandGrain final {
    ge3::Vector3 position{};
    ge3::Vector3 velocity{};
    float radius = 0.0f;
    float opacity = 0.0f;
};
struct RailTitleRailImpact final {
    ge3::Vector3 position{};
    float age = 0.0f;
    uint32_t seed = 0;
    bool active = false;
    ge3::Vector3 normal{0,1,0};
    bool wall = false;
};

// A bounded, presentation-only collapse. Positions are fixed in world space;
// the cinematic clock owns gravity, breakup and the delayed smoke together.
struct RailTitleSandCollapse final {
    ge3::Vector3 origin{}, right{}, forward{};
    float age = 0.0f;
    uint32_t seed = 0;
    bool active = false;
};
struct RailTitleSandClod final {
    ge3::Vector3 position{}, velocity{}, rotation{}, scale{}, impactPosition{};
    float emissionAge = -1.0f;
    float impactAge = -1.0f;
    bool visible = false;
};
struct RailTitleCollapsePuff final {
    ge3::Vector3 position{};
    float radius = 0.0f, aspect = 1.0f, rotation = 0.0f, opacity = 0.0f;
};

struct RailReadyDroneFlight final {
    float forward = -66.0f, lateral = 1.2f, vertical = 7.0f;
    ge3::Vector3 rotation{0.0f,3.14159265f,0.0f};
};
inline constexpr uint32_t kRailReadyDroneCount=2;
RailReadyDroneFlight EvaluateRailReadyDroneFlight(float elapsed,uint32_t droneIndex=0);
RailReadyDroneFlight EvaluateRailReadyDroneFlight(float elapsed,const RailPath& rail,
    float playerDistance,float playerSpeed,uint32_t droneIndex=0);
TwinShieldDronePose BuildRailReadyDronePose(const RailPath& rail,float railDistance,
    float lateral,float vertical,ge3::Vector3 rotation,float radius);

struct RailWorldRaycastInput;

// Presentation only: no actor IDs, damage, locks or gameplay projectiles.
class RailReadyDroneSalvo final {
public:
    using WallTrace=std::function<bool(ge3::Vector3,float,uint32_t,ge3::Vector3&,ge3::Vector3&)>;
    static constexpr std::array<float,2> kShotTimes{1.46f,1.69f};
    static constexpr float kShotSpeed=125.0f;
    RailReadyDroneFlight Flight(float elapsed,float playerDistance,const RailPath& rail,float radius) const;
    static ge3::Vector3 Muzzle(const TwinShieldDronePose& pose,uint32_t barrelIndex);
    void Reset();
    void Update(float elapsed,float playerDistance,const RailPath& rail,float radius,const WallTrace& trace);
    bool Visible() const { return !shots_.empty() || impacts_[0].active || impacts_[1].active; }
    std::span<const RailTitleShot> Shots() const { return shots_; }
    std::span<const RailTitleRailImpact> Impacts() const { return impacts_; }
    std::span<const RailTitleAttackCue> Cues() const { return cues_; }
    float MuzzleFlash() const { return muzzleFlash_; }
    ge3::Vector3 MuzzlePosition() const { return muzzlePosition_; }
    static bool TraceVehicleNearMiss(const RailWorldRaycastInput& terrain,ge3::Vector3 origin,
        float launchDistance,uint32_t shotIndex,ge3::Vector3& contact,ge3::Vector3& normal);
    static bool ClearsVehicle(const RailTitleShot& shot,const RailPath& rail,float playerDistanceAtLaunch);
private:
    std::array<bool,2> planAttempted_{}, planned_{};
    std::array<ge3::Vector3,2> targets_{};
    std::array<float,2> durations_{};
    std::array<bool,2> attempted_{};
    std::array<bool,2> launched_{};
    std::array<ge3::Vector3,2> normals_{};
    std::array<RailTitleRailImpact,2> impacts_{};
    std::vector<RailTitleShot> shots_{};
    std::vector<RailTitleAttackCue> cues_{};
    float muzzleFlash_=0.0f;
    ge3::Vector3 muzzlePosition_{};
};

struct RailReadyCameraShot final {
    // Rail-local right, up, forward. Rear pursuit settles into a close forward
    // shot; its weight releases after the turn, across GO rather than mid-pass.
    ge3::Vector3 eyeOffset{0.0f,5.2f,-8.0f};
    ge3::Vector3 droneOffset{1.2f,7.0f,-66.0f};
    ge3::Vector3 wingmanOffset{-1.8f,8.4f,-80.0f};
    float weight = 1.0f;
    float focusBlend = 0.0f;
    float fovY = 0.70f;
};
RailReadyCameraShot EvaluateRailReadyCameraShot(float elapsed);

// Presentation clock shared by the reveal, HUD startup, sound crossfade and
// combat/input gate. Rail travel can continue on this clock without ticking combat.
struct RailTitleGameplayEntryFrame final {
    float blackout = 0.0f;
    float cameraHandoffWeight = 0.0f;
    float reticleProgress = 1.0f;
    float gaugeProgress = 1.0f;
    float informationOpacity = 1.0f;
    float rollingHandoff = 1.0f;
    float travelDeltaTime = 0.0f;
    float readyOpacity = 0.0f, readyProgress = 0.0f, goOpacity = 0.0f;
    float droneTurnProgress = 0.0f;
    bool active = false;
    bool enemyFireAllowed = true;
    bool blockingGameplay = false;
    bool reticleStarted = false;
    bool gaugesStarted = false;
    bool readyStarted = false, goStarted = false;
};

struct CourseEnemyActorDesc;
CourseEnemyActorDesc BuildRailReadyDrone(float startDistance,uint32_t droneIndex=0);

class RailTitleGameplayEntry final {
public:
    static constexpr float kCameraSettleEnd = 3.0f;
    static constexpr float kDroneTurnBegin = 3.20f;
    static constexpr float kDroneTurnEnd = 4.35f;
    static constexpr float kDroneBrakeEnd = 4.70f;
    static constexpr float kDuration = 4.85f; // Complete the moving turn and braking before GO.
    static constexpr float kCameraReleaseBegin = kDuration - 0.05f;
    static constexpr float kCameraReleaseEnd = kDuration + 0.60f;
    static constexpr float kReadyBegin = 0.64f;
    static constexpr float kWingmanReadyBegin = kReadyBegin + 0.28f;
    static constexpr float kEnemyFireBegin = kDuration + 0.70f;
    static constexpr float kGoEnd = kDuration + 0.85f;
    static constexpr float kRevealBegin = 0.01f;
    static constexpr float kRevealEnd = 0.54f;
    static constexpr float kSandRevealDuration = 1.29f; // Includes the last falling fragments.
    static constexpr float kCameraBegin = 0.08f;
    static constexpr float kCameraEnd = 1.62f;
    void Reset();
    void Begin();
    void Update(float deltaTime);
    void Update(float deltaTime, bool shortDemo);
    // Retain markers crossed by cinematic travel until gameplay can dispatch them.
    std::vector<CourseEventMarker> DispatchCourseEvents(
        const std::vector<CourseEventMarker>& crossed, bool gameplayEnabled);
    const RailTitleGameplayEntryFrame& Frame() const { return frame_; }
    float Elapsed() const { return static_cast<float>(elapsed_); }
private:
    double elapsed_ = 0.0;
    bool begun_ = false;
    RailTitleGameplayEntryFrame frame_{};
    std::vector<CourseEventMarker> pendingEvents_;
};

// Submission replay loop. The same sand clock crosses the game/title swap;
// only a fully opaque cover permits resetting the playable world.
class RailTransitionDemo final {
public:
    static constexpr float kCoverDuration = 2.01f;
    static constexpr float kRevealDuration = RailTitleGameplayEntry::kSandRevealDuration;
    void BeginGameplay();
    void Update(float deltaTime, bool startupComplete);
    bool RequestReturn(bool fromResult=false);
    bool NeedsTitleSwap() const;
    void CommitTitleSwap();
    bool Returning() const;
    bool RevealingTitle() const;
    bool ButtonVisible() const;
    float ButtonOpacity() const;
    float Coverage() const;
    float SandAge() const;
    float DustStrength() const;
    float TravelDeltaTime() const { return travelDeltaTime_; }
    static bool HitTest(float x, float y, float width, float height);
private:
    enum class Phase { kTitle, kPlaying, kCovering, kRevealing };
    Phase phase_ = Phase::kTitle;
    bool startupComplete_ = false;
    double playTime_ = 0.0, transitionTime_ = 0.0;
    float travelDeltaTime_ = 0.0f;
};

struct RailSandTransitionAudioFrame final {
    bool start=false, pauseChanged=false, paused=false;
};
class RailSandTransitionAudioClock final {
public:
    RailSandTransitionAudioFrame Update(bool active,float age,bool focused);
    void Reset() { *this=RailSandTransitionAudioClock{}; }
private:
    bool wasActive_=false, started_=false, paused_=false;
    float previousAge_=0.0f;
};

class RailTitleMenu final {
public:
    enum class Action { kNone, kStart, kExit };
    enum class Key { kUp, kDown, kConfirm, kCancel };

    void Reset();
    Action HandlePointer(std::int32_t hitItem, bool activate);
    Action HandleKey(Key key);
    std::int32_t Selection() const { return static_cast<std::int32_t>(selection_); }
    bool ControlsVisible() const { return controlsVisible_; }

private:
    enum class Item { kStart, kControls, kExit };
    Action Activate();

    Item selection_ = Item::kStart;
    bool controlsVisible_ = false;
};

class RailTitleScene final {
public:
    bool Initialize();
    void Update(float deltaTime);
    void Update(float deltaTime, bool enemyAttackEnabled);
    void BeginStart();
    bool Starting() const { return starting_; }
    bool ReadyForGameplay() const { return starting_ && startTime_ >= kStartDuration &&
        StartProgress() >= 1.0f && Blackout() >= 0.999f; }
    float TunnelCameraDepth() const;
    float TunnelShade() const;
    float CurrentSpeed() const { return kSpeed; }
    float CameraFov() const { return 0.70f; }
    float StartProgress() const;
    float MenuOpacity() const;
    float Blackout() const;
    static float SandCoverageAtAge(float age);
    float AmbienceGain() const;
    float RollingGain() const;
    float RailReflectionOpacity() const;
    float RailReflectionDistance() const;
    ge3::Vector2 LightSweep() const;
    float LightSweepIllumination(ge3::Vector3 worldPosition) const;
    static CourseCameraKey DepartureCameraRig();
    RailTitleColors Colors(ge3::Vector4 gameplaySunColor) const;
    float Age() const { return age_; }
    const RailPath& Path() const { return path_; }
    const RailPath& SceneryPath() const { return starting_ ? sceneryPath_ : path_; }
    float SceneryDistance() const { return starting_ ? 400.0f+static_cast<float>(travel_-startTravel_) : state_.distance; }
    const CourseAsset& Scenery() const { return scenery_; }
    const CourseAsset& RenderScenery() const { return starting_ ? renderScenery_ : scenery_; }
    const CourseRailTrackMeshBakeResult& Track() const { return track_.Result(); }
    const RailVehicleRenderFrame& Vehicle() const { return vehicleFrame_; }
    const TwinShieldDronePose& Pursuer() const { return pursuer_; }
    ge3::Vector3 PursuerAimTarget() const { return pursuerAimTarget_; }
    const std::vector<RailTitleShot>& Shots() const { return shots_; }
    const std::vector<RailTitleAttackCue>& AttackCues() const { return attackCues_; }
    uint32_t ShotSequence() const { return shotSequence_; }
    const std::vector<RailTitleDustCloud>& DustClouds() const { return dustClouds_; }
    const RailTitleRailImpact& RailImpact() const { return railImpact_; }
    float RailImpactLight() const;
    float LensLeakAge() const;
    float LensLeakStrength() const;
    // Analytic trajectories stay identical at different frame rates and when paused.
    static RailTitleSandGrain EvaluateSandGrain(const RailTitleDustCloud& cloud, uint32_t index);
    static RailTitleSandGrain EvaluateRailSpark(const RailTitleRailImpact& impact, uint32_t index);
    const RailTitleSandCollapse& SandCollapse() const { return sandCollapse_; }
    static RailTitleSandClod EvaluateSandClod(const RailTitleSandCollapse& collapse, uint32_t index);
    static RailTitleSandGrain EvaluateCollapseGrain(const RailTitleSandCollapse& collapse, uint32_t index);
    static RailTitleCollapsePuff EvaluateCollapsePuff(const RailTitleSandCollapse& collapse, uint32_t index);
    float CollapseDustStrength() const;
    const RailVehicleWheelContactPresentationFrame& Wheels() const { return wheels_.Frame(); }
    ge3::Vector3 CameraPosition() const { return cameraPosition_; }
    ge3::Vector3 CameraTarget() const { return cameraTarget_; }
    float Distance() const { return state_.distance; }
    float LapLength() const { return lapLength_; }
    static constexpr float kSpeed = 12.0f;
    static constexpr float kOrbitDuration = 1.0f;
    static constexpr float kStartDuration = 3.69f;
    static constexpr float kFilmBurnDelay = 0.55f;
    static constexpr float kFilmBurnDuration = 1.20f;
    static constexpr float kFilmBurnTailBegin = 0.72f;
    static constexpr float kFilmBurnTailDuration = 0.08f;
    static constexpr float kDepartureShotTime = 1.02f;
    static constexpr float kDepartureNearMissTime = 1.44f;
    static constexpr float kDepartureImpactTime = 1.62f;
    static constexpr float kDepartureImpactAhead = 18.0f;
    static constexpr float kDepartureShotRadius = 0.65f;
    static constexpr uint32_t kRailImpactSparkCount = 30;
    static constexpr float kReflectionDuration = 0.44f;
    static constexpr float kReflectionDelay = 0.035f;
    static constexpr float kLightSweepDuration = 0.36f;
    static constexpr float kTunnelLead = 18.0f;
    static constexpr float kCollapseBegin = kDepartureImpactTime + 0.06f;
    static constexpr uint32_t kCollapseClodCount = 40;
    static constexpr uint32_t kCollapseGrainsPerClod = 12;
    static constexpr uint32_t kCollapsePuffsPerClod = 4;
    static constexpr uint32_t kCollapseGrainCount = kCollapseClodCount * kCollapseGrainsPerClod;
    static constexpr uint32_t kCollapsePuffCount = kCollapseClodCount * kCollapsePuffsPerClod;
    // Shared 1600 x 900 layout coordinates, including letterboxing.
    static std::int32_t HitTest(float x, float y, float width, float height);
private:
    void UpdateAttack(float deltaTime);
    void UpdateSandCollapse(uint32_t seed);
    ge3::Vector3 DepartureDronePosition(float elapsed) const;
    ge3::Vector3 DepartureImpactTarget() const;
    void PrepareDepartureWallShot();
    float ChaseDistance() const { return 8.0f; }
    RailPath path_;
    RailPath sceneryPath_;
    CourseAsset scenery_;
    CourseAsset renderScenery_;
    RailTitleSandCollapse sandCollapse_{};
    CourseRailTrackMeshBakePipeline track_;
    RailVehicleDefinition definition_ = RailVehicleDefinition::MineCartDefaults();
    RailVehicleRuntimeState state_;
    RailVehicleTrackContactPoseSolver contacts_;
    RailVehicleActor actor_;
    RailVehicleRenderer renderer_;
    RailVehicleRenderFrame vehicleFrame_;
    RailVehicleWheelContactPresentationBridge wheels_;
    double travel_ = 0.0;
    double startTravel_ = 0.0;
    float startDistance_ = 0.0f;
    bool starting_ = false;
    float startTime_ = 0.0f;
    float departureAge_ = 0.0f;
    float age_ = 0.0f;
    float lapStart_ = 0.0f;
    float lapLength_ = 0.0f;
    ge3::Vector3 cameraPosition_{};
    ge3::Vector3 cameraTarget_{};
    TwinShieldDronePose pursuer_{};
    ge3::Vector3 pursuerAimTarget_{};
    std::vector<RailTitleShot> shots_;
    std::vector<RailTitleAttackCue> attackCues_;
    std::vector<RailTitleDustCloud> dustClouds_;
    RailTitleRailImpact railImpact_{};
    bool departureShotFired_ = false;
    ge3::Vector3 departureShotOrigin_{}, departureWallTarget_{}, departureWallNormal_{0,1,0};
    bool departureWallHit_ = false;
    double attackTime_ = 0.0;
    double nextShotTime_ = 1.2;
    uint32_t shotSequence_ = 0;
    std::int32_t burstShot_ = 0;
    float muzzleFlashTime_ = 0.0f;
};
