/*@vjjjj
{ "type": "vjjjj.fx.vhs", "name": "VHS", "category": "Retro",
  "description": "VHS tape: tracking errors, tape warp, chroma bleed and shift, dropouts and head-switching noise",
  "tags": ["vhs", "tape", "retro", "analog", "lofi"],
  "inputs": ["src"], "identity": { "amount": 0 },
  "params": [
    { "key": "amount", "type": "float", "default": 1, "min": 0, "max": 1 },
    { "key": "tracking", "type": "float", "default": 0.3, "min": 0, "max": 1 },
    { "key": "warp", "type": "float", "default": 0.5, "min": 0, "max": 1, "label": "tape warp" },
    { "key": "bleed", "type": "float", "default": 0.5, "min": 0, "max": 1, "label": "chroma bleed" },
    { "key": "dropout", "type": "float", "default": 0.2, "min": 0, "max": 1 },
    { "key": "noise_amount", "type": "float", "default": 0.5, "min": 0, "max": 1, "label": "noise" },
    { "key": "chroma_shift", "type": "float", "default": 4, "min": 0, "max": 30, "label": "chroma shift (px)" },
    { "key": "softness", "type": "float", "default": 0.6, "min": 0, "max": 1, "label": "luma softness" },
    { "key": "saturation", "type": "float", "default": 0.8, "min": 0, "max": 2 }
  ] }
*/
#include "vj.hlsli"

float3 rgb2yiq(float3 c) { return float3(dot(c, float3(0.299, 0.587, 0.114)), dot(c, float3(0.596, -0.274, -0.322)), dot(c, float3(0.211, -0.523, 0.312))); }
float3 yiq2rgb(float3 y) { return float3(y.x + 0.956 * y.y + 0.621 * y.z, y.x - 0.272 * y.y - 0.647 * y.z, y.x - 1.106 * y.y + 1.703 * y.z); }

float4 main(VJ_PSIn i) : SV_Target {
    float t = vj_time.x;
    float2 uv = i.uv;
    float line_y = floor(uv.y * vj_res.y);
    // tape warp: slow horizontal wobble per line
    uv.x += (vj_vnoise(float2(uv.y * 8.0, t * 2.0)) - 0.5) * 0.012 * warp;
    // tracking band rolling down the picture
    float band = frac(t * 0.07);
    float in_band = smoothstep(0.06, 0.0, abs(uv.y - band));
    uv.x += in_band * (vj_hash11(line_y + floor(t * 30.0)) - 0.5) * 0.05 * tracking;
    // head-switching noise at the bottom
    float bottom = smoothstep(0.985, 1.0, uv.y);
    uv.x += bottom * (vj_hash11(line_y + t) - 0.5) * 0.08;
    // chroma is sampled wider and offset (bleed)
    // luma: slightly soft (VHS has about 240 lines of horizontal resolution)
    float3 yiq = 0;
    for (int k = -2; k <= 2; ++k) yiq += rgb2yiq(vj_sample(src, uv + float2(k * softness * 1.5 * vj_res.z, 0)).rgb);
    yiq /= 5.0;
    float3 chroma = 0;
    for (int k = -3; k <= 3; ++k) chroma += rgb2yiq(vj_sample(src, uv + float2((k * 2.0 * bleed + chroma_shift) * vj_res.z * 2.0, 0)).rgb);
    yiq.yz = lerp(yiq.yz, chroma.yz / 7.0, max(bleed, 0.5)) * saturation;
    yiq.x *= 0.94 + 0.06 * cos(uv.y * vj_res.y * VJ_PI);   // faint scanline structure
    float3 rgb = yiq2rgb(yiq);
    // noise and dropouts
    float n = vj_hash12(float2(i.uv.x * 640.0, line_y + floor(t * 60.0)));
    rgb += (n - 0.5) * 0.12 * noise_amount;
    float dr = vj_hash12(float2(line_y, floor(t * 24.0)));
    if (dr > 1.0 - dropout * 0.01) rgb = lerp(rgb, 1.0, smoothstep(0.3, 1.0, vj_hash11(i.uv.x * 50.0 + line_y)));
    rgb += in_band * tracking * 0.15;
    float4 c = vj_sample(src, i.uv);
    return lerp(c, float4(saturate(rgb), 1.0), amount);
}
