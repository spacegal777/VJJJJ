/*@vjjjj
{ "type": "vjjjj.fx.analog_feedback", "name": "Analog Feedback", "category": "Analog", "state": true, "state_scale": 1,
  "description": "A camera pointed at its own monitor through an analog video mixer: limited luma and chroma bandwidth, amplifier saturation, a colour phase that turns every loop, sync wobble and noise, at 60 loops per second",
  "tags": ["feedback", "analog", "video feedback", "camera", "monitor", "loop", "infinite", "sony", "mixer", "circuit", "fractal"],
  "inputs": ["src"],
  "params": [
    { "key": "steps", "type": "float", "default": 1, "min": 0.25, "max": 3, "label": "loops (x60 / s)", "random": false },
    { "key": "input_level", "type": "float", "default": 0.5, "min": 0, "max": 1.5, "label": "camera input level" },
    { "key": "mix_mode", "type": "enum", "options": ["Mix", "Non-additive (max)", "Luma key: input over loop", "Additive"], "default": 1 },
    { "key": "key_level", "type": "float", "default": 0.3, "min": 0, "max": 1, "label": "luma key level" },
    { "key": "gain", "type": "float", "default": 1.02, "min": 0.5, "max": 1.6, "label": "loop gain" },
    { "key": "black", "type": "float", "default": 0.02, "min": -0.2, "max": 0.3, "label": "black level (pedestal)" },
    { "key": "gamma", "type": "float", "default": 1.0, "min": 0.5, "max": 2 },
    { "key": "amp_clip", "type": "float", "default": 0.6, "min": 0, "max": 1, "label": "amp saturation" },
    { "key": "chroma_gain", "type": "float", "default": 1.05, "min": 0, "max": 2 },
    { "key": "phase", "type": "float", "default": 0.012, "min": -0.1, "max": 0.1, "label": "colour phase / loop" },
    { "key": "luma_bw", "type": "float", "default": 0.25, "min": 0, "max": 1, "label": "luma softness" },
    { "key": "chroma_bw", "type": "float", "default": 0.5, "min": 0, "max": 1, "label": "chroma bleed" },
    { "key": "chroma_delay", "type": "float", "default": 0.3, "min": -2, "max": 2, "label": "chroma delay (px)" },
    { "key": "detail", "type": "float", "default": 0.3, "min": 0, "max": 2, "label": "aperture / peaking" },
    { "key": "zoom", "type": "float", "default": 1.02, "min": 0.8, "max": 1.25 },
    { "key": "rotate", "type": "float", "default": 0.003, "min": -0.05, "max": 0.05 },
    { "key": "offset", "type": "vec2", "default": [0, 0], "min": -0.05, "max": 0.05 },
    { "key": "barrel", "type": "float", "default": 0.05, "min": -0.3, "max": 0.3, "label": "lens / tube curve" },
    { "key": "wobble", "type": "float", "default": 0.2, "min": 0, "max": 2, "label": "sync wobble" },
    { "key": "snow", "type": "float", "default": 0.015, "min": 0, "max": 0.2, "label": "snow" },
    { "key": "persistence", "type": "float", "default": 0.15, "min": 0, "max": 0.9, "label": "tube lag" },
    { "key": "scanlines", "type": "float", "default": 0.15, "min": 0, "max": 1 },
    { "key": "clear", "type": "bool", "default": false, "random": false }
  ] }
*/
// The loop runs as simulation steps at 60 per second of engine time (ADR-046), like an NTSC
// field-rate loop, so it looks the same at any display refresh rate. The state is the monitor
// picture; each step is one trip around camera -> mixer -> processor -> monitor.
#include "vj.hlsli"

static const float3x3 kToYiq = float3x3(0.299, 0.587, 0.114, 0.596, -0.274, -0.322, 0.211, -0.523, 0.312);
static const float3x3 kToRgb = float3x3(1.0, 0.956, 0.621, 1.0, -0.272, -0.647, 1.0, -1.106, 1.703);

float3 yiq_at(float2 uv) { return mul(kToYiq, saturate(vj_sample(vj_prev, uv).rgb)); }

float soft_clip(float x, float k) {
    // a video amplifier running out of headroom: linear below the knee, rounding off above it
    float knee = lerp(1.0, 0.55, k);
    return x < knee ? x : knee + (1.0 - knee) * tanh((x - knee) / max(1.0 - knee, 1e-3));
}

float4 af_step(float2 uv) {
    if (clear) return 0;
    float aspect = vj_res.x / vj_res.y;
    float line_no = floor(uv.y * vj_res.y);
    float t = vj_time.x * 60.0 + vj_pass;
    // camera framing: zoom, rotation, offset and the curve of lens and tube
    float2 p = uv - 0.5;
    p.x *= aspect;
    p *= 1.0 + barrel * dot(p, p);
    float a = rotate * VJ_TAU;
    p = float2(cos(a) * p.x - sin(a) * p.y, sin(a) * p.x + cos(a) * p.y) / max(zoom, 1e-3);
    p.x /= aspect;
    float2 cam = p + 0.5 - offset;
    // sync: a slow horizontal bend and per-line jitter from an unstable time base
    cam.x += wobble * 0.002 * (sin(uv.y * 9.0 + t * 0.031) + 0.6 * (vj_hash12(float2(line_no, floor(t))) - 0.5));
    // luma and chroma through their own bandwidth (horizontal, like a composite signal)
    float px = vj_res.z;
    float3 c0 = yiq_at(cam);
    float ly = c0.x;
    float2 iq = c0.yz;
    float wl = luma_bw * 1.5, wc = 1.0 + chroma_bw * 5.0;
    float2 cdel = float2(chroma_delay * px, 0);
    [unroll] for (int k = 1; k <= 3; ++k) {
        ly += (yiq_at(cam + float2(px * k * wl, 0)).x + yiq_at(cam - float2(px * k * wl, 0)).x);
        iq += yiq_at(cam + cdel + float2(px * k * wc, 0)).yz + yiq_at(cam + cdel - float2(px * k * wc, 0)).yz;
    }
    ly /= 7.0;
    iq /= 7.0;
    // aperture correction: the camera sharpens edges, which rings and builds halos in the loop
    ly += detail * (c0.x - ly);
    // processor: pedestal, gain, gamma, then the amplifier's soft limit
    ly = (ly - black) * gain;
    ly = pow(max(ly, 0.0), gamma);
    ly = soft_clip(ly, amp_clip);
    // the colour subcarrier is a little out of phase every trip: hues turn as the loop repeats
    float ph = phase * VJ_TAU;
    iq = float2(cos(ph) * iq.x - sin(ph) * iq.y, sin(ph) * iq.x + cos(ph) * iq.y) * chroma_gain;
    float cm = length(iq);
    if (cm > 0.6) iq *= 0.6 / cm; // chroma limiter
    if (any(cam < 0.0) || any(cam > 1.0)) { ly = black * -0.5; iq = 0; } // outside the monitor
    // snow
    ly += snow * (vj_hash12(uv * vj_res.xy + frac(t * 0.618) * 913.0) - 0.5);
    float3 loopc = saturate(mul(kToRgb, float3(ly, iq)));
    // the mixer: the camera input combined with the loop
    float4 sv = vj_sample(src, uv);
    float3 inp = sv.rgb * input_level;
    float3 o;
    if (mix_mode == 0) o = lerp(loopc, inp, saturate(input_level * 0.5));
    else if (mix_mode == 1) o = max(loopc, inp);
    else if (mix_mode == 2) o = vj_luma(sv.rgb) > key_level ? inp : loopc;
    else o = loopc + inp;
    // tube lag: the target keeps part of the previous picture
    o = lerp(o, vj_sample(vj_prev, uv).rgb, persistence);
    return float4(saturate(o), 1.0);
}

float4 main(VJ_PSIn i) : SV_Target {
    if (!vj_stage_display) return af_step(i.uv);
    float4 c = vj_sample(vj_prev, i.uv);
    float s = 1.0 - scanlines * 0.5 * (1.0 - cos(i.uv.y * vj_res.y * VJ_PI));
    return float4(c.rgb * s, 1.0);
}
