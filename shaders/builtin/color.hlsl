/*@vjjjj
{ "type": "vjjjj.fx.color", "name": "Color Correct", "category": "Composite", "tags": ["color", "grade", "brightness", "contrast"],
  "inputs": ["src"],
  "params": [
    { "key": "brightness", "type": "float", "default": 0, "min": -1, "max": 1 },
    { "key": "contrast", "type": "float", "default": 1, "min": 0, "max": 3 },
    { "key": "saturation", "type": "float", "default": 1, "min": 0, "max": 3 },
    { "key": "hue_shift", "type": "float", "default": 0, "min": -1, "max": 1 },
    { "key": "gamma", "type": "float", "default": 1, "min": 0.2, "max": 3 },
    { "key": "tint", "type": "color", "default": [1, 1, 1, 1] },
    { "key": "invert", "type": "bool", "default": false }
  ] }
*/
float3 rgb2hsv(float3 c) {
    float4 K = float4(0.0, -1.0 / 3.0, 2.0 / 3.0, -1.0);
    float4 p = lerp(float4(c.bg, K.wz), float4(c.gb, K.xy), step(c.b, c.g));
    float4 q = lerp(float4(p.xyw, c.r), float4(c.r, p.yzx), step(p.x, c.r));
    float d = q.x - min(q.w, q.y);
    return float3(abs(q.z + (q.w - q.y) / (6.0 * d + 1e-10)), d / (q.x + 1e-10), q.x);
}
float3 hsv2rgb(float3 c) {
    float3 p = abs(frac(c.xxx + float3(0, 2.0 / 3.0, 1.0 / 3.0)) * 6.0 - 3.0);
    return c.z * lerp(1.0.xxx, saturate(p - 1.0), c.y);
}

float4 main(VJ_PSIn i) : SV_Target {
    float4 c = vj_sample(src, i.uv);
    float3 rgb = c.rgb;
    if (hue_shift != 0.0) {
        float3 hsv = rgb2hsv(max(rgb, 0.0));
        hsv.x = frac(hsv.x + hue_shift);
        rgb = hsv2rgb(hsv);
    }
    float luma = dot(rgb, float3(0.2126, 0.7152, 0.0722));
    rgb = lerp(luma.xxx, rgb, saturation);
    rgb = (rgb - 0.5) * contrast + 0.5 + brightness;
    rgb = pow(max(rgb, 0.0), 1.0 / gamma) * tint.rgb;
    if (invert) rgb = 1.0 - rgb;
    return float4(rgb, c.a * tint.a);
}
