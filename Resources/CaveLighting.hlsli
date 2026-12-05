#ifndef GE3_CAVE_LIGHTING
#define GE3_CAVE_LIGHTING

// Camera constants are declared by TitleLighting.hlsli before this include.
float GameplayCaveWeightAtDistance(float along) {
    if (caveRange.w < 0.5f) return 0.0f;
    float t = saturate((along - caveRange.x) / max(caveRange.y, 1.0f));
    float outdoor = t * t * (3.0f - 2.0f * t) * saturate(caveRange.z);
    return 1.0f - smoothstep(0.10f, 0.75f, outdoor);
}

float GameplayCaveWeight(float3 worldPosition) {
    return GameplayCaveWeightAtDistance(caveRailOrigin.w +
        dot(worldPosition - caveRailOrigin.xyz, caveRailForward.xyz));
}

float3 CaveOpeningIrradiance(float3 worldPosition, float3 normal, out float proximity) {
    float amount = 0.0f;
    proximity = 0.0f;
    [unroll] for (uint i = 0; i < 4; ++i) {
        float3 delta = caveOpenings[i].xyz - worldPosition;
        float radius = caveOpenings[i].w;
        float distanceSquared = dot(delta, delta);
        float falloff = radius > 0.0f ? exp2(-2.0f * distanceSquared / max(radius * radius, 1.0f)) : 0.0f;
        float facing = saturate(dot(normal, delta * rsqrt(max(distanceSquared, 0.01f))));
        float diffuseFloor = radius > 64.0f ? 0.35f : 0.22f;
        amount += falloff * lerp(diffuseFloor, 1.0f, facing);
        proximity = max(proximity, falloff);
    }
    // Warm, diffuse bounce from openings, with a finite energy budget.
    return float3(0.90f, 0.70f, 0.45f) * min(amount, 1.15f);
}

float3 RailBounceIrradiance(float3 worldPosition, float3 normal, float crystalWallResponse) {
    [branch] if (railBounceControl.x == 0.0f) return 0.0f;
    float3 irradiance = 0.0f;
    float coverage = 0.0f;
    [loop] for (uint i = 0; i < (uint)railBounceControl.x; ++i) {
        RailBouncePatch patch = railBouncePatches[i];
        float3 delta = patch.positionRadius.xyz - worldPosition;
        float distanceSquared = dot(delta, delta);
        float radiusSquared = max(1.0f, patch.positionRadius.w * patch.positionRadius.w);
        const bool crystal = patch.normal.w > .5f;
        const float diffuseRadiusSquared = crystal ? radiusSquared * 1.56f : radiusSquared;
        if (distanceSquared >= diffuseRadiusSquared) continue;
        float edge = saturate(1.0f - distanceSquared / radiusSquared);
        float3 toPatch = delta * rsqrt(max(distanceSquared, 0.01f));
        // Crystal patches are point emitters and carry the crystal root in normal.xyz.
        float emitter = crystal ? rcp(1.0f + distanceSquared * .0075f) :
            saturate(dot(patch.normal.xyz, -toPatch));
        float receiver = saturate(dot(normal, toPatch));
        float weight = edge * edge * emitter;
        irradiance += patch.radiance.rgb * weight * receiver;
        if (crystal) {
            // Broad indirect light from the surrounding rock. A little wraps into
            // grazing faces while the strongest blue stays close to the crystal.
            const float diffuseEdge = saturate(1.0f - distanceSquared / diffuseRadiusSquared);
            const float diffuse = diffuseEdge * diffuseEdge / (1.0f + distanceSquared * .0019f);
            const bool landmark = patch.normal.w > 1.5f;
            const float power = min(patch.radiance.b / 5.1f, landmark ? 2.25f : 1.65f);
            const float gain = landmark ? 1.35f : 1.65f;
            const float3 tint = lerp(float3(.13f, .66f, 2.60f), float3(.22f, 1.44f, 3.30f), edge);
            const float diffuseStrength = power * diffuse * lerp(.18f, .94f, receiver);
            irradiance += tint * (gain * diffuseStrength);
            // The stronger blue fades out before the outer edge of the diffuse light.
            const float nearWall = crystalWallResponse * smoothstep(.18f, .84f, diffuseEdge);
            irradiance += float3(.08f, 1.60f, 7.00f) * (nearWall * diffuseStrength);
            coverage += diffuse * .35f;
        }
        if (distanceSquared < radiusSquared && patch.normal.w > 1.5f && patch.radiance.w >= 1.0f) {
            float age = patch.radiance.w - 1.0f;
            float ignition = smoothstep(0.0f, .075f, age) * (1.0f - smoothstep(.31f, .67f, age));
            float3 nearLight = patch.normal.xyz + float3(0.0f, 4.2f, 0.0f) - worldPosition;
            float nearDistance = dot(nearLight, nearLight);
            float nearEdge = saturate(1.0f - nearDistance / 529.0f);
            float nearFacing = saturate(dot(normal, nearLight * rsqrt(max(nearDistance, .01f))));
            irradiance += float3(.46f, 2.8f, 7.35f) *
                (ignition * nearFacing * nearEdge * nearEdge / (1.0f + nearDistance * .033f));
        }
        coverage += weight;
    }
    return irradiance * (railBounceControl.y / max(1.0f, coverage));
}

float CrystalLandmarkSurgeAge(float3 worldPosition) {
    float age = -1.0f;
    float nearest = 1e10f;
    [loop] for (uint i = 0; i < (uint)railBounceControl.x; ++i) {
        RailBouncePatch patch = railBouncePatches[i];
        if (patch.normal.w < 1.5f) continue;
        float2 delta = worldPosition.xz - patch.normal.xz;
        float distance = dot(delta, delta);
        float reach = patch.positionRadius.w * .70f;
        if (distance >= nearest || distance >= reach * reach) continue;
        nearest = distance;
        age = patch.radiance.w - 1.0f;
    }
    return age;
}

float CrystalSurgeAt(float3 worldPosition) {
    float flash = 0.0f;
    [loop] for (uint i = 0; i < (uint)railBounceControl.x; ++i) {
        RailBouncePatch patch = railBouncePatches[i];
        if (patch.normal.w < .5f || patch.radiance.w < 1.0f) continue;
        float age = patch.radiance.w - 1.0f;
        float reach = patch.positionRadius.w * .31f;
        float cover = 1.0f - smoothstep(reach * .43f, reach, length(worldPosition.xz - patch.normal.xz));
        float pulse = smoothstep(0.0f, .055f, age) * (1.0f - smoothstep(.10f, .43f, age));
        flash = max(flash, pulse * cover);
    }
    return flash;
}
#endif
