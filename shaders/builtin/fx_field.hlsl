/*@vjjjj
{ "type": "vjjjj.fx.field", "name": "Field / Interlace", "category": "Retro", "history": 4, "history_scale": 1,
  "description": "Interlaced video: odd and even lines from different moments (combing on motion), or one field line-doubled like a digital effects unit's field mode",
  "tags": ["field", "interlace", "combing", "line double", "video", "sony", "z10000", "dse", "retro", "60i"],
  "inputs": ["src"], "identity": { "amount": 0 },
  "params": [
    { "key": "amount", "type": "float", "default": 1, "min": 0, "max": 1 },
    { "key": "mode", "type": "enum", "options": ["Interlace (combing)", "Field (line doubled)", "Field strobe"], "default": 0 },
    { "key": "lines", "type": "float", "default": 480, "min": 120, "max": 1080 },
    { "key": "delay", "type": "float", "default": 2, "min": 1, "max": 3, "label": "other field delay (1/60 s)" },
    { "key": "line_gap", "type": "float", "default": 0.15, "min": 0, "max": 1, "label": "line gaps" }
  ] }
*/
#include "vj.hlsli"

float4 main(VJ_PSIn i) : SV_Target {
    float4 orig = vj_sample(src, i.uv);
    float ln = floor(i.uv.y * lines);
    bool odd = fmod(ln, 2.0) > 0.5;
    float4 c;
    if (mode == 0) {
        c = odd ? vj_history_frame(i.uv, delay) : orig;
    } else {
        // one field only: every pair of lines shows the same line of the field
        float field = mode == 2 ? fmod(floor(vj_time.x * 30.0), 2.0) : 0.0;
        float y = (floor(ln * 0.5) * 2.0 + field + 0.5) / lines;
        c = vj_sample(src, float2(i.uv.x, y));
    }
    float f = frac(i.uv.y * lines);
    c.rgb *= 1.0 - line_gap * smoothstep(0.6, 1.0, f);
    return lerp(orig, c, amount);
}
