/*@vjjjj
{ "name": "Present", "internal": true, "format": "rgba8",
  "inputs": ["src"],
  "params": [ { "key": "letterbox", "type": "bool", "default": true } ] }
*/
// Converts the RGBA16F canvas to RGBA8 for the window back buffer and the recorder.
float4 main(VJ_PSIn i) : SV_Target {
    float2 uv = i.uv;
    if (letterbox) {
        float w, h;
        src.GetDimensions(w, h);
        float src_aspect = w / max(h, 1.0);
        float dst_aspect = vj_res.x / vj_res.y;
        uv -= 0.5;
        if (src_aspect > dst_aspect) uv.y *= src_aspect / dst_aspect; else uv.x *= dst_aspect / src_aspect;
        uv += 0.5;
        if (any(uv < 0.0) || any(uv > 1.0)) return float4(0, 0, 0, 1);
    }
    float4 c = vj_sample(src, uv);
    return float4(saturate(c.rgb), 1.0); // output is opaque
}
