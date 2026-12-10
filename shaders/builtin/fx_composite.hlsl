/*@vjjjj
{ "type": "vjjjj.fx.composite", "name": "Composite Video", "category": "Analog", "scalable": true,
  "description": "The picture encoded into an NTSC composite signal and decoded again: dot crawl, rainbow fringes, chroma bleed and ringing",
  "tags": ["ntsc", "composite", "analog", "dot crawl", "rainbow", "bleed", "ringing", "rf", "video"],
  "inputs": ["src"], "identity": { "amount": 0 },
  "params": [
    { "key": "amount", "type": "float", "default": 1, "min": 0, "max": 1 },
    { "key": "lines", "type": "float", "default": 480, "min": 120, "max": 1080, "label": "lines" },
    { "key": "cycles", "type": "float", "default": 170, "min": 40, "max": 400, "label": "subcarrier cycles / line" },
    { "key": "crawl", "type": "float", "default": 1, "min": 0, "max": 1, "label": "dot crawl" },
    { "key": "separation", "type": "float", "default": 0.4, "min": 0, "max": 1, "label": "Y/C separation" },
    { "key": "bleed", "type": "float", "default": 0.5, "min": 0, "max": 1, "label": "chroma bleed" },
    { "key": "ringing", "type": "float", "default": 0.3, "min": 0, "max": 1 },
    { "key": "saturation", "type": "float", "default": 1.1, "min": 0, "max": 2 },
    { "key": "snow", "type": "float", "default": 0.02, "min": 0, "max": 0.3 },
    { "key": "rf_ghost", "type": "float", "default": 0.0, "min": 0, "max": 0.5, "label": "RF ghost" }
  ] }
*/
// The composite signal is rebuilt per output pixel along its line: s(x) = Y + I cos(wx + p) +
// Q sin(wx + p), then decoded with box filters over one subcarrier period (a cheap comb-less
// decoder, which is exactly where the artefacts come from).
#include "vj.hlsli"

static const float3x3 kToYiq = float3x3(0.299, 0.587, 0.114, 0.596, -0.274, -0.322, 0.211, -0.523, 0.312);
static const float3x3 kToRgb = float3x3(1.0, 0.956, 0.621, 1.0, -0.272, -0.647, 1.0, -1.106, 1.703);

float signal_at(float x, float y, float line_phase) {
    float2 uv = float2(x, y);
    float3 yiq = mul(kToYiq, vj_sample(src, uv).rgb);
    yiq += rf_ghost * (mul(kToYiq, vj_sample(src, uv - float2(0.012, 0)).rgb) - yiq) * float3(1, 0.3, 0.3);
    float w = x * cycles * VJ_TAU + line_phase;
    return yiq.x + yiq.y * cos(w) + yiq.z * sin(w);
}

float4 main(VJ_PSIn i) : SV_Target {
    float4 orig = vj_sample(src, i.uv);
    float y = (floor(i.uv.y * lines) + 0.5) / lines;
    // NTSC: the subcarrier phase flips every line and every frame (227.5 cycles per line)
    float ln = floor(i.uv.y * lines);
    float line_phase = VJ_PI * (ln + crawl * fmod(vj_misc.y, 2.0));
    const int N = 12;
    float period = 1.0 / cycles;
    float step_x = period / N;
    float sY = 0, sI = 0, sQ = 0;
    for (int k = -N; k < N; ++k) {
        float x = i.uv.x + (k + 0.5) * step_x;
        float s = signal_at(x, y, line_phase);
        float w = x * cycles * VJ_TAU + line_phase;
        sY += s;
        sI += s * cos(w);
        sQ += s * sin(w);
    }
    float Y = sY / (2 * N);
    float2 IQ = float2(sI, sQ) / N;
    // separation: how much of the luma comes from the (sharper) unfiltered signal
    float raw = signal_at(i.uv.x, y, line_phase);
    Y = lerp(Y, raw, 1.0 - separation);
    // chroma bleed: low chroma bandwidth smears colour to the right
    float2 IQb = 0;
    [unroll] for (int b = 1; b <= 4; ++b) {
        float3 t = mul(kToYiq, vj_sample(src, float2(i.uv.x - b * period * 1.5, y)).rgb);
        IQb += t.yz;
    }
    IQ = lerp(IQ, (IQ + IQb) / 5.0, bleed);
    // ringing: the luma overshoots at sharp edges
    float l1 = signal_at(i.uv.x - period * 1.5, y, line_phase), r1 = signal_at(i.uv.x + period * 1.5, y, line_phase);
    Y += ringing * (2.0 * Y - l1 * 0.5 - r1 * 0.5 - Y) * 0.6;
    Y += snow * (vj_hash12(i.uv * vj_res.xy + vj_misc.y * 0.37) - 0.5);
    float3 rgb = mul(kToRgb, float3(Y, IQ * saturation));
    return lerp(orig, float4(saturate(rgb), orig.a), amount);
}
