/*@vjjjj
{ "name": "Flash limiter", "internal": true, "inputs": ["src", "prev"],
  "params": [ { "key": "follow", "type": "float", "default": 1 } ] }
*/
// Flash guard, Limit mode (ADR-033): while the program flashes faster than the limit, the output
// follows the picture through a temporal average (follow = 1 - exp(-dt / tau), tau = 3 / limit s),
// so fast flashes shrink below the flash threshold; slow changes still come through.
// follow >= 1 passes the picture through unchanged.
float4 main(VJ_PSIn i) : SV_Target {
    float4 cur = vj_sample(src, i.uv);
    if (follow >= 1.0) return cur;
    return lerp(vj_sample(prev, i.uv), cur, follow);
}
