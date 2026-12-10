/*@vjjjj
{ "type": "vjjjj.fx.sync_loss", "name": "Sync Loss", "category": "Analog", "flash": true,
  "description": "A video signal losing its sync: the picture rolls, the lines tear sideways and the hold knobs hunt for lock",
  "tags": ["sync", "roll", "v-hold", "h-hold", "analog", "tear", "unstable", "tv", "signal"],
  "inputs": ["src"], "identity": { "amount": 0 },
  "params": [
    { "key": "amount", "type": "float", "default": 0.5, "min": 0, "max": 1 },
    { "key": "v_roll", "type": "float", "default": 0.3, "min": -3, "max": 3, "label": "vertical roll (frames / s)", "integrate": true },
    { "key": "h_tear", "type": "float", "default": 0.4, "min": 0, "max": 1, "label": "horizontal tearing" },
    { "key": "bend", "type": "float", "default": 0.3, "min": 0, "max": 1, "label": "top bend (flagging)" },
    { "key": "hunt", "type": "float", "default": 0.5, "min": 0, "max": 1, "label": "lock hunting" },
    { "key": "bar", "type": "float", "default": 0.6, "min": 0, "max": 1, "label": "blanking bar" },
    { "key": "audio", "type": "float", "default": 0.3, "min": 0, "max": 2, "label": "audio kicks it" }
  ] }
*/
#include "vj.hlsli"

float4 main(VJ_PSIn i) : SV_Target {
    float a = amount * (1.0 + vj_audio.x * audio);
    float t = vj_time.x;
    // the hold circuit hunts: lock is lost and regained in bursts
    float lock = smoothstep(0.3, 0.7, vj_vnoise(float2(t * 0.7, 3.1)));
    float unstable = a * lerp(1.0, lock, hunt);
    float2 uv = i.uv;
    uv.y = frac(uv.y + v_roll_phase * unstable);
    float line_no = floor(uv.y * vj_res.y * 0.5);
    float tear = (vj_vnoise(float2(line_no * 0.02, t * 3.0)) - 0.5) * h_tear * 0.3;
    tear += (vj_hash12(float2(line_no, floor(t * 30.0))) - 0.5) * h_tear * 0.02;
    float flag = bend * 0.08 * smoothstep(0.15, 0.0, uv.y) * sin(t * 2.0);
    uv.x += (tear + flag) * unstable;
    float4 c = vj_sample(src, frac(uv));
    // the vertical blanking interval rolls through as a dark bar
    float b = smoothstep(0.0, 0.02, abs(frac(i.uv.y + v_roll_phase * unstable) - 0.0)) * smoothstep(0.0, 0.02, abs(1.0 - frac(i.uv.y + v_roll_phase * unstable)));
    float bar_dark = lerp(1.0, b, bar * saturate(abs(v_roll) * unstable * 3.0));
    return lerp(vj_sample(src, i.uv), c * bar_dark, saturate(a * 2.0));
}
