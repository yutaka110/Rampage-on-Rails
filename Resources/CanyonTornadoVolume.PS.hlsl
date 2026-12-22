Texture2D<float> gDepth : register(t0);

cbuffer TornadoFrame : register(b0) {
    float4x4 gInverseViewProjection;
    float4 gEyeAndAge;
    float4 gGroundAndHeight;
    float4 gSunAndVisibility;
    float4 gDischargeAndFlash;
    float4 gFlowTiming; // Intake radius, throat radius, intake seconds, climb speed.
    float4 gFlowMotion; // Outer and inner turn speeds, lift height and ease.
    float4 gMiddleArc[4]; // Arc knots and inverse squared segment lengths. The final w stores distant scale (0 for foreground).
};

struct PixelInput { float4 position : SV_POSITION; float2 uv : TEXCOORD0; };

float Hash(float3 p) {
    p = frac(p * .1031f);
    p += dot(p, p.yzx + 33.33f);
    return frac((p.x + p.y) * p.z);
}

float Noise(float3 p) {
    const float3 base = floor(p);
    float3 f = frac(p);
    f = f * f * (3.0f - 2.0f * f);
    const float a = lerp(lerp(Hash(base), Hash(base + float3(1,0,0)), f.x),
        lerp(Hash(base + float3(0,1,0)), Hash(base + float3(1,1,0)), f.x), f.y);
    const float b = lerp(lerp(Hash(base + float3(0,0,1)), Hash(base + float3(1,0,1)), f.x),
        lerp(Hash(base + float3(0,1,1)), Hash(base + float3(1,1,1)), f.x), f.y);
    return lerp(a, b, f.z);
}

float AlongTrailNoise(float along, float seed) {
    const float cell = floor(along);
    const float f = frac(along);
    return lerp(Hash(float3(cell, seed, 5.7f)), Hash(float3(cell + 1.0f, seed, 5.7f)),
        f * f * (3.0f - 2.0f * f));
}

float2 Axis(float h, float time) {
    const float upper = smoothstep(.13f, .67f, h);
    const float swing = 2.42f * h * upper;
    const float bend = h * 2.85f - time * .38f;
    return float2(swing * sin(bend) - .85f * h * h * upper, swing * cos(bend) * .64f);
}

float FlowTravel(float radius, float h) {
    const float outer = saturate((radius - gFlowTiming.y) / (gFlowTiming.x - gFlowTiming.y));
    const float intake = gFlowTiming.z * (1.0f - sqrt(outer));
    // Invert the eased lift used by the ground and rising dust puffs.
    const float climb = max(h - gFlowMotion.z, 0.0f) / gFlowTiming.w;
    const float rise = .5f * (climb + sqrt(climb * (climb + 4.0f * gFlowMotion.w)));
    const float blend = smoothstep(.52f, 2.48f, h) * lerp(1.0f,
        smoothstep(1.1f, 3.1f, h), smoothstep(gFlowTiming.y, 6.25f, radius));
    return lerp(intake, gFlowTiming.z + rise, blend);
}

float TurnAlongFlow(float travel) {
    const float intake = min(travel, gFlowTiming.z);
    return gFlowMotion.x * intake + .5f * (gFlowMotion.y - gFlowMotion.x) * intake * intake / gFlowTiming.z +
        gFlowMotion.y * (travel - intake);
}

float3 OffsetToMiddleArc(float3 position) {
    float nearestSquared = 1.e8f;
    float3 nearest = 0.0f;
    [unroll] for (int i = 0; i < 3; ++i) {
        const float3 start = gMiddleArc[i].xyz;
        const float3 segment = gMiddleArc[i + 1].xyz - start;
        const float t = saturate(dot(position - start, segment) * gMiddleArc[i].w);
        const float3 offset = start + t * segment - position;
        const float distanceSquared = dot(offset, offset);
        if (distanceSquared < nearestSquared) {
            nearest = offset;
            nearestSquared = distanceSquared;
        }
    }
    return nearest;
}

struct SmokeTrail {
    float3 center;
    float3 forward;
    float3 side;
    float length;
    float density;
    float age;
    float seed;
};

static const float TrailSpacing = .92f;
static const float TrailLifetime = 2.32f;

SmokeTrail SampleSmokeTrail(float sequence, float time, float height) {
    const float3 seed = float3(Hash(float3(sequence, 4.7f, 1.6f)),
        Hash(float3(sequence, 9.1f, 16.3f)), Hash(float3(sequence, 12.9f, 5.2f)));
    const float birth = sequence * TrailSpacing + lerp(.06f, .39f, seed.x);
    const float age = time - birth;
    const float t = saturate(age / TrailLifetime);
    const float remaining = 1.0f - t;
    const float startHeight = height * lerp(.55f, .70f, seed.y);
    const float startRadius = lerp(3.6f, 4.9f, seed.z);
    const float lift = startHeight + gFlowTiming.w * TrailLifetime * (.5f * (1.0f - remaining * remaining) + .035f * t);
    const float startTurn = seed.z * 6.2831853f + TurnAlongFlow(FlowTravel(startRadius, startHeight));
    const float turn = startTurn + gFlowMotion.y * TrailLifetime * (.10f * t + .30f * (1.0f - remaining * remaining * remaining));
    const float2 outward = float2(cos(turn), sin(turn));
    const float reach = startRadius + lerp(2.4f, 4.0f, seed.x) * t;
    const float windAngle = .58f;
    const float2 wind = float2(cos(windAngle), sin(windAngle));
    const float2 center = Axis(min(lift / height, 1.0f), time) + outward * reach +
        wind * lerp(8.0f, 10.0f, seed.y) * t * t;
    // Pick one equivalent wind heading at birth to keep the trail's turn continuous.
    const float windHeading = windAngle +
        6.2831853f * round((startTurn + 3.0f - windAngle) / 6.2831853f);
    const float heading = lerp(turn + 1.5707963f, windHeading, smoothstep(.12f, .78f, t));
    const float2 along = float2(cos(heading), sin(heading));

    SmokeTrail trail;
    trail.center = float3(center.x, lift, center.y);
    trail.forward = normalize(float3(along.x, lerp(.70f, .08f, t), along.y));
    trail.side = float3(-along.y, 0.0f, along.x);
    trail.length = lerp(4.1f, 10.2f, t);
    trail.density = .72f * smoothstep(0.0f, .29f, age) * (1.0f - smoothstep(.54f, TrailLifetime, age));
    trail.age = t;
    trail.seed = seed.x * 27.0f + sequence * .31f;
    return trail;
}

float SmokeTrailDensity(float3 position, SmokeTrail trail) {
    const float3 offset = position - trail.center;
    const float along = dot(offset, trail.forward) / trail.length;
    [branch] if (along <= -1.0f || along >= .54f || trail.density <= 0.0f) return 0.0f;
    const float3 vertical = cross(trail.side, trail.forward);
    const float2 lateral = float2(dot(offset, trail.side), dot(offset, vertical));
    const float tail = saturate(-along);
    // The trailing end curls into the rising flow, then straightens in the wind.
    const float2 curl = float2(-1.45f, -.60f) * tail * tail * (1.0f - trail.age);
    const float2 crossSection = lateral - curl;
    const float spread = lerp(.27f, 1.47f, trail.age) * (.66f + .48f * tail);
    const float width = lerp(.92f, .57f, trail.age) * (1.0f - .28f * tail);
    const float crossBound = 1.62f * spread + 1.77f * width;
    [branch] if (dot(crossSection, crossSection) > crossBound * crossBound) return 0.0f;

    const float windExposure = saturate(trail.age + .16f * saturate(along * 2.0f + .44f));
    const float erosion = smoothstep(.18f, .71f, windExposure);
    const float endFade = smoothstep(-1.0f, -.53f, along) * (1.0f - smoothstep(.12f, .54f, along));
    // Erode the same sections across the trail, then break each strand into shorter pieces.
    const float tear = AlongTrailNoise(7.2f * along + .95f * trail.age, trail.seed);
    const float coverage = lerp(1.0f, smoothstep(.30f, .67f, tear), erosion);
    const float softEdge = lerp(.08f, .28f, erosion);
    float threads = 0.0f;
    [unroll] for (int i = 0; i < 3; ++i) {
        const float phase = trail.seed + float(i) * 2.39996f;
        const float fragment = AlongTrailNoise(along * (11.0f + 1.9f * float(i)) +
            trail.age * (1.4f + .43f * float(i)), phase);
        const float2 strand = float2(sin(phase + 3.1f * along + .68f * fragment * erosion), cos(phase + 2.6f * along)) *
            spread * (.76f + .19f * float(i));
        const float2 separation = (crossSection - strand) / (width * (1.0f - .12f * float(i)));
        const float crossDistance = dot(separation, separation);
        const float core = 1.0f - smoothstep(.07f, 1.0f, crossDistance);
        const float diffuse = 1.0f - smoothstep(0.0f, lerp(1.0f, 3.1f, erosion), crossDistance);
        const float profile = lerp(core, diffuse * softEdge, erosion);
        const float gaps = smoothstep(lerp(.12f, .45f, erosion), lerp(.65f, .79f, erosion), fragment);
        threads += profile * gaps;
    }
    return trail.density * endFade * coverage * saturate(threads);
}

float2 RayInterval(float3 origin, float3 direction, float3 low, float3 high) {
    const float3 inverse = lerp(-1.0f, 1.0f, step(0.0f, direction)) / max(abs(direction), .00001f);
    const float3 a = (low - origin) * inverse;
    const float3 b = (high - origin) * inverse;
    const float3 enter = min(a, b);
    const float3 exit = max(a, b);
    return float2(max(max(enter.x, enter.y), max(enter.z, 0.0f)), min(min(exit.x, exit.y), exit.z));
}

float4 DistantSmoke(float3 p, float height, float time) {
    const float altitude = p.y / height;
    const float2 wind = float2(cos(.58f), sin(.58f));
    const float2 center = Axis(saturate(altitude), time) + wind * (2.2f * smoothstep(.71f, 1.05f, altitude));
    // The helix and its denser packets climb together through the visible upper column.
    const float rise = altitude - .18f * time;
    const float wisps = Noise(float3(p.xz * .34f, rise * 13.0f));
    const float heading = 24.0f * rise + .22f * (wisps - .5f);
    const float2 outward = float2(cos(heading), sin(heading));
    const float2 tangent = float2(-outward.y, outward.x);
    const float radius = 2.24f + 6.35f * altitude * altitude + .94f * sin(altitude * 3.14159265f);
    const float2 section = (p.xz - center) / radius;
    const float core = .24f * (1.0f - smoothstep(.17f, .91f, length(section)));
    const float2 fromRibbon = section - outward * .56f;
    const float crossRibbon = dot(fromRibbon, tangent);
    const float2 ribbonProfile = float2(dot(fromRibbon, outward) / .45f, crossRibbon / .56f);
    const float packets = .5f + .5f * sin(23.0f * rise + 1.45f * wisps);
    const float ribbon = (.33f + .18f * packets) * (1.0f - smoothstep(.12f, 1.06f, length(ribbonProfile)));
    const float edge = .13f * smoothstep(.41f, .71f, wisps) * (1.0f - smoothstep(.62f, 1.30f, length(section)));
    const float fade = smoothstep(.48f, .59f, altitude) * (1.0f - smoothstep(.84f, 1.04f, altitude));
    const float density = core + ribbon + edge;
    const float rim = smoothstep(-.24f, .24f, crossRibbon) * (.76f + .24f * packets);
    const float3 ribbonColor = lerp(float3(.34f, .48f, .63f), float3(1.10f, 1.21f, 1.32f), rim);
    const float3 color = (core * float3(.32f, .42f, .56f) + ribbon * ribbonColor + edge * float3(.62f, .72f, .82f)) /
        max(density, .0001f);
    return float4(color, fade * density);
}

float4 main(PixelInput input) : SV_TARGET {
    uint w, h;
    gDepth.GetDimensions(w, h);
    const int2 dims = int2(w, h);
    const int2 texel = int2(input.uv * dims - .5f);
    float depth = 1.0f;
    [unroll] for (int i = 0; i < 4; ++i) {
        depth = min(depth, gDepth.Load(int3(clamp(texel + int2(i & 1, i >> 1), 0, dims - 1), 0)));
    }
    const float4 world = mul(float4(2.0f * input.uv.x - 1.0f, 1.0f - 2.0f * input.uv.y,
        min(depth, .99999f), 1.0f), gInverseViewProjection);
    const float3 delta = world.xyz / max(world.w, .00001f) - gEyeAndAge.xyz;
    const float distance = length(delta);
    const float3 direction = delta / max(distance, .0001f);
    const bool distant = gMiddleArc[3].w > 0.0f;
    const float scale = max(gMiddleArc[3].w, 1.0f);
    const float3 eye = (gEyeAndAge.xyz - gGroundAndHeight.xyz) / scale;
    const float height = gGroundAndHeight.w;
    const float bottom = distant ? height * .48f : -1.0f;
    const float2 interval = RayInterval(eye, direction, float3(-19.5f, bottom, -19.5f),
        float3(19.5f, height + 10.0f, 19.5f));
    const float stop = min(interval.y, (distance - .09f) / scale);
    if (stop <= interval.x) return 0.0f;

    const int steps = distant ? 24 : 40;
    const float stepLength = (stop - interval.x) / steps;
    const float phase = .82f + .28f * pow(saturate(dot(direction, gSunAndVisibility.xyz)), 3.0f);
    const float2 sunHorizontal = gSunAndVisibility.xz / max(length(gSunAndVisibility.xz), .001f);
    const float time = gEyeAndAge.w;
    // Three staggered trails cover the lifetime, including jittered births.
    const float newest = floor(time / TrailSpacing);
    SmokeTrail trails[3];
    [unroll] for (int j = 0; j < 3; ++j) {
        trails[j] = SampleSmokeTrail(newest - float(j), time, height);
    }
    const float3 lightning = gDischargeAndFlash.xyz - gGroundAndHeight.xyz;
    const float jitter = .31f + .38f * Hash(float3(floor(input.position.xy), 19.7f));
    float3 radiance = 0.0f;
    float transmittance = 1.0f;
    [loop] for (int i = 0; i < steps && transmittance > .025f; ++i) {
        const float3 p = eye + direction * (interval.x + (float(i) + jitter) * stepLength);
        [branch] if (distant) {
            const float4 smoke = DistantSmoke(p, height, time);
            const float optical = 1.0f - exp(-smoke.a * gSunAndVisibility.w * stepLength);
            radiance += transmittance * optical * smoke.rgb;
            transmittance *= 1.0f - optical;
            continue;
        }
        const float altitude = saturate(p.y / height);
        const float radius = 2.24f + 6.35f * altitude * altitude + .94f * sin(altitude * 3.14159265f);
        const float2 axial = p.xz - Axis(altitude, time);
        const float radial = length(axial);
        const float normalized = radial / radius;
        const float angle = atan2(axial.y, axial.x);
        // Backtrack to the ground intake. Both portions sample the same
        // incoming density, so a packet survives the turn into the shaft.
        const float travel = FlowTravel(radial, p.y);
        const float sourceTime = time - travel;
        const float entry = angle - TurnAlongFlow(travel);
        const float2 around = float2(cos(entry), sin(entry));
        const float crossSection = lerp(1.0f, min(normalized, 2.0f), smoothstep(.7f, 8.0f, p.y));
        const float3 q = float3(around * (1.20f + crossSection * .84f), sourceTime * .85f);
        const float pockets = Noise(q * .78f + float3(3.1f, -9.3f, 7.9f));
        const float rough = .68f * Noise(q * 1.43f) + .32f * Noise(q * 2.71f + 5.4f);
        const float eddies = Noise(float3(around * (1.0f + crossSection * 2.18f), sourceTime * 1.52f) + 14.2f);
        const float bands = pow(.5f + .5f * sin(entry * 2.0f - sourceTime * 1.18f + 3.37f * pockets + 1.52f * eddies), 2.19f);
        float upperRadius = normalized;
        float releaseHeight = 1.0f;
        float fringe = 1.0f;
        [branch] if (altitude > .39f) {
            const float upper = smoothstep(.39f, .73f, altitude);
            const float swell = Noise(float3(around * 1.36f, sourceTime * 1.12f) + float3(8.3f, 5.2f, 11.7f));
            const float cohesion = smoothstep(.32f, .72f, swell);
            upperRadius /= lerp(1.0f, lerp(.68f, 1.40f, cohesion), upper);
            releaseHeight = lerp(1.0f, lerp(.63f, 1.03f, cohesion), upper);
            fringe = lerp(1.0f, lerp(.22f, 1.0f, cohesion), upper);
        }
        const float lifetime = smoothstep(-.4f, 1.35f, p.y) * fringe *
            (1.0f - smoothstep(releaseHeight - lerp(.31f, .17f, pockets), releaseHeight, p.y / height));
        const float core = (1.0f - smoothstep(.09f, .84f + .21f * pockets, upperRadius + (.48f - rough) * .38f)) *
            smoothstep(.26f, .70f, pockets + .14f * bands) * (.07f + .66f * bands);
        // As the outside of the upper curl thins, the same rising flow carries the gaps upward.
        const float exposure = smoothstep(.43f, .68f, altitude) *
            smoothstep(.50f, 1.17f, max(normalized, upperRadius));
        float outerDensity = 1.0f;
        float outerSheen = 1.0f;
        [branch] if (exposure > 0.0f) {
            const float3 shear = float3(around * (5.7f + upperRadius), sourceTime * 2.65f) + float3(5.2f, 7.4f, 13.1f);
            const float tear = .72f * Noise(shear) + .28f * Noise(shear * 2.09f);
            const float openAir = smoothstep(.36f, .69f, tear);
            outerDensity = lerp(1.0f, .10f + .81f * openAir, exposure);
            outerSheen = lerp(1.0f, .32f + .68f * openAir, exposure);
        }
        const float driftRadius = .72f + .81f * pockets + .29f * rough + .16f * sin(entry + sourceTime * 1.23f);
        const float drift = (upperRadius - driftRadius) * (3.44f + 2.47f * rough + 1.22f * eddies);
        const float breakup = smoothstep(.43f, .68f, .49f * eddies + .31f * rough + .20f * pockets);
        const float wisps = exp2(-drift * drift) * breakup *
            smoothstep(.32f, .80f, .42f * rough + .31f * pockets + .27f * bands) *
            (1.0f - smoothstep(1.32f, 1.94f, upperRadius)) * (.16f + .13f * altitude);
        const float shaft = (core + wisps) * lifetime * outerDensity;

        const float middle = smoothstep(.18f, .34f, altitude) * (1.0f - smoothstep(.46f, .64f, altitude));
        float foldedSmoke = 0.0f;
        float3 foldTint = 0.0f;
        [branch] if (middle > 0.0f && normalized < 1.40f) {
            // The thick side follows the same climb and turn as the wisps.
            const float pulse = Noise(float3(sourceTime * .92f, 7.1f, 2.5f));
            const float heading = TurnAlongFlow(travel) + sourceTime * 1.12f + (pulse - .5f) * 1.14f;
            const float2 outward = float2(cos(heading), sin(heading));
            const float2 tangent = float2(-outward.y, outward.x);
            const float2 section = axial / radius;
            const float2 fromFold = section - outward * lerp(.32f, .54f, pulse);
            const float2 ellipse = float2(dot(fromFold, outward), dot(fromFold, tangent)) / float2(.67f, .57f);
            const float shape = dot(ellipse, ellipse) + (pockets - rough) * .46f;
            const float body = 1.0f - smoothstep(.12f, 1.0f, shape);
            foldedSmoke = middle * body * lerp(.42f, .78f, pulse) *
                smoothstep(.12f, .64f, .64f * rough + .36f * pockets);
            const float lightSide = .5f + dot(fromFold, sunHorizontal) * .82f;
            const float lit = smoothstep(.24f, .89f, lightSide) * (.65f + .35f * rough);
            foldTint = lerp(float3(.056f, .079f, .116f), float3(.42f, .58f, .82f), lit);
            [branch] if (gDischargeAndFlash.w > .01f && foldedSmoke > .001f) {
                const float3 toArc = OffsetToMiddleArc(p);
                const float reach = 1.0f - smoothstep(1.35f, 10.1f, length(toArc));
                // Use the ellipse's density gradient to light the side facing the arc.
                const float2 normal = outward * (ellipse.x / .67f) + tangent * (ellipse.y / .57f);
                const float facing = dot(normal, toArc.xz) *
                    rsqrt(max(dot(normal, normal) * dot(toArc.xz, toArc.xz), .04f));
                const float spill = lerp(.10f, 1.0f, smoothstep(-.46f, .56f, facing));
                foldTint += float3(3.7f, 5.25f, 7.4f) *
                    (gDischargeAndFlash.w * reach * spill * (.74f + .26f * rough));
            }
        }

        float rising = 0.0f;
        [branch] if (p.y > height * .43f) {
            [unroll] for (int j = 0; j < 3; ++j) {
                rising += SmokeTrailDensity(p, trails[j]);
            }
            // Let long tails dissipate before they reach the raymarch bounds.
            rising *= 1.0f - smoothstep(16.5f, 19.5f, max(abs(p.x), abs(p.z)));
        }

        const float groundSpread = 1.0f - smoothstep(gFlowTiming.y, gFlowTiming.x, radial);
        const float skirtTop = lerp(.83f, 2.69f, groundSpread * groundSpread);
        const float skirt = (1.0f - smoothstep(.25f, skirtTop, p.y)) * smoothstep(-1.0f, .22f, p.y) *
            (1.0f - smoothstep(gFlowTiming.x * .77f, gFlowTiming.x * 1.10f, radial)) *
            smoothstep(.31f, .68f, pockets + .17f * bands) * (.07f + .33f * bands);
        const float dust = shaft + foldedSmoke + rising;
        const float density = (dust + skirt) * gSunAndVisibility.w;
        const float optical = 1.0f - exp(-density * stepLength);
        const float dis = length((p - lightning) * float3(.82f, .56f, .82f));
        const float discharge = gDischargeAndFlash.w * exp2(-dis * .25f);
        const float sheen = .27f + .73f * bands;
        const float3 shade = lerp(float3(.052f, .083f, .148f), float3(.67f, .96f, 1.42f),
            outerSheen * sheen * (.53f + .47f * rough));
        const float3 groundTint = float3(.24f, .28f, .39f) * (.61f + .60f * rough);
        const float3 trailTint = float3(.30f, .48f, .72f);
        // Keep the broad ground flash in thin smoke. Dense smoke gets the directional arc light.
        const float broadFlash = discharge * (.51f + .49f * sheen) *
            (1.0f - .63f * foldedSmoke / max(dust + skirt, .0001f) * step(.01f, gDischargeAndFlash.w));
        const float3 scatter = ((shade * shaft + foldTint * foldedSmoke + trailTint * rising) * phase + groundTint * skirt) /
            max(dust + skirt, .0001f) +
            float3(1.6f, 2.6f, 4.4f) * broadFlash;
        radiance += transmittance * optical * scatter;
        transmittance *= 1.0f - optical;
    }
    return float4(radiance, 1.0f - transmittance);
}
