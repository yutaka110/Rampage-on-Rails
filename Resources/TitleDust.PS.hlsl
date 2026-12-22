// Seeded billows, with dense shaded centres and broken translucent edges.
#include "RailEnergyShield.hlsli"
#include "RailLightningFlight.hlsli"
struct PixelInput {
    float4 position : SV_POSITION;
    float2 texcoord : TEXCOORD0;
    float4 color : COLOR0;
};
float Hash(float2 p) { return frac(sin(dot(p,float2(127.1f,311.7f)))*43758.5453f); }
float Noise(float2 p) {
    float2 cell=floor(p), f=frac(p); f=f*f*(3.0f-2.0f*f);
    return lerp(lerp(Hash(cell),Hash(cell+float2(1,0)),f.x),
        lerp(Hash(cell+float2(0,1)),Hash(cell+float2(1,1)),f.x),f.y);
}
float Fbm(float2 p) {
    return Noise(p)*0.5f+Noise(p*2.07f+7.1f)*0.28f+Noise(p*4.13f+17.3f)*0.15f+Noise(p*8.3f)*0.07f;
}
float BurstHash(float3 p) {
    p = frac(p * float3(.1031f, .1030f, .0973f));
    p += dot(p, p.yzx + 33.33f);
    return frac((p.x + p.y) * p.z);
}
float BurstNoise(float3 p) {
    const float3 cell = floor(p);
    float3 f = frac(p);
    f = f * f * (3.0f - 2.0f * f);
    const float lower = lerp(
        lerp(BurstHash(cell), BurstHash(cell + float3(1, 0, 0)), f.x),
        lerp(BurstHash(cell + float3(0, 1, 0)), BurstHash(cell + float3(1, 1, 0)), f.x), f.y);
    const float upper = lerp(
        lerp(BurstHash(cell + float3(0, 0, 1)), BurstHash(cell + float3(1, 0, 1)), f.x),
        lerp(BurstHash(cell + float3(0, 1, 1)), BurstHash(cell + float3(1, 1, 1)), f.x), f.y);
    return lerp(lower, upper, f.z);
}
// The gap between the two nearest moving cells forms narrow, irregular light lines.
float WaterFilaments(float2 p, float time) {
    const float2 cell = floor(p);
    float first = 8.0f;
    float second = 8.0f;
    [unroll] for (int y = -1; y <= 1; ++y) {
        [unroll] for (int x = -1; x <= 1; ++x) {
            const float2 offset = float2(x, y);
            const float2 id = cell + offset;
            const float2 phase = float2(Hash(id), Hash(id + float2(19.3f, -7.1f)));
            const float2 delta = offset + .5f + .34f * sin(phase * 6.2831853f + time) - frac(p);
            const float dist = dot(delta, delta);
            second = min(second, max(first, dist));
            first = min(first, dist);
        }
    }
    return second - first;
}
float2 WarpWaterLight(float2 p) {
    const float2 current = float2(Noise(p * 1.43f + 4.5f), Noise(p * 1.62f + 16.2f)) - .5f;
    const float2 ripple = float2(Noise(p * 3.84f + 28.8f), Noise(p * 3.36f + 22.7f)) - .5f;
    return p + current * .93f + ripple * .24f;
}
static const float3 kRillSoot = float3(.009f, .0028f, .005f);
static const float3 kRillEmber = float3(6.35f, .31f, .115f);

float4 RillCrystalField(float2 uv, float4 state) {
    const float2 p = uv * 2.0f - 1.0f;
    const float r = length(p);
    const float2 heading = p / max(r, .001f);
    const float t = state.r;
    const float radius = state.g;
    const float fog = Fbm(p * 5.0f + float2(t * .55f, -t * .21f));
    const float edge = r - radius;
    const float aa = clamp(fwidth(r), .005f, .07f);
    const float rim = 1.0f - smoothstep(.008f, .028f + aa, abs(edge));
    const float halo = exp2(-265.0f * edge * edge);
    const float inside = 1.0f - smoothstep(-.03f, 0.0f, edge);
    const float border = 1.0f - smoothstep(.94f, 1.0f, r);
    if (state.b < .5f) {
        const float urgency = smoothstep(.79f, 1.0f, state.a);
        const float pulse = .5f + .5f * sin(t * (5.0f + 2.25f * t));
        const float radialScan = r - radius * frac(t * 1.58f);
        const float scan = exp2(-550.0f * radialScan * radialScan) * inside;
        const float bands = .5f + .5f * sin(dot(p, float2(31.4f, 31.4f)));
        const float fill = (.25f + .09f * bands + .07f * fog) * inside;
        const float3 crimson = lerp(float3(.37f, .012f, .024f), float3(3.35f, .145f, .10f),
            saturate(rim + .44f * scan + .32f * halo));
        return float4(crimson, smoothstep(0.0f, .15f, t) * border * (.62f + .38f * pulse) *
            saturate(fill + .84f * rim + (.36f + .41f * urgency) * halo + .27f * scan));
    }
    const float age = state.b - 1.0f;
    const float behind = max(0.0f, -edge);
    const float2 flow = heading * 13.0f + float2(behind * 24.0f - age * 4.0f, r * 14.0f);
    const float swirl = Fbm(flow + float2(1.76f, 7.41f));
    const float coal = Noise(p * 64.0f + swirl * 1.34f);
    const float2 fragments = heading * lerp(8.0f, 37.0f, radius) * float2(1.05f, .92f);
    const float edgeBreak = Noise(fragments + float2(age * 1.2f, 7.1f));
    // A faint line marks the hit radius beneath the brighter, ragged fragments.
    const float reach = (1.0f - smoothstep(.003f, .008f + min(.020f, aa), abs(edge))) * state.a;
    const float frayedEdge = edge + .044f * edgeBreak + .010f * swirl;
    const float arc = (1.0f - smoothstep(.004f, .019f + min(.019f, aa), abs(frayedEdge))) *
        smoothstep(.34f, .73f, .76f * edgeBreak + .24f * coal) * state.a;
    const float charFade = 1.0f - smoothstep(.25f, 1.32f, age);
    const float2 wakeFlow = fragments + float2(behind * 22.0f - age * 2.9f, behind * -31.0f + age * 1.7f);
    const float gaps = Noise(wakeFlow + swirl * 1.4f);
    const float nearWake = inside * (1.0f - smoothstep(.041f, .14f + .18f * gaps, behind));
    const float billows = smoothstep(.34f, .70f, .57f * gaps + .32f * swirl + .11f * fog);
    const float soot = charFade * (nearWake * 1.19f + inside * .17f * fog) * billows;
    const float embers = inside * charFade * smoothstep(.71f, .93f, coal) * (.13f + .87f * nearWake) * state.a;
    const float heat = saturate(reach * .31f + arc * .83f + embers * 1.18f);
    const float3 glow = lerp(float3(3.7f, .071f, .034f), kRillEmber, heat);
    const float3 color = lerp(kRillSoot * (.72f + .53f * swirl), glow, heat);
    const float alpha = saturate(soot + embers * .71f + reach * .49f + arc * .74f);
    return float4(color, border * alpha);
}

float4 main(PixelInput input, bool frontFace : SV_IsFrontFace) : SV_TARGET0 {
    if (input.texcoord.x >= 3790.0f && input.texcoord.x <= 3791.0f) {
        const float u = input.texcoord.x - 3790.0f;
        const float height = input.texcoord.y;
        const float age = input.color.r;
        const float2 flow = float2(u * lerp(14.0f, 39.0f, saturate(age * 1.6f)) +
            .86f * sin(height * 5.7f - age * 3.8f), height * 4.1f - age * 5.2f);
        const float smoke = Fbm(flow);
        const float grain = Noise(flow * float2(3.8f, 3.1f) + 3.3f);
        const float split = Noise(flow * float2(.91f, .58f) + 8.6f);
        const float plume = height / lerp(.24f, 1.27f, smoothstep(.30f, .69f, .77f * smoke + .23f * split));
        const float tornSmoke = smoothstep(.38f, .72f, .63f * smoke + .31f * split + .06f * grain);
        const float curtain = (1.0f - smoothstep(.32f, 1.0f, plume)) * tornSmoke;
        const float lip = exp2(-height * height * 218.0f) * smoothstep(.46f, .75f, .62f * grain + .38f * smoke);
        const float sparks = (1.0f - smoothstep(.21f, .92f, plume)) * smoothstep(.66f, .89f, grain) * smoke;
        const float span = smoothstep(.0f, .11f, u) * (1.0f - smoothstep(.89f, 1.0f, u));
        const float3 color = lerp(kRillSoot * (.78f + .42f * smoke), kRillEmber * .84f,
            saturate(lip * .86f + sparks * 1.35f));
        return float4(color, saturate(1.22f * curtain + .33f * lip + .47f * sparks) * span * input.color.a);
    }
    if (input.texcoord.x >= 3770.0f && input.texcoord.x <= 3771.0f) {
        const float2 p = float2(input.texcoord.x - 3770.5f, input.texcoord.y - .5f) * 2.0f;
        const float r = length(p);
        const float angle = atan2(p.y, p.x);
        const float age = input.color.r;
        const float locked = input.color.g;
        const float scan = angle + age * lerp(4.8f, .8f, locked);
        const float grain = Noise(float2(angle * 8.0f, age * 13.0f));
        const float edge = r - (.74f + (grain - .5f) * .042f);
        const float aa = clamp(fwidth(r), .014f, .065f);
        const float arcs = smoothstep(-.48f, .12f, cos(scan * 3.0f));
        const float rim = (1.0f - smoothstep(.009f, .024f + aa, abs(edge))) * arcs;
        const float inner = (1.0f - smoothstep(.010f, .029f + aa, abs(r - .59f))) *
            smoothstep(.20f, .70f, cos((angle - age * 1.8f) * 3.0f));
        const float ticks = smoothstep(.93f, .995f, cos(angle * 4.0f)) *
            smoothstep(.77f, .84f, r) * (1.0f - smoothstep(.89f, .96f, r));
        const float veil = exp2(-24.0f * edge * edge) * (.43f + .57f * grain);
        const float glow = exp2(-190.0f * edge * edge) * arcs;
        const float sweep = smoothstep(.0f, .18f, cos(angle - age * 6.4f)) * (1.0f - locked);
        const float hot = saturate(rim + ticks * locked + inner * .35f);
        const float3 color = lerp(float3(.014f, .002f, .006f), float3(3.05f, .085f, .075f), saturate(hot + .38f * glow));
        return float4(color + float3(1.7f, .32f, .19f) * rim * saturate(locked + .44f * sweep),
            saturate(.43f * veil + .25f * glow + hot) * input.color.a);
    }
    if (input.texcoord.x >= 3740.0f && input.texcoord.x <= 3741.0f) {
        return RillCrystalField(float2(input.texcoord.x - 3740.0f, input.texcoord.y), input.color);
    }
    if (input.texcoord.x >= 3730.0f && input.texcoord.x <= 3731.0f) {
        const float x = input.texcoord.x - 3730.0f;
        const float along = fmod(input.texcoord.y, 64.0f);
        const float t = floor(input.texcoord.y / 64.0f) / 30.0f;
        const float irregular = Noise(float2(x * 6.5f, along * 1.6f));
        const float shore = smoothstep(0.0f, .11f, x) * (1.0f - smoothstep(.85f, 1.0f, x + irregular * .07f));
        const float reflection = .5f + .5f * sin(x * 78.0f - along * 3.3f + t * 2.7f + 4.4f * irregular);
        const float streak = smoothstep(.77f, .99f, reflection) * smoothstep(.38f, .79f, irregular);
        const float ripple = .5f + .5f * sin(along * 17.0f + 4.0f * x - t * 6.0f + 1.8f * irregular);
        const float3 color = input.color.rgb * (.46f + .24f * irregular + .11f * ripple + 1.18f * streak);
        return float4(color, input.color.a * shore);
    }
    if (input.texcoord.x >= 3722.0f && input.texcoord.x <= 3723.0f) {
        const float2 uv = float2(input.texcoord.x - 3722.0f, fmod(input.texcoord.y, 2.0f));
        const float age = floor(input.texcoord.y * .5f) / 60.0f;
        const float reach = abs(uv.y * 2.0f - 1.0f);
        const float fade = 1.0f - smoothstep(.28f, 1.0f, reach);
        const float rim = 1.0f - smoothstep(.76f, 1.0f, abs(uv.x * 2.0f - 1.0f));
        const float ripples = .5f + .5f * cos(28.0f * reach - 18.0f * age + 2.4f * uv.x);
        const float caustic = smoothstep(.57f, .93f, ripples) * (.58f + .42f * Noise(uv * float2(7.0f, 20.0f)));
        const float3 color = lerp(input.color.rgb * .82f, float3(.89f, 1.12f, 1.33f), .68f * caustic);
        return float4(color, input.color.a * fade * rim * (.65f + .35f * caustic));
    }
    if (input.texcoord.x >= 3720.0f && input.texcoord.x <= 3721.0f) {
        const float2 uv = float2(input.texcoord.x - 3720.0f, fmod(input.texcoord.y, 2.0f));
        const float time = floor(input.texcoord.y * .5f) / 60.0f;
        const float h = 1.0f - uv.y;
        const float2 stream = float2(uv.x * 9.0f, h * 7.0f - time * 21.0f);
        const float turbulence = Fbm(stream);
        const float bend = .055f * sin(h * 7.0f - time * 9.0f);
        const float side = abs(uv.x - .5f - bend) / (.33f - .14f * h);
        const float edge = 1.0f - smoothstep(.64f, 1.18f, side + (turbulence - .5f) * .59f);
        const float vein = smoothstep(.46f, .81f, Noise(stream * float2(2.8f, .34f)));
        const float foam = smoothstep(.66f, .91f, turbulence + h * .18f);
        const float3 color = lerp(input.color.rgb * .47f, input.color.rgb * 1.32f, max(vein, foam));
        return float4(color, input.color.a * edge * (1.0f - smoothstep(.81f, 1.0f, h)) *
            (.46f + .36f * vein + .18f * foam));
    }
    if (input.texcoord.x >= 3710.0f && input.texcoord.x <= 3711.0f) {
        const float side = abs((input.texcoord.x - 3710.5f) * 2.0f);
        const float core = exp2(-side * side * 27.0f);
        const float halo = (1.0f - smoothstep(.17f, 1.0f, side)) * .25f;
        return float4(input.color.rgb, input.color.a * (core + halo));
    }
    if (input.texcoord.x >= 3711.5f && input.texcoord.x <= 3712.5f) return input.color;
    if (input.texcoord.x >= 3714.0f && input.texcoord.x <= 3715.0f) {
        const float2 p = (float2(input.texcoord.x - 3714.0f, fmod(input.texcoord.y, 2.0f)) - .5f) * 2.0f;
        const float age = floor(input.texcoord.y * .5f) / 60.0f;
        const float radius = length(p);
        const float angle = atan2(-p.y, p.x);
        const float variation = Fbm(p * 5.4f + float2(-age * 1.6f, age * .83f));
        const float arm = sin(angle * 2.0f + radius * 10.8f - age * 3.36f + variation * 1.75f);
        const float stripes = smoothstep(.47f, .94f, .50f + .50f * arm) * smoothstep(.24f, .69f, variation);
        const float outer = 1.0f - smoothstep(.48f, .995f, radius + (.46f - variation) * .32f);
        const float glow = exp2(-radius * radius * 16.0f) * .61f;
        const float spiral = smoothstep(.12f, .29f, radius) * stripes * smoothstep(.30f, .72f, variation) * .72f;
        return float4(input.color.rgb, input.color.a * outer * (glow + spiral));
    }
    // Rail Cavern wave materials share the depth-tested world overlay pass.
    if (input.texcoord.x >= 3690.0f && input.texcoord.x <= 3691.0f) {
        const float2 uv = float2(input.texcoord.x - 3690.0f, fmod(input.texcoord.y, 2.0f));
        const float time = floor(input.texcoord.y * .5f) / 60.0f;
        const float2 flow = uv * float2(14.0f, 5.1f) + float2(time * .43f, -time * 2.15f);
        const float surge = Noise(flow * .71f);
        const float detail = Noise(flow * 3.79f + float2(5.1f, -time * .88f));
        const float gap = WaterFilaments(WarpWaterLight(flow), time * 1.24f);
        const float aa = min(fwidth(gap), .13f);
        const float veins = (1.0f - smoothstep(.014f, .075f + aa, gap)) * smoothstep(.24f, .77f, detail);
        const float2 folds = float2(uv.x * 20.0f + uv.y * 1.7f, time * 3.7f);
        const float curl = Noise(folds);
        const float fold = Noise(folds * 2.63f + float2(uv.y * 8.4f, 3.3f));
        const float lipCenter = 5.0f / 7.0f + (curl - .5f) * .12f;
        const float crest = exp2(-pow((uv.y - lipCenter) / (.043f + .074f * fold), 2.0f));
        const float fingers = exp2(-pow((uv.y - lipCenter + .11f) / .12f, 2.0f)) *
            smoothstep(.48f, .93f, curl * .65f + detail * .35f);
        const float breakup = smoothstep(.34f, .78f, curl * .51f + fold * .22f + detail * .27f);
        const float collapse = input.color.g;
        const float foam = (crest * (.055f + .945f * breakup) + .57f * fingers * veins) *
            input.color.r * (1.0f - collapse * .86f);
        const float light = smoothstep(.06f, .71f, uv.y);
        const float skin = smoothstep(.01f + .12f * detail, .26f + .13f * surge, uv.y) *
            (1.0f - smoothstep(.89f + .06f * fold, 1.0f, uv.y));
        const float edge = smoothstep(0.0f, .049f + .066f * detail, uv.x) *
            (1.0f - smoothstep(.908f + .06f * surge, 1.0f, uv.x));
        const float3 water = lerp(float3(.026f, .075f, .18f), float3(.13f, .37f, .83f), light * surge);
        const float3 reflected = float3(.44f, .82f, 1.47f) * veins * (.29f + .53f * light);
        const float3 sheen = float3(.12f, .32f, .63f) * crest * (.52f + surge);
        const float3 glint = float3(4.2f, 4.86f, 5.62f) * foam * (.29f + .71f * fold);
        const float holes = smoothstep(.44f, .76f, uv.y) * smoothstep(.16f, .74f, detail * .64f + fold * .36f);
        const float torn = 1.0f - collapse * (.22f + .78f * holes);
        const float alpha = skin * edge * torn * (.08f + .20f * surge + .19f * veins + .40f * foam);
        return float4(water + reflected + sheen + glint, input.color.a * alpha);
    }
    if (input.texcoord.x >= 3692.0f && input.texcoord.x <= 3693.0f) {
        const float2 uv = float2(input.texcoord.x - 3692.0f, fmod(input.texcoord.y, 2.0f));
        const float time = floor(input.texcoord.y * .5f) / 60.0f;
        const float2 p = uv * float2(11.0f, 19.0f) + float2(time * .29f, time * 20.0f);
        const float broad = Noise(p * .32f);
        const float gap = WaterFilaments(WarpWaterLight(p + .42f * broad), time * .72f);
        const float breakUp = Noise(p * 2.18f + 3.28f);
        const float filament = (1.0f - smoothstep(.010f, .089f + min(fwidth(gap), .16f), gap)) *
            smoothstep(.21f, .68f, breakUp);
        const float edge = smoothstep(.012f, .23f + .18f * broad, uv.x) *
            (1.0f - smoothstep(.71f + .19f * broad, 1.0f, uv.x));
        const float fade = smoothstep(.16f, .65f, broad) * (1.0f - smoothstep(.32f, 1.0f, uv.y));
        const float alpha = input.color.a * edge * fade * (.25f + .66f * filament);
        return float4(input.color.rgb * (.51f + 1.12f * filament), alpha);
    }
    if (input.texcoord.x >= 3694.0f && input.texcoord.x <= 3695.0f) {
        float2 p = (float2(input.texcoord.x - 3694.0f, fmod(input.texcoord.y, 2.0f)) - .5f) * 2.0f;
        const float variant = floor(input.texcoord.y * .5f);
        const float seed = fmod(variant, 11.0f);
        const bool large = variant >= 11.0f;
        p.x += (.49f - Hash(float2(seed, 7.1f))) * p.y;
        p.x *= lerp(1.0f, 1.42f, smoothstep(-.3f, 1.0f, p.y));
        const float radius = length(p * float2(1.06f, .92f));
        const float coverage = 1.0f - smoothstep(large ? .69f : .26f, .97f, radius);
        const float2 tip = p + float2(.22f, .34f);
        const float glint = exp2(-14.0f * dot(tip, tip));
        if (large) {
            const float lowerEdge = exp2(-pow((radius - .75f) * 8.4f, 2.0f)) * smoothstep(-.12f, .73f, p.y);
            const float3 transmitted = float3(.075f, .20f, .37f) * (.57f + .61f * lowerEdge);
            return float4(transmitted + input.color.rgb * (1.15f * glint + .29f * lowerEdge),
                input.color.a * coverage * (.22f + .72f * glint + .42f * lowerEdge));
        }
        return float4(input.color.rgb * (.77f + 1.21f * glint), input.color.a * coverage * (.71f + .29f * glint));
    }
    if (input.texcoord.x >= 3696.0f && input.texcoord.x <= 3697.0f) {
        const float t = floor(input.texcoord.y * .5f) / 60.0f;
        const float u = input.texcoord.x - 3696.0f;
        const float v = fmod(input.texcoord.y, 2.0f);
        const float pulse = .68f + .32f * sin(6.2831853f * (v - t * 3.0f));
        const float edge = smoothstep(0.0f, .24f, u) * (1.0f - smoothstep(.76f, 1.0f, u));
        return float4(input.color.rgb, input.color.a * pulse * edge);
    }
    if (input.texcoord.x >= 3698.0f && input.texcoord.x <= 3699.0f) {
        const float2 p = (float2(input.texcoord.x - 3698.0f, fmod(input.texcoord.y, 2.0f)) - .5f) * 2.0f;
        const float seed = floor(input.texcoord.y * .5f);
        const float turbulence = Fbm(p * float2(2.7f, 2.2f) + seed * 1.37f);
        const float r = length(p) + (.57f - turbulence) * .53f;
        const float coverage = (1.0f - smoothstep(.19f, .96f, r)) * smoothstep(.17f, .76f, turbulence);
        return float4(input.color.rgb * (.75f + .63f * turbulence), input.color.a * coverage);
    }
    if (input.texcoord.x >= 3700.0f && input.texcoord.x <= 3701.0f) {
        const float2 uv = float2(input.texcoord.x - 3700.0f, fmod(input.texcoord.y, 2.0f));
        const float time = floor(input.texcoord.y * .5f) / 60.0f;
        const float angle = uv.y * 6.2831853f;
        const float2 crossSection = float2(cos(angle), sin(angle));
        const float flow = Noise(float2(uv.x * 14.0f - time * 13.0f, crossSection.x * 2.4f));
        const float light = .5f + .5f * crossSection.y;
        const float reflected = pow(saturate(dot(crossSection, float2(-.39f, .92f))), 8.8f);
        const float backlight = pow(saturate(dot(crossSection, float2(.47f, -.88f))), 6.0f);
        const float glint = reflected * (.17f + .83f * smoothstep(.23f, .78f, flow));
        const float3 transmission = lerp(float3(.031f, .11f, .24f), float3(.24f, .60f, 1.12f), light * (.63f + .37f * flow));
        const float3 specular = float3(2.54f, 3.07f, 3.46f) * glint + float3(.19f, .39f, .65f) * backlight;
        const float endFade = smoothstep(.0f, .18f, uv.x) * (1.0f - smoothstep(.85f, 1.0f, uv.x));
        const float opacity = (frontFace ? .74f : .35f) * (.29f + .28f * light + .34f * glint);
        return float4(transmission + specular, input.color.a * endFade * opacity);
    }
    if (input.texcoord.x >= 3680.0f && input.texcoord.x <= 3681.0f) {
        const float locked = step(1.5f, input.texcoord.y);
        const float2 uv = input.texcoord - float2(3680.0f, 2.0f * locked);
        const float2 edgeInPixels = min(uv, 1.0f - uv) / max(fwidth(uv), 0.0001f);
        const float distanceToEdge = min(edgeInPixels.x, edgeInPixels.y);
        const float width = lerp(1.3f, 2.7f, locked);
        const float border = 1.0f - smoothstep(width - .45f, width + .45f, distanceToEdge);
        const float3 outlineColor = lerp(float3(1.13f, .12f, .13f), float3(1.60f, .22f, .18f), locked);
        return float4(lerp(input.color.rgb, outlineColor, border),
            lerp(input.color.a, lerp(.76f, .98f, locked), border));
    }
    if (input.texcoord.x >= 3670.0f && input.texcoord.x <= 3671.0f) {
        const float2 p = float2(input.texcoord.x - 3670.5f, frac(input.texcoord.y * .5f) - .25f) * float2(2.0f, 4.0f);
        const float r2 = dot(p, p);
        if (r2 >= 1.0f) return 0.0f;
        const float seed = floor(input.texcoord.y * .5f) * 3.73f;
        const float age = input.color.g;
        const float extent = sqrt(1.0f - r2);
        const float heat = input.color.r;
        const bool crimson = input.color.b > .5f;
        const int sampleCount = heat > .18f ? 8 : 5;
        const float stepLength = 2.0f * extent / float(sampleCount);
        const float shift = frac(seed * .18f) - .5f;
        const float3 ignition = float3(shift * .38f - .05f, .25f + shift * .18f, .23f);
        float transmission = 1.0f;
        float3 radiance = 0.0f;
        // Accumulate near-to-far so the cooled front face can shadow the flash inside it.
        [loop] for (int index = 0; index < sampleCount && transmission > .025f; ++index) {
            const float3 samplePosition = float3(p, -extent + (float(index) + .5f) * stepLength);
            const float3 q = samplePosition * 2.8f +
                float3(seed + age * .65f, seed * .31f + age * 1.2f, seed * .57f - age * .43f);
            const float broad = BurstNoise(q);
            const float fine = BurstNoise(q * 2.41f + broad * 1.25f + 7.3f);
            const float field = .68f * broad + .32f * fine;
            const float shape = 1.0f - length(samplePosition) + (field - .51f) * .57f;
            const float density = smoothstep(-.04f, .26f, shape) * smoothstep(.21f, .73f, field);
            const float coverage = 1.0f - exp2(-density * stepLength * 3.55f);
            const float3 toLight = samplePosition - (crimson ? ignition + float3(.0f, -.21f, -.58f) : ignition);
            const float glow = exp2(-dot(toLight, toLight) * 1.72f);
            const float cells = smoothstep(.40f, .76f, .53f * fine + .47f * broad);
            const float hottest = smoothstep(.15f, .60f, glow * cells * heat);
            const float3 embers = crimson ? lerp(float3(2.44f, .055f, .018f), kRillEmber * 2.12f, hottest) :
                lerp(float3(1.18f, .39f, 3.48f), float3(13.0f, 11.5f, 17.0f), hottest);
            const float shade = .55f + .74f * fine + .27f * smoothstep(.08f, .88f, -samplePosition.y);
            const float3 smoke = crimson ? kRillSoot : float3(.019f, .023f, .041f);
            const float3 sampleColor = smoke * shade +
                embers * (heat * glow * (.23f + .77f * cells));
            radiance += transmission * coverage * sampleColor;
            transmission *= 1.0f - coverage;
        }
        const float alpha = 1.0f - transmission;
        return float4(radiance / max(alpha, .001f), input.color.a * alpha);
    }
    if (input.texcoord.x >= 3674.0f && input.texcoord.x <= 3675.0f) {
        const float2 p = float2(input.texcoord.x - 3674.5f, frac(input.texcoord.y * .5f) - .25f) * float2(2.0f, 4.0f);
        const float seed = floor(input.texcoord.y * .5f);
        const float skew = (Hash(float2(seed, 8.1f)) - .5f) * .86f;
        const float sides = max(abs(p.y + p.x * skew) * .88f, abs(p.x - p.y * .44f) * .91f);
        const float cut = max(sides, .70f * abs(p.x + p.y * (.82f + skew) + .09f));
        const float edge = max(.026f, fwidth(cut) * .69f);
        const float alpha = 1.0f - smoothstep(.70f - edge, .70f + edge, cut);
        const float grain = Noise(p * 7.6f + seed * 1.37f);
        const float facet = smoothstep(-.06f, .01f, p.y + p.x * .51f + skew * .49f);
        const float bevel = exp2(-pow((cut - .62f) * 13.0f, 2)) * smoothstep(-.40f, .39f, p.x + p.y);
        const float3 rock = float3(.014f, .016f, .027f) * (.64f + .79f * grain + facet * .83f);
        return float4(rock + input.color.rgb * (facet * .115f + bevel * .61f), input.color.a * alpha);
    }
    if (input.texcoord.x >= 3660.0f && input.texcoord.x <= 3661.0f) {
        const float2 p = float2(input.texcoord.x - 3660.5f, frac(input.texcoord.y * .5f) - .25f) * float2(2.0f, 4.0f);
        const float packed = floor(input.texcoord.y * .5f);
        const float age = fmod(packed, 64.0f) / 18.0f;
        const float seed = floor(packed / 64.0f) * 3.79f;
        const float2 q = p * float2(2.9f, 3.5f) + float2(seed + age * .48f, seed * .63f - age * .84f);
        const float clouds = Fbm(q);
        const float detail = Fbm(q * 2.17f + 9.2f);
        const float density = .72f * clouds + .28f * detail;
        const float r = length(p * float2(1.06f, 1.09f)) + (.51f - density) * .67f;
        const float coverage = (1.0f - smoothstep(.46f, .98f, r)) * smoothstep(.23f, .70f, density) *
            (1.0f - smoothstep(.81f, 1.0f, max(abs(p.x), abs(p.y))));
        const float ionized = (1.0f - smoothstep(.16f, .72f, age)) * smoothstep(.39f, .77f, detail) *
            smoothstep(-.34f, .72f, -p.y);
        const float3 smoke = input.color.rgb * (.62f + .70f * density) +
            float3(.24f, .10f, .72f) * ionized;
        return float4(smoke, input.color.a * coverage);
    }
    if (input.texcoord.x >= 3650.0f && input.texcoord.x <= 3651.0f) {
        const float2 p = float2(input.texcoord.x - 3650.5f, frac(input.texcoord.y * .5f) - .25f) * float2(2.0f, 4.0f);
        const float tick = floor(input.texcoord.y * .5f);
        const float2 q = p * 3.4f + float2(frac(tick * .039f), frac(tick * .061f)) * 7.0f;
        const float broad = Fbm(q);
        const float fine = Fbm(q * 2.25f + 4.37f);
        const float edge = length(p * float2(1.0f, 1.1f)) + (.49f - broad) * .56f;
        const float coverage = (1.0f - smoothstep(.35f, .96f, edge)) *
            smoothstep(.24f, .71f, .68f * broad + .32f * fine);
        const float shade = .68f + .74f * broad + .24f * fine;
        return float4(input.color.rgb * shade, input.color.a * coverage);
    }
    if (input.texcoord.x >= 3600.0f && input.texcoord.x <= 3601.0f) {
        const float2 p = (float2(input.texcoord.x - 3600.0f, input.texcoord.y) - .5f) * 2.0f;
        const float seed = input.color.x;
        const float skew = .33f * sin(seed * 2.71f);
        const float broad = max(abs(p.x + p.y * skew), abs(p.y - p.x * .29f));
        const float cut = max(broad, .69f * abs(p.x + p.y + .18f));
        const float aa = clamp(fwidth(cut) * .63f, .017f, .23f);
        const float coverage = 1.0f - smoothstep(.83f - aa, .83f + aa, cut);
        const float grain = Noise(p * 5.0f + seed * 7.47f);
        const float facet = smoothstep(-.24f, -.18f, p.x + p.y * .61f);
        const float edge = smoothstep(.65f, .82f, cut) * smoothstep(-.63f, .45f, p.y - p.x);
        const float3 shade = lerp(float3(.013f, .023f, .051f), float3(.036f, .089f, .16f),
            facet * (.40f + grain * .60f));
        const float3 glint = float3(.12f, .55f, 1.08f) * edge * input.color.y * (.69f + .31f * input.color.z);
        return float4(shade + glint, coverage * input.color.a * .97f);
    }
    if (input.texcoord.x >= 3500.0f && input.texcoord.x <= 3501.0f) {
        const float2 p = (float2(input.texcoord.x - 3500.0f,input.texcoord.y) - .5f) * 2.0f;
        const float phase = input.color.r;
        float angle;
        const float edge = RailLightningHeadEdge(p,phase,angle);
        const float aa = clamp(fwidth(edge)*.65f,.021f,.095f);
        const float coverage = 1.0f - smoothstep(-aa,aa,edge);
        const float flow = Noise(p * float2(9.5f,6.4f) + float2(-phase*.56f,1.4f));
        const float shoulder = smoothstep(-.31f,.01f,edge);
        const float3 deep = float3(.003f,.008f,.022f);
        const float3 navy = float3(.012f,.031f,.093f);
        const float3 color = lerp(deep,navy,shoulder*.51f+flow*.35f);
        return float4(color,coverage * input.color.a);
    }
    if(input.texcoord.x>=3400.0f && input.texcoord.x<=3401.0f) {
        float2 p=float2((input.texcoord.x-3400.5f)*2.0f,input.texcoord.y*2.0f-1.0f);
        float width=max(.10f,.68f*fwidth(p.x));
        float channel=1.0f-smoothstep(.40f-width,.56f+width,abs(p.x));
        float join=1.0f-smoothstep(.91f,1.0f,abs(p.y));
        return float4(input.color.rgb,channel*join*input.color.a);
    }
    if(input.texcoord.x>=3300.0f && input.texcoord.x<=3301.0f) {
        // Alpha blending gives the charged shell a dark interior against the rock and sky.
        float2 p=float2((input.texcoord.x-3300.5f)*2.0f,frac(input.texcoord.y*.5f)*4.0f-1.0f);
        float r=length(p);
        float aa=min(.14f,fwidth(r)*.65f);
        float coverage=1-smoothstep(.62f-aa,.73f+aa,r);
        float clock=fmod(floor(input.texcoord.y*.5f),64.0f)*(6.2831853f/64.0f);
        float churn=Noise(p*6.0f+float2(cos(clock),sin(clock))*.78f);
        float shoulder=smoothstep(.26f,.69f,r);
        float3 color=input.color.rgb*(.24f+.35f*churn+.63f*shoulder);
        return float4(color,coverage*input.color.a);
    }
    if(input.texcoord.x>=3200.0f && input.texcoord.x<=3201.0f) {
        float2 p=float2((input.texcoord.x-3200.5f)*2,frac(input.texcoord.y*.5f)*4-1);
        float packed=floor(input.texcoord.y*.5f);
        float phase=fmod(packed,32)/31,seed=floor(packed/32)*6.7f;
        float y=.5f-.5f*p.y;
        float2 flow=float2(p.x*4.2f,y*20-phase*6)+seed;
        float turbulence=Fbm(flow),fine=Noise(flow*2.7f+4.5f);
        float center=.10f*sin(y*27.0f+seed)+.14f*(Noise(float2(y*8,phase*2)+seed)-.5f);
        float edge=abs(p.x-center)+.48f*(turbulence-.5f);
        float cover=(1-smoothstep(.22f,.90f,edge))*(1-smoothstep(.76f,1,y));
        float rim=smoothstep(.49f,.83f,turbulence)*fine;
        float3 color=lerp(input.color.rgb,float3(.26f,.032f,.015f),rim*(1-phase)*.72f);
        return float4(color,cover*(.42f+.70f*turbulence)*input.color.a);
    }
    if(input.texcoord.x>=3000 && input.texcoord.x<3002)return RenderRailEnergyShieldBacking(input.texcoord,input.color);
    if(input.texcoord.x>=3100 && input.texcoord.x<=3101) {
        float2 p=float2((input.texcoord.x-3100.5f)*2,input.texcoord.y*2-1);
        float body=max(abs(p.x)-.24f,abs(p.y-.06f)-.76f);
        float pod=max(abs(abs(p.x)-.54f)-.23f,abs(p.y+.11f)-.45f);
        float crossbeam=max(abs(p.x)-.67f,abs(p.y+.09f)-.14f);
        float edge=min(body,min(pod,crossbeam));
        float softness=max(.13f,fwidth(edge));
        return float4(input.color.rgb,input.color.a*(1-smoothstep(-softness,softness,edge)));
    }
    if(input.texcoord.x>=4000.0f) {
        float2 p=float2((input.texcoord.x-4000.5f)*2,input.texcoord.y*2-1);
        float edge=max(abs(p.x)*0.82f+abs(p.y)*0.36f,abs(p.y)*0.94f)+0.12f*(p.x+p.y);
        float facet=step(p.y,p.x*0.45f-0.12f);
        float bevel=exp(-pow(edge-0.78f,2)*150)*0.6f;
        float3 color=input.color.rgb*(0.55f+facet*0.80f)+float3(0.35f,0.29f,0.19f)*bevel;
        return float4(color,(1-smoothstep(0.84f,1.0f,edge))*input.color.a);
    }
    if(input.texcoord.x>=2100.0f && input.texcoord.x<2400.0f) {
        // Weapon-specific solid bodies retain the exact spherical depth and
        // interception silhouette. Saturated edges survive pale hull/sky.
        float mode=floor((input.texcoord.x-2000.0f)/100.0f);
        float baseX=2000.0f+mode*100.0f;
        float2 p=float2((input.texcoord.x-baseX-0.5f)*2,frac(input.texcoord.y*0.5f)*4-1);
        float r=length(p),aa=max(fwidth(r),.008f);
        float packed=floor(input.texcoord.y*.5f);
        float clock=fmod(packed,64)/64*6.2831853f,seed=floor(packed/64)*1.713f;
        float coverage=1-smoothstep(1-aa,1+aa,r);
        if(mode<1.5f) {
            // Stable yellow-white seed with an orange shoulder; no rotating
            // dark channels or large halo obscuring the next rapid round.
            float hot=exp(-dot(p,p)*12);
            float shoulder=exp(-dot(p,p)*3);
            float3 color=input.color.rgb*(.60f+.50f*shoulder);
            color=lerp(color,float3(3.1f,2.65f,1.35f),hot);
            return float4(color,coverage*input.color.a);
        }
        float angle=atan2(p.y,p.x),cracked=step(2.5f,mode);
        float grain=Noise(p*4+float2(cos(clock),sin(clock))+seed);
        float core=exp(-dot(p,p)*lerp(22,12,cracked));
        float band=exp(-pow((r-.81f)/.065f,2));
        float plates=.65f+.35f*smoothstep(.10f,.32f,abs(sin(angle*3+seed)));
        float crack=exp(-pow(p.x+.17f*sin(p.y*7+seed)-.06f,2)*650)*cracked;
        crack*=smoothstep(.2f,.8f,r);
        float pulse=.94f+.06f*sin(clock*2+seed);
        float3 color=input.color.rgb*(.36f+.34f*(1-r)+band*plates*.65f);
        color+=input.color.rgb*grain*.12f;
        color=lerp(color,float3(3.1f,2.65f,3.05f)*pulse,saturate(core+crack*.80f));
        // The damaged shell loses complete bands, exposing bright fissures.
        float gaps=lerp(1,smoothstep(.15f,.55f,sin(angle*3+seed)),cracked);
        color+=input.color.rgb*band*plates*gaps*.35f;
        return float4(color,coverage*input.color.a);
    }
    if(input.texcoord.x>=2400.0f && input.texcoord.x<=2401.0f) {
        float packed=floor(input.texcoord.y*.5f);
        float clock=fmod(packed,64.0f)/64.0f*6.2831853f;
        float seed=floor(packed/64.0f)*2.713f;
        float2 p=float2((input.texcoord.x-2400.5f)*2,frac(input.texcoord.y*.5f)*4-1);
        float2 drift=float2(cos(clock),sin(clock));
        float broad=Noise(p*3.4f+drift*.7f+seed);
        float fine=Noise(p*9.0f-drift*1.1f+seed);
        float r=length(p),angle=atan2(p.y,p.x);
        float shape=r+.12f*sin(angle*5+clock*2+seed)+.13f*(broad-.5f);
        float aa=max(fwidth(shape),.014f);
        float coverage=1-smoothstep(.82f-aa,.94f+aa,shape);
        float seam=p.y+.24f*sin(p.x*5+clock*2)+.30f*(broad-.5f);
        float hot=exp(-seam*seam*19)*(1-smoothstep(.26f,.91f,shape));
        float shell=exp(-pow((shape-.73f)*9,2))*(.45f+.55f*fine);
        float3 plasma=input.color.rgb*(.32f+1.10f*broad+1.3f*shell);
        plasma+=float3(2.15f,.24f,.18f)*hot*(.64f+.36f*fine);
        float pulse=floor(clock*2.55f);
        float arcRadius=.70f+.12f*(Noise(float2(angle*5.0f,pulse+seed))-.5f);
        float arcWidth=max(.021f,fwidth(r)*.72f);
        float arc=exp(-pow((r-arcRadius)/arcWidth,2));
        float breaks=smoothstep(.03f,.62f,sin(angle*3+seed+pulse*.74f));
        plasma+=float3(2.2f,.13f,.12f)*arc*breaks;
        return float4(plasma,coverage*input.color.a);
    }
    if(input.texcoord.x>=2000.0f) {
        // Dense plasma, not a lit plastic sphere. Broad dark channels and a
        // torn hot seam remain visible at the actual 14-20px target size.
        const bool torn = input.texcoord.x >= 2500.0f && input.texcoord.x < 2548.0f;
        const float pieceUv = (input.texcoord.x - 2500.0f) * .5f;
        const float u = torn ? frac(pieceUv) * 2.0f : input.texcoord.x - 2000.0f;
        float2 p=float2(u*2.0f-1.0f,frac(input.texcoord.y*0.5f)*4.0f-1.0f);
        float r=length(p);
        float packed=floor(input.texcoord.y*0.5f);
        float clock=fmod(packed,64.0f)/64.0f*6.2831853f;
        float seed=floor(packed/64.0f)*1.713f;
        float angle=seed*0.7f+0.14f*sin(clock);
        float2 q=float2(p.x*cos(angle)-p.y*sin(angle),p.x*sin(angle)+p.y*cos(angle));
        float2 drift=float2(cos(clock+seed),sin(clock+seed));
        float coarse=Noise(q*2.6f+drift*0.65f+seed);
        float fine=Noise(q*5.7f-drift*0.45f+seed*1.3f);
        float swirl=q.y+0.24f*sin(q.x*3.8f+clock+seed)+(coarse-0.5f)*0.24f;
        float ribbon=exp(-swirl*swirl*28.0f)*(1-smoothstep(0.50f,0.95f,abs(q.x)));
        float density=saturate(coarse*0.95f+fine*0.30f+(1-r)*0.16f);
        float3 color=lerp(float3(0.14f,0.012f,0.003f),input.color.rgb*(0.55f+1.25f*density),smoothstep(0.23f,0.80f,density));
        color+=float3(1.2f,0.42f,0.025f)*ribbon*(0.3f+0.7f*coarse);
        // Small ragged slit instead of the former perfectly round white dot.
        float hot=exp(-swirl*swirl*210.0f)*(1-smoothstep(0.16f,0.48f,abs(q.x)));
        hot*=smoothstep(0.30f,0.60f,coarse+fine*0.25f);
        color=lerp(color,float3(3.5f,2.5f,0.95f),hot);
        // A red density edge anchors the aimable body on bright backgrounds.
        // The additive pass supplies broken flowing arcs over this edge.
        float rim=smoothstep(0.82f,0.98f,r);
        color=lerp(color,float3(0.09f,0.010f,0.003f),rim*0.83f);
        float aa=max(fwidth(r)*1.15f,0.012f);
        float coverage=1-smoothstep(1-aa,1+aa,r);
        if (torn) {
            const float code = floor(pieceUv);
            const float piece = fmod(code, 3.0f);
            const float age = floor(code / 3.0f) / 7.0f;
            const float spin = age * (piece == 1.0f ? -.32f : .23f);
            const float heading = 2.0943951f * piece - 1.5707963f + spin;
            const float2 axis = float2(cos(heading), sin(heading));
            const float outward = dot(p, axis);
            const float across = dot(p, float2(-axis.y, axis.x));
            const float bend = sin(outward * 7.3f + piece * .72f) * (.08f + .10f * age);
            const float cut = .8660254f * outward -
                .50f * abs(across + bend) - (.038f + .15f * age);
            const float cutAa = clamp(fwidth(cut) * .65f, .016f, .08f);
            const float shoulder = 1.0f - smoothstep(.02f, .19f, cut);
            const float heat = shoulder * (.86f - .48f * age);
            const float innerLight = smoothstep(.03f, .45f, outward) * (1.0f - smoothstep(.67f, .99f, r));
            color = lerp(color, float3(3.75f, 1.62f, .19f), saturate(heat + .30f * innerLight));
            const float hotEdge = (1.0f - smoothstep(.02f, .09f + cutAa, abs(cut))) *
                (1.0f - smoothstep(.72f, 1.0f, r)) * (1.0f - .74f * age);
            color += float3(2.8f, 1.55f, .38f) * hotEdge;
            coverage *= smoothstep(-cutAa, cutAa, cut);
        }
        return float4(color,input.color.a*coverage);
    }
    // Even UV offsets carry a stable puff seed without another vertex stream.
    float seed=floor(input.texcoord.x*0.5f)*2.0f;
    float2 uv=float2(input.texcoord.x-seed,input.texcoord.y);
    float2 p=uv*2.0f-1.0f;
    // Negative offsets mark angular grains using the same depth-tested pass.
    if(seed<0.0f) {
        if(seed<=-10.0f) {
            // Irregular, non-emissive ground grit. Random dimensions and
            // orientation come from fixed world geometry, not screen drift.
            float2 offset=float2(abs(seed)*.37f,abs(seed)*.71f);
            float2 warped=p+float2(Noise(p*3.1f+offset),Noise(p*3.7f+offset+17))*.32f-.16f;
            float edge=length(warped*float2(1.12f,.94f))+.20f*(Noise(p*5+offset)-.5f);
            float coverage=1-smoothstep(.30f,.95f,edge);
            return float4(input.color.rgb*(.65f+.25f*Noise(p*4+offset)),input.color.a*coverage);
        }
        if(seed<-3.0f) {
            float edge=length(p*float2(1.12f,0.92f));
            float coverage=1.0f-smoothstep(0.25f,0.95f,edge);
            return float4(input.color.rgb*(0.76f+0.24f*(1.0f-uv.y)),input.color.a*coverage);
        }
        float edge=max(abs(p.x),abs(p.y))+0.18f*(p.x+p.y);
        float coverage=1.0f-smoothstep(0.65f,1.0f,edge);
        return float4(input.color.rgb*(0.72f+0.30f*(1.0f-uv.y)),input.color.a*coverage);
    }
    float2 offset=float2(seed*1.37f,seed*0.73f);
    if(seed>=1000.0f) {
        // Original layered dust shading: irregular rolling lobes, granular
        // edges and self-shadowed centres, instead of an expanding flat disc.
        float2 flow=p+float2(0.23f*Noise(p*3.7f+offset),0.18f*Noise(p*4.1f+offset+13.0f))-0.10f;
        float coarse=Fbm(flow*3.1f+offset);
        float fine=Noise(flow*16.0f+offset*0.7f);
        float edge=length(flow)+0.34f*(coarse-0.5f)+0.06f*(fine-0.5f);
        float coverage=1.0f-smoothstep(0.38f,1.04f,edge);
        float density=coverage*(0.55f+1.85f*coarse);
        float alpha=1.0f-exp(-density*input.color.a*2.0f);
        float lighting=0.52f+0.28f*(1.0f-uv.y)+0.25f*coarse;
        lighting*=1.0f-0.16f*coverage*coarse;
        return float4(input.color.rgb*lighting,alpha);
    }
    float2 warped=p+0.38f*float2(Noise(p*3.0f+offset),Noise(p*3.0f+offset+19.0f))-0.19f;
    float density=Fbm(warped*3.2f+offset);
    float edge=length(warped)+0.40f*(density-0.5f);
    float coverage=1.0f-smoothstep(0.36f,1.02f,edge);
    if(seed>=700.0f && seed<800.0f) {
        // Fault soot is thin and non-luminous. Fade the complete quad boundary
        // as well as the noisy lobe so overlapping puffs never reveal cards.
        float border=(1-smoothstep(0.72f,0.98f,abs(p.x)))*(1-smoothstep(0.72f,0.98f,abs(p.y)));
        float alpha=1-exp(-coverage*border*(0.45f+1.25f*density)*input.color.a*1.6f);
        float lighting=0.55f+0.25f*(1-uv.y)+0.20f*density;
        return float4(input.color.rgb*lighting,alpha);
    }
    float opticalDepth=coverage*(0.40f+2.0f*density)*input.color.a;
    float alpha=1.0f-exp(-opticalDepth*2.1f);
    float lighting=0.46f+0.32f*(1.0f-uv.y)+0.52f*density;
    return float4(input.color.rgb*lighting,alpha);
}
