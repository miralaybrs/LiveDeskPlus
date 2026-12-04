#ifndef LSE_COMMON_HLSLI
#define LSE_COMMON_HLSLI

cbuffer ShaderUniforms : register(b0) {
    float  iTime;
    float  iDeltaTime;
    float2 iResolution;
    float4 iMouse;          // xy = pixel coords, z = left button down, w = right button down
    float4 iAudioBands[16]; // 64 logarithmic frequency bins packed into 16 float4s [0..1]
    float4 iAudioEnergy;    // x = bass, y = mid, z = treble, w = overall volume
    float4 iBackgroundInfo; // xy = photo width/height, z = 1 if photo loaded, w = photo aspect
    float4 iParams0;        // x = speed, y = intensity, z = scale, w = mouseReact
    float4 iParams1;        // x = audioReact, y = blurGlow, z = colorShift, w = vignette
    float4 iBgColorA;       // rgb = custom bg gradient color A, w = colorShiftEnabled (0/1)
    float4 iBgColorB;       // rgb = custom bg gradient color B
};

Texture2D    iPrevFrame      : register(t0);
Texture2D    iBackground     : register(t1);
Texture2D    iBackgroundPrev : register(t2);
SamplerState iSampler        : register(s0);

struct PSIn {
    float4 pos : SV_Position;
    float2 uv  : TEXCOORD0;
};

static const float PI  = 3.14159265359f;
static const float TAU = 6.28318530718f;

// Fetch a single audio frequency band [0..63]
float GetAudioBand(int index) {
    int idx = clamp(index, 0, 63);
    float4 pack = iAudioBands[idx >> 2];
    int comp = idx & 3;
    if (comp == 0) return pack.x;
    if (comp == 1) return pack.y;
    if (comp == 2) return pack.z;
    return pack.w;
}

// Smoothly sample the 64-band spectrum at normalized coordinate t in [0..1]
float SampleAudioSmooth(float t) {
    float f = saturate(t) * 63.0f;
    int i0 = (int)floor(f);
    int i1 = min(i0 + 1, 63);
    return lerp(GetAudioBand(i0), GetAudioBand(i1), frac(f));
}

float2x2 Rot2D(float a) {
    float c = cos(a);
    float s = sin(a);
    return float2x2(c, -s, s, c);
}

float Hash21(float2 p) {
    p = frac(p * float2(123.34f, 456.21f));
    p += dot(p, p + 45.32f);
    return frac(p.x * p.y);
}

float2 Hash22(float2 p) {
    float3 p3 = frac(float3(p.xyx) * float3(0.1031f, 0.1030f, 0.0973f));
    p3 += dot(p3, p3.yzx + 33.33f);
    return frac((p3.xx + p3.yz) * p3.zy);
}

float3 CosinePalette(float t, float3 a, float3 b, float3 c, float3 d) {
    return a + b * cos(TAU * (c * t + d));
}

// Aspect-ratio preserving "object-fit: cover" UV mapping for iBackground
float2 CoverUV(float2 uv) {
    float screenAspect = iResolution.x / max(iResolution.y, 1.0f);
    float photoAspect  = max(iBackgroundInfo.w, 0.01f);
    float2 scale = float2(1.0f, 1.0f);
    if (screenAspect > photoAspect) {
        scale.y = photoAspect / screenAspect;
    } else {
        scale.x = screenAspect / photoAspect;
    }
    return (uv - 0.5f) * scale + 0.5f;
}

// Smooth RGB hue shift (only applied when iBgColorA.w > 0.5 and shift != 0)
float3 HueShift(float3 col, float shift) {
    if (iBgColorA.w < 0.5f || abs(shift) < 0.001f) return col;
    float angle = shift * TAU;
    float3 k = float3(0.57735f, 0.57735f, 0.57735f);
    float cosA = cos(angle);
    return col * cosA + cross(k, col) * sin(angle) + k * dot(k, col) * (1.0f - cosA);
}

// Smooth customizable diagonal/vertical background gradient for non-photo shaders
float3 BgGradient(float2 uv) {
    float t = saturate(uv.y * 0.72f + uv.x * 0.28f);
    return lerp(iBgColorA.rgb, iBgColorB.rgb, t);
}

// Samples active photo with automatic smooth slideshow crossfade (iBgColorB.w = blend 0..1)
float4 SamplePhoto(float2 uv, float mipLevel) {
    float2 cuv = saturate(uv);
    float4 result = iBackground.SampleLevel(iSampler, cuv, mipLevel);
    float blend = saturate(iBgColorB.w);
    if (blend < 0.999f) {
        float4 prev = iBackgroundPrev.SampleLevel(iSampler, cuv, mipLevel);
        result = lerp(prev, result, blend);
    }
    return result;
}

#endif // LSE_COMMON_HLSLI
