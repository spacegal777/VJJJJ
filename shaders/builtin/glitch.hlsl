/*@vjjjj
{ "type": "vjjjj.fx.glitch", "name": "Glitch", "category": "Glitch", "tags": ["glitch", "rgb", "scanlines", "breakcore"],
  "inputs": ["src"],
  "params": [
    { "key": "amount", "type": "float", "default": 0.3, "min": 0, "max": 1 },
    { "key": "rgb_split", "type": "float", "default": 0.01, "min": 0, "max": 0.1 },
    { "key": "block_size", "type": "float", "default": 24, "min": 2, "max": 200 },
    { "key": "rate", "type": "float", "default": 8, "min": 0, "max": 60 },
    { "key": "scanlines", "type": "float", "default": 0.2, "min": 0, "max": 1 }
  ] }
*/
float hash(float2 p) { return frac(sin(dot(p, float2(127.1, 311.7))) * 43758.5453); }

float4 main(VJ_PSIn i) : SV_Target {
    float tick = floor(vj_time.x * rate);
    float2 block = floor(i.uv * vj_res.xy / block_size);
    float r = hash(block + tick);
    float2 uv = i.uv;
    if (r < amount * 0.35) {
        uv.x += (hash(block.yy + tick) - 0.5) * 0.2 * amount;
    }
    float split = rgb_split * (0.5 + hash(float2(tick, 3.0)));
    float4 c;
    c.r = vj_sample(src, uv + float2(split, 0)).r;
    float4 g = vj_sample(src, uv);
    c.g = g.g;
    c.b = vj_sample(src, uv - float2(split, 0)).b;
    c.a = g.a;
    float sl = 1.0 - scanlines * (0.5 + 0.5 * sin(i.uv.y * vj_res.y * 3.14159));
    c.rgb *= sl;
    return c;
}
