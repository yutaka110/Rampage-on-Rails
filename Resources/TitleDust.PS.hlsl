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
float4 main(PixelInput input) : SV_TARGET0 {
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
            const float3 toLight = samplePosition - ignition;
            const float glow = exp2(-dot(toLight, toLight) * 1.72f);
            const float cells = smoothstep(.40f, .76f, .53f * fine + .47f * broad);
            const float hottest = smoothstep(.15f, .60f, glow * cells * heat);
            const float3 embers = lerp(float3(1.18f, .39f, 3.48f), float3(13.0f, 11.5f, 17.0f), hottest);
            const float shade = .55f + .74f * fine + .27f * smoothstep(.08f, .88f, -samplePosition.y);
            const float3 sampleColor = float3(.019f, .023f, .041f) * shade +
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
