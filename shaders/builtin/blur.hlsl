/*@vjjjj
{ "type": "vjjjj.fx.blur", "name": "Blur", "category": "Composite", "tags": ["blur", "soft"], "identity": { "radius": 0 },
  "inputs": ["src"], "passes": 2,
  "params": [ { "key": "radius", "type": "float", "default": 8, "min": 0, "max": 64 } ] }
*/
// Separable Gaussian: pass 0 horizontal from src, pass 1 vertical from pass 0.
float4 main(VJ_PSIn i) : SV_Target {
    float2 dir = vj_pass == 0 ? float2(vj_res.z, 0) : float2(0, vj_res.w);
    float sigma = max(radius * 0.5, 0.001);
    int taps = (int)min(ceil(radius), 64.0);
    float4 sum = 0;
    float wsum = 0;
    for (int k = -taps; k <= taps; ++k) {
        float w = exp(-0.5 * (k * k) / (sigma * sigma));
        float2 uv = i.uv + dir * k;
        sum += (vj_pass == 0 ? vj_sample(src, uv) : vj_sample(vj_pass_in, uv)) * w;
        wsum += w;
    }
    return sum / wsum;
}
