/*@vjjjj
{ "type": "vjjjj.fx.reaction_diffusion", "name": "Reaction Diffusion", "category": "Simulation", "state": true, "state_scale": 0.5,
  "description": "Gray-Scott reaction-diffusion: coral, spots, mazes and dividing cells grow from the picture, from drops or from the pointer",
  "tags": ["reaction diffusion", "colour", "size", "turing", "coral", "organic", "cells", "maze", "simulation", "pointer", "generative"],
  "inputs": ["src"],
  "params": [
    { "key": "pattern", "type": "enum", "options": ["Coral", "Spots", "Maze", "Mitosis", "Worms", "Waves", "Custom"], "default": 0 },
    { "key": "feed", "type": "float", "default": 0.0545, "min": 0.005, "max": 0.1, "label": "feed (Custom)" },
    { "key": "kill", "type": "float", "default": 0.062, "min": 0.04, "max": 0.075, "label": "kill (Custom)" },
    { "key": "size", "type": "float", "default": 1, "min": 1, "max": 8, "label": "pattern size" },
    { "key": "steps", "type": "float", "default": 12, "min": 0, "max": 40, "label": "speed (steps)", "random": false },
    { "key": "image_map", "type": "float", "default": 0.3, "min": 0, "max": 1, "label": "picture shapes pattern" },
    { "key": "input_seed", "type": "float", "default": 0.3, "min": 0, "max": 1, "label": "grow from bright areas" },
    { "key": "spawn", "type": "float", "default": 1, "min": 0, "max": 10, "label": "random drops / s" },
    { "key": "origin", "type": "vec2", "default": [0.5, 0.5], "min": 0, "max": 1, "label": "origin (pointer)" },
    { "key": "inject", "type": "bool", "default": false, "label": "seed at origin" },
    { "key": "brush", "type": "float", "default": 0.03, "min": 0.003, "max": 0.2 },
    { "key": "drift", "type": "vec2", "default": [0, 0], "min": -1, "max": 1 },
    { "key": "swirl", "type": "float", "default": 0, "min": -1, "max": 1 },
    { "key": "clear", "type": "bool", "default": false, "random": false },
    { "key": "look", "type": "enum", "options": ["Palette", "Over picture", "Mask picture", "Relief", "Ink"], "default": 1 },
    { "key": "colors", "type": "enum", "options": ["Rainbow", "Fire", "Ice", "Toxic", "Candy", "Gold", "Ocean", "Neon", "Sunset", "Mono", "Custom"], "default": 0, "label": "colours" },
    { "key": "hue", "type": "float", "default": 0.55, "min": 0, "max": 1, "label": "hue (shift)" },
    { "key": "color_a", "type": "color", "default": [0.05, 0.0, 0.25, 1.0], "label": "colour A (Custom)" },
    { "key": "color_b", "type": "color", "default": [1.0, 0.85, 0.3, 1.0], "label": "colour B (Custom)" },
    { "key": "background", "type": "color", "default": [0, 0, 0, 1], "label": "background (Palette)" },
    { "key": "opacity", "type": "float", "default": 1, "min": 0, "max": 1, "label": "mix" }
  ] }
*/
// Simulation state (ADR-046): x = 1 - A (so the empty state is A = 1, B = 0), y = B, z = age.
#include "vj.hlsli"

float2 rd_feed_kill(float luma) {
    float2 fk;
    switch (pattern) {
    case 0: fk = float2(0.0545, 0.0620); break; // coral
    case 1: fk = float2(0.0300, 0.0620); break; // spots
    case 2: fk = float2(0.0290, 0.0570); break; // maze
    case 3: fk = float2(0.0367, 0.0649); break; // mitosis
    case 4: fk = float2(0.0780, 0.0610); break; // worms
    case 5: fk = float2(0.0140, 0.0450); break; // waves
    default: fk = float2(feed, kill); break;
    }
    // the picture bends the pattern: dark areas grow finer, bright areas grow bolder
    fk += float2(0.012, 0.003) * (luma - 0.5) * image_map;
    return fk;
}

// The state at uv, read with wrap-around. Neighbours are read `size` texels apart: the same
// equation on a coarser grid, so every feature (spot, stripe, maze wall) grows `size` times larger.
float2 rd_at(float2 uv) { return vj_prev.SampleLevel(vj_wrap, uv, 0).xy; }

float4 rd_step(float2 uv) {
    if (clear) return 0;
    // drift and swirl move the pattern: read the centre from slightly upstream
    float2 c = uv - 0.5;
    float2 flow = (drift * 0.6 + float2(-c.y, c.x) * swirl * 2.0) * max(size, 1.0);
    float4 s = vj_prev.SampleLevel(vj_wrap, uv - flow * vj_res.zw, 0);
    float2 st = vj_res.zw * max(size, 1.0);
    // On a coarse grid, texels `size` apart never see their direct neighbours and drift apart into a
    // fine checker. A small 3x3 blur of the centre ties them together (none at size 1).
    if (size > 1.0) {
        float2 px = vj_res.zw;
        float2 fine = 0.25 * s.xy + 0.125 * (rd_at(uv + float2(px.x, 0)) + rd_at(uv - float2(px.x, 0)) + rd_at(uv + float2(0, px.y)) + rd_at(uv - float2(0, px.y))) +
                      0.0625 * (rd_at(uv + px) + rd_at(uv - px) + rd_at(uv + float2(px.x, -px.y)) + rd_at(uv + float2(-px.x, px.y)));
        s.xy = lerp(s.xy, fine, saturate(size - 1.0));
    }
    float2 lap = -s.xy;
    lap += 0.2 * (rd_at(uv + float2(st.x, 0)) + rd_at(uv - float2(st.x, 0)) + rd_at(uv + float2(0, st.y)) + rd_at(uv - float2(0, st.y)));
    lap += 0.05 * (rd_at(uv + st) + rd_at(uv - st) + rd_at(uv + float2(st.x, -st.y)) + rd_at(uv + float2(-st.x, st.y)));
    float a = 1.0 - s.x, b = s.y;
    float luma = vj_luma(vj_sample(src, uv).rgb);
    float2 fk = rd_feed_kill(luma);
    float abb = a * b * b;
    // lap.x is the Laplacian of (1 - A), so A's diffusion term is -lap.x
    float na = a + (1.0 * -lap.x - abb + fk.x * (1.0 - a));
    float nb = b + (0.5 * lap.y + abb - (fk.x + fk.y) * b);
    // seeds: bright areas of the picture, random drops, the origin (pointer)
    nb += input_seed * smoothstep(0.55, 0.95, luma) * 0.02;
    float aspect = vj_res.x / vj_res.y;
    if (vj_pass == 0 && spawn > 0) {
        float t = vj_time.x * spawn;
        for (int k = 0; k < 2; ++k) {
            float2 h = vj_hash22(float2(floor(t) + k * 17.0, 3.7));
            float2 d = (uv - (0.1 + 0.8 * h)) * float2(aspect, 1);
            if (dot(d, d) < 0.0004 * max(size, 1.0) * max(size, 1.0) && frac(t) < 0.5) nb = 1.0;
        }
    }
    if (inject) {
        float2 d = (uv - origin) * float2(aspect, 1);
        if (length(d) < brush) { nb = 1.0; na = 0.5; }
    }
    float age = nb > 0.2 ? s.z + 1.0 / 60.0 : s.z * 0.99;
    return float4(1.0 - saturate(na), saturate(nb), min(age, 100.0), 0);
}

// Colour schemes: three stops from the background of the pattern to its brightest cores.
float3 rd_ramp(float3 c0, float3 c1, float3 c2, float t) { return t < 0.5 ? lerp(c0, c1, t * 2.0) : lerp(c1, c2, t * 2.0 - 1.0); }

float3 rd_colour(float4 s) {
    float t = saturate(s.y * 2.2);
    if (colors == 0) // the original cycling rainbow: hue moves with concentration and age
        return vj_palette(hue + s.y * 0.8 + s.z * 0.01, float3(0.5, 0.5, 0.5), float3(0.5, 0.5, 0.5), float3(1, 1, 1), float3(0.0, 0.33, 0.67));
    float3 o;
    switch (colors) {
    case 1: o = rd_ramp(float3(0.25, 0.0, 0.0), float3(1.0, 0.35, 0.0), float3(1.0, 0.95, 0.55), t); break;  // fire
    case 2: o = rd_ramp(float3(0.0, 0.08, 0.3), float3(0.2, 0.6, 1.0), float3(0.9, 1.0, 1.0), t); break;     // ice
    case 3: o = rd_ramp(float3(0.0, 0.2, 0.0), float3(0.45, 1.0, 0.0), float3(1.0, 1.0, 0.5), t); break;     // toxic
    case 4: o = rd_ramp(float3(0.45, 0.0, 0.5), float3(1.0, 0.3, 0.7), float3(1.0, 0.92, 0.96), t); break;   // candy
    case 5: o = rd_ramp(float3(0.25, 0.12, 0.0), float3(0.85, 0.6, 0.15), float3(1.0, 0.96, 0.7), t); break; // gold
    case 6: o = rd_ramp(float3(0.0, 0.1, 0.25), float3(0.0, 0.55, 0.6), float3(0.6, 1.0, 0.9), t); break;    // ocean
    case 7: o = rd_ramp(float3(0.35, 0.0, 0.8), float3(0.0, 1.0, 1.0), float3(1.0, 0.25, 1.0), t); break;    // neon
    case 8: o = rd_ramp(float3(0.3, 0.0, 0.35), float3(1.0, 0.3, 0.25), float3(1.0, 0.85, 0.4), t); break;   // sunset
    case 9: o = rd_ramp(float3(0.15, 0.15, 0.15), float3(0.6, 0.6, 0.6), float3(1.0, 1.0, 1.0), t); break;   // mono
    default: o = lerp(color_a.rgb, color_b.rgb, t); break;                                                   // custom
    }
    return vj_hue_rotate(o, hue - 0.55); // "hue" shifts every scheme; at its default the scheme is as designed
}

float4 main(VJ_PSIn i) : SV_Target {
    if (!vj_stage_display) return rd_step(i.uv);
    float4 pic = vj_sample(src, i.uv);
    float sw, sh;
    vj_prev.GetDimensions(sw, sh);
    float2 tx = 1.0 / float2(sw, sh);
    float4 s = vj_sample(vj_prev, i.uv);
    float b = saturate(s.y * 2.5);
    float3 col = rd_colour(s);
    float4 o;
    if (look == 0) {
        o = float4(lerp(background.rgb, col, b), 1);
    } else if (look == 1) {
        o = float4(lerp(pic.rgb, col, b), max(pic.a, b));
    } else if (look == 2) {
        o = pic * smoothstep(0.1, 0.4, s.y);
    } else if (look == 3) {
        float hx = vj_sample(vj_prev, i.uv + float2(tx.x, 0)).y - vj_sample(vj_prev, i.uv - float2(tx.x, 0)).y;
        float hy = vj_sample(vj_prev, i.uv + float2(0, tx.y)).y - vj_sample(vj_prev, i.uv - float2(0, tx.y)).y;
        float3 n = normalize(float3(-hx * 6.0, -hy * 6.0, 1.0));
        float lit = saturate(dot(n, normalize(float3(-0.5, -0.6, 0.6))));
        float spec = pow(saturate(dot(reflect(-normalize(float3(-0.5, -0.6, 0.6)), n), float3(0, 0, 1))), 24.0);
        float3 base = lerp(pic.rgb, col, 0.35 * b);
        o = float4(base * (0.35 + 0.9 * lit) + spec * 0.6 * b, max(pic.a, 1.0));
    } else {
        // ink: dark pattern lines over the picture, like printed on paper
        o = float4(pic.rgb * (1.0 - 0.85 * smoothstep(0.15, 0.35, s.y)), pic.a);
    }
    return lerp(pic, o, opacity);
}
