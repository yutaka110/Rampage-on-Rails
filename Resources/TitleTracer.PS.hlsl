// Depth-tested world ribbons and readable projectile heads. Impact flashes retain their own profile.
#include "RailEnergyShield.hlsli"
#include "RailLightningFlight.hlsli"
struct PixelInput {
    float4 position : SV_POSITION;
    float2 texcoord : TEXCOORD0;
    float4 color : COLOR0;
};
float ImpactNoise(float2 p) {
    float2 cell=floor(p),f=frac(p);f=f*f*(3.0f-2.0f*f);
    float4 n=frac(sin(float4(dot(cell,float2(127.1f,311.7f)),
        dot(cell+float2(1,0),float2(127.1f,311.7f)),
        dot(cell+float2(0,1),float2(127.1f,311.7f)),
        dot(cell+float2(1,1),float2(127.1f,311.7f))))*43758.5453f);
    return lerp(lerp(n.x,n.y,f.x),lerp(n.z,n.w,f.x),f.y);
}
// UV.y packs a 32-step dissolve clock and a deterministic shape variant.
// Geometry and simulation own time; the shader never reads wall-clock time.
void ImpactCoordinates(float2 uv,float baseX,out float2 p,out float phase,out float seed) {
    float packed=floor(uv.y*0.5f);
    phase=fmod(packed,32.0f)/31.0f;
    seed=floor(packed/32.0f)*2.713f;
    p=float2((uv.x-baseX-0.5f)*2.0f,frac(uv.y*0.5f)*4.0f-1.0f);
}
float2 FangOrbitArc(float2 p,float tilt,float clock,float seed) {
    float c=cos(tilt),s=sin(tilt);
    float2 q=float2(dot(p,float2(c,s)),dot(p,float2(-s,c)));
    q.y*=1.40f;
    float angle=atan2(q.y,q.x),r=length(q);
    float tick=floor(clock*3.0f+seed);
    float2 orbit=float2(cos(angle),sin(angle));
    float radius=.71f+.16f*(ImpactNoise(orbit*7.0f+tick*.71f+seed)-.5f);
    float distance=r-radius;
    float width=max(.031f,fwidth(distance)*.72f);
    float head=cos(angle-clock*2.0f+seed);
    float segment=smoothstep(-.38f,.54f,head)*
        (.42f+.58f*smoothstep(-.55f,.32f,sin(angle*6+tick)));
    float core=exp(-pow(distance/width,2))*segment;
    float halo=exp(-pow(distance/.105f,2))*segment;
    float branch=exp(-pow((distance-.11f*sin(angle*8+seed))/width,2))*
        smoothstep(.62f,.96f,head);
    return float2(core+branch*.45f,halo);
}

float4 main(PixelInput input) : SV_TARGET0 {
    if (input.texcoord.x >= 230.0f && input.texcoord.x <= 231.0f) {
        const float2 p = float2(input.texcoord.x - 230.5f, input.texcoord.y - .5f) * 2.0f;
        const float clock = input.color.r;
        const float streak = ImpactNoise(float2(p.x * 7.5f, p.y * 15.0f - clock * 3.2f));
        const float ripple = .5f + .5f * sin(p.y * 54.0f + p.x * 4.0f - clock * 18.0f);
        const float skew = p.x + .09f * sin(p.y * 7.0f - clock * 3.4f);
        const float envelope = exp2(-dot(float2(skew, p.y), float2(skew * 4.1f, p.y * 3.4f))) *
            (1.0f - smoothstep(.70f, 1.0f, length(p)));
        const float glint = smoothstep(.49f, .82f, .54f * streak + .46f * ripple);
        const float3 tint = lerp(float3(1.52f, .037f, .023f), float3(4.7f, .42f, .19f), glint);
        return float4(tint, envelope * (.29f + .71f * glint) * input.color.a);
    }
    if (input.texcoord.x >= 224.0f && input.texcoord.x <= 225.0f) {
        const float across = (input.texcoord.x - 224.5f) * 2.0f;
        const float age = input.color.r;
        const float residue = smoothstep(.072f, .25f, age);
        const float grains = ImpactNoise(float2(input.texcoord.y * 119.0f, input.color.g));
        const float width = max(.15f, .71f * fwidth(across));
        const float filament = exp2(-1.50f * across * across / (width * width));
        const float fringe = exp2(-4.6f * across * across);
        const float scattered = lerp(1.0f, smoothstep(.49f, .76f, grains), residue * .98f);
        const float edge = 1.0f - smoothstep(.71f, 1.0f, abs(across));
        const float cooling = 1.0f - smoothstep(.085f, .54f, age);
        const float3 red = lerp(float3(6.8f, .07f, .022f), float3(10.6f, 1.17f, .25f), filament * (1.0f - .62f * residue));
        return float4(red, (filament + fringe * lerp(.44f, .14f, residue)) * edge * scattered * cooling * input.color.a);
    }
    if (input.texcoord.x >= 226.0f && input.texcoord.x <= 227.0f) {
        const float2 p = float2(input.texcoord.x - 226.5f, input.texcoord.y - .5f) * 2.0f;
        const float taper = lerp(.27f, .86f, smoothstep(-.87f, .32f, p.x));
        const float2 envelope = float2((p.x - .13f) * 1.50f, p.y / taper);
        const float shape = dot(envelope, envelope);
        const float core = exp2(-7.1f * shape);
        const float shell = exp2(-1.95f * shape);
        const float halo = exp2(-2.8f * dot(p, p));
        const float edge = 1.0f - smoothstep(.74f, 1.0f, max(abs(p.x), abs(p.y)));
        const float3 light = lerp(float3(8.3f, .14f, .041f), float3(13.4f, 1.9f, .43f), core);
        return float4(light, saturate(.32f * halo + .59f * shell + .91f * core) * edge * input.color.a);
    }
    if (input.texcoord.x >= 228.0f && input.texcoord.x <= 229.0f) {
        const float2 p = float2(input.texcoord.x - 228.5f, input.texcoord.y - .5f) * 2.0f;
        const float time = input.color.r;
        const float seed = input.color.g;
        const float r = length(p);
        const float angle = atan2(p.y, p.x + .0001f);
        const float grain = ImpactNoise(p * (9.5f - 3.4f * time) + seed);
        const float scallop = ImpactNoise(float2(angle * 3.7f, time * 12.4f) + seed);
        const float boundary = r + .28f * (scallop - .5f) + .19f * (grain - .5f);
        const float burst = 1.0f - smoothstep(.19f, .64f, boundary);
        const float core = exp2(-28.0f * r * r) * (1.0f - smoothstep(0.0f, .081f, time));
        const float embers = smoothstep(.36f, .83f, grain) * (1.0f - smoothstep(.22f, 1.0f, boundary));
        const float glow = exp2(-3.65f * r * r) * (1.0f - smoothstep(.76f, 1.0f, r));
        const float3 tint = lerp(float3(7.4f, .085f, .023f), float3(13.8f, 1.65f, .39f), saturate(core + burst * embers * .85f));
        return float4(tint, (core + .52f * burst * embers + .62f * glow) * input.color.a);
    }
    if (input.texcoord.x >= 220.0f && input.texcoord.x <= 221.0f) {
        const float2 p = (float2(input.texcoord.x - 220.0f, input.texcoord.y) - .5f) * 2.0f;
        // A bright, rounded head with a soft, pinched tail along the velocity.
        const float taper = lerp(.28f, .93f, smoothstep(-.93f, .29f, p.x));
        const float shape = length(float2((p.x - .05f) * 1.08f, p.y / taper));
        const float aa = clamp(fwidth(shape) * .52f, .048f, .30f);
        const float coverage = 1.0f - smoothstep(.81f - aa, .87f + aa, shape);
        const float heat = exp(-dot(p - float2(.34f, -.13f), p - float2(.34f, -.13f)) * 8.2f);
        const float body = smoothstep(-.96f, .10f, p.x);
        const float3 color = lerp(input.color.rgb * (.76f + .40f * body),
            float3(6.20f, 3.52f, .82f), heat * .84f);
        const float glow = exp(-shape * shape * 2.65f) * .28f;
        return float4(color, (coverage * (.35f + .62f * body) + glow) * input.color.a);
    }
    if (input.texcoord.x >= 216.0f && input.texcoord.x <= 217.0f) {
        // The long rays carry the flash away from the adjacent rounds.
        const float2 p = abs(float2(input.texcoord.x - 216.5f, input.texcoord.y - .5f) * 2.0f);
        const float longRay = exp(-p.y * p.y * 175.0f) * pow(saturate(1.0f - p.x), 1.08f);
        const float crossRay = exp(-p.x * p.x * 248.0f) * pow(saturate(1.0f - p.y), 2.05f);
        const float center = exp(-dot(p * float2(1.55f, 1.0f), p * float2(1.55f, 1.0f)) * 27.0f);
        const float halo = exp(-dot(p * float2(1.32f, 1.0f), p * float2(1.32f, 1.0f)) * 9.0f);
        const float3 color = lerp(input.color.rgb * float3(1.0f, .55f, .22f), input.color.rgb, saturate(longRay + center));
        const float brightness = saturate(max(longRay, crossRay * .82f) * .94f + center * .34f + halo * .19f);
        return float4(color, brightness * input.color.a);
    }
    if (input.texcoord.x >= 212.0f && input.texcoord.x <= 213.0f) {
        const float along = input.texcoord.x - 212.0f;
        const float seed = floor(input.texcoord.y * .5f);
        const float across = frac(input.texcoord.y * .5f) * 4.0f - 1.0f;
        const float taper = sin(along * 3.14159265f);
        const float variation = ImpactNoise(float2(along * 9.7f + seed * .23f, seed * .71f));
        const float detail = ImpactNoise(float2(along * 27.0f, seed * 1.31f + 9.1f));
        const float channel = across - (detail - .5f) * .28f * taper;
        const float width = clamp(fwidth(channel) * .57f, .075f, .26f) + .041f * variation;
        const float thread = exp2(-pow(channel / width, 2));
        const float shoulder = exp2(-pow(channel / .42f, 2));
        const float halo = exp2(-pow(channel / .64f, 2));
        const float strength = lerp(.27f, 1.0f, smoothstep(.27f, .69f, .75f * variation + .25f * detail));
        const float ends = smoothstep(0.0f, .042f, along) * (1.0f - smoothstep(.956f, 1.0f, along));
        const float3 color = input.color.rgb * (.66f + .53f * thread);
        return float4(color, input.color.a * ends * (strength * (.71f * thread + .17f * shoulder) + .078f * halo));
    }
    if (input.texcoord.x >= 208.0f && input.texcoord.x <= 209.0f) {
        const float2 p = float2(input.texcoord.x - 208.5f, frac(input.texcoord.y * .5f) - .25f) * float2(2.0f, 4.0f);
        const float packed = floor(input.texcoord.y * .5f);
        const float age = fmod(packed, 32.0f) / 24.0f;
        const float seed = floor(packed / 32.0f) * 3.71f;
        const float2 q = p * 3.4f + float2(seed + age * .91f, seed * .57f - age * 2.4f);
        const float broad = ImpactNoise(q);
        const float fine = ImpactNoise(q * 2.48f + 8.9f);
        const float billows = .72f * broad + .28f * fine;
        const float distance = length(p * float2(1.08f, 1.0f)) + (.50f - billows) * .70f;
        const float coverage = (1.0f - smoothstep(.38f, .98f, distance)) *
            (1.0f - smoothstep(.80f, 1.0f, max(abs(p.x), abs(p.y))));
        const float pockets = smoothstep(.35f, .75f, billows + .10f * (1.0f - distance));
        const float flame = smoothstep(.37f, .89f, pockets * (.76f + .24f * fine));
        const float3 color = input.color.rgb * lerp(float3(.23f, .075f, .42f),
            float3(1.0f, .92f, 1.10f), flame);
        return float4(color, input.color.a * coverage * (.34f + .66f * pockets));
    }
    if (input.texcoord.x >= 210.0f && input.texcoord.x <= 211.0f) {
        const float2 p = float2(input.texcoord.x - 210.5f, frac(input.texcoord.y * .5f) - .25f) * float2(2.0f, 4.0f);
        const float age = floor(input.texcoord.y * .5f) / 32.0f;
        const float azimuth = atan2(p.y, p.x);
        const float r = length(p);
        const float grain = ImpactNoise(p * 6.4f + float2(age * .71f, -.84f * age));
        const float radius = .14f + age * 1.67f;
        const float ripple = exp2(-pow((r - radius + (grain - .5f) * .047f) / (.028f + .078f * age), 2));
        const float sectors = .20f + .80f * smoothstep(.27f, .72f, grain);
        const float fingers = .5f + .5f * sin(azimuth * 17.0f + grain * 3.8f);
        const float bleed = exp2(-r * r * 24.0f) * (1.0f - smoothstep(.02f, .18f, age));
        const float edge = 1.0f - smoothstep(.77f, .98f, r);
        return float4(input.color.rgb, input.color.a * edge *
            (.29f * ripple * sectors * (.34f + .66f * fingers) + .065f * bleed));
    }
    if (input.texcoord.x >= 204.0f && input.texcoord.x <= 207.0f) {
        const bool afterglow = input.texcoord.x >= 206.0f;
        const float along = input.texcoord.x - (afterglow ? 206.0f : 204.0f);
        const float seed = floor(input.texcoord.y * .5f);
        const float across = frac(input.texcoord.y * .5f) * 4.0f - 1.0f;
        const float ends = smoothstep(0.0f, .12f, along) * (1.0f - smoothstep(.88f, 1.0f, along));
        if (afterglow) {
            const float2 coord = float2(along * 3.2f + seed * .07f, across * 1.9f + seed * .23f);
            const float cloud = .64f * ImpactNoise(coord) + .36f * ImpactNoise(coord * 2.25f + 7.7f);
            const float halo = exp2(-pow((across + (.46f - cloud) * .51f) / .53f, 2));
            const float coverage = .57f * ends * halo * smoothstep(.21f, .78f, cloud) *
                (1.0f - smoothstep(.67f, 1.0f, abs(across)));
            return float4(input.color.rgb, input.color.a * coverage);
        }
        const float2 grain = float2(along * 5.0f, seed * .84f);
        const float taper = sin(along * 3.14159265f);
        const float channel = across - (ImpactNoise(grain) - .5f) * .34f * taper;
        const float strength = lerp(.55f, 1.0f, smoothstep(.18f, .85f, ImpactNoise(grain + 9.1f)));
        const float width = clamp(fwidth(channel) * .52f, .075f, .25f);
        const float thread = exp2(-pow(channel / width, 2));
        const float edge = exp2(-pow(channel / .37f, 2));
        const float3 color = input.color.rgb * (.56f + thread * .54f);
        return float4(color, input.color.a * ends * strength * (.81f * thread + .16f * edge));
    }
    if (input.texcoord.x >= 202.0f && input.texcoord.x <= 203.0f) {
        const float along = input.texcoord.x - 202.0f;
        const float seed = floor(input.texcoord.y * .5f);
        const float across = frac(input.texcoord.y * .5f) * 4.0f - 1.0f;
        const float taper = sin(along * 3.14159265f);
        const float2 grain = float2(along * 6.0f, seed * .91f);
        const float channel = across - (ImpactNoise(grain) - .5f) * .49f * taper;
        const float hot = smoothstep(.26f, .80f, ImpactNoise(grain + float2(3.7f, 12.6f)));
        const float width = clamp(fwidth(channel) * .48f, .070f, .24f) + .068f * hot;
        const float core = exp2(-pow(channel / width, 2));
        const float shoulder = exp2(-pow(channel / .29f, 2));
        const float halo = exp2(-pow(channel / .64f, 2));
        const float ends = smoothstep(0.0f, .095f, along) * (1.0f - smoothstep(.905f, 1.0f, along));
        const float intensity = .46f + .54f * hot;
        const float3 color = input.color.rgb * (.48f + .41f * shoulder) +
            float3(2.3f, 2.2f, 2.9f) * core * intensity;
        const float alpha = (.72f * core * intensity + .20f * shoulder + .17f * halo) *
            ends * (1.0f - smoothstep(.72f, 1.0f, abs(across)));
        return float4(color, input.color.a * alpha);
    }
    if (input.texcoord.x >= 192.0f && input.texcoord.x <= 193.0f) {
        const float along = input.texcoord.x - 192.0f;
        const float across = input.texcoord.y * 2.0f - 1.0f;
        const float drift = .13f * sin(along * 15.0f) + .087f * sin(along * 39.0f + .5f);
        const float jagged = across - drift;
        const float core = exp2(-jagged * jagged * 66.0f);
        const float halo = exp2(-jagged * jagged * 5.3f);
        const float junction = smoothstep(0.0f, .12f, along) * (1.0f - smoothstep(.88f, 1.0f, along));
        const float3 color = input.color.rgb * (.58f + .62f * core) +
            float3(1.65f, .83f, 2.05f) * core;
        return float4(color, input.color.a * junction * (.73f * core + .33f * halo));
    }
    if (input.texcoord.x >= 194.0f && input.texcoord.x <= 195.0f) {
        const float2 uv = float2(input.texcoord.x - 194.5f, frac(input.texcoord.y * .5f) * 2.0f - .5f) * 2.0f;
        const float time = floor(input.texcoord.y * .5f) / 24.0f;
        const float r = length(uv);
        const float angle = atan2(uv.y, uv.x);
        const float grain = ImpactNoise(uv * 10.0f + time * float2(.44f, -.27f));
        const float wave = exp2(-pow((r - .67f - .061f * sin(angle * 12.0f + time * 16.0f)) * 13.0f, 2.0f));
        const float rays = pow(saturate(.53f + .47f * sin(angle * 19.0f + grain * 8.0f)), 4.0f);
        const float center = exp2(-r * r * 6.4f);
        const float opacity = (.51f * center + .27f * wave + .28f * rays * exp2(-r * 2.1f)) *
            (1.0f - smoothstep(.77f, 1.0f, r));
        return float4(input.color.rgb * (.64f + .36f * grain) + float3(1.8f, .91f, 2.3f) * center,
            input.color.a * opacity);
    }
    if (input.texcoord.x >= 196.0f && input.texcoord.x <= 197.0f) {
        const float2 p = float2(input.texcoord.x - 196.5f, frac(input.texcoord.y * .5f) - .25f) * float2(2.0f, 4.0f);
        const float time = floor(input.texcoord.y * .5f);
        const float r = length(p);
        const float sectors = .66f + .34f * sin(atan2(p.y, p.x) * 6.0f - time * .22f);
        const float ring = exp2(-pow((r - .62f) * 19.0f, 2.0f)) * sectors;
        const float core = exp2(-dot(p,p) * 26.0f);
        const float haze = exp2(-dot(p,p) * 5.7f);
        return float4(input.color.rgb * (.66f + .56f * ring + .76f * core),
            input.color.a * saturate(core + ring * .82f + haze * .29f));
    }
    if (input.texcoord.x >= 198.0f && input.texcoord.x <= 199.0f) {
        const float2 q = float2(input.texcoord.x - 198.5f, input.texcoord.y - .5f) * 2.0f;
        const float r = length(q);
        const float lobes = .80f + .20f * ImpactNoise(q * 7.5f);
        const float rim = exp2(-pow((r - .68f) * 11.0f, 2.0f)) * lobes;
        const float black = 1.0f - smoothstep(.47f, .76f, r);
        return float4(input.color.rgb * rim + float3(.018f, .004f, .033f) * black,
            input.color.a * max(rim, black) * (1.0f - smoothstep(.80f, .99f, r)));
    }
    if (input.texcoord.x >= 200.0f && input.texcoord.x <= 201.0f) {
        const float2 q = float2(input.texcoord.x - 200.5f, input.texcoord.y - .5f) * 2.0f;
        const float r = length(q);
        const float n = ImpactNoise(q * 11.3f);
        const float hot = exp2(-r * r * 15.0f);
        const float glow = exp2(-r * r * 5.5f) * (.68f + .32f * n);
        const float sparkle = exp2(-abs(q.x * q.y) * 26.0f - r * 4.0f);
        return float4(input.color.rgb * (.71f + .51f * hot) + float3(1.7f, 1.4f, 1.6f) * hot,
            input.color.a * saturate(hot + .56f * glow + .39f * sparkle) * (1.0f - smoothstep(.82f, .99f, r)));
    }
    if (input.texcoord.x >= 190.0f && input.texcoord.x <= 191.0f) {
        // Cross the axial roll with a softer fold that billows above the jet.
        const float u = input.texcoord.x - 190.0f;
        const float vertical = step(1.5f, input.color.y);
        const float across = (input.texcoord.y * 2.0f - 1.0f) * (1.0f - 2.0f * vertical);
        const float clock = input.color.x * (6.2831853f / 64.0f);
        const float seed = input.color.y * 4.6f;
        const float roll = sin(u * 17.0f - clock * 3.0f + seed);
        const float flow = ImpactNoise(float2(u * 11.0f + seed - sin(clock) * 1.7f, across * 4.6f));
        const float width = lerp(.68f, .24f, smoothstep(.14f, 1.0f, u));
        const float rise = vertical * (.44f + .08f * roll) * smoothstep(.05f, .64f, u);
        const float profile = (across - rise - roll * u * .12f) / width;
        const float volume = exp2(-profile * profile * 2.9f);
        const float fold = (profile - (.30f + roll * .22f)) * 3.7f;
        const float crest = exp2(-fold * fold) * (.39f + .61f * flow);
        const float retreat = lerp(1.0f, .57f, input.color.z) + (flow - .5f) * .09f;
        const float lengthMask = smoothstep(.0f, .23f, u) * (1.0f - smoothstep(retreat - .25f, retreat, u));
        const float feather = 1.0f - smoothstep(.79f, 1.0f, abs(across));
        const float3 color = float3(.04f, .57f, 1.85f) * volume * (.35f + .65f * flow)
            + float3(.21f, 1.75f, 3.50f) * crest * volume * .63f;
        return float4(color, lengthMask * feather * input.color.a);
    }
    if (input.texcoord.x >= 188.0f && input.texcoord.x <= 189.0f) {
        // The upper and lower folds shear at different rates around the core.
        const float u = input.texcoord.x - 188.0f;
        const float upper = step(1.5f, input.color.y);
        const float side = step(.5f, input.color.y - upper * 2.0f) * 2.0f - 1.0f;
        const float across = (1.0f - input.texcoord.y * 2.0f) * side;
        const float clock = input.color.x * (6.2831853f / 64.0f);
        const float seed = input.color.y * 2.91f;
        const float flow = ImpactNoise(float2(u * 10.0f + seed - sin(clock + seed) * 1.6f,
            across * 6.5f + cos(clock * 2.0f + seed) * .66f));
        const float roll = sin(u * lerp(19.0f, 24.0f, upper) - clock * (2.0f + upper) + seed + across * 2.1f);
        const float spread = smoothstep(.33f, .72f, u);
        const float width = lerp(.15f, .84f, spread) * (.83f + .23f * flow);
        const float envelope = across / width;
        const float body = exp2(-envelope * envelope * 3.5f) * (.46f + flow * .54f);
        const float fold = across - width * (.49f + .19f * roll + .17f * (flow - .5f));
        const float aa = min(.07f, fwidth(fold) * .65f);
        const float foldWidth = lerp(.10f, .080f, upper) + aa;
        const float ridgeDistance = fold / foldWidth;
        const float ridge = exp2(-ridgeDistance * ridgeDistance * 2.5f);
        const float tear = smoothstep(.27f, .74f, flow * .64f + (.5f + .5f * roll) * .36f);
        const float retreat = lerp(.98f, .57f, input.color.z) + (flow - .5f) * .16f;
        const float tail = 1.0f - smoothstep(retreat - .20f, retreat, u);
        const float edge = smoothstep(.025f, .19f, across) * (1.0f - smoothstep(.76f, 1.0f, across));
        const float3 bodyBlue = lerp(float3(.026f, .20f, 1.26f), float3(.035f, .45f, 1.48f), upper);
        const float3 crestBlue = lerp(float3(.10f, .92f, 2.89f), float3(.25f, 1.95f, 3.65f), upper);
        const float3 color = bodyBlue * body * (.20f + .47f * tear)
            + crestBlue * ridge * spread * (.20f + .80f * tear);
        return float4(color, smoothstep(.19f, .46f, u) * edge * tail * input.color.a);
    }
    if (input.texcoord.x >= 180.0f && input.texcoord.x <= 181.0f) {
        const float2 p = float2(input.texcoord.x - 180.5f, input.texcoord.y - .5f) * 2.0f;
        const float layer = input.color.y;
        const float charge = saturate(input.color.z);
        const float seal = smoothstep(.68f, .96f, charge);
        const float t = input.color.x * (1.17f + layer * .21f);
        const float seed = 1.3f + layer * 4.6f;
        const float2 turbulence = float2(ImpactNoise(p * 5.2f + float2(t * .9f, seed)),
            ImpactNoise(p * 4.8f + float2(seed, -t * .71f))) - .50f;
        const float2 q = p + turbulence * (.065f + .39f * saturate(length(p)));
        const float r = length(q * float2(.94f + .045f * layer, 1.1f - .035f * layer));
        const float a = atan2(q.y, q.x + .00001f);
        const float swirl = a + (1.38f - r) * (3.31f + layer * .47f) -
            t * (1.54f + .69f * charge) + layer * 1.03f;
        const float2 flow = float2(cos(swirl), sin(swirl)) * (r * 5.1f);
        const float2 drift = float2(t * .39f, -t * .21f);
        const float broad = ImpactNoise(flow + drift + seed);
        const float threads = ImpactNoise(flow * 2.83f - drift * 1.36f + seed * 7.1f);
        const float smoke = smoothstep(.21f, .74f, broad * .69f + threads * .31f);
        const float arms = abs(sin(swirl * 3.0f + broad * 3.15f + .44f * sin(a * 5.0f - t * 2.3f)));
        const float ribbon = 1.0f - smoothstep(.065f, .42f, arms);
        const float gaps = smoothstep(.31f, .71f, ImpactNoise(p * 7.8f + drift * 2.10f + seed));
        const float fan = (.22f + .78f * smoothstep(.18f, .70f, threads)) *
            (.35f + .65f * gaps) * (.58f + .42f * cos(a * 3.0f + r * 8.0f - t * 3.5f));
        const float pupil = smoothstep(lerp(.20f, .04f, seal), lerp(.39f, .13f, seal), length(p));
        const float plume = exp2(-r * r * 3.6f) * smoke * pupil;
        const float stream = ribbon * fan * pupil * (1.0f - smoothstep(.48f, 1.03f, r));
        const float pulse = .84f + .12f * sin(t * 6.5f + layer) + .10f * sin(t * 13.1f);
        const float2 eye = p - float2(.045f * sin(t * 3.3f + seed), .035f * cos(t * 2.8f));
        const float d2 = dot(eye, eye);
        const float corona = exp2(-d2 * 15.2f) * (.66f + .34f * broad) * (.035f + .65f * seal);
        const float heart = exp2(-d2 * (97.0f - seal * 25.0f)) * seal * step(1.5f, layer);
        const float eyeStreak = exp2(-abs(p.y + .22f * p.x) * 16.0f - abs(p.x) * 3.9f) * .21f;
        const float tongues = pow(saturate(broad * .62f + threads * .38f), 3.0f) *
            (1.0f - smoothstep(.32f, 1.0f, r)) * pupil;
        const float3 vapor = lerp(float3(.086f, .091f, .99f), float3(.027f, .29f, 1.51f), layer * .5f);
        const float3 current = lerp(float3(.195f, .24f, 2.33f), float3(.18f, 1.23f, 4.05f), layer * .5f);
        const float3 emissive = plume * vapor +
            (stream + tongues * (.71f + .32f * layer)) * current * pulse +
            (corona + eyeStreak * (.035f + .965f * seal)) * float3(.16f, 1.28f, 3.13f) * pulse +
            heart * float3(3.30f, 6.10f, 8.44f) * pulse;
        const float boundary = (1.0f - smoothstep(.67f, 1.01f, r + (broad - .50f) * .16f)) *
            (1.0f - smoothstep(.87f, 1.0f, max(abs(p.x), abs(p.y))));
        return float4(emissive, input.color.a * boundary);
    }
    if (input.texcoord.x >= 182.0f && input.texcoord.x <= 183.0f) {
        const float2 p = float2(input.texcoord.x - 182.5f, input.texcoord.y - .5f) * 2.0f;
        const float t = input.color.x, seed = input.color.y;
        const float2 field = p * float2(3.8f, 2.55f) + float2(-t * .68f, t * .39f) + seed;
        const float broad = ImpactNoise(field);
        const float grain = ImpactNoise(field * 2.25f + float2(t * .30f, -t * .71f));
        const float eddy = ImpactNoise(field * .54f + 5.0f) - .50f;
        const float shape = length(float2(p.x * .83f, (p.y - .24f * eddy) * 1.13f));
        const float fog = smoothstep(.20f, .72f, broad * .69f + grain * .31f) *
            (1.0f - smoothstep(.25f, .98f, shape));
        return float4(float3(.14f, .56f, 1.39f) * input.color.z, fog * input.color.a);
    }
    if (input.texcoord.x >= 186.0f && input.texcoord.x <= 187.0f) {
        const float u = input.texcoord.x - 186.0f;
        const float seed = input.color.x;
        const float age = input.color.y;
        const float nearSide = input.color.z;
        const float flow = ImpactNoise(float2(u * 17.0f - age * 13.0f, seed * 3.7f));
        const float across = input.texcoord.y * 2.0f - 1.0f - (flow - .5f) * .19f;
        const float aa = min(.3f, fwidth(across) * .7f);
        const float halo = 1.0f - smoothstep(.04f, .84f, abs(across));
        const float filament = 1.0f - smoothstep(.11f, .29f + aa, abs(across));
        const float edge = (1.0f - smoothstep(.05f, .14f + aa, abs(across + .38f))) * .28f;
        const float tip = smoothstep(0.0f, .29f, u) * (1.0f - smoothstep(.85f, 1.0f, u));
        const float3 back = float3(.15f, .46f, 1.35f);
        const float3 front = float3(.52f, 2.25f, 3.64f);
        const float3 color = lerp(back, front, nearSide) * (.37f + .63f * flow);
        return float4(color, (halo * .24f + filament * .66f + edge) * tip *
            lerp(.40f, 1.0f, nearSide) * input.color.a);
    }
    if (input.texcoord.x >= 184.0f && input.texcoord.x <= 185.0f) {
        const float2 p = float2(input.texcoord.x - 184.5f, input.texcoord.y - .5f) * 2.0f;
        const float seed = input.color.x;
        const float skew = .23f * sin(seed * 2.71f);
        const float d = max(abs(p.x + p.y * skew), abs(p.y + p.x * .21f));
        const float cut = max(d, .68f * abs(p.x - p.y));
        const float outline = 1.0f - smoothstep(.75f, .80f + min(fwidth(cut), .32f), cut);
        const float face = smoothstep(-.39f, -.16f, p.x + p.y * .38f);
        const float bevel = smoothstep(.55f, .78f, cut) * .55f;
        const float3 bright = lerp(float3(.61f, 1.48f, 2.84f), float3(1.28f, 1.78f, 2.32f),
            step(.5f, frac(seed * .618f)));
        const float3 color = lerp(float3(.075f, .18f, .34f), bright,
            (.38f + .62f * input.color.y) * (.28f + .58f * face + bevel));
        return float4(color * input.color.z, outline * input.color.a);
    }
    if (input.texcoord.x >= 174.0f && input.texcoord.x <= 175.0f) {
        const float2 p = (float2(input.texcoord.x - 174.0f,input.texcoord.y) - .5f) * 2.0f;
        const float phase = input.color.r;
        const float heat = input.color.g;
        float angle;
        const float edge = RailLightningHeadEdge(p,phase,angle);
        const float aa = clamp(fwidth(edge)*.71f,.029f,.105f);
        const float grain = ImpactNoise(p * 17.0f + float2(phase*.36f,-phase*.49f));
        const float gathered = .5f + .5f * sin(angle * 6.0f + phase * 1.3f + grain * 2.9f);
        const float knots = smoothstep(.56f,.94f,gathered) * (.54f+.46f*heat);
        const float rim = exp2(-pow(edge / aa,2));
        const float halo = exp2(-pow(max(edge,0.0f) / .145f,2)) *
            smoothstep(-.045f,.025f,edge);
        const float3 blue = float3(.24f,2.58f,6.0f);
        const float3 white = float3(7.25f,9.1f,10.9f);
        const float sweep = input.color.b;
        const float front = saturate(sweep) * 2.76f;
        const float angularDistance = abs(angle) - front;
        const float sweepFade = smoothstep(0.0f,.12f,sweep) * (1.0f-smoothstep(.69f,1.0f,sweep));
        const float crest = exp2(-pow(angularDistance / .25f,2));
        const float trail = exp2(-pow((angularDistance + .24f) / .37f,2));
        const float run = sweepFade * (crest + .28f*trail);
        const float3 rimColor = lerp(blue,white,saturate((knots + run*1.21f) * rim));
        const float sections = smoothstep(.23f,.74f,.5f+.5f*sin(angle*3.0f-phase*.32f+grain*1.6f));
        const float alpha = (rim*((.095f+.30f*knots)*sections+run*.93f)+
            halo*(.065f+.11f*knots+.27f*run)) * input.color.a;
        return float4(rimColor,alpha);
    }
    if (input.texcoord.x >= 176.0f && input.texcoord.x <= 177.0f) {
        const float along = input.texcoord.x - 176.0f;
        const float across = input.texcoord.y * 2.0f - 1.0f;
        const float phase = input.color.r;
        const float seed = input.color.g;
        const float heat = input.color.b;
        const float flow = ImpactNoise(float2(along * 15.0f - phase * .57f, across * 2.8f + seed));
        const float fold = across - (.07f * sin(along * 27.0f - phase * 1.23f + seed) + .20f * (flow - .5f));
        const float body = exp2(-fold * fold * lerp(3.1f,5.3f,flow));
        const float brightEdge = exp2(-pow((fold - .26f) / max(.11f,fwidth(fold)*.73f),2));
        const float peak = smoothstep(.45f,.82f,flow) * (.54f+.46f*heat);
        const float endFade = smoothstep(0.0f,.10f,along) * (1.0f-smoothstep(.89f,1.0f,along));
        const float3 blue = float3(.19f,1.84f,5.3f);
        const float3 white = float3(6.8f,8.6f,10.4f);
        const float3 color = lerp(blue,white,brightEdge * peak);
        const float alpha = (body * (.29f+.42f*flow) + brightEdge * (.13f+.44f*peak)) *
            (1.0f-smoothstep(.72f,1.0f,abs(across))) * endFade * input.color.a;
        return float4(color,alpha);
    }
    if (input.texcoord.x >= 178.0f && input.texcoord.x <= 179.0f) {
        const float2 p = (float2(input.texcoord.x - 178.0f,input.texcoord.y) - .5f) * 2.0f;
        const float progress = input.color.r;
        const float seed = input.color.g;
        const float angle = atan2(p.y,p.x+.0001f);
        const float grain = ImpactNoise(p*11.0f + float2(seed,progress*2.1f));
        const float edge = length(p) - (.66f+.023f*sin(angle*5.0f+seed)+.021f*(grain-.5f));
        const float opening = lerp(.50f,1.24f,progress);
        const float sector = 1.0f-smoothstep(opening*.62f,opening,abs(angle));
        const float width = clamp(fwidth(edge)*.85f,.032f,.115f);
        const float rim = exp2(-pow(edge / width,2));
        const float veil = exp2(-pow((edge + .035f) / .14f,2));
        const float variation = lerp(.65f,1.0f,grain);
        const float3 tint = lerp(float3(.16f,1.18f,3.65f),float3(.67f,2.95f,4.8f),rim*variation);
        return float4(tint,(rim*.84f+veil*.27f)*sector*variation*input.color.a);
    }
    if (input.texcoord.x >= 162.0f && input.texcoord.x <= 163.0f) {
        const float2 p = (float2(input.texcoord.x - 162.0f, input.texcoord.y) - .5f) * 2.0f;
        const float distance = dot(p, p);
        const float core = exp2(-distance * 7.8f);
        const float skirt = exp2(-distance * 3.4f) * .48f;
        const float3 blue = input.color.rgb * float3(.29f, .64f, 1.0f);
        const float3 white = lerp(blue, input.color.rgb, smoothstep(.11f, .79f, core));
        return float4(white, (core + skirt) * (1.0f - smoothstep(.67f, 1.0f, distance)) * input.color.a);
    }
    if (input.texcoord.x >= 164.0f && input.texcoord.x <= 165.0f) {
        const float along = input.texcoord.x - 164.0f;
        const float across = frac(input.texcoord.y * .5f) * 4.0f - 1.0f;
        const float clock = floor(input.texcoord.y * .5f);
        const float shape = ImpactNoise(float2(11.0f * along, 4.0f * across) + clock * float2(.36f, .17f));
        const float curl = (shape - .5f) * .39f * (1.0f - along);
        const float profile = (across - curl) / lerp(.41f, .89f, along);
        const float plume = exp2(-profile * profile * 7.4f) * (.45f + shape * .55f);
        const float envelope = smoothstep(0.0f, .31f, along) * (.20f + .80f * along) *
            (1.0f - smoothstep(.90f, 1.0f, along));
        const float violet = 1.0f - smoothstep(.20f, .39f, along);
        const float3 tint = lerp(input.color.rgb, float3(.91f, .36f, 3.45f), violet);
        return float4(tint, plume * envelope * input.color.a);
    }
    if (input.texcoord.x >= 166.0f && input.texcoord.x <= 167.0f) {
        const float along = input.texcoord.x - 166.0f;
        const float across = (input.texcoord.y - .5f) * 2.0f;
        const float width = clamp(fwidth(across) * .55f, .27f, .65f);
        const float core = exp2(-pow(across / width, 2));
        const float halo = exp2(-across * across * 3.9f) * .30f;
        const float ends = smoothstep(0.0f, .15f, along) * (1.0f - smoothstep(.85f, 1.0f, along));
        return float4(input.color.rgb, (core + halo) * ends * input.color.a);
    }
    if (input.texcoord.x >= 168.0f && input.texcoord.x <= 169.0f) {
        float2 p;
        float phase, seed;
        ImpactCoordinates(input.texcoord, 168.0f, p, phase, seed);
        const float radius = length(p);
        const float2 radial = p / max(radius,.001f);
        const float turbulence = ImpactNoise(radial*5.8f + float2(seed,phase*1.7f));
        const float grains = ImpactNoise(radial*17.0f + float2(-phase*4.2f,seed));
        const float forward = saturate(.5f+.46f*radial.x+.15f*radial.y);
        const float arrival = lerp(.63f,.025f,forward) + (turbulence-.5f)*.16f;
        const float opening = smoothstep(arrival-.10f,arrival+.095f,phase);
        const float breakup = 1.0f-smoothstep(.32f+.47f*grains,.64f+.36f*grains,phase);
        const float sector = opening * breakup;
        const float contour = .72f + .077f*radial.x + (turbulence-.5f)*.152f + (grains-.5f)*.059f;
        const float edge = radius-contour;
        const float aa = clamp(fwidth(edge)*.65f,.020f,.080f);
        const float filament = exp2(-pow(edge / aa,2));
        const float corona = exp2(-pow((edge+.038f) / .121f,2));
        const float inner = exp2(-radius*radius*2.75f)*(1.0f-smoothstep(.51f,.91f,radius));
        const float cyanEdge = exp2(-pow((edge+.033f) / max(.016f,aa*.58f),2));
        const float violetEdge = exp2(-pow((edge-.041f) / max(.016f,aa*.58f),2));
        const float weight = .46f+.54f*grains;
        const float3 light = input.color.rgb * (filament*weight+corona*.32f+inner*.41f*(1.0f-phase));
        const float3 fringe = (float3(.16f,2.18f,1.92f)*cyanEdge+float3(1.16f,.35f,1.6f)*violetEdge)*weight*.57f;
        const float alpha = filament*weight + corona*.32f + inner*.41f*(1.0f-phase) +
            (cyanEdge+violetEdge)*.27f;
        return float4((light+fringe)/max(.0001f,alpha),alpha*input.color.a*sector);
    }
    if (input.texcoord.x >= 170.0f && input.texcoord.x <= 171.0f) {
        float2 p;
        float phase, seed;
        ImpactCoordinates(input.texcoord, 170.0f, p, phase, seed);
        const float2 conduit = p * float2(1.09f, 1.22f);
        const float coarse = ImpactNoise(conduit * 6.0f + float2(phase * 2.2f,seed));
        const float grains = ImpactNoise(conduit * 17.0f + float2(seed, -phase * 3.7f));
        const float heat = saturate(input.color.r);
        const float radius = length(conduit) + .19f * (coarse - .5f);
        const float skin = exp2(-pow((radius - .45f) / .22f, 2));
        const float plume = exp2(-radius * radius * 4.2f);
        const float detail = .31f + .69f * smoothstep(.24f, .81f, coarse * .61f + grains * .39f);
        const float alpha = (plume * .34f + skin * detail * .83f) *
            (1.0f - smoothstep(.73f, .98f, radius)) * input.color.a;
        const float3 cool = float3(.12f, 1.09f, 4.8f);
        const float3 hot = float3(.85f, 4.1f, 7.2f);
        return float4(lerp(cool, hot, heat * detail), alpha);
    }
    if (input.texcoord.x >= 172.0f && input.texcoord.x <= 173.0f) {
        const float2 p = (float2(input.texcoord.x - 172.0f, input.texcoord.y) - .5f) * 2.0f;
        const float radius = length(p);
        const float angle = atan2(p.y, p.x + .0001f);
        const float turn = input.color.r;
        const float charge = input.color.g;
        const float flow = angle + radius * 3.8f - turn;
        const float current = .5f + .5f * cos(flow * 3.0f + 0.71f * sin(angle * 4.0f - turn));
        const float patches = ImpactNoise(p * 8.4f + float2(turn * .46f, -turn * .21f));
        const float hole = smoothstep(.13f, .34f, radius);
        const float edge = 1.0f - smoothstep(.55f, 1.0f, radius);
        const float haze = exp2(-pow((radius - .48f) / .34f, 2));
        const float spiral = pow(current, 3.2f) * (.35f + .65f * patches);
        const float alpha = hole * edge * haze * (.16f + .72f * spiral) * input.color.a;
        const float3 blue = float3(.065f,.63f,2.76f);
        const float3 cyan = float3(.21f,2.23f,4.65f);
        return float4(lerp(blue,cyan,saturate(spiral*.63f+charge*.33f)),alpha);
    }
    if (input.texcoord.x >= 140.0f && input.texcoord.x <= 141.0f) {
        const float2 uv = float2(input.texcoord.x - 140.0f, input.texcoord.y);
        const float age = input.color.g;
        const float wave = max(0.0f, input.color.b);
        const float idle = max(0.0f, -input.color.b);
        const float facing = input.color.r;
        const float front = smoothstep(-.10f, .075f, facing);
        const float grazing = 1.0f - saturate(facing);
        const float rimDistance = abs(facing - .090f);
        const float rimAA = clamp(fwidth(facing), .020f, .072f);
        const float rimSide = smoothstep(-.11f, .13f, facing);
        const float rimCore = (1.0f - smoothstep(.042f, .171f + rimAA, rimDistance)) * rimSide;
        const float rimHalo = exp2(-pow(rimDistance / .31f, 2)) * rimSide;
        const float lipCore = (1.0f - smoothstep(.003f, .024f, uv.y)) * front;
        const float lipHalo = (1.0f - smoothstep(.006f, .067f, uv.y)) * front;
        const float azimuth = uv.x * 6.2831853f;
        const float interior = smoothstep(.04f, .18f, uv.y) * (1.0f - smoothstep(.86f, 1.0f, uv.y));
        const float glide = azimuth + uv.y * 2.3f - age * 2.42f - 2.25f;
        const float reflection = pow(saturate(.5f + .5f * cos(glide)), 2.8f);
        const float idleBend = idle * interior * (.34f + .66f * reflection);
        const float2 idleOffset = float2(sin(glide + .70f), cos(glide - .45f)) * float2(.052f, .068f) * idleBend;
        // Flex the lattice as the wave passes while keeping the lip and dome silhouette steady.
        const float flex = smoothstep(.04f, .90f, wave) * interior;
        const float2 bend = float2(sin(azimuth * 3.0f + uv.y * 8.0f - wave * 3.6f),
            sin(azimuth * 2.0f - uv.y * 6.0f + wave * 4.3f)) * float2(.17f, .21f);
        const float2 tile = float2(1.0f, 1.7320508f);
        const float2 q = uv * float2(24.0f, 8.4f) + bend * flex + idleOffset;
        const float2 a = frac(q / tile) * tile - .5f * tile;
        const float2 b = frac((q - .5f * tile) / tile) * tile - .5f * tile;
        const float2 cell = dot(a, a) < dot(b, b) ? a : b;
        const float hex = max(abs(cell.x), dot(abs(cell), float2(.5f, .8660254f)));
        const float edgeDistance = abs(hex - .5f);
        const float antialias = max(.014f, fwidth(hex) * .72f);
        const float grid = 1.0f - smoothstep(.013f, .013f + antialias, edgeDistance);
        const float gridCore = 1.0f - smoothstep(.007f, .007f + antialias, edgeDistance);
        const float gridHalo = exp2(-pow(edgeDistance / .063f, 2));
        // A translucent indigo face and a narrow luminous rim have separate falloffs.
        const float gridOpacity = (.112f * gridCore + .032f * gridHalo) * (1.0f - .27f * rimCore);
        const float bodyOpacity = .043f + .036f * grazing * grazing;
        const float3 bodyTint = float3(.25f, .37f, 1.85f);
        const float3 gridTint = float3(.16f, .44f, 1.94f);
        const float outerGlint = smoothstep(.715f, 1.0f, age) * reflection;
        const float whiteEdge = rimCore * (.34f + .062f * outerGlint) + lipCore * .20f;
        const float blueEdge = rimHalo * (.25f + .035f * outerGlint) + lipHalo * .21f;
        float coverage = (bodyOpacity + gridOpacity) * front;
        float3 light = (bodyTint * bodyOpacity + gridTint * gridOpacity) * front;
        light += float3(2.38f, 4.25f, 6.88f) * whiteEdge + float3(.27f, 1.16f, 3.42f) * blueEdge;
        coverage = max(coverage, whiteEdge + blueEdge);
        if (age < .64f) {
            const float2 center = q - cell;
            const float phaseOffset = ImpactNoise(float2(fmod(center.x + 24.0f, 24.0f), center.y) * 1.43f + 8.2f);
            const float arrival = .013f + saturate(center.y / 8.4f) * .452f + phaseOffset * .044f;
            const float localAge = age - arrival;
            const float built = smoothstep(0.0f, .082f, localAge);
            const float panel = smoothstep(hex - .037f, hex + .037f, lerp(-.04f, .56f, built));
            const float lockIn = smoothstep(.016f, .070f, localAge) *
                (1.0f - smoothstep(.072f, .124f, localAge));
            const float seam = grid * lerp(.51f, 1.0f, phaseOffset);
            const float fill = exp2(-dot(cell, cell) * 6.1f);
            const float activation = panel * lockIn * front * (seam * .72f + fill * .26f);
            const float3 blue = lerp(float3(.37f, 2.08f, 5.22f), float3(2.28f, 4.67f, 7.25f), seam);
            light = light * panel + blue * activation;
            coverage = max(coverage * panel, activation);
        }
        const float seal = smoothstep(.565f, .60f, age) * (1.0f - smoothstep(.61f, .715f, age));
        const float cap = seal * smoothstep(.81f, 1.0f, uv.y) * smoothstep(-.16f, .08f, facing);
        light += float3(1.32f, 3.92f, 7.40f) * cap * (.14f + grid * .67f);
        coverage = max(coverage, cap * .60f);
        if (wave > .001f) {
            const float elevation = lerp(-.29423f, 1.5707963f, uv.y);
            const float2 horizontal = float2(cos(azimuth), sin(azimuth)) * cos(elevation);
            const float2 upright = float2(dot(horizontal, float2(.58f, .815f)), sin(elevation));
            const float2 drift = float2(.37f, -.53f) * age;
            const float broad = ImpactNoise(horizontal * 4.8f + drift);
            const float fine = ImpactNoise(upright * 7.2f + float2(7.1f, -3.8f) - drift);
            const float pools = smoothstep(.20f, .78f, broad * .55f + fine * .45f);
            const float crest = smoothstep(.18f, .91f, wave);
            const float3 ripple = lerp(float3(.14f, .67f, 1.82f), float3(.49f, 1.69f, 3.38f), pools);
            const float3 sheen = float3(.31f, 1.08f, 2.18f) * crest * (.21f + .15f * grid) * pools;
            const float visibility = smoothstep(-.17f, .19f, facing);
            light += (ripple * wave * (.29f + .23f * crest) + sheen) * visibility;
            coverage = max(coverage, wave * visibility * .59f);
        }
        return float4(light / max(coverage, .0001f), coverage * input.color.a);
    }
    if (input.texcoord.x >= 160.0f && input.texcoord.x <= 161.0f) {
        const float2 uv = float2(input.texcoord.x - 160.0f, input.texcoord.y);
        const float facing = input.color.r;
        const float age = input.color.g;
        const float azimuth = uv.x * 6.2831853f;
        const float glide = azimuth + uv.y * 2.85f - age * 1.82f - 1.44f;
        const float band = pow(saturate(.5f + .5f * cos(glide)), 2.7f);
        const float lobe = .64f + .36f * cos(azimuth * 2.0f - uv.y * 5.1f + age * .56f);
        const float height = smoothstep(.02f, .21f, uv.y) * (1.0f - smoothstep(.85f, 1.0f, uv.y));
        const float face = band * height * smoothstep(.02f, .34f, facing) * (.13f + .06f * lobe);
        const float shoulder = exp2(-pow((facing - .17f) / .225f, 2)) * smoothstep(-.07f, .13f, facing);
        const float arc = shoulder * height * (.034f + .24f * band) * lobe;
        const float coverage = face + arc;
        const float3 light = float3(.23f, .58f, 1.68f) * face + float3(.34f, .94f, 2.48f) * arc;
        return float4(light / max(.0001f, coverage), coverage * input.color.a);
    }
    const bool shieldWisp = input.texcoord.x >= 146.0f && input.texcoord.x <= 147.0f;
    if (shieldWisp || (input.texcoord.x >= 144.0f && input.texcoord.x <= 145.0f)) {
        const float2 p = float2(input.texcoord.x - (shieldWisp ? 146.5f : 144.5f), input.texcoord.y - .5f) * 2.0f;
        const float phase = input.color.r;
        const float seed = input.color.g * 2.71f;
        const float2 flow = p * float2(3.25f, 3.92f) + float2(seed + phase * .65f, seed * .61f - phase * 2.2f);
        const float coarse = ImpactNoise(flow);
        const float fine = ImpactNoise(flow * 2.36f + float2(7.4f, -4.6f));
        const float clouds = coarse * .66f + fine * .34f;
        const float density = smoothstep(.24f + phase * .13f, .74f, clouds);
        const float falloff = 1.0f - smoothstep(.17f, .99f, length(p) + (coarse - .5f) * .30f);
        const float edge = 1.0f - smoothstep(.82f, 1.0f, max(abs(p.x), abs(p.y)));
        const float3 blue = lerp(float3(.095f, .35f, .82f), float3(.21f, .78f, 1.63f), density);
        const float alpha = density * falloff * edge * input.color.b * input.color.a * (shieldWisp ? .45f : .51f);
        return float4(blue, alpha);
    }
    if (input.texcoord.x >= 148.0f && input.texcoord.x <= 149.0f) {
        const float2 p = float2(input.texcoord.x - 148.5f, input.texcoord.y - .5f) * 2.0f;
        const float heat = input.color.r;
        const float age = input.color.g;
        const float seed = input.color.b;
        const float r2 = dot(p, p);
        const float grain = ImpactNoise(p * 5.7f + float2(seed * 2.2f, age * -7.1f));
        const float core = exp2(-21.0f * r2) * (1.0f - smoothstep(.024f, .105f, age));
        const float halo = exp2(-5.6f * r2) * (.54f + .46f * grain) * heat;
        const float streak = exp2(-4.5f * abs(p.x) - 140.0f * p.y * p.y) * core;
        const float edge = 1.0f - smoothstep(.60f, .99f, r2);
        const float alpha = saturate(core + halo * .68f + streak * .26f) * edge * input.color.a;
        const float3 tint = lerp(float3(6.9f, 2.0f, .70f), float3(13.0f, 12.4f, 11.8f),
            saturate(core * 1.6f + streak * .25f));
        return float4(tint, alpha);
    }
    if (input.texcoord.x >= 150.0f && input.texcoord.x <= 151.0f) {
        const float along = input.texcoord.x - 150.0f;
        const float across = (input.texcoord.y * 2.0f - 1.0f) / lerp(.27f, .94f, along);
        const float core = exp2(-10.0f * across * across);
        const float halo = .32f * exp2(-3.2f * across * across);
        const float taper = smoothstep(0.0f, .75f, along) * (1.0f - smoothstep(.94f, 1.0f, along));
        const float3 tint = lerp(input.color.rgb, float3(9.5f, 7.0f, 4.6f), core * along * .78f);
        return float4(tint, (core + halo) * taper * input.color.a);
    }
    if (input.texcoord.x >= 154.0f && input.texcoord.x <= 155.0f) {
        const float across = (input.texcoord.x - 154.5f) * 2.0f;
        const float distance = input.texcoord.y;
        const float age = input.color.r;
        const float newCrack = 1.0f - smoothstep(.015f, .13f, max(0.0f, age - distance / 11.5f));
        const float notch = ImpactNoise(float2(distance * 10.0f, input.color.g)) - .5f;
        const float edge = 1.0f - smoothstep(.69f, .99f, abs(across));
        const float body = exp2(-across * across * 3.6f) * .47f;
        const float crackCore = exp2(-pow((across + notch * .25f) * 3.8f, 2));
        const float3 tint = lerp(float3(.21f, 2.55f, 6.30f), float3(6.7f, 9.3f, 12.0f),
            saturate(crackCore * (.34f + .66f * newCrack)));
        return float4(tint, (body + crackCore * .76f) * edge * input.color.a * input.color.b);
    }
    if (input.texcoord.x >= 156.0f && input.texcoord.x <= 157.0f) {
        const float2 p = float2(input.texcoord.x - 156.5f, (input.texcoord.y - .5f) * 1.1547005f);
        const float hex = max(abs(p.x), dot(abs(p), float2(.5f, .8660254f)));
        const float border = 1.0f - smoothstep(.024f, .094f, .5f - hex);
        const float glint = pow(saturate(1.0f - input.color.r), 1.6f);
        const float phase = input.color.b;
        const float stripe = 1.0f - smoothstep(.04f, .14f,
            abs(dot(p, float2(.78f, .63f)) - (input.color.g - .5f) * .64f + phase * .28f));
        const float3 face = lerp(float3(.13f, .77f, 2.52f), float3(.78f, 2.49f, 5.10f), stripe * .65f);
        const float3 rim = lerp(float3(.25f, 2.04f, 5.65f), float3(3.35f, 5.95f, 8.25f), glint);
        return float4(lerp(face, rim, border), (.20f + stripe * .13f + border * (.37f + .18f * glint)) * input.color.a);
    }
    if (input.texcoord.x >= 158.0f && input.texcoord.x <= 159.0f) {
        const float2 p = float2(input.texcoord.x - 158.5f, input.texcoord.y - .5f) * 2.0f;
        const float radial = length(p);
        const float phase = saturate(input.color.r / .78f);
        const float radius = lerp(.38f, .94f, 1.0f - (1.0f - phase) * (1.0f - phase));
        const float distance = radial - radius;
        const float edge = 1.0f - smoothstep(.86f, 1.0f, radial);
        const float core = exp2(-pow(distance * 44.0f, 2));
        const float halo = exp2(-pow(distance * 11.5f, 2)) * .46f;
        const float echo = exp2(-pow((distance + .10f + phase * .055f) * 26.0f, 2)) * phase * .42f;
        const float tick = .58f + .42f * pow(saturate(.5f + .5f * cos(atan2(p.y, p.x + .0001f) * 18.0f)), 5);
        const float3 tint = lerp(float3(.23f, 1.91f, 5.82f), float3(2.22f, 5.04f, 7.20f), core);
        return float4(tint, (core * tick + halo + echo) * edge * input.color.a);
    }
    if (input.texcoord.x >= 136.0f && input.texcoord.x <= 137.0f) {
        const float along = input.texcoord.x - 136.0f;
        const float across = abs(input.texcoord.y - .5f) * 2.0f;
        const float profile = across / lerp(.37f, 1.0f, along);
        const float core = exp2(-profile * profile * 12.0f);
        const float halo = exp2(-profile * profile * 3.5f) * .31f;
        const float ends = smoothstep(0.0f, .25f, along) * (1.0f - smoothstep(.85f, 1.0f, along));
        const float head = lerp(.16f, .91f, smoothstep(.24f, .90f, along));
        const float edge = 1.0f - smoothstep(.69f, 1.0f, across);
        const float3 color = lerp(input.color.rgb, float3(4.7f, 6.1f, 8.65f), core * head);
        return float4(color, (core * head + halo) * ends * edge * input.color.a);
    }
    if (input.texcoord.x >= 134.0f && input.texcoord.x <= 135.0f) {
        float2 p;
        float phase, seed;
        ImpactCoordinates(input.texcoord, 134.0f, p, phase, seed);
        float radius = length(p);
        float bearing = atan2(p.y, p.x + .0001f) + seed;
        float grain = ImpactNoise(p * 8.0f + seed);
        float warp = grain * .46f + radius * 1.15f;
        float fracture = abs(sin(bearing * 3.5f + warp));
        float lineWidth = max(.040f, min(fwidth(fracture), .23f));
        float arms = (1.0f - smoothstep(.035f, .055f + lineWidth, fracture)) *
            (1.0f - smoothstep(.24f, .84f, radius + grain * .12f));
        float front = abs(radius + (grain - .5f) * .145f - lerp(.14f, .83f, phase));
        float crest = (1.0f - smoothstep(.014f, .082f, front)) * smoothstep(.34f, .76f, grain);
        float core = exp2(-radius * radius * 24.0f) * .63f;
        float edge = 1.0f - smoothstep(.79f, .98f, radius);
        return float4(lerp(input.color.rgb, float3(3.7f, 5.9f, 8.2f), saturate(core + .49f * arms)),
            (core + arms * .58f + crest * .71f) * edge * input.color.a);
    }
    if (input.texcoord.x >= 132.0f && input.texcoord.x <= 133.0f) {
        float2 p;
        float phase, seed;
        ImpactCoordinates(input.texcoord, 132.0f, p, phase, seed);
        float height = saturate(.5f - .5f * p.y);
        float upperFade = smoothstep(.30f, .96f, height);
        float curl = sin(height * 8.7f - phase * 5.8f + seed) * smoothstep(.05f, .63f, height);
        float2 field = float2(p.x * 4.1f + seed, height * 5.2f - phase * 4.4f);
        float eddy = ImpactNoise(field * .67f + float2(13.8f, 3.4f)) - .5f;
        float center = curl * .32f + eddy * (.19f + .24f * height);
        float extent = lerp(.16f, .40f, height);
        float coreDist = (p.x - center) / extent;
        float core = exp2(-2.4f * coreDist * coreDist);
        // The higher stream peels away from the core and breaks into fine wisps.
        float split = sin(height * 6.5f - phase * 5.8f + seed + 1.9f) * (.12f + .38f * height);
        float strandDist = (p.x - center - split) / (.10f + .16f * height);
        float strand = exp2(-2.9f * strandDist * strandDist);
        float silhouettes = core + strand * smoothstep(.17f, .61f, height) * .84f;

        field.x += curl * .88f + eddy * 1.41f;
        float noise = ImpactNoise(field) * .52f + ImpactNoise(field * 2.0f + 7.3f) * .31f +
            ImpactNoise(field * 4.8f + 2.7f) * .17f;
        float breakup = smoothstep(.24f + height * .145f, .66f + height * .09f, noise);
        float edge = smoothstep(0.0f, .13f, height) * (1.0f - smoothstep(.82f, 1.0f, height)) *
            (1.0f - smoothstep(.75f, .99f, abs(p.x)));
        float density = silhouettes * breakup * edge * lerp(.72f, .20f, upperFade) * (1.0f - phase * .30f);
        float3 tint = lerp(float3(.46f, .77f, .98f), float3(.39f, .62f, .89f), upperFade);
        return float4(input.color.rgb * tint, density * input.color.a);
    }
    if (input.texcoord.x >= 128.0f && input.texcoord.x <= 129.0f) {
        const float2 p = float2(input.texcoord.x - 128.5f, input.texcoord.y - .5f) * 2.0f;
        const float distance = abs(p.x + p.y * .19f) * 1.30f + abs(p.y - .10f) * 1.13f;
        const float antialias = min(fwidth(distance), .38f);
        const float face = 1.0f - smoothstep(.78f, .92f + antialias, distance);
        const float glint = 1.0f - smoothstep(.055f, .29f, abs(p.x + p.y * .32f));
        const float facet = smoothstep(-.12f, .09f, p.x + p.y * .30f);
        const float halo = (1.0f - smoothstep(.74f, 1.18f, distance)) * .18f;
        const float3 color = input.color.rgb * (.54f + .46f * facet) + float3(1.72f, 1.85f, 2.0f) * glint;
        return float4(color, max(face, halo) * input.color.a);
    }
    if (input.texcoord.x >= 130.0f && input.texcoord.x <= 131.0f) {
        const float2 p = float2(input.texcoord.x - 130.5f, input.texcoord.y - .5f) * 2.0f;
        const float radiusSquared = dot(p, p);
        const float core = exp(-radiusSquared * 42.0f);
        const float halo = exp(-radiusSquared * 5.9f) * .53f;
        const float rays = exp(-abs(p.y) * 42.0f - abs(p.x) * 2.5f) * .33f;
        const float edge = 1.0f - smoothstep(.63f, 1.0f, radiusSquared);
        return float4(lerp(input.color.rgb, float3(7.4f, 9.6f, 13.2f), core),
            (core + halo + rays) * edge * input.color.a);
    }
    if (input.texcoord.x >= 124.0f && input.texcoord.x <= 125.0f) {
        float2 p;
        float phase, seed;
        ImpactCoordinates(input.texcoord, 124.0f, p, phase, seed);
        float angle = phase * 6.2831853f;
        float2 drift = float2(cos(angle), sin(angle));
        float2 field = p * float2(4.2f, 2.8f) + seed;
        float turbulence = ImpactNoise(field + drift * .72f) * .58f +
            ImpactNoise(field * 2.3f - drift * .52f) * .29f + ImpactNoise(field * 5.4f + drift) * .13f;
        float envelope = 1.0f - smoothstep(.21f, 1.0f, length(p));
        float wisps = smoothstep(.32f, .78f, turbulence) * envelope * envelope;
        return float4(input.color.rgb * lerp(.48f, 1.18f, turbulence), wisps * input.color.a);
    }
    if (input.texcoord.x >= 126.0f && input.texcoord.x <= 127.0f) {
        float2 p = abs(float2(input.texcoord.x - 126.5f, input.texcoord.y - .5f)) * 2.0f;
        float shape = p.x * 1.22f + p.y * .90f;
        float core = 1.0f - smoothstep(.12f, .56f, shape);
        float halo = (1.0f - smoothstep(.38f, 1.0f, length(p))) * .28f;
        const float3 hot = input.color.r > input.color.b ? float3(6.6f, 1.33f, .63f) : float3(2.5f, 4.1f, 6.0f);
        return float4(lerp(input.color.rgb, hot, core),
            (core + halo) * input.color.a);
    }
    if (input.texcoord.x >= 120.0f && input.texcoord.x <= 121.0f) {
        // The shock front expands in world space, exposing larger gaps as it cools.
        float2 p;
        float phase, seed;
        ImpactCoordinates(input.texcoord, 120.0f, p, phase, seed);
        const float radius = length(p);
        const float2 radial = p / max(radius, .0001f);
        const float angle = atan2(radial.y, radial.x + .0001f);
        const float roughness = ImpactNoise(radial * 8.0f + seed);
        const float distance = radius - (.79f + .028f * sin(angle * 5.0f + seed)
            + lerp(.028f, .082f, phase) * (roughness - .5f));
        const float erosion = .69f * sin(angle * 4.0f + seed)
            + .34f * sin(angle * 9.0f - seed) + .38f * (roughness - .5f);
        const float threshold = lerp(-.54f, .44f, phase);
        const float arcs = smoothstep(threshold, threshold + .20f, erosion);
        const float width = lerp(.048f, .015f, phase) + min(.063f, fwidth(distance) * .63f);
        const float edge = 1.0f - smoothstep(width * .25f, width * 1.20f, abs(distance));
        const float shoulder = (1.0f - smoothstep(width, width * 2.05f, abs(distance))) * .22f;
        const float3 color = input.color.rgb * (.80f + .35f * roughness + .18f * edge);
        return float4(color, (edge + shoulder) * arcs * input.color.a);
    }
    if (input.texcoord.x >= 122.0f && input.texcoord.x <= 123.0f) {
        // A tapered streak with a bright tip and a saturated wake.
        const float head = saturate(input.texcoord.x - 122.0f);
        const float cross = abs(input.texcoord.y * 2.0f - 1.0f);
        const float profile = cross / lerp(.19f, .79f, sqrt(head));
        const float core = exp(-profile * profile * 11.0f);
        const float halo = exp(-profile * profile * 2.8f) * .32f;
        const float taper = smoothstep(0.0f, .42f, head) * (1.0f - smoothstep(.79f, 1.0f, head));
        const float3 color = input.color.rgb * 1.35f + (.58f * core * head);
        return float4(color, (core * .80f + halo) * taper * input.color.a);
    }
    if(input.texcoord.x>=118.0f && input.texcoord.x<=119.0f) {
        // Red rims border the alpha-blended dark channel. Only the moving
        // leader and the impact glint carry white heat.
        const float u=input.texcoord.x-118.0f;
        const float v=abs(input.texcoord.y*2.0f-1.0f);
        const float aa=max(fwidth(v)*.55f,.045f);
        const float rim=1.0f-smoothstep(.055f,.14f+aa,abs(v-.48f));
        const float shoulder=exp(-pow((v-.48f)/.25f,2.0f))*.19f;
        const float hollow=smoothstep(.16f,.32f,v);
        const float end=smoothstep(0.0f,.055f,u)*(1.0f-smoothstep(.945f,1.0f,u));
        return float4(input.color.rgb,(rim+shoulder)*hollow*end*input.color.a);
    }
    const bool cartArcTip=input.texcoord.x>=116.0f && input.texcoord.x<=117.0f;
    if(cartArcTip || (input.texcoord.x>=114.0f && input.texcoord.x<=115.0f)) {
        const float u=input.texcoord.x-(cartArcTip?116.0f:114.0f);
        const float v=abs(input.texcoord.y*2.0f-1.0f);
        const float aa=max(fwidth(v)*.55f,.055f);
        const float core=1.0f-smoothstep(.10f,.22f+aa,v);
        const float halo=exp(-v*v*6.6f)*(1.0f-smoothstep(.75f,1.0f,v));
        const float end=smoothstep(0.0f,.055f,u)*(1.0f-smoothstep(.945f,1.0f,u));
        return float4(input.color.rgb,(core*.84f+halo*(cartArcTip?.12f:.31f))*end*input.color.a);
    }
    const bool violetDischarge=input.texcoord.x>=112.0f && input.texcoord.x<=113.0f;
    if(violetDischarge || (input.texcoord.x>=106.0f && input.texcoord.x<=107.0f)) {
        // The hollow discharge front has a hot edge and a thin shoulder.
        float2 p=float2(input.texcoord.x-(violetDischarge?112.5f:106.5f),input.texcoord.y-.5f)*2.0f;
        float angle=atan2(p.y,p.x);
        float r=length(p)-.016f*sin(angle*5.0f+.9f);
        float band=abs(r-.79f);
        float width=max(.032f,min(.105f,fwidth(r)*.65f));
        float crest=1-smoothstep(width*.27f,width*1.15f,band);
        float shoulder=(1-smoothstep(width,width*2.18f,band))*.29f;
        float arcs=.62f+.38f*smoothstep(-.54f,.63f,sin(angle*3.0f-.5f)+.24f*sin(angle*7.0f));
        float3 hotEdge=lerp(input.color.rgb,violetDischarge?float3(3.30f,1.37f,5.40f):float3(4.55f,1.71f,.28f),crest*.71f);
        return float4(hotEdge,(crest+shoulder)*arcs*input.color.a);
    }
    if(input.texcoord.x>=104.0f && input.texcoord.x<=105.0f) {
        // A small photographic glint pinned to the hot nose.
        float2 p=float2(input.texcoord.x-104.5f,input.texcoord.y-.5f)*2.0f;
        float horiz=exp(-abs(p.x)*3.9f-p.y*p.y*150.0f);
        float vert=exp(-abs(p.y)*5.5f-p.x*p.x*190.0f);
        float star=(horiz+vert*.60f)*(1-smoothstep(.70f,1.0f,length(p)));
        float3 tint=lerp(input.color.rgb,float3(5.3f,4.48f,3.27f),exp(-dot(p,p)*28.0f));
        return float4(tint,saturate(star)*input.color.a);
    }
    if(input.texcoord.x>=102.0f && input.texcoord.x<=103.0f) {
        // Curved, tapered pieces retain the colour of the orbiting shell.
        float2 p=float2(input.texcoord.x-102.5f,input.texcoord.y-.5f)*2.0f;
        float curve=p.y+.38f*p.x*p.x+.13f*p.x;
        float halves=1-smoothstep(.42f,1.0f,abs(p.x));
        float edge=abs(curve)/(.22f+halves*.29f);
        float width=max(.065f,min(.40f,fwidth(edge)*.60f));
        float chip=(1-smoothstep(.72f-width,.86f+width,edge))*halves;
        float fracture=exp(-pow((curve+.16f)/.18f,2.0f));
        float3 color=lerp(input.color.rgb*.57f,float3(4.8f,2.45f,.59f),fracture);
        return float4(color,chip*input.color.a);
    }
    const bool violetShell=input.texcoord.x>=110.0f && input.texcoord.x<=111.0f;
    if(violetShell || (input.texcoord.x>=100.0f && input.texcoord.x<=101.0f)) {
        // Shade the visible hemisphere with the shot's world heading in camera space.
        float packed=floor(input.texcoord.y*.5f);
        float clock=fmod(packed,64.0f)*(6.2831853f/64.0f);
        float heat=saturate(floor(packed/64.0f)/63.0f);
        float2 p=float2((input.texcoord.x-(violetShell?110.5f:100.5f))*2.0f,1.0f-frac(input.texcoord.y*.5f)*4.0f);
        float r=length(p);
        float aa=min(.14f,fwidth(r)*.65f);
        float body=1-smoothstep(.66f-aa,.72f+aa,r);
        float2 sphereUV=p/.71f;
        float3 normal=float3(sphereUV,sqrt(saturate(1-dot(sphereUV,sphereUV))));
        float heading=dot(normal,input.color.rgb);
        float ahead=smoothstep(-.52f,.88f,heading);
        float rim=smoothstep(.43f,.70f,r)*(.60f+.40f*ahead);
        float2 hotOffset=p-input.color.xy*.27f;
        float core=exp(-dot(hotOffset,hotOffset)*15.0f)*(1-smoothstep(.45f,.68f,r));
        float angle=atan2(p.y,p.x);
        float orbit=angle-clock;
        float sweepingArc=smoothstep(-.46f,.70f,sin(orbit*2.0f+.34f*sin(orbit*5.0f)));
        float flicker=.5f+.5f*sin(orbit*7.0f+clock*2.0f);
        float flameEdge=.69f+sweepingArc*(.075f+.071f*flicker);
        float flameDistance=abs(r-flameEdge);
        float crest=1-smoothstep(.024f,.084f+aa*.43f,flameDistance);
        float flame=crest*sweepingArc*(.69f+.31f*flicker)*smoothstep(.46f,.66f,r);
        float wake=exp(-flameDistance*flameDistance*59.0f)*sweepingArc*.30f;
        wake*=1-smoothstep(.88f,.99f,r);
        float3 shoulder=violetShell?
            lerp(float3(.42f,.035f,.99f),float3(1.05f,.23f,2.18f),ahead):
            lerp(float3(.96f,.18f,.017f),float3(2.08f,.66f,.073f),ahead);
        shoulder+=(violetShell?float3(.79f,.19f,1.38f):float3(1.08f,.40f,.052f))*rim;
        float whiteHot=smoothstep(.24f,.86f,heat);
        float3 white=violetShell?lerp(float3(.13f,.022f,.23f),float3(4.68f,4.16f,5.20f),whiteHot):
            lerp(float3(.18f,.009f,.004f),float3(5.3f,5.02f,4.5f),whiteHot);
        float3 shell=lerp(shoulder*lerp(.26f,1.0f,heat),white,core);
        float3 fire=violetShell?
            lerp(float3(1.35f,.13f,3.30f),float3(2.84f,.78f,4.72f),flame):
            lerp(float3(2.92f,.37f,.035f),float3(4.22f,1.68f,.26f),flame);
        float fireBlend=saturate(flame*.83f+wake*.42f)*(1-core);
        float halo=exp(-r*r*4.8f)*.39f*(1-smoothstep(.76f,1.0f,r));
        return float4(lerp(shell,fire,fireBlend),saturate(body+halo+(flame+wake)*.75f)*input.color.a);
    }
    if(input.texcoord.x>=98.0f && input.texcoord.x<=99.0f) {
        // A single shock front with a clear interior. World geometry owns its expansion.
        float2 p=float2(input.texcoord.x-98.5f,input.texcoord.y-.5f)*2.0f;
        float angle=atan2(p.y,p.x);
        float r=length(p)-.014f*sin(angle*5.0f+.7f);
        float width=max(.026f,min(.12f,fwidth(r)*.72f));
        float distance=abs(r-.79f);
        float band=1-smoothstep(width*.3f,width*1.2f,distance);
        float fringe=(1-smoothstep(width,width*2.35f,distance))*.23f;
        float sector=.74f+.26f*cos(angle*2.0f-.54f);
        return float4(input.color.rgb,(band+fringe)*sector*input.color.a);
    }
    const bool violetWake=input.texcoord.x>=108.0f && input.texcoord.x<=109.0f;
    if(violetWake || (input.texcoord.x>=96.0f && input.texcoord.x<=97.0f)) {
        // Anchor the wake at the shell. The thin end wavers and erodes into air.
        float clock=fmod(floor(input.texcoord.y*.5f),64.0f)*(6.2831853f/64.0f);
        float along=input.texcoord.x-(violetWake?108.0f:96.0f);
        float across=frac(input.texcoord.y*.5f)*4.0f-1.0f;
        float loose=1-smoothstep(.27f,.87f,along);
        across-=loose*(.24f*sin(along*16.0f+clock)+.09f*sin(along*25.0f+clock*2.0f));
        float width=lerp(.115f,.89f,pow(along,.85f));
        float v=across/width;
        float filament=exp(-v*v*6.8f);
        float glow=exp(-v*v*2.3f)*.30f;
        float ragged=.79f+.21f*sin(along*23.0f+clock*2.0f);
        float ends=smoothstep(.025f,.66f,along)*(1-smoothstep(.90f,1.0f,along))*lerp(1.0f,ragged,loose);
        float twist=.38f*sin(along*12.0f+clock*2.0f);
        float strand=exp(-pow((v-twist)*5.4f,2.0f));
        strand*=smoothstep(.16f,.77f,.5f+.5f*sin(along*20.0f+clock*3.0f));
        float3 hot=violetWake?float3(2.55f,1.0f,4.72f):float3(4.0f,2.15f,.70f);
        float3 color=lerp(input.color.rgb,hot,saturate(filament*along*.52f+strand*.51f));
        return float4(color,(filament+glow+strand*.30f)*ends*input.color.a);
    }
    if(input.texcoord.x>=94.0f && input.texcoord.x<=95.0f) {
        // One thin front, with feathered edges and a transparent centre.
        float2 p=(float2(input.texcoord.x-94.0f,input.texcoord.y)*2.0f)-1.0f;
        float radius=length(p);
        float distance=abs(radius-.81f);
        float width=max(.025f,fwidth(radius)*.66f);
        float rim=1-smoothstep(width*.35f,width*1.35f,distance);
        float fringe=(1-smoothstep(width,width*2.5f,distance))*.23f;
        float sector=.83f+.17f*cos(4.0f*atan2(p.y,p.x));
        return float4(input.color.rgb,(rim+fringe)*sector*input.color.a);
    }
    if(input.texcoord.x>=92.0f && input.texcoord.x<=93.0f) {
        float2 p;float phase,seed;
        ImpactCoordinates(input.texcoord,92,p,phase,seed);
        float y=.5f-.5f*p.y,clock=phase*16.0f;
        float bend=.075f*sin(y*30.0f+seed)+.047f*sin(y*104.0f-clock*2.7f);
        bend+=(ImpactNoise(float2(y*29.0f,clock*.37f)+seed)-.5f)*.16f;
        float x=p.x-bend;
        float aa=max(.016f,fwidth(x)*.56f);
        float core=exp(-pow(x/aa,2));
        float arc=exp(-pow((x-.14f*sin(y*61+clock))/max(.018f,aa*.67f),2));
        arc*=smoothstep(.33f,.68f,ImpactNoise(float2(y*14,clock*.6f)+seed+5));
        float heat=ImpactNoise(float2(p.x*9.0f,y*30-clock*1.65f)+seed);
        float fringe=exp(-x*x*7.0f)*smoothstep(.32f,.83f,heat);
        float glow=exp(-x*x*21.0f);
        float tip=1-smoothstep(.78f,1,y);
        float3 tint=lerp(float3(4.3f,.035f,.061f),float3(6.8f,1.18f,.47f),fringe*.68f);
        tint=lerp(tint,float3(8.0f,3.85f,3.18f),saturate(core+arc*.42f));
        return float4(tint * input.color.rgb,(core*.91f+arc*.50f+glow*.27f+fringe*.65f)*tip*input.color.a);
    }
    if(input.texcoord.x>57.5f && input.texcoord.x<59.5f) {
        // White-hot coherent core surrounded by a turbulent crimson sheath.
        float u=saturate(input.texcoord.x-58);
        float v=frac(input.texcoord.y*.5f)*4-1;
        float phase=fmod(floor(input.texcoord.y*.5f),32)/31;
        float noise=ImpactNoise(float2(u*43-phase*9,v*8+phase*3));
        float core=exp(-v*v*100);
        float sheath=exp(-v*v*5.5f)*(.55f+.45f*noise);
        float filaments=exp(-pow(abs(v)-.26f-.06f*sin(u*57-phase*17),2)*180)*noise;
        float ends=smoothstep(0,.012f,u)*(1-smoothstep(.94f,1,u));
        float3 color=lerp(input.color.rgb,float3(7.0f,6.8f,6.2f),smoothstep(.06f,.70f,core));
        return float4(color,saturate(core+sheath*.64f+filaments*.28f)*ends*input.color.a);
    }
    if(input.texcoord.x>=60.0f && input.texcoord.x<=61.0f) {
        float2 p;float phase,seed;
        ImpactCoordinates(input.texcoord,60,p,phase,seed);
        float radius=length(p);
        float noise=ImpactNoise(p*7+phase*3);
        float halo=exp(-radius*radius*5)*(.65f+.35f*noise);
        float core=exp(-radius*radius*75);
        float rays=(exp(-p.y*p.y*420)*exp(-p.x*p.x*5)+
            exp(-p.x*p.x*500)*exp(-p.y*p.y*8))*.24f;
        float edge=1-smoothstep(.72f,1,radius);
        return float4(lerp(input.color.rgb,float3(7.2f,7.0f,6.5f),core),
            saturate(halo*.6f+core+rays)*edge*input.color.a);
    }
    if(input.texcoord.x>=62.0f && input.texcoord.x<=63.0f) {
        float2 p;float phase,seed;
        ImpactCoordinates(input.texcoord,62,p,phase,seed);
        float r=length(p),angle=atan2(p.y,p.x);
        float front=.15f+.68f*sqrt(phase);
        float width=max(.018f+.055f*(1-phase),fwidth(r));
        float ring=exp(-pow((r-front)/width,2));
        float fragments=.35f+.65f*ImpactNoise(p*11+seed);
        float spokes=pow(saturate(sin(angle*13+seed)),18)*exp(-pow((r-front)/.19f,2))*.35f;
        return float4(input.color.rgb,(ring*fragments+spokes)*(1-smoothstep(.90f,1,r))*input.color.a);
    }
    if(input.texcoord.x>=70.0f && input.texcoord.x<=71.0f) {
        // The red front advances in the same direction as the charge packets.
        float u=input.texcoord.x-70.0f;
        float y=frac(input.texcoord.y*.5f)*4.0f-1.0f;
        float tick=fmod(floor(input.texcoord.y*.5f),64.0f);
        float clock=tick/64.0f;
        float seed=input.color.g;
        float heat=smoothstep(u+.01f,u+.14f,input.color.r);
        float leading=1.0f-smoothstep(.035f,.15f,abs(input.color.r-u-.064f));
        float packet=pow(.5f+.5f*cos(6.2831853f*(3.0f*u-clock)),5.0f);
        float jitter=ImpactNoise(float2(u*26.0f,floor(tick*.52f))+seed*7.11f)-.5f;
        float seam=y-.13f*sin(u*28.0f-clock*6.2831853f)-jitter*(.62f*heat+.30f*leading);
        float hot=exp(-seam*seam*22.0f);
        float glow=exp(-y*y*4.6f);
        float ends=smoothstep(0.0f,.045f,u)*(1.0f-smoothstep(.94f,1.0f,u));
        float3 plasma=lerp(float3(.24f,2.2f,4.8f),float3(6.6f,.34f,.073f),heat);
        float3 white=lerp(float3(5.5f,5.8f,6.2f),float3(7.8f,3.6f,2.55f),heat);
        float3 color=lerp(plasma,white,hot*saturate(packet*.64f+leading*.48f));
        float density=glow*lerp(.30f,.39f,input.color.b)+hot*(.28f+.66f*packet+.32f*leading);
        return float4(color,density*ends*input.color.a);
    }
    if(input.texcoord.x>=68.0f && input.texcoord.x<=69.0f) {
        float u=input.texcoord.x-68.0f;
        float v=input.texcoord.y*2.0f-1.0f;
        float profile=exp(-v*v*8.0f)*(1.0f-smoothstep(.80f,1.0f,abs(v)));
        return float4(input.color.rgb,profile*(1.0f-smoothstep(.97f,1.0f,u))*input.color.a);
    }
    if(input.texcoord.x>=66.0f && input.texcoord.x<=67.0f) {
        float u=input.texcoord.x-66.0f;
        float y=frac(input.texcoord.y*.5f)*4.0f-1.0f;
        float clock=fmod(floor(input.texcoord.y*.5f),64.0f)/64.0f;
        float packet=pow(.5f+.5f*cos(6.2831853f*(3.0f*u-clock)),5.0f);
        float seam=y-.15f*sin(31.0f*u-6.2831853f*clock);
        float hot=exp(-seam*seam*18.0f);
        float glow=exp(-y*y*4.6f);
        float ends=smoothstep(.0f,.05f,u)*(1.0f-smoothstep(.94f,1.0f,u));
        return float4(lerp(input.color.rgb,float3(5.5f,5.8f,6.2f),hot*packet*.76f),
            (glow*.33f+hot*(.25f+.68f*packet))*ends*input.color.a);
    }
    if(input.texcoord.x>=72.0f && input.texcoord.x<=73.0f) {
        // One cross-section for every segment of the curved ion wake.
        float v=2.0f*input.texcoord.y-1.0f;
        float core=exp(-v*v*22.0f);
        float halo=exp(-v*v*3.8f)*(1.0f-smoothstep(.72f,1.0f,abs(v)));
        return float4(lerp(input.color.rgb,float3(1.18f,2.1f,4.6f),core),
            (core*.78f+halo*.39f)*input.color.a);
    }
    if (input.texcoord.x >= 218.0f && input.texcoord.x <= 219.0f) {
        const float along = input.texcoord.x - 218.0f;
        const float across = input.texcoord.y * 2.0f - 1.0f;
        const float core = exp(-across * across * 12.0f);
        const float halo = exp(-across * across * 3.8f) *
            (1.0f - smoothstep(.73f, 1.0f, abs(across)));
        const float ageFade = smoothstep(0.0f, 0.77f, along);
        return float4(input.color.rgb, (core * .76f + halo * .24f) * ageFade * input.color.a);
    }
    if(input.texcoord.x>=74.0f && input.texcoord.x<=75.0f) {
        // A compact laser bolt with a tight white core and a cyan shoulder.
        float along=input.texcoord.x-74.0f;
        float across=input.texcoord.y*2.0f-1.0f;
        float width=lerp(.50f,1.0f,smoothstep(.05f,.78f,along));
        float tip=(max(0.0f,along-.86f)/.14f);
        float radiusSquared=across*across/(width*width)+tip*tip;
        float core=exp(-radiusSquared*14.0f);
        float shoulder=exp(-radiusSquared*3.5f)*.50f;
        float envelope=smoothstep(0.0f,.22f,along)*(1.0f-smoothstep(.68f,1.0f,radiusSquared));
        float3 color=lerp(input.color.rgb,float3(4.75f,5.45f,5.65f),core);
        return float4(color,saturate(core+shoulder)*envelope*input.color.a);
    }
    if(input.texcoord.x>=76.0f && input.texcoord.x<=77.0f) {
        float2 p; float phase,seed;
        ImpactCoordinates(input.texcoord,76.0f,p,phase,seed);
        float r=length(p),angle=atan2(p.y,p.x);
        float2 flow=p*5.2f+float2(seed,-seed*.73f)-float2(0,phase*1.3f);
        float noise=ImpactNoise(flow);
        float edge=.68f+.10f*sin(angle*5.0f+seed+phase*1.8f)+.07f*sin(angle*8.0f-seed);
        edge+=(noise-.5f)*.19f;
        float band=(r-edge)/(.24f-phase*.11f);
        float shell=exp(-band*band);
        float tongues=smoothstep(.12f,.78f,noise+.18f*sin(angle*3.0f+seed));
        float streak=abs(ImpactNoise(flow*2.2f+phase*2.0f)-.51f);
        float filaments=(1-smoothstep(.018f,.082f,streak))*shell*tongues;
        float core=exp(-r*r*11.0f)*(1-smoothstep(.07f,.39f,phase));
        float glow=exp(-r*r*3.0f)*(.19f+.37f*noise)*(1-phase);
        float3 green=lerp(float3(.10f,2.35f,1.09f),float3(1.46f,4.4f,2.67f),filaments);
        return float4(lerp(green,float3(5.1f,5.3f,3.9f),saturate(core*1.7f)),
            saturate(shell*tongues*.83f+filaments*.33f+core+glow)*
            (1-smoothstep(.86f,1.0f,r))*input.color.a);
    }
    if(input.texcoord.x>63.5f)return RenderRailEnergyShield(input.texcoord,input.color);
    if(input.texcoord.x>=50.0f && input.texcoord.x<=51.0f) {
        float u=input.texcoord.x-50.0f;
        float v=frac(input.texcoord.y*.5f)*4.0f-1.0f;
        float clock=fmod(floor(input.texcoord.y*.5f),64.0f)/64.0f*6.2831853f;
        float turbulence=.08f*sin(62.0f*u-clock)+.046f*sin(131.0f*u-clock*2.0f);
        float radius=abs(v-turbulence);
        float cloud=ImpactNoise(float2(110.0f*u,9.0f*v)+float2(cos(clock),sin(clock))*2.5f);
        float flare=exp(-radius*radius*8.8f);
        float shell=exp(-radius*radius*3.3f)*(.28f+.72f*cloud);
        float fibres=pow(.5f+.5f*sin(v*27.0f+u*89.0f-clock*2.0f),6.0f);
        float edge=(1.0f-smoothstep(.68f,1.0f,abs(v)))*(1.0f-smoothstep(.93f,1.0f,u));
        float3 hot=input.color.rgb+float3(1.6f,.46f,.18f)*flare*fibres;
        return float4(hot,(flare*.60f+shell*.58f)*edge*input.color.a);
    }
    if(input.texcoord.x>=56.0f && input.texcoord.x<=57.0f) {
        float2 p=float2((input.texcoord.x-56.5f)*2,frac(input.texcoord.y*.5f)*4-1);
        float packed=floor(input.texcoord.y*.5f);
        float clock=fmod(packed,64.0f)/64.0f*6.2831853f;
        float seed=floor(packed/64.0f)*1.73f;
        float2 arc=FangOrbitArc(p,clock+seed,clock,seed);
        arc+=FangOrbitArc(p,-clock*.5f+seed+1.42f,-clock,seed+3.5f)*.72f;
        float3 color=lerp(input.color.rgb,float3(3.1f,.54f,.47f),saturate(arc.x));
        return float4(color,saturate(arc.x*.79f+arc.y*.31f)*input.color.a);
    }
    if(input.texcoord.x>=54.0f && input.texcoord.x<=55.0f) {
        float along=input.texcoord.x-54.0f, across=frac(input.texcoord.y*.5f)*4-1;
        float packed=floor(input.texcoord.y*.5f);
        float phase=fmod(packed,32.0f)/31.0f,seed=floor(packed/32.0f)*3.17f;
        float displacement=(ImpactNoise(float2(along*11,seed+phase*6))-.5f)*.90f;
        displacement*=sin(along*3.14159265f);
        float d=across-displacement;
        float core=exp(-d*d*95),halo=exp(-d*d*10)*.23f;
        float branch=d+.43f*sin(along*8+seed);
        float fork=exp(-branch*branch*180)*smoothstep(.12f,.35f,along)*(1-smoothstep(.64f,.88f,along));
        // A gap opens in the arc as the shot pulls free from the muzzle.
        float gap=smoothstep(.35f,.72f,phase)*.22f;
        float intact=smoothstep(gap,gap+.04f,abs(along-.5f));
        float ends=smoothstep(0,.045f,along)*(1-smoothstep(.94f,1,along));
        float3 color=lerp(input.color.rgb,float3(4.6f,.82f,.67f),core*.8f);
        return float4(color,(core+halo+fork*.57f)*ends*lerp(1,intact,smoothstep(.35f,.50f,phase))*input.color.a);
    }
    if(input.texcoord.x>51.5f && input.texcoord.x<53.5f) {
        // Soft rising vent vapor. Geometry carries the paused gameplay age;
        // this shader has no independent clock and no projectile-shaped head.
        float2 p=float2((input.texcoord.x-52.5f)*2,input.texcoord.y*2-1);
        float width=.48f+.14f*(1-p.y);
        float flow=ImpactNoise(p*float2(4,3)+8.7f);
        float edge=exp(-pow((p.x+.10f*sin(p.y*5))/width,2)*3.5f);
        float ends=(1-smoothstep(.55f,1,abs(p.y)));
        return float4(input.color.rgb,edge*ends*(.45f+.55f*flow)*input.color.a);
    }
    if(input.texcoord.x>45.5f && input.texcoord.x<49.5f) {
        bool cracked=input.texcoord.x>47.5f;
        float baseX=cracked?48:46;
        float2 p=float2((input.texcoord.x-baseX-.5f)*2,frac(input.texcoord.y*.5f)*4-1);
        float packed=floor(input.texcoord.y*.5f),clock=fmod(packed,64)/64*6.2831853f;
        float seed=floor(packed/64)*1.713f,r=length(p),angle=atan2(p.y,p.x);
        float radius=.76f+.025f*sin(angle*3+clock+seed);
        float width=max(.025f,fwidth(r));
        float arc=exp(-pow((r-radius)/width,2));
        float gaps=smoothstep(-.25f,.55f,sin(angle*3+clock*.4f+seed));
        if(cracked)gaps*=smoothstep(-.1f,.6f,sin(angle*5-seed));
        float crack=cracked?exp(-pow(p.x+.14f*sin(p.y*8+seed),2)*500)*smoothstep(.25f,.7f,r):0;
        float a=(arc*gaps+crack*.65f)*(1-smoothstep(.9f,1,r))*input.color.a;
        return float4(input.color.rgb+float3(.20f,.12f,.20f)*(arc+crack),a);
    }
    if(input.texcoord.x>=44.0f && input.texcoord.x<=45.0f) {
        // Contact spark. R and G carry energy and heat; alpha carries age fade.
        float along = input.texcoord.x - 44.0f;
        float across = input.texcoord.y * 2.0f - 1.0f;
        float width = lerp(0.07f, 0.9f, sqrt(along)) * (1.0f - 0.55f * smoothstep(0.87f, 1.0f, along));
        float transverse = across / width;
        float core = exp(-transverse * transverse * 11.0f);
        float halo = exp(-transverse * transverse * 2.8f) * 0.24f;
        float tip = core * smoothstep(0.5f, 0.92f, along) * input.color.g;
        float3 amber = lerp(float3(1.8f, 0.23f, 0.024f), float3(3.3f, 1.28f, 0.18f), input.color.g);
        float3 color = lerp(amber, float3(5.2f, 4.45f, 2.55f), tip) * input.color.r;
        float ends = smoothstep(0.0f, 0.52f, along) * (1.0f - smoothstep(0.91f, 1.0f, along));
        return float4(color, (core + halo) * ends * input.color.a);
    }
    if(input.texcoord.x>41.5f) {
        // Thin world-space near-ground streak, with no round projectile head.
        float u=saturate(input.texcoord.x-42),v=input.texcoord.y*2-1;
        float ends=smoothstep(0,0.18f,u)*(1-smoothstep(0.72f,1,u));
        return float4(input.color.rgb,exp(-v*v*7)*ends*input.color.a);
    }
    if(input.texcoord.x>39.5f) {
        // Original turbulent underbody plume: anchored hot root, longitudinal
        // fibers and a broken fading tail. Simulation time pauses with play.
        float u=saturate(input.texcoord.x-40);
        float across=frac(input.texcoord.y*0.5f)*4-1;
        const float detached = step(128.0f, input.texcoord.y);
        float clock=fmod(floor(input.texcoord.y*0.5f),64)/64*6.2831853f;
        // u=1 is the aperture; increasing phase must carry both filaments
        // toward u=0 (the tail), rather than sending one back into the nozzle.
        float wave=sin(u*23+clock*5)*0.055f+sin(u*37+clock*7)*0.025f;
        float noise=ImpactNoise(float2(u*17+cos(clock)*3,across*4+sin(clock)*2));
        // The head is finite-width and luminous all the way to the metal
        // lip. Only the tail breaks up; the root must never dissolve away.
        float width=lerp(0.85f,0.52f,u);
        float edge=exp(-pow((across+wave)/width,2)*4);
        float core=exp(-pow((across-wave*0.5f)/width,2)*38);
        float tail=smoothstep(0,0.30f,u);
        float diamonds=0.80f+0.20f*pow(0.5f+0.5f*cos(u*35+clock*6),4);
        float root=exp(-pow((u-0.88f)/0.17f,2));
        float flowing=.5f+.5f*sin(u*51+clock*9+across*3);
        float fibers=lerp(0.55f+0.30f*noise+0.15f*flowing,1.0f,smoothstep(0.70f,1.0f,u));
        float3 color=lerp(input.color.rgb,float3(2.8f,3.0f,3.1f),core*(0.28f+u*0.55f)*(1.0f-.76f*detached));
        const float rootFade = 1.0f - detached * smoothstep(.71f, 1.0f, u);
        return float4(color,(edge*0.52f+core*(0.48f+root*0.20f))*rootFade*tail*fibers*diamonds*input.color.a);
    }
    if(input.texcoord.x>37.5f) {
        // A concentrated spear of light with ragged secondary filaments.
        // Tapered ends and empty shoulders keep the enemy silhouette visible.
        float along=(input.texcoord.x-38.5f)*2,across=(input.texcoord.y-0.5f)*2;
        float taper=pow(saturate(1-abs(along)),0.55f);
        float width=0.08f+0.92f*taper;
        float core=exp(-pow(across/width,2)*24);
        float fringe=ImpactNoise(float2(along*15,across*4)+11.3f);
        float fibers=exp(-pow((abs(across)-0.32f*width)/width,2)*75)*fringe*0.22f;
        float halo=exp(-pow(across/width,2)*3.5f)*0.17f;
        float ends=1-smoothstep(0.84f,1,abs(along));
        return float4(lerp(input.color.rgb,float3(3.8f,4.0f,4.2f),core*0.88f),
            (core+halo+fibers)*ends*taper*input.color.a);
    }
    if(input.texcoord.x>35.5f) {
        // A torn, oblique shock sheet: unequal fronts with negative space,
        // followed by erosion. Avoid a complete HUD-like circular ring.
        float2 p;float phase,seed;
        ImpactCoordinates(input.texcoord,36.0f,p,phase,seed);
        float noise=ImpactNoise(p*5+seed+phase*0.8f);
        float2 q=float2(p.x,p.y+0.10f*sin(p.x*5+seed));
        float r=length(q*float2(0.94f,1.25f)),angle=atan2(q.y,q.x);
        float frontRadius=0.18f+0.60f*sqrt(phase)+0.055f*sin(angle*3+seed);
        float width=max(0.025f+0.055f*(1-phase),fwidth(r)*0.8f);
        float front=exp(-pow((r-frontRadius)/width,2));
        float broken=smoothstep(0.15f,0.67f,noise+0.16f*sin(angle*2+seed));
        float wake=exp(-pow((r-frontRadius+0.08f)/0.16f,2))*0.23f;
        float spine=exp(-q.y*q.y*180)*(1-smoothstep(0.25f,0.88f,abs(q.x)))*(1-phase)*0.28f;
        float alpha=((front+wake)*broken+spine)*(1-smoothstep(0.90f,1.0f,r))*input.color.a;
        float3 color=lerp(input.color.rgb,float3(2.8f,3.2f,3.5f),front*broken*0.65f);
        return float4(color,alpha);
    }
    if(input.texcoord.x>33.5f) {
        float2 p=float2((input.texcoord.x-34.5f)*2.0f,frac(input.texcoord.y*0.5f)*4.0f-1.0f);
        float packed=floor(input.texcoord.y*0.5f);
        float clock=fmod(packed,64.0f)/64.0f*6.2831853f,seed=floor(packed/64.0f)*1.713f;
        float r=length(p),angle=atan2(p.y,p.x);
        float noise=ImpactNoise(p*4+float2(cos(clock),sin(clock))+seed);
        float radius=0.73f+0.07f*sin(angle*3+clock+seed)+0.025f*sin(angle*7-clock);
        float width=max(0.035f+0.022f*noise,fwidth(r)*0.75f);
        float filament=exp(-(r-radius)*(r-radius)/(width*width));
        float broken=smoothstep(-0.12f,0.64f,sin(angle*2+clock+seed)+0.22f*sin(angle*5-seed));
        float shoulder=exp(-(r-radius)*(r-radius)*80.0f)*0.18f;
        float opacity=(filament+shoulder)*broken*(1-smoothstep(0.88f,1.0f,r));
        return float4(lerp(input.color.rgb,float3(2.4f,1.15f,0.20f),filament*0.40f),opacity*input.color.a);
    }
    if(input.texcoord.x>31.5f) {
        float along=saturate(input.texcoord.x-32.0f),across=input.texcoord.y*2-1;
        float width=lerp(0.08f,0.85f,along);
        float edge=exp(-across*across/(width*width)*4.5f);
        float fade=smoothstep(0.0f,0.30f,along)*(1-smoothstep(0.88f,1.0f,along));
        return float4(input.color.rgb,edge*fade*input.color.a);
    }
    if(input.texcoord.x>29.5f) {
        // Internal core rupture: a white-hot seed expands into turbulent,
        // cooling lobes. Geometry supplies staggered births and world drift.
        float2 p;float phase,seed;
        ImpactCoordinates(input.texcoord,30.0f,p,phase,seed);
        float2 flow=p*3.9f+float2(seed,seed*0.61f)-float2(0,phase*1.6f);
        float coarse=ImpactNoise(flow);
        float fine=ImpactNoise(flow*2.7f+seed+phase*2.3f);
        float angle=atan2(p.y,p.x);
        float radius=length(p)+0.15f*sin(angle*5+seed)+0.07f*cos(angle*9-seed);
        float field=radius+(coarse-0.5f)*0.28f+(fine-0.5f)*0.10f;
        float silhouette=1-smoothstep(0.57f,0.95f,field);
        float density=coarse*0.60f+fine*0.20f+(1-radius)*0.50f;
        float erosion=smoothstep(0.25f,1.0f,phase)*0.94f;
        float matter=smoothstep(erosion-0.12f,erosion+0.16f,density);
        float heat=saturate((1-radius)*0.65f+coarse*0.40f-phase*0.85f);
        float3 color=lerp(float3(1.35f,0.065f,0.008f),float3(3.8f,1.05f,0.09f),smoothstep(0.05f,0.65f,heat));
        float hot=(1-smoothstep(0.12f,0.52f,radius))*(1-smoothstep(0.08f,0.32f,phase));
        color=lerp(color,float3(4.4f,3.7f,2.6f),hot);
        return float4(color*input.color.rgb,silhouette*matter*input.color.a);
    }
    if(input.texcoord.x>27.5f) {
        float along=(input.texcoord.x-28.5f)*2.0f;
        float across=(input.texcoord.y-0.5f)*2.0f;
        float taper=sqrt(saturate(1.0f-along*along));
        float width=0.06f+0.94f*taper;
        float core=exp(-across*across/(width*width)*14.0f);
        float shoulder=exp(-across*across/(width*width)*3.6f)*0.28f;
        float ends=1-smoothstep(0.82f,1.0f,abs(along));
        float3 color=lerp(input.color.rgb,float3(4.0f,3.8f,3.4f),core);
        return float4(color,(core+shoulder)*ends*taper*input.color.a);
    }
    if(input.texcoord.x>25.5f) {
        // Short laser pulse with a bright core and a saturated green edge.
        float2 p=float2(input.texcoord.x-26.5f,input.texcoord.y-0.5f)*2.0f;
        float end=max(0.0f,abs(p.x)-0.83f)/0.17f;
        float d2=end*end+p.y*p.y;
        float edge=1.0f-smoothstep(.53f,1.0f,sqrt(d2));
        float core=exp(-d2*16.0f);
        float3 highlight=input.color.rgb*float3(4.0f,1.16f,2.1f);
        return float4(lerp(input.color.rgb,highlight,core),edge*input.color.a);
    }
    if(input.texcoord.x>23.5f) {
        // Small faceted energy fragments, with a sharp centre and soft edges.
        float2 p=float2(input.texcoord.x-24.5f,input.texcoord.y-0.5f)*2.0f;
        float diamond=abs(p.x)*0.70f+abs(p.y);
        float edge=1-smoothstep(0.55f,1.0f,diamond);
        float core=exp(-dot(p,p)*7.0f);
        return float4(lerp(input.color.rgb,float3(3.6f,3.8f,4.0f),core),edge*input.color.a);
    }
    if(input.texcoord.x>21.5f) {
        float2 p;float phase,seed;
        ImpactCoordinates(input.texcoord,22.0f,p,phase,seed);
        float r=length(p),angle=atan2(p.y,p.x);
        float noise=ImpactNoise(p*5.0f+float2(seed,seed*0.43f));
        float radius=0.22f+0.64f*pow(phase,0.55f);
        radius+=0.035f*sin(angle*5+seed)+0.018f*sin(angle*11-seed);
        float width=lerp(0.075f,0.018f,phase);
        float front=exp(-(r-radius)*(r-radius)/(width*width));
        float gaps=smoothstep(0.30f,0.62f,noise);
        float alpha=front*gaps*(1-smoothstep(0.93f,1.0f,r))*input.color.a;
        return float4(input.color.rgb,alpha);
    }
    if(input.texcoord.x>19.5f) {
        // A lumpy, eroding impact volume rather than a smooth circular glow.
        float2 p;float phase,seed;
        ImpactCoordinates(input.texcoord,20.0f,p,phase,seed);
        float angle=atan2(p.y,p.x);
        float noise=ImpactNoise(p*4.8f+float2(seed,seed*0.73f));
        float fine=ImpactNoise(p*12.0f+seed+phase*1.4f);
        float lobe=0.64f+0.10f*sin(angle*5+seed)+0.06f*cos(angle*9+seed*1.9f);
        float radial=length(p)/lobe;
        float field=radial+(noise-0.5f)*0.24f+fine*0.10f;
        float silhouette=1-smoothstep(0.70f,1.0f,field);
        float erosion=smoothstep(0.28f,1.0f,phase)*1.10f;
        float matter=noise*0.65f+(1-radial)*0.75f;
        float dissolved=smoothstep(erosion-0.14f,erosion+0.10f,matter);
        float core=(1-smoothstep(0.12f,0.60f,radial))*(1-phase);
        float3 color=lerp(input.color.rgb*(0.75f+0.35f*fine),float3(4.8f,4.9f,5.0f),core);
        return float4(color,silhouette*dissolved*input.color.a);
    }
    if(input.texcoord.x>17.5f) {
        // A sharp tapered core-break cut, with a restrained cyan shoulder.
        float along=(input.texcoord.x-18.0f)*2.0f-1.0f;
        float across=input.texcoord.y*2.0f-1.0f;
        float taper=pow(saturate(1.0f-abs(along)),0.58f);
        float width=0.10f+0.90f*taper;
        float core=exp(-across*across/(width*width)*18.0f);
        float halo=exp(-across*across/(width*width)*4.0f)*0.34f;
        float ends=1.0f-smoothstep(0.86f,1.0f,abs(along));
        float3 color=lerp(input.color.rgb,float3(3.0f,3.1f,3.2f),core);
        return float4(color,(core+halo)*ends*taper*input.color.a);
    }
    if(input.texcoord.x>15.5f) {
        float2 p=float2(input.texcoord.x-16.5f,input.texcoord.y-0.5f)*2.0f;
        float glow=exp(-dot(p,p)*4.0f)*(1-smoothstep(0.65f,1.0f,length(p)));
        return float4(input.color.rgb,glow*input.color.a);
    }
    if(input.texcoord.x>13.5f) {
        float across=input.texcoord.y*2.0f-1.0f;
        float glow=exp(-across*across*6.0f)*(1-smoothstep(0.75f,1.0f,abs(across)));
        return float4(input.color.rgb,glow*input.color.a);
    }
    if(input.texcoord.x>11.5f) {
        float along=input.texcoord.x-12.0f;
        float across=input.texcoord.y*2.0f-1.0f;
        float ends=smoothstep(0.0f,0.18f,along)*(1.0f-smoothstep(0.70f,1.0f,along));
        return float4(input.color.rgb,exp(-across*across*5.0f)*ends*input.color.a);
    }
    if(input.texcoord.x>9.5f) {
        float along=input.texcoord.x-10.0f;
        float across=abs(input.texcoord.y*2.0f-1.0f);
        float pulse=smoothstep(0.0f,0.12f,along)*(1.0f-smoothstep(0.55f,1.0f,along));
        float core=exp(-across*across*12.0f);
        float edge=1.0f-smoothstep(0.75f,1.0f,across);
        return float4(lerp(input.color.rgb,float3(2.2f,1.7f,0.90f),core),
            pulse*(0.35f+0.65f*core)*edge*input.color.a);
    }
    if(input.texcoord.x>7.5f) {
        float2 p=float2(input.texcoord.x-8.5f,input.texcoord.y-0.5f)*2.0f;
        float edge=1.0f-smoothstep(0.65f,1.0f,abs(p.x));
        float glow=exp(-p.y*p.y*5.0f)*edge;
        return float4(input.color.rgb,glow*input.color.a);
    }
    if(input.texcoord.x>5.5f) {
        float2 p=float2(input.texcoord.x-6.5f,input.texcoord.y-0.5f)*2.0f;
        float noise=ImpactNoise(p*5.1f+13.7f);
        float radius=length(p)+0.12f*(noise-0.5f);
        float glow=exp(-radius*radius*3.2f)*(1.0f-smoothstep(0.65f,1.0f,radius));
        return float4(input.color.rgb*(0.70f+noise*0.55f),glow*input.color.a);
    }
    if(input.texcoord.x>3.5f) {
        float2 p=float2(input.texcoord.x-4.5f,input.texcoord.y-0.5f)*2.0f;
        float radius=length(p);
        float core=exp(-dot(p,p)*5.5f);
        float halo=exp(-dot(p,p)*2.2f)*(1.0f-smoothstep(0.72f,1.0f,radius));
        float3 color=lerp(input.color.rgb*1.2f,float3(1.7f,1.35f,0.90f),core);
        return float4(color,(halo*0.70f+core*0.65f)*input.color.a);
    }
    if(input.texcoord.x>1.5f) {
        float2 p=float2(input.texcoord.x-2.5f,input.texcoord.y-0.5f)*2.0f;
        float core=exp(-dot(p,p)*12.0f);
        float glow=exp(-dot(p,p)*4.0f)*(1.0f-smoothstep(0.6f,1.0f,length(p)));
        return float4(lerp(input.color.rgb,float3(1.9f,1.55f,1.1f),core),glow*input.color.a);
    }
    float width=lerp(1.0f,0.18f,smoothstep(0.12f,1.0f,input.texcoord.x));
    float across=abs(input.texcoord.y*2.0f-1.0f)/width;
    float head=smoothstep(0.0f,0.065f,input.texcoord.x);
    float tail=pow(saturate(1.0f-input.texcoord.x),0.55f);
    float halo=exp(-across*across*3.5f)*(1.0f-smoothstep(0.65f,1.0f,across));
    float core=exp(-across*across*10.0f);
    float alpha=head*tail*(halo*0.65f+core*0.88f)*input.color.a;
    float3 color=lerp(input.color.rgb,float3(1.4f,1.20f,0.85f),core*0.9f);
    return float4(color,alpha);
}
