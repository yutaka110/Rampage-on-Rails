#include "Object3d.hlsli"

// ------------------------------------------------------------
// Material / Light
// ------------------------------------------------------------
struct Material
{
    float32_t4 color;
    int32_t enableLighting;
    float detailNormalPadding;
    float primaryImpactReceiver;
    float32_t4x4 uvTransform;
    float shininess;
    float environmentCoefficient;
    int32_t specularMode;
    float pad_; // Mode 8: gameplay/title exposure ratio; otherwise padding.
    // Modes 10, 27, 28 and cavern assembly: world-to-local columns, including translation.
    float4 caveSurface; // Mode 15: colour/roughness.
    float4 caveResponse; // Mode 15: response.
    float4 railLightingOrigin; // Mode 15: rail origin/distance.
    float3 railLightingAxis; // Cavern assembly: spawn phase, charge, contact phase; mode 15: rail gradient; mode 10: shield attachment.
};

struct DirectionalLight
{
    float4 color; // light color
    float3 direction; // light direction (unit vector)
    float intensity; // brightness
};

struct PointLight
{
    float4 color; // ライトの色
    float3 position; // ライト位置
    float intensity; // 輝度
    float radius; // 影響半径（最大距離）
    float decay; // 減衰の指数（大きいほど急激）
    float2 pad_; // 16byte alignment（重要）
};

struct SpotLight
{
    float4 color;
    float3 position;
    float intensity;
    float3 direction; // スポットが向く方向（ワールド、単位ベクトル）
    float distance; // 最大到達距離
    float decay; // 減衰指数
    float cosAngle; // 内側円錐のcos（例: cos(pi/3)）
    float pad_; // 16byte alignment
};

ConstantBuffer<SpotLight> gSpotLight : register(b4);



ConstantBuffer<Material> gMaterial : register(b0);
ConstantBuffer<DirectionalLight> gDirectionalLight : register(b1);

// ★追加：PointLight は b3（資料どおり）
ConstantBuffer<PointLight> gPointLight : register(b3);

Texture2D<float4> gTexture : register(t0);
TextureCube<float4> gEnvironmentTexture : register(t1);
SamplerState gSampler : register(s0);

// kept for your project (not used here)
Texture2D<float4> gReceivedTex : register(t4);

// motion mask (optional)
Texture2D<float4> motionMaskTex : register(t2);

// ------------------------------------------------------------
// Output
// ------------------------------------------------------------
struct PixelShaderOutput
{
    float4 color : SV_TARGET0;
};

// ------------------------------------------------------------
// Safe normalize (prevents NaN when vector length is near zero)
// ------------------------------------------------------------
static float3 SafeNormalize(float3 v)
{
    float len2 = dot(v, v);
    if (len2 < 1e-8f)
    {
        return float3(0.0f, 0.0f, 1.0f);
    }
    return v * rsqrt(len2);
}

static float EvaluateSpecular(float3 N, float3 L, float3 V, float shininess, int specularMode)
{
    // Authored matte stone/paint: keep diffuse lighting, without washing out
    // fracture marks under the camera-facing spot light. 0/1 retain Phong/Blinn.
    if (specularMode >= 2 && specularMode != 15) return 0.0f;
    float power = max(shininess, 1.0f);
    if (specularMode == 0)
    {
        float3 R = reflect(-L, N);
        return pow(saturate(dot(R, V)), power);
    }

    float3 H = SafeNormalize(L + V);
    return pow(saturate(dot(N, H)), power);
}

#include "TitleLighting.hlsli"
#include "WorldImpact.hlsli"
#include "SunfallLighting.hlsli"
#include "CaveLighting.hlsli"
#include "CrystalOpticalHulls.hlsli"
#include "RailShadowReceiver.hlsli"

// Mode 10 uses the existing normal SRV (t4); alpha carries linear roughness.
// Other models continue to use their existing material modes and shader path.
static float3 DroneNormal(VertexShaderOutput input, float3 sampledNormal)
{
    float3 N = SafeNormalize(input.normal);
    float3 dx = ddx(input.worldPosition), dy = ddy(input.worldPosition);
    float2 ux = ddx(input.texcoord), uy = ddy(input.texcoord);
    float determinant = ux.x*uy.y-ux.y*uy.x;
    if (abs(determinant)<1e-8f) return N;
    float3 T = (dx*uy.y-dy*ux.y)/determinant;
    float3 B = (dy*ux.x-dx*uy.x)/determinant;
    T = SafeNormalize(T-N*dot(N,T));
    float handedness = dot(cross(N,T),B)<0 ? -1.0f : 1.0f;
    B = cross(N,T)*handedness;
    float3 mapped = sampledNormal*2.0f-1.0f;
    return SafeNormalize(T*mapped.x+B*mapped.y+N*mapped.z);
}

static float3 DroneDirect(float3 base, float metal, float rough, float3 N, float3 V, float3 L, float3 radiance)
{
    float nv = max(saturate(dot(N,V)),0.001f), nl = saturate(dot(N,L));
    float3 H = SafeNormalize(V+L);
    float nh = saturate(dot(N,H)), vh = saturate(dot(V,H));
    float a = rough*rough, a2 = a*a;
    float denominator = nh*nh*(a2-1.0f)+1.0f;
    float D = a2/max(3.14159265f*denominator*denominator,0.0001f);
    float k = (rough+1.0f)*(rough+1.0f)*0.125f;
    float G = nv/(nv*(1.0f-k)+k)*nl/(nl*(1.0f-k)+k);
    float3 F = lerp(float3(0.04f,0.04f,0.04f),base,metal);
    F += (1.0f-F)*pow(1.0f-vh,5.0f);
    return ((1.0f-F)*(1.0f-metal)*base/3.14159265f + D*G*F/max(4.0f*nv*max(nl,0.001f),0.001f))*radiance*nl;
}

// Small authored ambient occlusion volumes, not scene raycasts or a screen-space
// outline. Positions are runtime left-handed model coordinates (front is -Z).
static float DroneContactVisibility(float3 worldPosition, float3 shapeN)
{
    if (dot(gMaterial.caveSurface.xyz, gMaterial.caveSurface.xyz) < 1e-8f) return 1.0f;
    float4 p = float4(worldPosition, 1.0f);
    float3 local = float3(dot(p, gMaterial.caveSurface), dot(p, gMaterial.caveResponse),
        dot(p, gMaterial.railLightingOrigin));
    float3 localN = SafeNormalize(float3(
        dot(shapeN, SafeNormalize(gMaterial.caveSurface.xyz)),
        dot(shapeN, SafeNormalize(gMaterial.caveResponse.xyz)),
        dot(shapeN, SafeNormalize(gMaterial.railLightingOrigin.xyz))));
    float side = gMaterial.railLightingAxis.x;
    float attachment = side < -0.5f || (abs(side) < 0.5f && local.x < 0.0f)
        ? gMaterial.railLightingAxis.y : gMaterial.railLightingAxis.z;
    float shade = 0.10f * smoothstep(0.05f, 0.85f, -localN.y);
    if (abs(side) > 0.5f) {
        // The inner thickness and rear mounting pad sit close to the hull.
        float mount = 1.0f - smoothstep(0.22f, 0.58f, abs(local.y + 0.04f));
        float inner = saturate(-side * localN.x);
        float rear = smoothstep(-0.08f, 0.15f, local.z);
        shade += attachment * mount * (0.20f * inner + 0.16f * rear);
    } else {
        float joint = (1.0f - smoothstep(0.12f, 0.34f, abs(abs(local.x) - 0.78f))) *
            (1.0f - smoothstep(0.18f, 0.46f, abs(local.y + 0.10f))) *
            (1.0f - smoothstep(0.22f, 0.48f, abs(local.z)));
        float radius = length(local.xy);
        float recess = smoothstep(0.16f, 0.23f, radius) *
            (1.0f - smoothstep(0.34f, 0.44f, radius)) * smoothstep(0.48f, 0.63f, -local.z);
        shade += 0.23f * joint * attachment + 0.16f * recess;
    }
    return max(0.68f, 1.0f - shade);
}

static float CartSurfaceNoise(float2 p)
{
    float2 cell=floor(p), f=frac(p);
    f=f*f*(3.0f-2.0f*f);
    float4 h=float4(dot(cell,float2(127.1f,311.7f)),
        dot(cell+float2(1,0),float2(127.1f,311.7f)),
        dot(cell+float2(0,1),float2(127.1f,311.7f)),
        dot(cell+float2(1,1),float2(127.1f,311.7f)));
    h=frac(sin(h)*43758.5453f);
    return lerp(lerp(h.x,h.y,f.x),lerp(h.z,h.w,f.x),f.y);
}

static float3 ArmorContactArc(float2 uv,float age,float width,bool blue)
{
    const float delay=blue?.018f:0;
    if(age<delay)return 0;
    age-=delay;
    const float travel=lerp(.42f,2.15f,smoothstep(0,.064f,age));
    const float decay=1-smoothstep(.044f,.18f-delay,age);
    const float phase=floor(age*38.0f);
    float core=0, glow=0;
    [unroll] for(int branch=0;branch<3;++branch) {
        float angle=.37f+2.39996f*branch;
        float2 axis=float2(cos(angle),sin(angle));
        float2 across=float2(-axis.y,axis.x);
        float x=dot(uv,axis), y=dot(uv,across);
        float xCell=max(0,x)*4.8f;
        float cell=floor(xCell);
        // Keep the root fixed. New charge paths form only farther along the plate.
        float bend0=sin(cell*14.7f+branch*7.3f+phase*2.1f)*min(cell,1)*.19f;
        float bend1=sin((cell+1)*14.7f+branch*7.3f+phase*2.1f)*.19f;
        float bend=lerp(bend0,bend1,frac(xCell));
        float limit=travel*(1-.17f*branch);
        float extent=smoothstep(-width,0,x)*(1-smoothstep(limit*.74f,limit,x));
        float split=1-smoothstep(.45f,max(.46f,limit),x);
        float spur=abs(y-bend*.70f-max(0,x-.31f)*.67f);
        float distance=abs(y-bend);
        core=max(core,extent*(1-smoothstep(width*.44f,width*1.15f,distance)));
        glow=max(glow,extent*max(1-smoothstep(width, width*2.75f,distance),
            .59f*smoothstep(.31f,.45f,x)*split*(1-smoothstep(width*.36f,width*1.35f,spur))));
    }
    float root=(1-smoothstep(.075f,.38f,length(uv)))*(1-smoothstep(.012f,.056f,age));
    const float3 coreColor=blue?float3(2.4f,3.9f,7.6f):float3(1.55f,4.2f,2.95f);
    const float3 glowColor=blue?float3(.12f,.84f,3.4f):float3(.12f,1.65f,.68f);
    const float3 rootColor=blue?float3(2.8f,4.1f,6.3f):float3(2.85f,4.7f,3.8f);
    return decay*(coreColor*core+glowColor*glow+rootColor*root);
}

static float3 CombatScorch(float owner,float3 world,float3 normal,inout float3 base,inout float roughness)
{
    float3 emission=0;
    if(owner==0 || titleSubject.w>.5f)return emission;
    float pixelWorld=max(length(ddx(world)),length(ddy(world)));
    [unroll] for(int i=0;i<GE3_COMBAT_MARK_DRAW_CAPACITY;++i) {
        float4 stamp=combatMarkPosition[i], contact=combatMarkNormalAge[i], ink=combatMarkTintRadius[i];
        [branch] if(floor(stamp.w)==owner && ink.w>0) {
            float3 delta=world-stamp.xyz;
            float style=frac(stamp.w);
            const uint effect=uint(style*16.0f)&3u;
            const bool blue=effect==1u || effect==3u;
            if(dot(delta,delta)>(effect!=0u?10.0f:5.0f)*ink.w*ink.w)continue;
            float along=dot(delta,contact.xyz);
            float3 side=normalize(cross(abs(contact.y)>.9f?float3(1,0,0):float3(0,1,0),contact.xyz));
            float3 up=cross(contact.xyz,side);
            float2 uv=float2(dot(delta,side),dot(delta,up))/ink.w;
            if(owner == -1.0f && style == .125f) {
                // A brief coloured reflection on a cover. It leaves no scorch.
                const float radius=length(uv*float2(.89f,1.21f));
                const float face=smoothstep(-.04f,.61f,dot(normal,contact.xyz));
                const float reach=1.0f-smoothstep(.23f,.89f,abs(along)/ink.w);
                const float edge=1.0f-smoothstep(.25f,1.0f,radius);
                const float hot=1.0f-smoothstep(.06f,.52f,radius);
                emission+=ink.rgb*face*reach*edge*(.63f+.37f*hot);
                continue;
            }
            if(owner>0) {
                style-=float(effect)*.0625f;
                if(effect!=0u) {
                    float arcFace=smoothstep(-.07f,.48f,dot(normal,contact.xyz));
                    float arcDepth=1-smoothstep(.33f,1.35f,abs(along)/ink.w);
                    float arcWidth=clamp(pixelWorld*.72f/ink.w,.025f,.17f);
                    if(effect!=3u)emission+=ArmorContactArc(uv,contact.w,arcWidth,blue)*arcFace*arcDepth;
                    if(blue) {
                        const float blueFlash=(1-smoothstep(.006f,.059f,contact.w))*
                            (1-smoothstep(.18f,1.48f,length(uv)));
                        emission+=float3(.20f,1.25f,5.8f)*blueFlash*arcFace*arcDepth;
                    }
                }
                bool deflect=style>.4f && style<.6f;
                bool rupture=style>.6f;
                // Evaluate on the receiver's actual fragments. Depth and facing
                // keep the pulse on the struck side of the opaque geometry.
                float face=smoothstep(.02f,.68f,dot(normal,contact.xyz));
                float slab=1-smoothstep(.65f,1.85f,abs(along)/ink.w);
                float grain=CartSurfaceNoise(uv*7.0f+9.0f);
                float r=length(uv*(deflect?float2(.90f,1.65f):float2(.73f,.88f)));
                r+=(grain-.5f)*.11f;
                float area=(1-smoothstep(.43f,1.22f,r))*slab*face;
                float age=contact.w;
                float wake=1-smoothstep(deflect?.021f:.046f,deflect?.091f:.154f,age);
                float spread=.23f+min(age,.16f)*(deflect?7.2f:5.2f);
                float front=1-smoothstep(.075f,.22f,abs(r-spread));
                float core=1-smoothstep(.09f,deflect?.48f:.59f,r);
                emission+=ink.rgb*area*wake*(.49f+.47f*front+core*.90f)*(blue?.36f:1.0f);
                emission+=float3(1.0f,.95f,.77f)*area*core*wake*(rupture?.85f:.54f);
                if(!deflect && !rupture && !blue) {
                    // Keep a mint edge on pale paint after tone mapping.
                    float tint=saturate(area*wake*(1.0f-.62f*core));
                    base*=lerp(1.0f,float3(.34f,1.0f,.77f),tint);
                }
                if(!deflect) {
                    float scar=area*(1-smoothstep(.29f,.72f,r))*
                        smoothstep(.065f,.19f,age)*(1-smoothstep(2.20f,3.40f,age));
                    base*=1-scar*(rupture?.77f:.47f);
                    roughness=lerp(roughness,.84f,scar);
                }
                continue;
            }
            float facing=smoothstep(.16f,.68f,dot(normal,contact.xyz));
            float depth=1-smoothstep(ink.w*.48f,ink.w*1.95f,abs(along));
            float jitter=CartSurfaceNoise(uv*6+9);
            float distanceToEdge=length(uv*float2(.86f,1.18f))+(jitter-.5f)*.23f;
            float coverage=(1-smoothstep(.34f,.94f,distanceToEdge))*facing*depth;
            float opacity=1-smoothstep(2.2f,3.4f,contact.w);
            float gouge=(1-smoothstep(.035f,.17f,abs(uv.y+.14f*sin(uv.x*12))))*
                (1-smoothstep(.24f,.65f,abs(uv.x)))*coverage;
            base*=1-opacity*(coverage*.68f+gouge*.18f);
            roughness=lerp(roughness,.85f,coverage*opacity);
            float front=.14f+contact.w*4.4f;
            float edge=1-smoothstep(.05f,.23f,abs(distanceToEdge-front));
            float hot=(1-smoothstep(.035f,.25f,contact.w))*
                (gouge*1.15f+edge*coverage*(.30f+.75f*jitter));
            emission+=ink.rgb*hot;
        }
    }
    return emission;
}

static float3 CaveSubjectLighting(float3 base, float metal, float rough,
    float3 N, float3 shapeN, float3 V, float3 worldPosition, float contactVisibility)
{
    float openingProximity;
    float3 opening = CaveOpeningIrradiance(worldPosition, shapeN, openingProximity);
    // Broad rock bounce is neutral; the same openings as the terrain provide
    // warm directional gradients. Downward faces and running gear stay shaded.
    float hemisphere = lerp(0.38f, 1.0f, saturate(shapeN.y * 0.5f + 0.5f));
    float3 irradiance = float3(0.46f, 0.44f, 0.40f) * hemisphere + opening * 0.62f;
    float3 f0 = lerp(float3(0.04f, 0.04f, 0.04f), base, metal);
    float3 lit = (base * (1.0f - metal) + f0 * 0.75f) * irradiance * contactVisibility;
    lit += DroneDirect(base, metal, rough, N, V, SafeNormalize(-gDirectionalLight.direction),
        gDirectionalLight.color.rgb * gDirectionalLight.intensity * (0.04f + openingProximity * 0.38f));
    float3 reflected = gEnvironmentTexture.SampleLevel(gSampler, reflect(-V, N), rough * 4.0f).rgb;
    lit += reflected * f0 * 0.06f * contactVisibility;
    return lit;
}

static float3 RailWorldEffectSurfaceLighting(float3 base,float metal,float rough,float3 N,float3 V,float3 worldPosition)
{
    float3 lighting=0.0f;
    [unroll] for(int source=0;source<2;++source) {
        float3 L;
        float3 energy=RailBoostRadiance(worldPosition,source,L);
        [branch] if(any(energy>0.0f))
            lighting+=DroneDirect(base,metal,max(rough,0.30f),N,V,L,energy);
        energy=VeilBeamRadiance(worldPosition,source,L);
        [branch] if(any(energy>0.0f))
            lighting+=DroneDirect(base,metal,max(rough,0.30f),N,V,L,energy);
        energy=RailFrictionRadiance(worldPosition,source,L);
        [branch] if(any(energy>0.0f))
            lighting+=DroneDirect(base,metal,max(rough,0.30f),N,V,L,energy);
        energy=RoadBatteryRadiance(worldPosition,source,L);
        [branch] if(any(energy>0.0f))
            lighting+=DroneDirect(base,metal,max(rough,0.30f),N,V,L,energy)+
                (.06f+.14f*base)*energy*saturate(dot(N,L));
    }
    float3 beamDirection;
    float3 bridgeLight=BridgeBeamRadiance(worldPosition,beamDirection);
    [branch] if(any(bridgeLight>0.0f))
        lighting+=DroneDirect(base,metal,max(rough,.30f),N,V,beamDirection,bridgeLight);
    float3 impactDirection;
    float3 impactLight=CombatImpactRadiance(worldPosition,impactDirection);
    if(any(impactLight>0.0f))lighting+=DroneDirect(base,metal,max(rough,.30f),N,V,impactDirection,impactLight);
    return lighting;
}

static float3 RailSurfaceLighting(float3 base, float metal, float rough,
    float3 N, float3 V, float3 worldPosition, float contactVisibility, float caveWeight)
{
    // Evaluate derivatives before the varying cave/sky branch at the exit.
    float3 dx = ddx(N), dy = ddy(N);
    float variance = min(0.25f, 0.5f * (dot(dx, dx) + dot(dy, dy)));
    float filteredRoughness = sqrt(saturate(rough * rough + variance));
    float3 caveLit = 0.0f;
    [branch] if (caveWeight > 0.0f)
        caveLit = CaveSubjectLighting(base, metal, rough, N, N, V, worldPosition, contactVisibility);
    float3 L = SafeNormalize(-gDirectionalLight.direction);
    float3 f0 = lerp(float3(0.04f, 0.04f, 0.04f), base, metal);
    float3 outdoorLit = 0.0f;
    [branch] if (caveWeight < 1.0f) {
        float3 sun = gDirectionalLight.color.rgb * gDirectionalLight.intensity;
        // Integrate the geometric normal variation of distant, subpixel rails
        // into roughness so reflections do not become a continuous white line.
        outdoorLit = DroneDirect(base, metal, filteredRoughness, N, V, L, sun);
        float3 sky = SunfallSkyIrradiance(N, L, gDirectionalLight.color.rgb, gDirectionalLight.intensity);
        float3 reflection = SunfallSkyRadiance(reflect(-V, N), L,
            gDirectionalLight.color.rgb, gDirectionalLight.intensity);
        if (sunfallSky.x < 0.5f) {
            sky = float3(0.35f, 0.35f, 0.33f);
            reflection = gEnvironmentTexture.SampleLevel(gSampler, reflect(-V, N), filteredRoughness * 4.0f).rgb;
        }
        // The albedo, metalness and roughness remain fixed across the exit.
        // Only incident sky/sun energy changes; no legacy additive white gloss.
        outdoorLit += (base * (1.0f - metal) * 0.65f + f0 * 0.45f) * sky * contactVisibility;
        outdoorLit += f0 * lerp(reflection, sky, filteredRoughness * filteredRoughness) *
            (0.18f * (1.0f - filteredRoughness * 0.5f)) * contactVisibility;
    }
    float directFacing = saturate(dot(N, L)) * (1.0f - caveWeight);
    float3 bounceResponse = base * (1.0f - metal) * 0.80f + f0 * 0.28f;
    float3 bounce = RailBounceIrradiance(worldPosition, N, 0.0f) * bounceResponse *
        (contactVisibility * lerp(1.0f, 0.34f, directFacing));
    return lerp(outdoorLit, caveLit, caveWeight) + bounce +
        RailWorldEffectSurfaceLighting(base,metal,filteredRoughness,N,V,worldPosition);
}

static float ApplyWreckSand(float3 world, float3 normal, inout float3 base, inout float metal, inout float roughness)
{
    const float patch = CartSurfaceNoise(world.xz * float2(0.75f, 0.42f) + world.y * 0.56f);
    const float grit = CartSurfaceNoise(world.xz * 7.0f + world.y * 5.0f);
    const float deposit = saturate(normal.y * 0.55f + patch * 0.78f + grit * 0.12f);
    const float sand = smoothstep(0.34f, 0.81f, deposit);
    const float3 sandColor = float3(0.30f, 0.22f, 0.15f) * lerp(0.82f, 1.15f, grit);
    base = lerp(base, sandColor, sand);
    metal = lerp(metal, 0.04f, sand);
    roughness = lerp(roughness, 0.90f, sand);
    return sand;
}

static float FilteredCarrierNoise(float2 uv, float2 frequency, float seed)
{
    float2 position = uv * frequency;
    float2 footprint = fwidth(position);
    float visibility = 1.0f - smoothstep(.32f, .90f, max(footprint.x, footprint.y));
    return (CartSurfaceNoise(position + seed) - .5f) * visibility;
}

static float2 CrystalVein(float3 localPosition, float footprint, float minimumCharge) {
    // A folded cellular field produces branching fractures through the volume.
    float2 q = float2(localPosition.x * 8.8f + localPosition.z * 5.4f,
        localPosition.y * 5.8f - localPosition.z * 3.7f);
    q += .23f * sin(q.yx * 2.23f + localPosition.z * float2(4.3f, -3.1f));
    float2 cell = floor(q);
    float2 cellPosition = frac(q);
    float nearDistance = 8.0f;
    float secondDistance = 8.0f;
    float nearEnergy = 0.0f;
    float secondEnergy = 0.0f;
    [unroll] for (int y = -1; y <= 1; ++y) {
        [unroll] for (int x = -1; x <= 1; ++x) {
            float2 offset = float2(x, y);
            float2 seed = cell + offset;
            float3 hash = frac(float3(seed.xyx) * float3(.1031f, .11369f, .13787f));
            hash += dot(hash, hash.yzx + 19.19f);
            float2 jitter = frac((hash.xx + hash.yz) * hash.zy);
            float2 delta = offset + .16f + .68f * jitter - cellPosition;
            float distanceSquared = dot(delta, delta);
            float energy = frac(jitter.x * 1.67f + jitter.y * 2.37f);
            if (distanceSquared < nearDistance) {
                secondDistance = nearDistance;
                secondEnergy = nearEnergy;
                nearDistance = distanceSquared;
                nearEnergy = energy;
            } else if (distanceSquared < secondDistance) {
                secondDistance = distanceSquared;
                secondEnergy = energy;
            }
        }
    }
    float edge = sqrt(secondDistance) - sqrt(nearDistance);
    // Both sides of a fracture use the same pair, avoiding hard changes across it.
    float charge = smoothstep(minimumCharge, minimumCharge + .44f, nearEnergy + secondEnergy);
    float halo = 1.0f - smoothstep(.02f, .15f + footprint, edge);
    float core = 1.0f - smoothstep(.006f, .037f + footprint, edge);
    return float2(halo, core) * charge * (1.0f - smoothstep(.045f, .27f, footprint));
}

static float3 CavernGunshipMembrane(float3 local, float3 N, float3 V, float phase, float2 terminal, out float armor) {
    const float2 surface = float2(local.x + local.z * .55f, local.y * 1.50f - local.z * .45f);
    const float2 drift = float2(phase * .92f, -phase * .67f);
    const float clouds = CartSurfaceNoise(surface * 3.0f + drift);
    const float wisps = CartSurfaceNoise(surface * 8.0f - drift * 1.9f + 12.1f);
    const float span = abs(local.x);
    const bool shoulder = span > .89f || (span > .68f && local.y > .36f);
    const float2 alongPlate = (float2(span, local.y) - terminal) * float2(.89f, .94f);
    const float travel = min(.30f, length(alongPlate) * .34f + .042f * saturate(local.z + .25f));
    // The arc and the start of each shoulder's dissolve share a contact phase.
    const float arrival = shoulder ? gMaterial.railLightingAxis.z + travel : .126f + min(.20f, span * .27f);
    const float since = phase - arrival;
    const float form = shoulder ? smoothstep(.08f, .30f, phase) : smoothstep(.015f, .15f, phase);
    const float release = smoothstep(0.0f, .115f + wisps * .073f, since);
    armor = release;
    const float cover = form * (1.0f - release);
    const float footprint = clamp(length(fwidth(local)) * 1.65f, .027f, .15f);
    const float2 ripple = CrystalVein(local * .56f + float3(-phase * .18f, phase * .23f, .04f), footprint, .38f);
    const float rim = pow(1.0f - saturate(dot(N, V)), 2.4f);
    const float mottling = smoothstep(.18f, .82f, clouds * .78f + wisps * .22f);
    const float blue = (.13f + 1.16f * mottling) * (.60f + .50f * rim);
    const float tornEdge = 4.0f * release * (1.0f - release) * wisps;
    const float decay = 1.0f - smoothstep(.89f, 1.0f, phase);
    return (cover * (blue * float3(.014f, .23f, .84f) +
        (ripple.x * .35f + ripple.y * .38f) * float3(.025f, .51f, 1.37f)) +
        tornEdge * float3(.022f, .34f, 1.13f)) * decay;
}

static bool CavernGunshipAssembling() {
    return gMaterial.railLightingAxis.x >= 1.0f && gMaterial.railLightingAxis.x < 2.0f;
}

static float3 ApplyCavernGunshipAssembly(float3 shaded, float3 worldPosition, float3 N, float3 V, float2 terminal) {
    if (!CavernGunshipAssembling()) return shaded;
    const float4 world = float4(worldPosition, 1.0f);
    const float3 local = float3(dot(world, gMaterial.caveSurface), dot(world, gMaterial.caveResponse),
        dot(world, gMaterial.railLightingOrigin));
    float armor;
    const float3 membrane = CavernGunshipMembrane(local, N, V, gMaterial.railLightingAxis.x - 1.0f, terminal, armor);
    return shaded * lerp(.09f, 1.0f, armor) + membrane;
}

static float3 CrystalLocalDirection(float3 direction) {
    return SafeNormalize(float3(dot(direction, gMaterial.caveSurface.xyz),
        dot(direction, gMaterial.caveResponse.xyz), dot(direction, gMaterial.railLightingOrigin.xyz)));
}

static float CrystalOpticalPath(float3 entry, float3 direction, uint shard, out float3 reflectionGradient) {
    uint2 range = CrystalHullRanges[shard];
    float exitDistance = 1.55f;
    reflectionGradient = 0.0f;
    [loop] for (uint i = range.x; i < range.x + range.y; ++i) {
        float4 plane = CrystalHullPlanes[i];
        float gap = plane.w - dot(plane.xyz, entry);
        // Use the same normal field on both sides of each facet boundary.
        float weight = 1.0f - smoothstep(0.0f, .19f, abs(gap));
        reflectionGradient += plane.xyz * weight;
        float facing = dot(plane.xyz, direction);
        if (facing <= .0001f) continue;
        float distance = (gap + .0001f) / facing;
        exitDistance = min(exitDistance, max(distance, 0.0f));
    }
    return exitDistance;
}

static float3 CrystalLighting(float3 worldPosition, float3 N, float3 V, float2 uv, bool landmark) {
    const float4 position = float4(worldPosition, 1.0f);
    float3 local = float3(dot(position, gMaterial.caveSurface), dot(position, gMaterial.caveResponse),
        dot(position, gMaterial.railLightingOrigin));
    float3 internalRay = CrystalLocalDirection(refract(-V, N, 1.0f / 1.46f));
    float footprint = min(.30f, length(fwidth(local)) * 3.55f);
    float height = saturate(uv.y);
    uint shardCount = landmark ? CrystalLandmarkShardCount : CrystalClusterShardCount;
    uint branch = (uint)clamp(floor(uv.x), 0.0f, float(shardCount - 1));
    uint shard = landmark ? branch + CrystalClusterShardCount : branch;
    // Use the full chord at this pixel so points at equal height can have very different depths.
    float3 reflectionGradient;
    float path = CrystalOpticalPath(local, CrystalLocalDirection(-V), shard, reflectionGradient);
    float thin = 1.0f - smoothstep(.035f, .22f, path);
    float thick = smoothstep(.11f, .52f, path);
    float3 transmission = exp2(-path * float3(5.0f, 3.1f, 1.28f));
    float branchSeed = .5f;
    float wake, root;
    float crest = 0.0f;
    float tip = 0.0f;
    float veinStrength = 1.0f;
    if (landmark) {
        // The landmark mesh encodes a branch number in the integer part of UV.x.
        branchSeed = frac(sin((float(branch) + 4.0f) * 19.823f) * 1523.273f);
        float age = CrystalLandmarkSurgeAge(worldPosition);
        float launchDelay = .09f * branchSeed * smoothstep(.05f, .49f, height);
        float sinceFront = age - (.035f + height * .39f + launchDelay);
        wake = smoothstep(-.043f, .019f, sinceFront) * (1.0f - smoothstep(.069f, .29f, sinceFront));
        crest = smoothstep(-.026f, .019f, sinceFront) * (1.0f - smoothstep(.034f, .109f, sinceFront));
        root = exp2(-height * 9.3f) * smoothstep(-.011f, .092f, age) *
            (1.0f - smoothstep(.13f, .43f, age));
        float tipAge = age - (.43f + .12f * branchSeed);
        float selectedTip = smoothstep(.44f, .72f, branchSeed) * smoothstep(.69f, .98f, height);
        tip = selectedTip * smoothstep(-.035f, .016f, tipAge) * (1.0f - smoothstep(.061f, .20f, tipAge));
    } else {
        // The world-to-local Y row gives the reciprocal of the authored height scale.
        float heightScale = rcp(max(.001f, length(gMaterial.caveResponse.xyz)));
        float size = smoothstep(15.0f, 33.0f, heightScale);
        float flash = CrystalSurgeAt(worldPosition);
        veinStrength = lerp(.78f, .94f, size);
        wake = flash * lerp(.10f, .44f, size) * (1.0f - smoothstep(.61f, 1.0f, height));
        root = exp2(-height * 8.3f) * (.12f + flash * lerp(.28f, .52f, size));
    }

    float3 distortion = sin(local.yzx * float3(13.1f, 11.7f, 8.4f) + branchSeed * 5.1f);
    // Trace two depths along the refracted view. Sparse coarse fractures carry
    // the brightest light. The denser fracture field sits deeper in the blue.
    float3 mainPoint = local + internalRay * min(path * .47f, .28f);
    float3 finePoint = local + internalRay * min(path * .82f, .43f);
    float2 mainVein = CrystalVein(mainPoint * float3(.54f, .46f, .57f) + distortion * .045f,
        footprint * .55f, 1.02f);
    float2 fineVein = CrystalVein(finePoint * 1.12f + float3(.24f, .17f, -.31f) - distortion * .035f,
        footprint * 1.12f, .28f);
    float density = .5f + .5f * sin(dot(local, float3(10.0f, 8.9f, -12.9f)) + distortion.z * 1.65f);
    float pockets = smoothstep(.12f, .90f, density);
    float3 body = lerp(float3(.010f, .019f, .079f), float3(.030f, .14f, .43f), pockets);
    body *= lerp(1.0f, float3(.49f, .65f, .84f), thick);
    float3 mainLight = mainVein.x * float3(.075f, .39f, 1.14f) + mainVein.y * float3(.47f, 1.56f, 3.45f);
    float3 fineLight = fineVein.x * float3(.016f, .095f, .45f) + fineVein.y * float3(.026f, .16f, .68f);
    float3 mainTransmission = lerp(float3(1.0f, 1.0f, 1.0f), float3(.38f, .60f, .88f), thick);
    float3 interior = body + veinStrength * (mainLight * mainTransmission + fineLight * transmission);
    interior += wake * (mainVein.x * float3(.38f, 1.56f, 3.95f) + mainVein.y * float3(2.50f, 5.82f, 9.90f)) *
        mainTransmission;
    float lightLeak = thin * (.17f + .44f * mainVein.x + .20f * fineVein.x + .29f * wake);
    interior += lightLeak * float3(.18f, .62f, 1.13f);
    float junction = smoothstep(.41f, .95f, pockets * .58f + mainVein.x * .64f);
    interior += crest * junction * float3(.91f, 3.15f, 7.25f);
    interior += root * (.20f + .80f * max(mainVein.x, pockets * .57f)) * float3(1.55f, 4.20f, 8.6f);
    interior += tip * (.36f + .64f * mainVein.x) * float3(2.65f, 6.23f, 11.1f);

    // Transform the local gradient by the transpose of the world-to-local
    // basis. Use it only for the moving specular lobes on the polished faces.
    float3 reflectionNormal = reflectionGradient.x * gMaterial.caveSurface.xyz +
        reflectionGradient.y * gMaterial.caveResponse.xyz + reflectionGradient.z * gMaterial.railLightingOrigin.xyz;
    reflectionNormal = dot(reflectionNormal, reflectionNormal) > 1e-8f ? normalize(reflectionNormal) : N;
    float rim = pow(1.0f - saturate(dot(N, V)), 3.9f);
    float reflectionEdge = pow(1.0f - saturate(dot(reflectionNormal, V)), 1.95f);
    float3 reflection = reflect(-V, reflectionNormal);
    float key = pow(saturate(dot(reflection, normalize(float3(-.48f, .52f, -.70f)))), 24.0f);
    float fill = pow(saturate(dot(reflection, normalize(float3(.68f, .43f, .59f)))), 17.0f);
    float3 surface = rim * (.21f + .29f * thin) * float3(.53f, 1.74f, 3.55f) +
        (key * 1.35f + fill * .68f) * (.24f + .76f * reflectionEdge) * float3(.66f, 1.02f, 1.60f);
    float3 impactDirection;
    float3 strike = CombatImpactRadiance(worldPosition, impactDirection) *
        (.11f + .35f * saturate(dot(N, impactDirection)));
    return interior * (1.0f - .26f * rim) + surface + strike;
}

PixelShaderOutput main(VertexShaderOutput input)
{
    PixelShaderOutput output;

    float2 uv = input.texcoord;

    if (gMaterial.specularMode == 19) {
        // Three world-to-panel columns anchor the light to the moving armor.
        float4 world = float4(input.worldPosition, 1.0f);
        float3 local = float3(dot(world, gMaterial.caveSurface), dot(world, gMaterial.caveResponse),
                             dot(world, gMaterial.railLightingOrigin));
        bool veil = gMaterial.railLightingAxis.z > .5f;
        float band = clamp(floor(uv.x / 4.0f), 0.0f, 11.0f);
        float2 paletteUv = veil ? float2((band + .5f) / 12.0f, .5f) : uv;
        float3 base = gTexture.SampleLevel(gSampler, paletteUv, 0).rgb;
        float3 N = SafeNormalize(input.normal);
        float3 V = SafeNormalize(cameraWorldPosition - input.worldPosition);
        float3 front = -SafeNormalize(gMaterial.railLightingOrigin.xyz);
        float facing = saturate(dot(N, front));
        float2 p = local.xy / (veil ? float2(.195f, .178f) : float2(.235f, .132f));
        float grain = CartSurfaceNoise(p * float2(11.0f, 8.0f) + 13.7f);
        bool broken = gMaterial.pad_ < 0.0f;
        float recess = 1.0f - smoothstep(.45f, .84f, length(p) + .13f * (grain - .5f));
        base *= float3(.65f, .76f, .88f);
        if (broken) {
            base = lerp(float3(.24f, .14f, .091f), float3(.014f, .017f, .022f),
                recess) * (.80f + .31f * grain);
        }
        float roughness = broken ? .68f : .48f;
        float3 impact = CombatScorch(gMaterial.primaryImpactReceiver, input.worldPosition, N, base, roughness);
        float3 lit = RailSurfaceLighting(base, .55f, roughness, N, V,
            input.worldPosition, 1.0f, GameplayCaveWeight(input.worldPosition));
        lit += base * (.065f + .12f * facing);

        if (broken) {
            // The sheared rim catches light while the empty middle stays dark.
            float rim = smoothstep(.04f, .34f, recess) * (1.0f - smoothstep(.51f, .86f, recess));
            lit += rim * facing * float3(.24f, .121f, .056f) * lerp(.52f,1.f,grain);
            output.color = float4(lit + impact, gMaterial.color.a);
            return output;
        }
        float curve = .28f * p.x + .40f * (CartSurfaceNoise(float2(p.x * 3.7f, 4.2f)) - .5f);
        float seam = p.y - curve;
        float branch = p.y - (curve - .63f * (p.x + .22f) + .14f * (grain - .5f));
        float end = 1.0f - smoothstep(.49f, .96f, abs(p.x));
        float forkEnd = smoothstep(-.25f, .03f, p.x) * (1.0f - smoothstep(.24f, .65f, p.x));
        float aa = clamp(fwidth(seam) * .5f, .025f, .22f);
        float mainCore = (1.0f - smoothstep(.05f, .12f + aa, abs(seam))) * end;
        float forkCore = (1.0f - smoothstep(.035f, .09f + aa, abs(branch))) * forkEnd;
        float core = max(mainCore, forkCore * .72f) * lerp(.74f, 1.0f, grain);
        float fringe = max((1.0f - smoothstep(.07f, .39f, abs(seam))) * end,
            (1.0f - smoothstep(.06f, .29f, abs(branch))) * forkEnd);
        float spill = (1.0f - smoothstep(.30f, 1.13f, length(p * float2(1.0f, .86f))));
        float exposed = smoothstep(.02f, veil ? .21f : .26f, -local.z) * lerp(.24f, 1.0f, facing);

        float time = gMaterial.railLightingAxis.x;
        float flow = pow(saturate(.5f + .5f * sin(p.x * 4.4f - time * 3.1f)), 3.0f);
        float pulse = .88f + .12f * sin(time * 3.8f);
        float lockFlash = gMaterial.railLightingAxis.y;
        float3 emission = float3(.018f, .17f, .51f) * spill +
                          float3(.024f, .56f, 2.4f) * fringe +
                          float3(.62f, 2.25f, 4.5f) * core * (.77f + .33f * flow);
        lit += exposed * (pulse + .87f * lockFlash) * emission;
        output.color = float4(lit + impact, gMaterial.color.a);
        return output;
    }

    if (gMaterial.specularMode == 18) {
        // Project onto the moving stone's metric axes. Large blocks and
        // chips retain the same grain scale, including through the fall.
        float3 axisX=gMaterial.caveSurface.xyz, axisY=gMaterial.caveResponse.xyz;
        float3 axisZ=SafeNormalize(cross(axisX,axisY));
        float3 N=SafeNormalize(input.normal);
        float3 rel=input.worldPosition-gMaterial.railLightingOrigin.xyz;
        float3 p=float3(dot(rel,axisX),dot(rel,axisY),dot(rel,axisZ));
        float3 localN=float3(dot(N,axisX),dot(N,axisY),dot(N,axisZ));
        bool arch=gMaterial.caveResponse.w>=1;
        if(gMaterial.caveSurface.w>2.5f)p+=float3(8.5f,17,0);
        else if(gMaterial.caveSurface.w>1.5f)p+=float3(0,20,0);
        float3 weights=pow(abs(localN),4);
        weights/=max(dot(weights,float3(1,1,1)),.001f);
        float broad=dot(weights,float3(CartSurfaceNoise(p.yz*.62f+3),CartSurfaceNoise(p.xz*.62f+8),CartSurfaceNoise(p.xy*.62f+13)));
        float3 grains=p+float3(p.z*.23f,p.x*.31f,p.y*.19f);
        float grain=dot(weights,float3(CartSurfaceNoise(grains.yz*5.2f+12),
            CartSurfaceNoise(grains.xz*5.2f+21),CartSurfaceNoise(grains.xy*5.2f+32)));
        float bed=CartSurfaceNoise(float2(p.y*.88f+p.x*.17f,p.z*.22f)+float2(broad*.52f,19));
        float seam=CartSurfaceNoise(float2(p.y*2.35f+p.x*.31f,p.z*.48f)+float2(broad*.84f,27));
        float footprint=length(fwidth(p));
        float vein=smoothstep(.58f,.81f,seam)*smoothstep(.24f,.59f,broad)*
            (1-smoothstep(.10f,.37f,footprint));
        float fineGrain=1-smoothstep(.032f,.15f,footprint);
        float pores=smoothstep(.48f,.77f,grain)*fineGrain;
        float fresh=arch?smoothstep(.58f,.74f,uv.x):gMaterial.caveSurface.w*smoothstep(.43f,.83f,-localN.y);
        float cutRim=fresh*(1-smoothstep(.018f,.15f,uv.y));
        float bedding=p.y+.095f*p.x+.16f*p.z+(broad-.5f)*.68f;
        float coarseLamina=CartSurfaceNoise(float2(p.z*.48f+p.x*.30f,bedding*2.8f)+37.1f);
        float lamina=smoothstep(.57f,.81f,coarseLamina)*(1-smoothstep(.12f,.32f,footprint));
        float splitRelief=lamina*fresh;
        float height=-vein*.026f+(bed-.5f)*.022f+(broad-.5f)*.060f-pores*.005f-splitRelief*.024f;
        float3 dpdx=ddx_fine(input.worldPosition),dpdy=ddy_fine(input.worldPosition);
        float3 u=cross(dpdy,N),v=cross(N,dpdx);
        float determinant=dot(dpdx,u);
        float3 bumped=SafeNormalize(N*max(abs(determinant),.00001f)-
            sign(determinant)*(ddx_fine(height)*u+ddy_fine(height)*v));
        float3 base=gMaterial.color.rgb*(.32f+.33f*broad+.28f*bed-.14f*vein-.045f*pores);
        if(arch) {
            float bands=CartSurfaceNoise(float2(p.x*.105f+p.z*.18f,bedding*1.17f)+27);
            float worn=smoothstep(.22f,.78f,bands);
            base*=lerp(float3(.74f,.78f,.84f),float3(1.16f,1.10f,1.02f),worn);
        }
        float3 exposed=lerp(float3(.42f,.33f,.25f),float3(.68f,.59f,.47f),broad);
        exposed*=.91f+.20f*bed+.16f*(grain-.5f)*fineGrain-.24f*splitRelief;
        base=lerp(base,exposed,fresh*.88f);
        base*=1-.24f*cutRim;
        float3 V=SafeNormalize(cameraWorldPosition-input.worldPosition);
        float contact=1-.22f*cutRim-.17f*splitRelief;
        float3 lit=RailSurfaceLighting(base,0,lerp(.89f,.81f,fresh),bumped,V,input.worldPosition,contact,
            GameplayCaveWeight(input.worldPosition));
        lit=max(lit,base*lerp(.52f,.28f,sunfallSky.w));
        float3 hit=gMaterial.railLightingAxis-input.worldPosition;
        float distanceToHit=length(hit);
        if(arch && gMaterial.caveResponse.w>1.001f) {
            float x=dot(hit,axisX), y=-dot(hit,axisY),z=dot(hit,axisZ);
            float reach=gMaterial.caveResponse.w-1;
            float split=abs(y+x*.26f+.13f*sin(x*7.9f)+.053f*sin(x*21.0f));
            float mask=(1-smoothstep(.035f,.10f,split))*(1-smoothstep(.5f,1.0f,abs(z)));
            mask*=smoothstep(-.22f,0,x)*(1-smoothstep(reach*3.1f-.13f,reach*3.1f+.08f,x));
            lit*=1-mask*.77f;
        }
        float falloff=1-smoothstep(.8f,17.0f,distanceToHit);
        float facing=saturate(dot(bumped,hit/max(distanceToHit,.05f))*.7f+.32f);
        lit+=gMaterial.railLightingOrigin.w*falloff*falloff*facing*float3(3.9f,.96f,1.21f)*(.44f+base);
        if(titleSubject.w>.5f)lit=TitleAtmosphere(lit*TitleCaveExposure(),input.worldPosition);
        output.color=float4(ApplyWorldScorch(lit,input.worldPosition,N,false),gMaterial.color.a);
        return output;
    }

    if (gMaterial.specularMode == 16) {
        // Carrier weapon UV contract: the integer band selects paint, steel,
        // ceramic or rubber; the fractional face coordinates move with the
        // actual barrel, so wear never swims during rotation or recoil.
        int band=clamp((int)floor(uv.x/4.0f),0,11);
        float2 detail=saturate(float2((uv.x-band*4.0f-.125f)/.75f,uv.y));
        float3 base=gTexture.SampleLevel(gSampler,float2((band+.5f)/12.0f,.5f),0).rgb*gMaterial.color.rgb;
        const float roughness[12]={.72f,.58f,.36f,.88f,.70f,.48f,.83f,.48f,.28f,.79f,.94f,.70f};
        const float metalness[12]={.08f,.15f,.90f,0,.06f,.80f,.25f,.75f,1,.06f,0,.05f};
        float rough=roughness[band]+gMaterial.shininess;
        float metal=metalness[band]*saturate(gMaterial.environmentCoefficient);
        const bool assembling = CavernGunshipAssembling();
        float hull=assembling ? 0.0f : saturate(gMaterial.caveSurface.z);
        float grain=FilteredCarrierNoise(detail,float2(8,26),4.2f);
        float broad=FilteredCarrierNoise(detail,float2(3,2),11.7f);
        bool painted=band==0 || band==1 || band==4 || band==9 || band==11;
        float2 edge=min(detail,1.0f-detail);
        float2 edgeWidth=max(fwidth(detail),.002f);
        float2 visibleEdge=(1.0f-smoothstep(.032f,.032f+edgeWidth,edge))*
            (1.0f-smoothstep(.065f,.18f,edgeWidth));
        float wear=max(visibleEdge.x,visibleEdge.y)*
            smoothstep(-.14f,.25f,FilteredCarrierNoise(detail,float2(5,6),8.1f))*(painted?.22f:0);
        base*=1.0f+broad*.12f+grain*lerp(.032f,.018f,hull);
        base=lerp(base,base*.70f+float3(.14f,.16f,.17f),wear);
        metal=lerp(metal,.67f,wear);
        rough+=broad*.07f+grain*.024f-wear*.09f;
        if(hull>.5f && band==7) {
            // Broad dull highlights distinguish exposed bevels from paint.
            rough=max(rough,.56f);
            metal=max(metal,.48f);
        }
        if(band==7) {
            // Subdued blue/straw tempering belongs only to hot steel collars.
            float3 temper=lerp(float3(.74f,.80f,1.0f),float3(1.0f,.79f,.56f),detail.y);
            base*=temper;
        }
        rough=clamp(rough,.30f,.95f);
        float3 N=SafeNormalize(input.normal),V=SafeNormalize(cameraWorldPosition-input.worldPosition);
        float3 impactEmission=CombatScorch(gMaterial.primaryImpactReceiver,input.worldPosition,N,base,rough);
        float hullContact=lerp(.92f,lerp(.48f,.94f,smoothstep(-.70f,.60f,N.y)),hull);
        float panelEdge=1-smoothstep(.012f,.075f,min(min(detail.x,1-detail.x),min(detail.y,1-detail.y)));
        hullContact*=1-.15f*panelEdge*hull*(painted?1:0);
        float3 lit=RailSurfaceLighting(base,metal,rough,N,V,input.worldPosition,hullContact,GameplayCaveWeight(input.worldPosition));
        // Retain readable dark steel in shadow without the old orange outline.
        lit=max(lit,base*.16f);
        float counter=saturate(assembling ? gMaterial.railLightingAxis.y : gMaterial.caveSurface.x);
        float rim=pow(1-saturate(abs(dot(N,V))),3);
        lit+=float3(.12f,.075f,.012f)*counter*(.3f+.7f*rim);
        float carrierGrade=saturate(railCanyonGrade.x+railCanyonGrade.y);
        float sideLight=smoothstep(.10f,.78f,1.0f-abs(N.y));
        float keyFacing=saturate(dot(N,SafeNormalize(-gDirectionalLight.direction)));
        // Add a soft lateral sky response to the hull and preserve the dark
        // underside where the bridge's reflected light defines the planes.
        lit*=1.0f-hull*railCanyonGrade.y*keyFacing*.13f;
        lit+=base*float3(.13f,.21f,.29f)*sideLight*(.38f+.62f*rim)*hull*carrierGrade;
        // The existing counter state lights exposed armour edges locally.
        lit+=float3(.21f,.128f,.041f)*counter*carrierGrade*(.14f+.58f*rim);
        lit=lerp(lit,float3(1.4f,1.3f,1.1f),saturate(gMaterial.pad_)*.85f);
        if(titleSubject.w>.5f)lit=TitleAtmosphere(lit*TitleCaveExposure(),input.worldPosition);
        // Mode 16 is opaque. Reserve one alpha value for the near-shadow
        // pass so the carrier can cast onto the deck without self-stippling.
        float sceneAlpha=railCanyonGrade.z>.5f ? kRailShadowCasterOnly : gMaterial.color.a;
        const float3 shaded = ApplyCavernGunshipAssembly(lit + impactEmission, input.worldPosition, N, V, float2(0.0f, 0.0f));
        output.color=float4(shaded,sceneAlpha);return output;
    }

    if(gMaterial.specularMode==21 || gMaterial.specularMode==29 || gMaterial.specularMode==31) {
        const bool cavernGunship = gMaterial.specularMode == 29;
        // UV bands are authored per surface, not sampled from a shared palette.
        // Hard surface bevels and recessed optics stay physical geometry.
        int band=(int)floor(input.texcoord.x/4);
        float2 face=float2(frac(input.texcoord.x),input.texcoord.y);
        float grain=FilteredCarrierNoise(face,float2(33,47),5.1f);
        float broad=FilteredCarrierNoise(face,float2(3,5),1.7f);
        float3 base=float3(.49f,.54f,.57f);
        float metal=.16f,rough=.59f;
        if(band==1){base=float3(.026f,.043f,.063f);metal=.58f;rough=.48f;}
        if(band==2){base=float3(.24f,.28f,.31f);metal=.83f;rough=.37f;}
        if(band==3){base=float3(.13f,.008f,.003f);metal=.20f;rough=.25f;}
        if(band==4){base=float3(.009f,.014f,.020f);metal=.10f;rough=.88f;}
        if(band==5){base=float3(.22f,.038f,.025f);metal=.15f;rough=.64f;}
        if(band==6){base=float3(.07f,.018f,.006f);metal=.40f;rough=.35f;}
        if(band==7){base=float3(.19f,.20f,.20f);metal=.22f;rough=.79f;}
        base*=.92f+.10f*broad+.035f*grain;
        // Restrained edge wear breaks up paint without turning every panel
        // border into a bright outline. Filtered noise remains quiet at range.
        float edge=min(min(face.x-.125f,.875f-face.x),min(face.y-.125f,.875f-face.y));
        float wear=(1-smoothstep(.003f,.018f,edge))*smoothstep(.56f,.78f,grain+.5f);
        if(band==0 || band==5) {
            base=lerp(base,float3(.29f,.32f,.34f),wear*.27f);
            rough=lerp(rough,.42f,wear*.35f);
        }
        if(cavernGunship && (band==0 || band==2 || band==5 || band==7)) {
            base *= float3(.38f, .43f, .51f);
            metal = max(metal, .36f);
        }
        if(cavernGunship && band==0) {
            base *= float3(.52f, .64f, .74f);
            rough = .46f;
            metal = .52f;
        }
        if(cavernGunship && band==5) base = float3(.018f, .066f, .15f);
        float3 N=SafeNormalize(input.normal),V=SafeNormalize(cameraWorldPosition-input.worldPosition);
        if (gMaterial.specularMode == 31) {
            if (band == 3 || band == 6) base *= 0.25f;
            ApplyWreckSand(input.worldPosition, N, base, metal, rough);
            output.color = float4(RailSurfaceLighting(base, metal, rough, N, V, input.worldPosition,
                0.82f, GameplayCaveWeight(input.worldPosition)), 1.0f);
            return output;
        }
        float3 emission=CombatScorch(gMaterial.primaryImpactReceiver,input.worldPosition,N,base,rough);
        float3 lit=RailSurfaceLighting(base,metal,rough,N,V,input.worldPosition,.85f,GameplayCaveWeight(input.worldPosition));
        lit=max(lit,base*.20f);
        float charge=saturate(cavernGunship ? gMaterial.railLightingAxis.y : gMaterial.caveSurface.x);
        if (cavernGunship) {
            const float edgeLight = pow(1.0f - saturate(dot(N, V)), 2.0f);
            lit += base * edgeLight * float3(.08f, .22f, .47f);
            if (band==3) emission += float3(.02f, .12f, .43f) * (.32f + charge * 1.3f);
            if (band==5) emission += float3(.045f, .33f, .75f);
            if (band==6) emission += float3(.052f, .27f, .72f);
        } else {
            if(band==3)emission+=float3(1.85f,.15f,.028f)*(.45f+charge*1.7f);
            if(band==6)emission+=float3(.95f,.19f,.035f);
        }
        lit=lerp(lit,float3(1.35f,1.20f,.96f),saturate(gMaterial.pad_)*.65f);
        const float2 terminal = float2(gMaterial.shininess, gMaterial.environmentCoefficient);
        const float3 shaded = ApplyCavernGunshipAssembly(lit + emission, input.worldPosition, N, V, terminal);
        if(CartSurfaceNoise(input.position.xy*.73f)>gMaterial.color.a)discard;
        output.color=float4(shaded,1);return output;
    }

    if(gMaterial.specularMode==20) {
        // Original dry stone: broad mineral variation, fine pits, matte fresh
        // fracture planes. UVs travel with every independently rotating chunk.
        float2 stoneUv=input.texcoord;
        const float interior=abs(stoneUv.y)>1.5f?1.0f:0.0f;
        stoneUv.y=frac(stoneUv.y);
        const float broad=CartSurfaceNoise(stoneUv*6.3f+4.1f);
        const float grain=CartSurfaceNoise(stoneUv*91.0f+17.0f);
        const float pits=smoothstep(.62f,.84f,CartSurfaceNoise(stoneUv*38.0f));
        const float strata=.5f+.5f*sin(stoneUv.y*37.0f+5.0f*broad);
        float3 base=lerp(float3(.31f,.245f,.17f),float3(.49f,.405f,.30f),interior);
        base*=lerp(.70f,1.24f,broad)*lerp(.88f,1.10f,grain)*(1-.14f*pits)*lerp(.93f,1.04f,strata);
        float3 N=SafeNormalize(input.normal),V=SafeNormalize(cameraWorldPosition-input.worldPosition);
        float3 lit=RailSurfaceLighting(base,0,.91f,N,V,input.worldPosition,.91f,GameplayCaveWeight(input.worldPosition));
        lit=max(lit,base*.22f);
        float hitDistance=length(input.worldPosition-gMaterial.caveSurface.xyz);
        float flash=(1-smoothstep(.10f,.78f,hitDistance))*gMaterial.caveSurface.w;
        lit+=float3(2.6f,1.85f,.94f)*flash;
        // Opaque fragments dissolve as fine coverage instead of transparent stones.
        if(CartSurfaceNoise(input.position.xy*.73f)>gMaterial.color.a)discard;
        output.color=float4(ApplyWorldScorch(lit,input.worldPosition,N,false),1);return output;
    }

    if (gMaterial.specularMode == 27 || gMaterial.specularMode == 28) {
        float3 normal = SafeNormalize(input.normal);
        float3 toEye = SafeNormalize(cameraWorldPosition - input.worldPosition);
        float3 crystal = CrystalLighting(input.worldPosition, normal, toEye, uv, gMaterial.specularMode == 28);
        if (gMaterial.color.b < .42f && gMaterial.color.a > .0f) {
            // The arc contacts the upper facets first. UV.y runs from the root to the tips.
            const float activation = saturate(gMaterial.color.a);
            const float front = activation * 1.30f - .04f;
            const float behindFront = front - (1.0f - saturate(uv.y));
            const float red = smoothstep(0.0f, .17f, behindFront);
            const float band = behindFront - .07f;
            const float crest = exp2(-132.0f * band * band) *
                smoothstep(0.0f, .14f, activation) * (1.0f - smoothstep(.81f, 1.0f, activation));
            const float glow = .28f + max(crystal.r, max(crystal.g, crystal.b)) * .86f;
            crystal = lerp(crystal, gMaterial.color.rgb * (glow * 1.24f + .12f), red);
            crystal += float3(1.88f, .098f, .072f) * crest * (.22f + glow * .80f);
        }
        output.color = float4(crystal, 1.0f);
        return output;
    }

    // Only the forward surfaces of exposed pursuit hardware use the extra U band.
    const bool pursuitWound = gMaterial.specularMode == 17 && uv.x > 1.0f;
    const float2 albedoUv = pursuitWound ? float2(3.5f/9.0f, .5f) : uv;
    float4 texColor = gTexture.Sample(gSampler, albedoUv);
    float4 maskColor = motionMaskTex.Sample(gSampler, uv);

    float3 baseRgb = texColor.rgb * gMaterial.color.rgb;
    float baseA = texColor.a * gMaterial.color.a;
    float caveSurfaceWeight = 0.0f;
    float3 caveSurfaceLit = 0.0f;
    if (gMaterial.specularMode == 15) {
        int profile=(int)gMaterial.caveResponse.w;
        if(profile>0 && gMaterial.enableLighting!=0) {
            float3 N=SafeNormalize(input.normal),V=SafeNormalize(cameraWorldPosition-input.worldPosition);
            float3 base=texColor.rgb*gMaterial.caveSurface.rgb;
            float metal=gMaterial.caveResponse.x,rough=gMaterial.caveSurface.w;
            float contact=gMaterial.caveResponse.y;
            float caveWeight=GameplayCaveWeight(input.worldPosition);
            if(gMaterial.caveResponse.z>.5f) {
                float along=gMaterial.railLightingOrigin.w+dot(input.worldPosition-gMaterial.railLightingOrigin.xyz,gMaterial.railLightingAxis);
                caveWeight=GameplayCaveWeightAtDistance(along);
            }
            if(profile<=3) {
                bool bevel=uv.x>1.5f;
                float2 face=float2(uv.x-(bevel?2:0),uv.y);
                float grain=CartSurfaceNoise(face*float2(8,15)+3.2f);
                float rim=min(min(face.x,1-face.x),min(face.y,1-face.y));
                float wear=(bevel?.88f:1.0f-smoothstep(.012f,.055f,rim))*smoothstep(.36f,.76f,grain);
                float dirt=smoothstep(.38f,.94f,face.y)*smoothstep(.24f,.80f,grain);
                base*=.92f+.15f*grain-.28f*dirt;
                base=lerp(base,float3(.30f,.32f,.33f),wear*(profile==2?.19f:.34f));
                metal=lerp(metal,.78f,wear*.42f);
                rough=saturate(rough+.12f*dirt-.16f*wear);
            } else if(profile<=6) {
                float grain=CartSurfaceNoise(input.worldPosition.xz*float2(.8f,.49f));
                if(profile==4) {
                    float crown=smoothstep(.56f,.87f,N.y);
                    float worn=crown*lerp(.67f,.94f,grain);
                    base=lerp(base*float3(.60f,.51f,.43f),float3(.39f,.43f,.46f),worn);
                    metal=lerp(.22f,.84f,worn);
                    rough=lerp(.83f,.44f,worn);
                } else if(profile==5) {
                    base=lerp(base,base*float3(1.48f,1.07f,.73f),.25f+.54f*grain);
                } else {
                    float tread=1.0f-smoothstep(.38f,.82f,abs(dot(N,gMaterial.railLightingAxis)));
                    base=lerp(base,float3(.25f,.28f,.31f),tread*.43f);
                    rough=lerp(.72f,.49f,tread);
                }
                if(profile!=6)contact*=GameplayWheelContactVisibility(input.worldPosition,N);
            } else {
                float grain=CartSurfaceNoise(input.worldPosition.xz*.18f+input.worldPosition.y*.23f);
                base*=lerp(.83f,1.12f,grain);
                if(profile==7) {
                    int panel=clamp((int)floor(uv.x*7.0f),0,6);
                    metal=panel==2?.68f:panel==3?.24f:.16f;
                    rough=panel==2?.44f:panel==3?.88f:.69f;
                    base*=panel==3?.54f:1.0f;
                }
                if(profile==8)contact*=GameplayWheelContactVisibility(input.worldPosition,N);
            }
            const float3 impactEmission=CombatScorch(profile==1 || profile==3?-1.0f:gMaterial.primaryImpactReceiver,
                input.worldPosition,N,base,rough);
            if(profile<=3) {
                float skyFace=smoothstep(-.50f,.85f,N.y);
                contact*=profile==2?lerp(.55f,.84f,skyFace):lerp(.80f,1.0f,skyFace);
            }
            float3 lit=RailSurfaceLighting(base,metal,rough,N,V,input.worldPosition,contact,caveWeight);
            if(profile<=3) {
                // Broad upper-side reflection reveals bevels and paint planes;
                // the back and running gear keep their lower illumination.
                float3 side=SafeNormalize(cross(float3(0,1,0),V));
                float3 skyKey=SafeNormalize(V*.32f+side*.90f+float3(0,.95f,0));
                lit+=DroneDirect(base,metal,max(rough,.42f),N,V,skyKey,
                    float3(.70f,.88f,1.08f)*lerp(1.0f,.30f,caveWeight))*contact;
            }
            // Subdued support light preserves the difference between sunlit
            // paint, side panels and the shaded running gear.
            float fill=profile<=3?.14f:profile==7?.23f:.22f;
            lit=max(lit,base*fill*contact);
            if(profile==4 || profile==5 || profile==8)lit*=lerp(.69f,1.0f,contact);
            output.color=float4(lit+impactEmission,baseA);
            return output;
        }
        if (gMaterial.caveResponse.z > 0.5f && gMaterial.enableLighting != 0) {
            float along = gMaterial.railLightingOrigin.w + dot(input.worldPosition -
                gMaterial.railLightingOrigin.xyz, gMaterial.railLightingAxis);
            float3 N = SafeNormalize(input.normal);
            float3 V = SafeNormalize(cameraWorldPosition - input.worldPosition);
            output.color = float4(RailSurfaceLighting(texColor.rgb * gMaterial.caveSurface.rgb,
                gMaterial.caveResponse.x, gMaterial.caveSurface.w, N, V, input.worldPosition,
                gMaterial.caveResponse.y, GameplayCaveWeightAtDistance(along)), baseA);
            return output;
        }
        caveSurfaceWeight = GameplayCaveWeight(input.worldPosition);
        [branch] if (caveSurfaceWeight > 0.001f) {
            float3 N = SafeNormalize(input.normal);
            float3 V = SafeNormalize(cameraWorldPosition - input.worldPosition);
            float3 caveBase = texColor.rgb * gMaterial.caveSurface.rgb;
            caveSurfaceLit = CaveSubjectLighting(caveBase, gMaterial.caveResponse.x,
                gMaterial.caveSurface.w, N, N, V, input.worldPosition, gMaterial.caveResponse.y);
            // Deep inside the cave, skip the legacy sun/point/spot rig entirely.
            [branch] if (caveSurfaceWeight >= 0.999f) {
                output.color = float4(caveSurfaceLit+RailWorldEffectSurfaceLighting(caveBase,gMaterial.caveResponse.x,
                    gMaterial.caveSurface.w,N,V,input.worldPosition),baseA);
                return output;
            }
        }
    }

    if (gMaterial.specularMode == 11) {
        float3 core = baseRgb*max(gMaterial.pad_,1.0f);
        if (titleSubject.w > 0.5f) core = TitleAtmosphere(core,input.worldPosition);
        output.color = float4(core,baseA);
        return output;
    }
    if (gMaterial.specularMode == 30) {
        const float3 p = input.worldPosition;
        const float3 shapeN = SafeNormalize(input.normal);
        const float4 surface = gReceivedTex.Sample(gSampler, uv);
        const float3 mappedN = DroneNormal(input, surface.rgb);
        float3 base = baseRgb * float3(0.70f, 0.78f, 0.82f);
        float metal = 0.64f;
        float roughness = clamp(surface.a, 0.31f, 0.67f);
        const float sand = ApplyWreckSand(p, shapeN, base, metal, roughness);
        const float3 N = SafeNormalize(lerp(mappedN, shapeN, sand * 0.75f));
        const float3 V = SafeNormalize(cameraWorldPosition - p);
        const float3 lit = RailSurfaceLighting(base, metal, roughness,
            N, V, p, 0.82f, GameplayCaveWeight(p));
        output.color = float4(lit, baseA);
        return output;
    }
    if (gMaterial.specularMode == 10) {
        float4 surface = gReceivedTex.Sample(gSampler,uv);
        float3 N = DroneNormal(input,surface.rgb);
        float3 V = SafeNormalize(cameraWorldPosition-input.worldPosition);
        float rough = clamp(surface.a,0.30f,0.90f);
        float3 impactEmission=CombatScorch(gMaterial.primaryImpactReceiver,input.worldPosition,SafeNormalize(input.normal),baseRgb,rough);
        float painted = saturate((texColor.r-texColor.b)*4.0f);
        float armour=smoothstep(.045f,.15f,dot(baseRgb,float3(.2126f,.7152f,.0722f)))*(1-painted);
        baseRgb*=lerp(float3(.75f,.86f,.98f),float3(.76f,.91f,1.13f),armour);
        rough=max(rough,lerp(.50f,.60f,armour));
        float metal = lerp(saturate(gMaterial.environmentCoefficient),0.10f,saturate(painted+armour*.72f));
        float caveAmount = GameplayCaveWeight(input.worldPosition);
        float3 lit = 0.0f;
        [branch] if (caveAmount < 0.999f) {
            lit = DroneDirect(baseRgb,metal,rough,N,V,SafeNormalize(-gDirectionalLight.direction),
                gDirectionalLight.color.rgb*gDirectionalLight.intensity);
            float3 toPoint = gPointLight.position-input.worldPosition;
            float pointAtten = pow(saturate(1.0f-length(toPoint)/max(gPointLight.radius,0.001f)),gPointLight.decay);
            lit += DroneDirect(baseRgb,metal,rough,N,V,SafeNormalize(toPoint),gPointLight.color.rgb*gPointLight.intensity*pointAtten);
            float3 toSpot = gSpotLight.position-input.worldPosition;
            float spotAtten = pow(saturate(1.0f-length(toSpot)/max(gSpotLight.distance,0.001f)),gSpotLight.decay);
            spotAtten *= saturate((dot(-SafeNormalize(toSpot),SafeNormalize(gSpotLight.direction))-gSpotLight.cosAngle)/max(1.0f-gSpotLight.cosAngle,0.0001f));
            lit += DroneDirect(baseRgb,metal,rough,N,V,SafeNormalize(toSpot),gSpotLight.color.rgb*gSpotLight.intensity*spotAtten);
            float3 reflected = gEnvironmentTexture.SampleLevel(gSampler,reflect(-V,N),rough*4.0f).rgb;
            float3 f0 = lerp(float3(0.04f,0.04f,0.04f),baseRgb,metal);
            float rim = pow(1.0f-saturate(abs(dot(N,V))),3.0f);
            if (titleSubject.w > 0.5f) {
                lit += reflected*f0*(1.0f-rough*0.55f) + baseRgb*0.38f;
                lit += float3(0.18f,0.20f,0.22f)*rim;
            } else {
                // Cool upper-side key separates the metal from warm cave rock.
                // Keep the mapped GGX response so opposing faces stay distinct.
                float3 right=SafeNormalize(cross(float3(0,1,0),V));
                float3 fill=SafeNormalize(V+right*0.70f+float3(0,0.85f,0));
                lit += DroneDirect(baseRgb,metal,rough,N,V,fill,float3(2.0f,2.5f,3.2f));
                // A broad soft frontal source reveals the sensor housing and shield
                // faces at gameplay distance, rather than lighting only the bevels.
                float3 front=SafeNormalize(V+right*0.20f+float3(0,0.25f,0));
                lit += DroneDirect(baseRgb,metal,max(rough,0.55f),N,V,front,float3(.20f,.26f,.34f));
                float3 bounce=SafeNormalize(V*0.45f-right*0.65f-float3(0,0.40f,0));
                lit += DroneDirect(baseRgb,metal,rough,N,V,bounce,float3(0.90f,0.73f,0.57f));

                // Broad fill and edge reflection use the geometric normal: normal
                // map scratches must not become a noisy glowing outline.
                float3 shapeN=SafeNormalize(input.normal);
                float skyFacing=saturate(shapeN.y*0.5f+0.5f);
                float ambient=lerp(0.085f,0.21f,skyFacing);
                lit += baseRgb*ambient + reflected*f0*(0.55f-rough*0.12f);
                lit += f0*float3(0.18f,0.22f,0.28f)*lerp(0.50f,1.0f,skyFacing);
                float3 edgeLight=SafeNormalize(-V*0.45f+right*0.90f+float3(0,0.70f,0));
                float edge=pow(1.0f-saturate(abs(dot(shapeN,V))),2.8f);
                edge *= smoothstep(-0.20f,0.65f,dot(shapeN,edgeLight));
                lit += float3(.18f,.29f,.44f)*edge*lerp(.65f,1.0f,skyFacing);
            }
        }
        [branch] if (caveAmount > 0.001f) {
            float3 shapeN = SafeNormalize(input.normal);
            float contact = DroneContactVisibility(input.worldPosition, shapeN);
            float3 caveLit = CaveSubjectLighting(baseRgb, metal, rough, N, shapeN, V, input.worldPosition, contact);
            // Preserve the readable ambient floor. A higher, oblique soft key
            // separates bevels/front/side instead of adding a frontal wash.
            float3 right = SafeNormalize(cross(float3(0,1,0), V));
            float3 key = SafeNormalize(V * 0.65f + right * 0.85f + float3(0,1.30f,0));
            caveLit += DroneDirect(baseRgb, metal, max(rough, 0.48f), N, V, key,
                float3(1.65f,2.05f,2.55f) * lerp(0.78f, 1.0f, contact));
            lit = lerp(lit, caveLit, caveAmount);
        }
        float3 impactDirection;
        float3 impactLight=CombatImpactRadiance(input.worldPosition,impactDirection);
        lit+=DroneDirect(baseRgb,metal,rough,N,V,impactDirection,impactLight)+impactEmission;
        lit = lerp(lit,float3(1.4f,1.15f,0.80f),saturate(gMaterial.pad_)*0.85f);
        if (titleSubject.w > 0.5f) lit = TitleAtmosphere(lit,input.worldPosition);
        output.color = float4(lit,baseA);
        return output;
    }

    // The opening gameplay palette anchors the title, while actual surface
    // normals and GGX roughness produce distinct lit and shaded faces.
    if (gMaterial.specularMode == 8 || gMaterial.specularMode == 13) {
        float3 N = SafeNormalize(input.normal);
        float3 L = SafeNormalize(-gDirectionalLight.direction);
        float3 V = SafeNormalize(cameraWorldPosition-input.worldPosition);
        bool wheel = gMaterial.specularMode == 13;
        float3 surfaceBase = wheel ? lerp(baseRgb,float3(0.42f,0.43f,0.44f),0.55f) : baseRgb;
        float rough = clamp(gMaterial.shininess,0.35f,0.85f);
        float metal = saturate(gMaterial.environmentCoefficient);
        if (!wheel) {
            // Object-authored UVs keep weathering attached during suspension
            // and laps. U+2 identifies the actual chamfer strips/corners.
            bool bevel = input.texcoord.x > 1.5f;
            float2 uv = input.texcoord-float2(bevel ? 2.0f : 0.0f,0.0f);
            float mottling = CartSurfaceNoise(uv*float2(7.0f,5.0f)+3.7f);
            float grit = CartSurfaceNoise(uv*float2(46.0f,31.0f));
            float worn = (bevel ? 1.0f : 0.0f)*
                smoothstep(0.63f,0.86f,CartSurfaceNoise(uv*float2(13,7)+11.0f));
            float2 scratchesUV=uv*float2(4.0f,18.0f);
            float scratchLine=abs(frac(scratchesUV.y+CartSurfaceNoise(float2(floor(scratchesUV.x),2.0f))*7.0f)-0.5f);
            float aa=max(fwidth(scratchesUV.y),0.018f);
            float scratches=(1.0f-smoothstep(0.018f,0.018f+aa,scratchLine))*
                smoothstep(0.68f,0.88f,CartSurfaceNoise(scratchesUV*float2(1,0.11f)))*
                (1.0f-smoothstep(0.25f,0.90f,aa));
            float dust=(1.0f-smoothstep(0.55f,1.70f,input.worldPosition.y-titleSubject.y))*
                lerp(0.35f,0.75f,mottling);
            float exposed=saturate(worn*0.28f+scratches*0.12f)*(1.0f-dust*0.45f);
            float gritFilter=1.0f-smoothstep(0.35f,1.0f,max(fwidth(uv.x)*46.0f,fwidth(uv.y)*31.0f));
            surfaceBase *= 0.97f+mottling*0.05f+(grit-0.5f)*0.03f*gritFilter;
            // Chipped paint exposes subdued iron; dusty lower panels are
            // matte, with no emissive outline painted onto the rim.
            surfaceBase=lerp(surfaceBase,float3(0.30f,0.28f,0.25f),exposed);
            surfaceBase=lerp(surfaceBase,surfaceBase*float3(0.84f,0.78f,0.69f),dust*0.50f);
            metal=lerp(metal,0.70f,exposed);
            rough=clamp(rough+(mottling-0.5f)*0.08f+dust*0.13f-exposed*0.16f-(bevel?0.05f:0.0f),0.35f,0.85f);
        }
        float3 paint = DroneDirect(surfaceBase,metal,rough,N,V,L,
            gDirectionalLight.color.rgb*gDirectionalLight.intensity);
        float caveAmount = GameplayCaveWeight(input.worldPosition);
        float openingProximity = 0.0f;
        float3 openingIrradiance = 0.0f;
        [branch] if (caveAmount > 0.001f)
            openingIrradiance = CaveOpeningIrradiance(input.worldPosition, N, openingProximity);
        paint *= lerp(1.0f, 0.08f + openingProximity * 0.60f, caveAmount);
        float hemisphere = lerp(0.48f,1.0f,saturate(N.y*0.5f+0.5f));
        float cavity = wheel ? 0.80f : lerp(0.62f,1.0f,
            smoothstep(0.60f,2.8f,input.worldPosition.y-titleSubject.y));
        float3 skyIrradiance=TitleSkyIrradiance();
        if(sunfallSky.x>0.5f) skyIrradiance=lerp(skyIrradiance,
            SunfallSkyIrradiance(N,L,gDirectionalLight.color.rgb,gDirectionalLight.intensity),sunfallSky.y);
        float3 sky = skyIrradiance*hemisphere*cavity;
        sky = lerp(sky, (float3(0.26f, 0.25f, 0.23f) + openingIrradiance) * hemisphere * cavity, caveAmount);
        float3 f0 = lerp(float3(0.04f,0.04f,0.04f),surfaceBase,metal);
        float3 reflected = gEnvironmentTexture.SampleLevel(gSampler,reflect(-V,N),rough*4.0f).rgb;
        reflected *= lerp(1.0f, 0.18f, caveAmount);
        paint += surfaceBase*sky*0.42f*(1.0f-metal) + f0*(sky*0.24f+reflected*0.16f);
        if(!wheel) paint *= max(gMaterial.pad_,0.0001f);
        paint+=RailWorldEffectSurfaceLighting(surfaceBase,metal,rough,N,V,input.worldPosition);
        if (titleSubject.w > 0.5f) {
            // The menu has an oblique cool softbox, keeping the real teal
            // albedo legible beneath the warm sun without baking highlights.
            float3 heroRight=SafeNormalize(cross(float3(0,1,0),V));
            float3 heroKey=SafeNormalize(V*.65f+heroRight*.72f+float3(0,1.15f,0));
            paint+=DroneDirect(surfaceBase,metal,rough,N,V,heroKey,float3(2.4f,3.25f,3.8f));
            paint+=surfaceBase*float3(.06f,.095f,.13f)*(1-metal);
            paint *= TitleCaveExposure();
            paint += DroneDirect(surfaceBase,metal,rough,N,V,TitleImpactDirection(input.worldPosition),
                TitleImpactRadiance(input.worldPosition));
            float glintRoughness=(!wheel && input.texcoord.x>1.5f) ? 0.24f : rough;
            // Reflected impact light emphasizes metal edges without painting
            // a moving yellow diffuse patch across every body panel.
            paint += DroneDirect(surfaceBase,1.0f,glintRoughness,N,V,TitleSweepDirection(),
                float3(4.2f,2.8f,1.10f)*TitleSweepAmount(input.worldPosition));
            paint = TitleAtmosphere(paint,input.worldPosition);
        }
        output.color = float4(paint,baseA);
        return output;
    }

    // Title-only warm key / cool sky fill. The camera flag isolates this rig
    // from gameplay materials. Landscape/caves use the terrain PBR pipeline.
    if (titleSubject.w > 0.5f && gMaterial.enableLighting != 0 && gMaterial.specularMode != 7) {
        float3 N = SafeNormalize(input.normal);
        float3 L = SafeNormalize(-gDirectionalLight.direction);
        float diffuse = saturate(dot(N,L));
        float3 skyFill = TitleSkyIrradiance()*0.370f*lerp(0.65f,1.0f,saturate(N.y*0.5f+0.5f));
        float3 key = gDirectionalLight.color.rgb*gDirectionalLight.intensity*diffuse*0.82f;
        float contactShadow = gMaterial.specularMode == 12 ? TitleGroundShadow(input.worldPosition,N) : 0.0f;
        skyFill *= 1.0f-contactShadow*0.72f;
        key *= 1.0f-contactShadow;
        float3 lit = baseRgb*(skyFill+key);
        if (gMaterial.specularMode != 6) {
            float3 V = SafeNormalize(cameraWorldPosition-input.worldPosition);
            float rim = pow(1.0f-saturate(dot(N,V)),3.0f)*smoothstep(-0.25f,0.65f,dot(N,L));
            float specular = EvaluateSpecular(N,L,V,max(gMaterial.shininess,24.0f),
                gMaterial.specularMode == 12 ? 1 : gMaterial.specularMode);
            lit += gDirectionalLight.color.rgb*(rim*0.10f+specular*0.10f)*(1.0f-contactShadow);
        }
        float sweep=TitleSweepAmount(input.worldPosition);
        lit *= TitleCaveExposure();
        lit += baseRgb*TitleImpactRadiance(input.worldPosition)*
            saturate(dot(N,TitleImpactDirection(input.worldPosition)))*0.32f;
        lit += baseRgb*float3(1.8f,1.15f,0.46f)*sweep*saturate(dot(N,TitleSweepDirection()));
        if(gMaterial.specularMode==12)
            lit += float3(2.0f,1.38f,0.50f)*TitleRailGlint(input.worldPosition,N);
        output.color = float4(TitleAtmosphere(lit,input.worldPosition),baseA);
        return output;
    }

    float3 outRgb = baseRgb;

    if (gMaterial.enableLighting != 0)
    {
        float3 N = SafeNormalize(input.normal);

        // V = pixel -> camera
        float3 V = SafeNormalize(cameraWorldPosition - input.worldPosition);

        //========================================================
        // 1) DirectionalLight 分
        //========================================================
        float3 Ld = SafeNormalize(-gDirectionalLight.direction); // pixel -> light
        float3 dirLightColor = gDirectionalLight.color.rgb * gDirectionalLight.intensity;

        // Diffuse (Half-Lambert)
        float NdotLd = saturate(dot(N, Ld));
        float halfLambertD = pow(NdotLd * 0.5f + 0.5f, 2.0f);

        float3 diffuseD =
            baseRgb *
            dirLightColor *
            halfLambertD;

        float specPowD = EvaluateSpecular(N, Ld, V, gMaterial.shininess, gMaterial.specularMode);

        float3 specularD =
            dirLightColor *
            specPowD;

       //========================================================
// 2) PointLight 分 ★距離減衰あり（逆二乗）
//========================================================
        float3 toPL = gPointLight.position - input.worldPosition;

        float dist = length(toPL);

// 半径が0だと割れちゃうので保険
        float r = max(gPointLight.radius, 0.001f);

// 資料の形：pow(saturate(-dist/r + 1), decay) = pow(saturate(1 - dist/r), decay)
        float factor = pow(saturate(1.0f - dist / r), gPointLight.decay);


// Lp = pixel -> pointLight（入射光方向）
        float3 Lp = SafeNormalize(toPL);

// 色 = pointLight の色 * intensity * 減衰
        float3 pointLightColor = gPointLight.color.rgb * gPointLight.intensity * factor;


// Diffuse (Half-Lambert)
        float NdotLp = saturate(dot(N, Lp));
        float halfLambertP = pow(NdotLp * 0.5f + 0.5f, 2.0f);

        float3 diffuseP =
    baseRgb *
    pointLightColor *
    halfLambertP;

        float specPowP = EvaluateSpecular(N, Lp, V, gMaterial.shininess, gMaterial.specularMode);

        float3 specularP =
    pointLightColor *
    specPowP;

       //========================================================
// 2.5) SpotLight 分（距離減衰 + Falloff）※向き整理版
//========================================================
        float3 toSurface = input.worldPosition - gSpotLight.position; // light -> pixel
        float distS = length(toSurface);

// light->pixel（フォールオフ用）
        float3 Ls_out = SafeNormalize(toSurface);

// pixel->light（拡散・鏡面用）
        float3 Ls = -Ls_out;

// 距離減衰：0で最大、distanceで0
        float maxDist = max(gSpotLight.distance, 0.001f);
        float atten = pow(saturate(1.0f - distS / maxDist), gSpotLight.decay);

// Falloff（角度減衰）
// direction は「スポットが向く方向」（lightから照らす向き）とする
        float3 Sd = SafeNormalize(gSpotLight.direction);
        float cosA = dot(Ls_out, Sd); // 中心軸だと1

// cosAngleが1に近いと分母が0になるので保険
        float denom = max(1.0f - gSpotLight.cosAngle, 1e-4f);
        float falloff = saturate((cosA - gSpotLight.cosAngle) / denom);

// ライト色（距離減衰＋角度減衰込み）
        float3 spotColor = gSpotLight.color.rgb * gSpotLight.intensity * atten * falloff;

// Diffuse（Half-Lambert）
        float NdotLs = saturate(dot(N, Ls));
        float halfLambertS = pow(NdotLs * 0.5f + 0.5f, 2.0f);
        float3 diffuseS = baseRgb * spotColor * halfLambertS;

// Specular（Blinn）
        float specPowS = EvaluateSpecular(N, Ls, V, gMaterial.shininess, gMaterial.specularMode);
        float3 specularS = spotColor * specPowS;



        //========================================================
        // 3) 最終合成：全部足す（資料どおり）
        //========================================================
        outRgb = (diffuseD + specularD) + (diffuseP + specularP) + (diffuseS + specularS);


    }

    if(sunfallSky.x>0.5f && gMaterial.enableLighting!=0 &&
        gMaterial.specularMode!=3 && gMaterial.specularMode!=4 && gMaterial.specularMode!=5) {
        float3 sky=SunfallSkyIrradiance(SafeNormalize(input.normal),SafeNormalize(-gDirectionalLight.direction),
            gDirectionalLight.color.rgb,gDirectionalLight.intensity);
        outRgb+=baseRgb*sky*sunfallSky.y*sunfallSky.z*0.75f;
    }

    if (gMaterial.environmentCoefficient > 0.0f)
    {
        float3 N = SafeNormalize(input.normal);
        float3 cameraToPosition = SafeNormalize(input.worldPosition - cameraWorldPosition);
        float3 reflectedVector = reflect(cameraToPosition, N);
        float3 environmentColor = gEnvironmentTexture.Sample(gSampler, reflectedVector).rgb;
        outRgb += environmentColor * gMaterial.environmentCoefficient;
    }

    // Enemy presentation modes: retain volume in shadow and separate the rim
    // from rock. These modes never alter depth or collision geometry.
    if (gMaterial.specularMode == 3 || gMaterial.specularMode == 4)
    {
        float3 N = SafeNormalize(input.normal);
        float3 V = SafeNormalize(cameraWorldPosition - input.worldPosition);
        float rim = pow(1.0f - saturate(abs(dot(N, V))), 2.5f);
        outRgb = max(outRgb, baseRgb * 0.62f + float3(0.06f, 0.035f, 0.02f));
        outRgb += float3(1.0f, 0.48f, 0.12f) * rim * 0.85f;
        // A confirmed hit flashes even on a dark texture, not just its specular.
        if (gMaterial.specularMode == 4)
            outRgb = lerp(outRgb, float3(1.4f, 1.3f, 1.1f), 0.88f);
    }
    // Small turret muzzle cores use their own light colour, independent of
    // the sphere's texture or scene lighting. The owning attack gates them.
    if (gMaterial.specularMode == 5)
        outRgb = gMaterial.color.rgb * 1.6f;
    if (gMaterial.specularMode == 33) {
        // The white palette swatch belongs to the barricade's upper rail.
        const float upperBand = 1.0f - smoothstep(.026f, .054f, abs(uv.x - .5f));
        const float localX = dot(input.worldPosition - gMaterial.caveSurface.xyz, gMaterial.caveResponse.xyz);
        const float spread = 1.0f - smoothstep(.12f, .75f, abs(localX - gMaterial.caveSurface.w));
        const float reflection = upperBand * spread * gMaterial.caveResponse.w;
        const float3 redLight = outRgb * float3(1.03f,.33f,.30f) + float3(.58f,.015f,.021f);
        outRgb = lerp(outRgb, redLight, reflection * .77f);
    }
    if (gMaterial.specularMode == 15) {
        outRgb = lerp(outRgb, caveSurfaceLit, caveSurfaceWeight);
        outRgb+=RailWorldEffectSurfaceLighting(lerp(baseRgb,texColor.rgb*gMaterial.caveSurface.rgb,caveSurfaceWeight),
            gMaterial.caveResponse.x,gMaterial.caveSurface.w,SafeNormalize(input.normal),
            SafeNormalize(cameraWorldPosition-input.worldPosition),input.worldPosition);
    }
    if (pursuitWound) {
        float2 p = (uv - float2(1.5f,.5f)) * 2.0f;
        float2 shape = float2(p.x + .28f*p.y, p.y - .18f*p.x);
        float grain = CartSurfaceNoise(p*9.0f + 14.0f);
        float broad = CartSurfaceNoise(p*4.0f + 3.0f);
        float boundary = length(shape*float2(1.05f,1.40f)) + .34f*(broad-.5f) + .13f*(grain-.5f);
        float halo = 1.0f - smoothstep(.38f,.98f,boundary);
        float red = (1.0f - smoothstep(.24f,.78f,boundary)) * (.78f+.22f*broad);
        float hot = (1.0f - smoothstep(.08f,.51f,boundary)) * (.61f+.39f*grain);
        // Leave a saturated fringe around the hot centre after bloom and tone mapping.
        float3 emission = float3(2.3f,.016f,.046f)*halo +
                          float3(5.0f,.075f,.17f)*red +
                          float3(6.4f,1.75f,1.30f)*hot;
        outRgb += emission * gMaterial.pad_;
    }
    float impactRoughness=.65f;
    float3 impactBase=1.0f;
    const float3 surfaceHit=CombatScorch(gMaterial.primaryImpactReceiver,input.worldPosition,
        SafeNormalize(input.normal),impactBase,impactRoughness);
    output.color = float4(outRgb*impactBase+surfaceHit, baseA);
    return output;
}
