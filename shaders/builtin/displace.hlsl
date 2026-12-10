/*@vjjjj
{ "type": "vjjjj.fx.displace", "name": "Displace", "category": "Composite", "tags": ["displace", "warp", "distortion"],
  "inputs": ["src", "map"],
  "params": [
    { "key": "strength", "type": "float", "default": 0.05, "min": -0.5, "max": 0.5 },
    { "key": "angle", "type": "float", "default": 0, "min": 0, "max": 1 }
  ] }
*/
// Offsets src by the luminance of `map` (unconnected map = no displacement).
float4 main(VJ_PSIn i) : SV_Target {
    float4 m = vj_sample(map, i.uv);
    float l = dot(m.rgb, float3(0.299, 0.587, 0.114)) - 0.5;
    float a = angle * 6.2831853 + l * 3.0;
    float2 off = float2(cos(a), sin(a)) * l * strength * m.a;
    return vj_sample(src, i.uv + off);
}
