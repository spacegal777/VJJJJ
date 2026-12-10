/*@vjjjj
{ "type": "vjjjj.fx.echo", "name": "Echo / Delay", "category": "Time", "history": 32, "history_scale": 0.5,
  "description": "Delayed copies of the last frames: video echo trails, or red, green and blue each from a different moment",
  "tags": ["echo", "delay", "trails", "rgb", "time", "breakcore", "history"],
  "inputs": ["src"], "identity": { "amount": 0 },
  "params": [
    { "key": "amount", "type": "float", "default": 1, "min": 0, "max": 1 },
    { "key": "mode", "type": "enum", "options": ["Echo", "RGB delay"], "default": 0 },
    { "key": "delay", "type": "float", "default": 4, "min": 1, "max": 15, "label": "delay (1/60 s)" },
    { "key": "copies", "type": "int", "default": 3, "min": 1, "max": 7 },
    { "key": "decay", "type": "float", "default": 0.65, "min": 0, "max": 1 }
  ] }
*/
#include "vj.hlsli"

float4 main(VJ_PSIn i) : SV_Target {
    float4 now = vj_sample(src, i.uv);
    float4 o = now;
    if (mode == 0) {
        float g = 1.0;
        for (int k = 1; k <= copies; ++k) {
            g *= decay;
            o.rgb = max(o.rgb, vj_history_frame(i.uv, k * delay).rgb * g);
        }
    } else {
        o.g = vj_history_frame(i.uv, delay).g;
        o.b = vj_history_frame(i.uv, delay * 2.0).b;
    }
    return lerp(now, o, amount);
}
