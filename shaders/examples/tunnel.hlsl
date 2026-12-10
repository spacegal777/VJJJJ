/*@vjjjj
{ "name": "Tunnel (example)", "category": "Shader",
  "inputs": ["src"],
  "params": [
    { "key": "speed", "type": "float", "default": 0.5, "min": -3, "max": 3 },
    { "key": "twist", "type": "float", "default": 0.2, "min": -2, "max": 2 },
    { "key": "audio_react", "type": "float", "default": 0.5, "min": 0, "max": 2 }
  ] }
*/
// Example user shader: load it with a "Shader File" node. Edit and save while running:
// the node recompiles in the background and swaps in when the compile succeeds.
float4 main(VJ_PSIn i) : SV_Target {
    float2 p = i.uv - 0.5;
    p.x *= vj_res.x / vj_res.y;
    float r = length(p) + 1e-4;
    float a = atan2(p.y, p.x) / 6.2831853;
    float2 uv = float2(a + twist / r + vj_time.x * 0.05, 0.3 / r + vj_time.x * speed);
    float4 c = src.SampleLevel(vj_wrap, uv, 0);
    c.rgb *= saturate(r * 3.0) * (1.0 + vj_audio.x * audio_react);
    return c;
}
