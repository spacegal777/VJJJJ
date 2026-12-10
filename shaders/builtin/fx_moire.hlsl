/*@vjjjj
{ "type": "vjjjj.fx.moire", "name": "Moiré", "category": "Psychedelic",
  "description": "Two fine patterns laid over each other make big, slowly swimming interference waves; the picture bends them",
  "tags": ["moire", "moiré", "interference", "op art", "lines", "circles", "waves", "optical illusion", "psychedelic", "drug movie"],
  "inputs": ["src"], "identity": { "amount": 0 },
  "params": [
    { "key": "amount", "type": "float", "default": 0.7, "min": 0, "max": 1 },
    { "key": "shape", "type": "enum", "options": ["Lines", "Circles", "Dots", "Spirals"], "default": 1 },
    { "key": "frequency", "type": "float", "default": 400, "min": 40, "max": 1200, "label": "fineness" },
    { "key": "offset", "type": "float", "default": 0.04, "min": 0, "max": 0.3, "label": "offset between layers" },
    { "key": "speed", "type": "float", "default": 0.1, "min": -2, "max": 2, "integrate": true },
    { "key": "bend", "type": "float", "default": 0.5, "min": 0, "max": 3, "label": "picture bends the waves" },
    { "key": "look", "type": "enum", "options": ["Over the picture", "Black and white", "Rainbow"], "default": 0 },
    { "key": "hue", "type": "float", "default": 0.6, "min": 0, "max": 1 }
  ] }
*/
#include "vj.hlsli"

float mo_layer(float2 p, float2 shift, float rot) {
    float2 q = vj_rot(p - shift, rot);
    if (shape == 0) return 0.5 + 0.5 * cos(q.y * frequency);
    if (shape == 1) return 0.5 + 0.5 * cos(length(q) * frequency);
    if (shape == 2) return (0.5 + 0.5 * cos(q.x * frequency)) * (0.5 + 0.5 * cos(q.y * frequency));
    return 0.5 + 0.5 * cos(length(q) * frequency + atan2(q.y, q.x) * 6.0);
}

float4 main(VJ_PSIn i) : SV_Target {
    float4 pic = vj_sample(src, i.uv);
    float2 p = vj_centered(i.uv);
    float l = vj_luma(pic.rgb);
    p += (l - 0.5) * bend * 0.02;
    float t = speed_phase * VJ_TAU;
    float2 shift = float2(cos(t), sin(t * 0.7)) * offset;
    float a = mo_layer(p, -shift * 0.5, 0.0);
    float b = mo_layer(p, shift * 0.5, offset * 0.6 * sin(t * 0.5));
    float m = a * b;
    // the product of the two fine layers: fine lines plus the big interference waves between them
    float wave = saturate(m * 2.2);
    float3 o;
    if (look == 0) o = pic.rgb * (0.25 + 0.95 * wave);
    else if (look == 1) o = wave.xxx;
    else o = vj_palette(hue + wave * 0.6 + l * 0.3, float3(0.5, 0.5, 0.5), float3(0.5, 0.5, 0.5), float3(1, 1, 1), float3(0.0, 0.33, 0.67)) * (0.3 + 0.7 * wave);
    return lerp(pic, float4(o, look == 0 ? pic.a : 1.0), amount);
}
