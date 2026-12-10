/*@vjjjj
{ "name": "Deck transition", "internal": true,
  "inputs": ["a", "b"],
  "params": [
    { "key": "fit", "type": "enum", "options": ["Fill", "Fit", "Stretch"], "default": 0 },
    { "key": "opacity", "type": "float", "default": 1 },
    { "key": "progress", "type": "float", "default": 0 },
    { "key": "mode", "type": "enum", "options": ["Cut", "Crossfade", "Through black", "Wipe"], "default": 1 },
    { "key": "has_a", "type": "bool", "default": false },
    { "key": "has_b", "type": "bool", "default": false },
    { "key": "wipe", "type": "enum", "options": ["Left to right", "Right to left", "Top to bottom", "Bottom to top", "Diagonal", "Diagonal (other way)", "Barn door (sideways)", "Barn door (up and down)", "Box", "Iris (circle)", "Diamond", "Cross", "Star", "Heart", "Clock", "Fan", "Spiral", "Rays", "Rings", "Blinds (horizontal)", "Blinds (vertical)", "Diagonal stripes", "Checkerboard", "Random blocks", "Pixel dissolve", "Zigzag", "Wave", "Noise curtain", "Rain", "Corners"], "default": 0 },
    { "key": "softness", "type": "float", "default": 0.03 }
  ] }
*/
// Clip deck output: the playing clip (a) and, during a transition, the incoming clip (b), each
// scaled into the canvas like the Video node (sRGB-encoded RGBA8 frames, output premultiplied).
#include "vj.hlsli"
#include "vj_wipe.hlsli"

float4 fit_sample(Texture2D t, float2 uv0) {
    float w, h;
    t.GetDimensions(w, h);
    float src_aspect = w / max(h, 1.0);
    float dst_aspect = vj_res.x / vj_res.y;
    float2 uv = uv0 - 0.5;
    if (fit == 0) {
        if (src_aspect > dst_aspect) uv.x *= dst_aspect / src_aspect; else uv.y *= src_aspect / dst_aspect;
    } else if (fit == 1) {
        if (src_aspect > dst_aspect) uv.y *= src_aspect / dst_aspect; else uv.x *= dst_aspect / src_aspect;
    }
    uv += 0.5;
    if (any(uv < 0.0) || any(uv > 1.0)) return 0;
    float4 c = vj_sample(t, uv);
    return float4(c.rgb * c.a, c.a);
}

float4 main(VJ_PSIn i) : SV_Target {
    float4 ca = has_a ? fit_sample(a, i.uv) : 0;
    float4 cb = has_b ? fit_sample(b, i.uv) : 0;
    float t = saturate(progress);
    float4 c;
    if (!has_b) c = ca;
    else if (mode == 0) c = t > 0.0 ? cb : ca;                              // cut
    else if (mode == 2) c = t < 0.5 ? ca * (1.0 - 2.0 * t) : cb * (2.0 * t - 1.0); // through black
    else if (mode == 3) c = lerp(ca, cb, vj_wipe_mask(vj_wipe_field(i.uv, wipe, float2(0.5, 0.5), 8.0), t, softness)); // wipe (vj_wipe.hlsli)
    else c = lerp(ca, cb, t);                                                 // crossfade
    return c * opacity;
}
