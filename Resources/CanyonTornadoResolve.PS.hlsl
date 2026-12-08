Texture2D<float4> gVolume : register(t0);
Texture2D<float> gDepth : register(t1);

cbuffer ResolveParams : register(b0) { float gNear; float gFar; };
struct PixelInput { float4 position : SV_POSITION; float2 uv : TEXCOORD0; };

float LinearDepth(float value) { return gNear * gFar / max(gFar - value * (gFar - gNear), .00001f); }

float4 main(PixelInput input) : SV_TARGET {
    uint w, h, dw, dh;
    gVolume.GetDimensions(w, h);
    const float2 samplePosition = input.uv * float2(w, h) - .5f;
    const int2 base = int2(floor(samplePosition));
    const float2 weight = frac(samplePosition);
    float4 samples[4];
    float maxDensity = 0.0f;
    [unroll] for (int k = 0; k < 4; ++k) {
        const int2 pixel = clamp(base + int2(k & 1, k >> 1), 0, int2(w, h) - 1);
        samples[k] = gVolume.Load(int3(pixel, 0));
        maxDensity = max(maxDensity, samples[k].a);
    }
    if (maxDensity < .0001f) return 0.0f;

    gDepth.GetDimensions(dw, dh);
    const int2 depthSize = int2(dw, dh);
    const float depth = LinearDepth(gDepth.Load(int3(clamp(int2(input.uv * depthSize), 0, depthSize - 1), 0)));
    float4 volume = 0.0f;
    float sumWeights = 0.0f;
    [unroll] for (int i = 0; i < 4; ++i) {
        const int2 offset = int2(i & 1, i >> 1);
        const int2 pixel = clamp(base + offset, 0, int2(w, h) - 1);
        const float2 sampleUv = (float2(pixel) + .5f) / float2(w, h);
        const int2 depthPixel = int2(sampleUv * depthSize - .5f);
        float nearest = 1.0f;
        [unroll] for (int j = 0; j < 4; ++j) {
            nearest = min(nearest, gDepth.Load(int3(clamp(depthPixel + int2(j & 1, j >> 1), 0, depthSize - 1), 0)));
        }
        const float2 bilinear = lerp(1.0f - weight, weight, float2(offset));
        const float sampleWeight = bilinear.x * bilinear.y * exp(-abs(LinearDepth(nearest) - depth) / max(depth * .022f, .36f));
        volume += sampleWeight * samples[i];
        sumWeights += sampleWeight;
    }
    return volume / max(sumWeights, .0001f);
}
