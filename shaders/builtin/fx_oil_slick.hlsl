/*@vjjjj
{ "type": "vjjjj.fx.oil_slick", "name": "Oil Slick", "category": "Psychedelic",
  "description": "Iridescent colours of a thin film of oil or a soap bubble flow over the picture, thicker where it is brighter",
  "tags": ["oil slick", "iridescent", "soap bubble", "thin film", "petrol", "holographic", "rainbow", "psychedelic", "drug movie"],
  "inputs": ["src"], "identity": { "amount": 0 },
  "params": [
    { "key": "amount", "type": "float", "default": 0.7, "min": 0, "max": 1 },
    { "key": "thickness", "type": "float", "default": 2.5, "min": 0.3, "max": 8, "label": "film thickness (rings)" },
    { "key": "picture_shape", "type": "float", "default": 0.7, "min": 0, "max": 1, "label": "picture shapes the film" },
    { "key": "swirl_scale", "type": "float", "default": 2.5, "min": 0.3, "max": 12, "label": "swirl size" },
    { "key": "flow", "type": "float", "default": 0.15, "min": 0, "max": 2, "integrate": true, "label": "flow speed" },
    { "key": "look", "type": "enum", "options": ["Over the picture", "Replace the colours", "Tint the shadows"], "default": 0 },
    { "key": "vividness", "type": "float", "default": 1, "min": 0, "max": 2, "label": "saturation" }
  ] }
*/
#include "vj.hlsli"

// Thin-film interference: red, green and blue light cancel at different thicknesses.
float3 os_film(float d) {
    return 0.5 + 0.5 * cos(VJ_TAU * (d * float3(1.0, 1.18, 1.42) + float3(0.0, 0.08, 0.16)));
}

float4 main(VJ_PSIn i) : SV_Target {
    float4 pic = vj_sample(src, i.uv);
    float2 p = vj_centered(i.uv) * swirl_scale;
    float t = flow_phase;
    // a swirling film: noise advected by noise
    float2 w = float2(vj_fbm(p + float2(t, 0.3 * t), 4), vj_fbm(p + float2(4.7, -t), 4));
    float n = vj_fbm(p + w * 2.0 + t * 0.2, 4);
    float l = vj_luma(pic.rgb);
    float d = (n * (1.0 - picture_shape) + l * picture_shape) * thickness + t * 0.1;
    float3 film = os_film(d);
    float fl = vj_luma(film);
    film = saturate(lerp(fl.xxx, film, vividness));
    float3 o;
    if (look == 0) o = pic.rgb + film * (1.0 - pic.rgb) * (0.35 + 0.65 * l);
    else if (look == 1) o = film * (0.2 + 0.9 * l);
    else o = lerp(film * 0.6, pic.rgb, smoothstep(0.1, 0.6, l));
    return lerp(pic, float4(o, pic.a), amount);
}
