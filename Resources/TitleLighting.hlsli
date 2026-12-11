#ifndef GE3_TITLE_LIGHTING
#define GE3_TITLE_LIGHTING
#include "CombatMarkConfig.hlsli"

// Shared b2 layout matches CameraForGPU; the first 16 bytes are the camera ABI.
struct RailBouncePatch {
    float4 positionRadius;
    float4 normal;
    float4 radiance;
};

cbuffer Camera : register(b2)
{
    float3 cameraWorldPosition;
    float padCam;
    float4 titleSubject;
    float4 titleForward;
    float4 titleHaze;
    float4 titleWheelContacts[4];
    float4 titleLightSweep; // sheet offset/intensity, rail glint distance/intensity
    float4 titleRailImpact; // fixed world contact and transient radiance
    float4 sunfallSky; // enabled, outdoor blend, sky fill, reserved
    float4 caveOpenings[4]; // world position and diffuse influence radius
    float4 caveRailOrigin; // world position and course distance
    float3 caveRailForward;
    float connectedCavernDetailFade;
    float4 caveRange; // outdoor start, transition length, outdoor strength, enabled
    float4 railBoostLights[2]; // world exhaust source + transient intensity
    float4 veilBeamLights[2]; // muzzle/contact world position + intensity
    float4 veilBeamLightColor; // linear RGB and finite influence radius
    float4 railFrictionLights[2]; // short warm flashes at the wheel contacts
    float4 bridgeBeamStart;
    float4 bridgeBeamEnd;
    float4 batteryFootContacts[2];
    float4 combatMarkPosition[GE3_COMBAT_MARK_DRAW_CAPACITY]; // world position and receiver id (0 means empty)
    float4 combatMarkNormalAge[GE3_COMBAT_MARK_DRAW_CAPACITY];
    float4 combatMarkTintRadius[GE3_COMBAT_MARK_DRAW_CAPACITY];
    float4 combatImpactLight;
    float4 combatImpactTint;
    float4 railBounceControl; // patch count, distance fade, cavern weight, cavern time
    RailBouncePatch railBouncePatches[5];
    float4 railCanyonGrade; // bridge blend, carrier arena blend, near-shadow tagging, outdoor terrain detail blend
    float4 roadBatteryLights[2]; // live shell position and amber light strength
    float4 wreckTrailStart;
    float4 wreckTrailEnd;
}

static float3 RoadBatteryRadiance(float3 worldPosition,int source,out float3 direction)
{
    float4 light=roadBatteryLights[source];
    direction=float3(0,1,0);
    [branch] if(light.w<=0.0f)return 0.0f;
    float3 delta=light.xyz-worldPosition;
    float distanceSquared=dot(delta,delta);
    const float reachSquared=110.25f;
    [branch] if(distanceSquared>=reachSquared)return 0.0f;
    direction=delta*rsqrt(max(distanceSquared,.02f));
    float edge=1.0f-distanceSquared/reachSquared;
    return float3(6.5f,1.94f,.34f)*light.w*edge*edge/(1.0f+distanceSquared*.063f);
}

static float3 CombatImpactRadiance(float3 worldPosition,out float3 direction)
{
    direction=float3(0,1,0);
    if(combatImpactLight.w<=0)return 0;
    float3 delta=combatImpactLight.xyz-worldPosition;
    float d2=dot(delta,delta);
    float edge=saturate(1-d2/max(.01f,combatImpactTint.w*combatImpactTint.w));
    direction=delta*rsqrt(max(d2,.025f));
    return combatImpactTint.rgb*combatImpactLight.w*edge*edge/(1+d2*.19f);
}

static float3 BridgeBeamRadiance(float3 worldPosition, out float3 direction)
{
    direction=float3(0,1,0);
    [branch] if(bridgeBeamStart.w<=0.0f)return 0.0f;
    float3 span=bridgeBeamEnd.xyz-bridgeBeamStart.xyz;
    float3 fromMuzzle=worldPosition-bridgeBeamStart.xyz;
    float along=saturate(dot(fromMuzzle,span)/max(dot(span,span),0.01f));
    float3 delta=span*along-fromMuzzle;
    float distanceSquared=dot(delta,delta);
    float radiusSquared=bridgeBeamEnd.w*bridgeBeamEnd.w;
    [branch] if(distanceSquared>=radiusSquared)return 0.0f;
    direction=delta*rsqrt(max(distanceSquared,0.05f));
    float edge=1.0f-distanceSquared/radiusSquared;
    float head=lerp(.78f,1.32f,smoothstep(.80f,1.0f,along));
    return float3(6.3f,1.24f,.38f)*bridgeBeamStart.w*head*edge*edge/(1.0f+distanceSquared*.012f);
}

static float GroundBatteryContactVisibility(float3 worldPosition)
{
    float visibility=1;
    [unroll] for(int i=0;i<2;++i) {
        float4 foot=batteryFootContacts[i];
        if(foot.w>0) {
            float3 d=worldPosition-foot.xyz;
            float contact=1.0f-smoothstep(.73f,1.75f,length(d.xz)/foot.w);
            contact*=1.0f-smoothstep(.70f,3.0f,abs(d.y));
            visibility=min(visibility,1.0f-.55f*contact);
        }
    }
    return visibility;
}

static float GameplayWheelContactVisibility(float3 worldPosition, float3 normal)
{
    if(titleSubject.w>.5f || normal.y<.20f) return 1.0f;
    float occlusion=0;
    [unroll] for(int i=0;i<4;++i) {
        float3 d=worldPosition-titleWheelContacts[i].xyz;
        float radial=1.0f-smoothstep(.12f,.90f,length(d.xz));
        float height=1.0f-smoothstep(.04f,.34f,abs(d.y));
        occlusion=max(occlusion,titleWheelContacts[i].w*radial*height);
    }
    return 1.0f-.48f*occlusion*smoothstep(.20f,.75f,normal.y);
}

static float3 RailFrictionRadiance(float3 worldPosition, int source, out float3 direction)
{
    float4 light = railFrictionLights[source];
    direction = float3(0,1,0);
    [branch] if (light.w <= 0.0f) return 0.0f;
    float3 delta = light.xyz - worldPosition;
    float distanceSquared = dot(delta, delta);
    [branch] if (distanceSquared >= 5.76f) return 0.0f;
    direction = delta * rsqrt(max(distanceSquared, 0.01f));
    float falloff = 1.0f - distanceSquared / 5.76f;
    return float3(3.40f, 1.55f, 0.44f) * light.w * falloff * falloff / (1.0f + distanceSquared * 1.7f);
}

static float3 VeilBeamRadiance(float3 worldPosition,int source,out float3 direction)
{
    float4 light=veilBeamLights[source];
    direction=float3(0,1,0);
    [branch] if(light.w<=0.0f) return 0.0f;
    float3 delta=light.xyz-worldPosition;
    float distanceSquared=dot(delta,delta);
    float radiusSquared=max(veilBeamLightColor.w*veilBeamLightColor.w,0.01f);
    [branch] if(distanceSquared>=radiusSquared) return 0.0f;
    direction=delta*rsqrt(max(distanceSquared,0.01f));
    float cutoff=saturate(1.0f-distanceSquared/radiusSquared);
    return veilBeamLightColor.rgb*light.w*cutoff*cutoff/(1.0f+distanceSquared*0.035f);
}

// Finite six-unit support avoids washing the cave in blue. Inactive sources
// exit before distance/normal/BRDF work; no scene or terrain queries are needed.
static float3 RailBoostRadiance(float3 worldPosition,int source,out float3 direction)
{
    float4 light=railBoostLights[source];
    direction=float3(0,1,0);
    [branch] if(light.w<=0.0f) return 0.0f;
    float3 delta=light.xyz-worldPosition;
    float distanceSquared=dot(delta,delta);
    [branch] if(distanceSquared>=36.0f) return 0.0f;
    direction=delta*rsqrt(max(distanceSquared,0.01f));
    float cutoff=saturate(1.0f-distanceSquared/36.0f);
    return float3(0.22f,1.60f,3.40f)*light.w*cutoff*cutoff/(1.0f+distanceSquared*0.42f);
}

static float TitleCaveExposure()
{
    return titleSubject.w>0.5f ? lerp(1.0f,0.42f,saturate(titleForward.w)) : 1.0f;
}
static float3 TitleImpactDirection(float3 worldPosition)
{
    float3 delta=titleRailImpact.xyz+float3(0,0.30f,0)-worldPosition;
    return delta/max(length(delta),0.001f);
}
static float3 TitleImpactRadiance(float3 worldPosition)
{
    float3 delta=titleRailImpact.xyz-worldPosition;
    return float3(5.0f,2.4f,0.72f)*titleRailImpact.w/(1.0f+dot(delta,delta)*0.22f);
}

static float3 TitleSweepDirection()
{
    float3 forward = normalize(titleForward.xyz);
    float3 right = float3(forward.z,0,-forward.x);
    return normalize(-right*0.65f-forward*0.35f+float3(0,0.8f,0));
}
static float TitleSweepAmount(float3 worldPosition)
{
    if(titleSubject.w<0.5f || titleLightSweep.y<=0.0f) return 0.0f;
    float3 forward=normalize(titleForward.xyz);
    float3 right=float3(forward.z,0,-forward.x);
    float3 delta=worldPosition-titleSubject.xyz;
    float along=dot(delta,forward);
    float sheet=(dot(delta,right)+0.28f*along-0.80f*delta.y-titleLightSweep.x)/1.4f;
    return titleLightSweep.y*exp(-sheet*sheet)*exp(-along*along/200.0f);
}
static float TitleRailGlint(float3 worldPosition,float3 normal)
{
    if(titleLightSweep.w<=0.0f) return 0.0f;
    float3 forward=normalize(titleForward.xyz);
    float3 right=float3(forward.z,0,-forward.x);
    float3 delta=worldPosition-titleSubject.xyz;
    float lane=abs(dot(delta,right));
    float head=1.0f-smoothstep(0.10f,0.17f,abs(lane-1.9f));
    float along=(dot(delta,forward)-titleLightSweep.z-2.0f)/2.5f;
    return head*smoothstep(0.55f,0.95f,normal.y)*exp(-along*along)*titleLightSweep.w;
}

// Diffuse fill follows the opening course hue without changing its luminance.
// Partial desaturation keeps shaded ground readable and avoids orange shadows.
static float3 TitleSkyIrradiance()
{
    float3 hue = gDirectionalLight.color.rgb;
    hue /= max(dot(hue,float3(0.2126f,0.7152f,0.0722f)),0.001f);
    return lerp(float3(1.0f,1.0f,1.0f),hue,0.55f);
}

static float TitleGroundShadow(float3 worldPosition, float3 normal)
{
    float receiver = smoothstep(0.65f,0.95f,normal.y)*
        (1.0f-smoothstep(0.38f,0.70f,abs(worldPosition.y-titleSubject.y)));
    float2 forward = normalize(titleForward.xz);
    float2 right = float2(forward.y,-forward.x);
    float2 delta = worldPosition.xz-titleSubject.xz;
    float2 footprint = float2(dot(delta,right)/1.85f,dot(delta,forward)/3.25f);
    float contact = exp(-2.0f*dot(footprint,footprint))*0.46f;
    float2 castOffset = gDirectionalLight.direction.xz*(1.7f/max(-gDirectionalLight.direction.y,0.25f));
    float2 castDelta = delta-castOffset;
    float2 castFootprint = float2(dot(castDelta,right)/2.1f,dot(castDelta,forward)/3.3f);
    float cast = (1.0f-smoothstep(0.50f,1.15f,length(castFootprint)))*0.30f;
    float wheelContact = 0.0f;
    [unroll] for (int i=0;i<4;++i) {
        float2 wheelDelta = worldPosition.xz-titleWheelContacts[i].xz;
        float height = abs(worldPosition.y-titleWheelContacts[i].y);
        float softness = lerp(1.0f,1.7f,saturate(height/0.45f));
        float2 wheelFootprint = float2(dot(wheelDelta,right)/0.26f,dot(wheelDelta,forward)/0.44f)/softness;
        float softContact = exp(-dot(wheelFootprint,wheelFootprint))*0.66f;
        float2 coreFootprint = float2(dot(wheelDelta,right)/0.12f,dot(wheelDelta,forward)/0.20f);
        float hardContact = exp(-dot(coreFootprint,coreFootprint))*0.84f*
            (1.0f-smoothstep(0.035f,0.22f,height));
        wheelContact = max(wheelContact,max(softContact,hardContact)*titleWheelContacts[i].w);
    }
    return min(0.86f,max(wheelContact,contact+cast))*receiver;
}

static float3 TitleAtmosphere(float3 color, float3 worldPosition)
{
    float haze = smoothstep(48.0f,260.0f,length(cameraWorldPosition-worldPosition))*0.90f;
    return lerp(color,titleHaze.rgb,haze*(1.0f-titleForward.w*0.80f));
}
#endif
