Texture2D<float4> gBackground : register(t0);
Texture2D<float> gOpaqueDepth : register(t1);
SamplerState gSampler : register(s0);

struct PixelInput {
    float4 position : SV_POSITION;
    float2 texcoord : TEXCOORD0;
    float4 color : COLOR0;
};

float4 main(PixelInput input) : SV_TARGET {
    const float2 waveUV = float2(input.texcoord.x - 3690.0f, fmod(input.texcoord.y, 2.0f));
    const float time = floor(input.texcoord.y * .5f) / 60.0f;
    const float edge = smoothstep(0.0f, .105f, waveUV.x) * (1.0f - smoothstep(.89f, 1.0f, waveUV.x));
    const float thickness = smoothstep(.095f, .43f, waveUV.y) * (1.0f - smoothstep(.59f, .735f, waveUV.y));
    const float water = edge * thickness * input.color.a * (1.0f - input.color.g * .57f);
    const float2 flow = waveUV * float2(38.0f, 19.0f);
    const float lens = sin(flow.x + sin(flow.y * .76f) * 1.32f - time * 14.0f);
    const float fold = sin(flow.y + flow.x * .31f + time * 15.0f + .82f * lens);
    const float ripple = sin(flow.x * 1.91f - flow.y * 2.72f + time * 22.0f);
    const float2 normal = float2(lens * .81f + ripple * .19f, fold * .86f - ripple * .14f);

    uint width, height;
    gBackground.GetDimensions(width, height);
    const float2 resolution = float2(width, height);
    uint depthWidth, depthHeight;
    gOpaqueDepth.GetDimensions(depthWidth, depthHeight);
    const float2 depthResolution = float2(depthWidth, depthHeight);
    const int2 depthMax = int2(depthResolution) - 1;
    const int2 pixel = clamp(int2(input.position.xy * depthResolution / resolution), 0, depthMax);
    const float opaqueDepth = gOpaqueDepth.Load(int3(pixel, 0));
    const float separation = smoothstep(0.0f, .00055f, opaqueDepth - input.position.z);
    const float2 offset = normal * (min(resolution.y / 720.0f, 2.0f) * 4.8f * water * separation);
    const float2 samplePixel = clamp(input.position.xy + offset, .5f, resolution - .5f);
    const int2 shiftedPixel = clamp(int2(samplePixel * depthResolution / resolution), 0, depthMax);
    const float shiftedDepth = gOpaqueDepth.Load(int3(shiftedPixel, 0));
    // At intersections, shifted samples must stay behind this water surface.
    const float safe = step(input.position.z + .00002f, shiftedDepth);
    const float2 sampleUv = lerp(input.position.xy, samplePixel, safe) / resolution;
    return float4(gBackground.SampleLevel(gSampler, sampleUv, 0).rgb, water * separation * safe * .91f);
}
