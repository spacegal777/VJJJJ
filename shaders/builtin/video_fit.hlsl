/*@vjjjj
{ "name": "Video fit", "internal": true,
  "inputs": ["src"],
  "params": [
    { "key": "fit", "type": "enum", "options": ["Fill", "Fit", "Stretch"], "default": 0 },
    { "key": "opacity", "type": "float", "default": 1 }
  ] }
*/
// Scales a decoded video frame (sRGB-encoded RGBA8) into the canvas.
float4 main(VJ_PSIn i) : SV_Target {
    float w, h;
    src.GetDimensions(w, h);
    float src_aspect = w / max(h, 1.0);
    float dst_aspect = vj_res.x / vj_res.y;
    float2 uv = i.uv - 0.5;
    if (fit == 0) { // fill: crop
        if (src_aspect > dst_aspect) uv.x *= dst_aspect / src_aspect; else uv.y *= src_aspect / dst_aspect;
    } else if (fit == 1) { // fit: letterbox
        if (src_aspect > dst_aspect) uv.y *= src_aspect / dst_aspect; else uv.x *= dst_aspect / src_aspect;
    }
    uv += 0.5;
    if (any(uv < 0.0) || any(uv > 1.0)) return 0;
    float4 c = vj_sample(src, uv);
    return float4(c.rgb * c.a, c.a) * opacity;
}
