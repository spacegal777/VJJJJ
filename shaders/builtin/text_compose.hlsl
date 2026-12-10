/*@vjjjj
{ "name": "Text compose", "internal": true,
  "inputs": ["src"],
  "params": [
    { "key": "color", "type": "color", "default": [1, 1, 1, 1] },
    { "key": "position", "type": "vec2", "default": [0, 0] },
    { "key": "scale", "type": "float", "default": 1 },
    { "key": "rotation", "type": "float", "default": 0 },
    { "key": "background", "type": "color", "default": [0, 0, 0, 0] }
  ] }
*/
// Places the rasterised text (white, premultiplied) on the canvas and colours it. Position,
// scale and rotation are applied here so animating them never re-rasterises the text.
float4 main(VJ_PSIn i) : SV_Target {
    float aspect = vj_res.x / vj_res.y;
    float2 p = i.uv - 0.5 - position * float2(0.5, -0.5);
    p.x *= aspect;
    float a = -rotation * 6.2831853;
    p = float2(cos(a) * p.x - sin(a) * p.y, sin(a) * p.x + cos(a) * p.y) / max(scale, 1e-4);
    p.x /= aspect;
    float2 uv = p + 0.5;
    float cov = 0;
    if (all(uv >= 0.0) && all(uv <= 1.0)) cov = vj_sample(src, uv).a;
    float4 fg = float4(color.rgb * color.a, color.a) * cov;
    return fg + background * (1.0 - fg.a);
}
