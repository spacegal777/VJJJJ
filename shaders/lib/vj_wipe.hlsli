// Wipe patterns shared by the Wipe node, clip deck transitions and the Layer Mix crossfader
// (ADR-046). Include after vj.hlsli. The option list for an enum parameter is VJ_WIPE_OPTIONS
// (copy it into the metadata; keep the order).
//
// vj_wipe_field(uv, pattern, center, count) returns, for each pixel, the moment (0..1) at which the
// wipe reaches it. vj_wipe_mask() turns that into the share of picture B (0 = A, 1 = B) at
// `progress`, with a soft edge; vj_wipe_border() gives a band along the edge.
//
// "Left to right", "Right to left", "Top to bottom", "Bottom to top", "Diagonal", "Diagonal (other way)",
// "Barn door (sideways)", "Barn door (up and down)", "Box", "Iris (circle)", "Diamond", "Cross",
// "Star", "Heart", "Clock", "Fan", "Spiral", "Rays", "Rings", "Blinds (horizontal)",
// "Blinds (vertical)", "Diagonal stripes", "Checkerboard", "Random blocks", "Pixel dissolve",
// "Zigzag", "Wave", "Noise curtain", "Rain", "Corners"
static const int VJ_WIPE_COUNT = 30;

float vj_wipe_corner_max(float2 c, float2 aspect, int metric) {
    // the largest distance from the centre to a corner, so radial wipes finish exactly at 1
    float m = 0;
    [unroll] for (int k = 0; k < 4; ++k) {
        float2 corner = float2(k & 1, k >> 1);
        float2 d = abs(corner - c) * aspect;
        m = max(m, metric == 0 ? length(d) : metric == 1 ? max(d.x, d.y) : d.x + d.y);
    }
    return max(m, 1e-4);
}

float vj_wipe_field(float2 uv, int w_pattern, float2 w_center, float w_count) {
    float aspect = vj_res.x / vj_res.y;
    float2 asp = float2(aspect, 1);
    float2 d = (uv - w_center) * asp;
    float r = length(d);
    float ang = frac(atan2(d.x, -d.y) / VJ_TAU + 1.0); // 0 at twelve o'clock, clockwise
    float n = max(w_count, 1.0);
    switch (w_pattern) {
    case 0: return uv.x;
    case 1: return 1.0 - uv.x;
    case 2: return uv.y;
    case 3: return 1.0 - uv.y;
    case 4: return (uv.x + uv.y) * 0.5;
    case 5: return (1.0 - uv.x + uv.y) * 0.5;
    case 6: return abs(uv.x - 0.5) * 2.0;
    case 7: return abs(uv.y - 0.5) * 2.0;
    case 8: return max(abs(d.x), abs(d.y)) / vj_wipe_corner_max(w_center, asp, 1);
    case 9: return r / vj_wipe_corner_max(w_center, asp, 0);
    case 10: return (abs(d.x) + abs(d.y)) / vj_wipe_corner_max(w_center, asp, 2);
    case 11: return saturate(min(abs(d.x), abs(d.y)) / (0.5 * min(aspect, 1.0) + max(abs(w_center.x - 0.5) * aspect, abs(w_center.y - 0.5))));
    case 12: { // five-pointed star growing from the centre
        float s = 0.62 + 0.38 * cos(ang * VJ_TAU * 5.0);
        return saturate(r / s / (vj_wipe_corner_max(w_center, asp, 0) * 1.6));
    }
    case 13: { // heart (the classic polar heart curve)
        float2 p = d / (vj_wipe_corner_max(w_center, asp, 0) * 1.3);
        p.y = -p.y + 0.1;
        float w_a = atan2(p.x, p.y) / VJ_PI;
        float h = abs(w_a);
        float shape = (13.0 * h - 22.0 * h * h + 10.0 * h * h * h) / (6.0 - 5.0 * h);
        return saturate(length(p) / max(shape * 0.45, 1e-3));
    }
    case 14: return ang;
    case 15: return abs(ang - 0.5) * 2.0;
    case 16: { // spiral: each ring is swept like a clock, inner rings first
        float rr = r / vj_wipe_corner_max(w_center, asp, 0) * n;
        return saturate((floor(rr) + ang) / n);
    }
    case 17: return frac(ang * n);
    case 18: return frac(r / vj_wipe_corner_max(w_center, asp, 0) * n);
    case 19: return frac(uv.y * n);
    case 20: return frac(uv.x * n);
    case 21: return frac((uv.x * aspect + uv.y) * n * 0.5);
    case 22: {
        float2 cell = floor(uv * float2(n * aspect, n));
        float parity = fmod(cell.x + cell.y, 2.0);
        return (frac(uv.x * n * aspect) + parity) * 0.5;
    }
    case 23: return vj_hash12(floor(uv * float2(n * aspect, n)) + 0.5);
    case 24: return vj_hash12(floor(uv * vj_res.xy) + 0.5);
    case 25: {
        float tri = abs(frac(uv.y * n) - 0.5) * 2.0;
        return uv.x * 0.9 + tri * 0.1;
    }
    case 26: return uv.x * 0.85 + 0.15 * (0.5 + 0.5 * sin(uv.y * n * VJ_TAU));
    case 27: return uv.x * 0.75 + 0.25 * vj_fbm(uv * float2(3.0, 6.0), 4);
    case 28: { // columns falling at their own speed
        float col = floor(uv.x * n * aspect * 2.0);
        return uv.y * 0.6 + 0.4 * vj_hash11(col * 3.17 + 0.5);
    }
    default: { // from the four corners inwards
        float2 q = min(uv, 1.0 - uv) * asp;
        return 1.0 - saturate(min(q.x, q.y) / (0.5 * min(aspect, 1.0)));
    }
    }
}

// Share of picture B at `w_progress` (0 = all A, 1 = all B); w_softness 0..1.
float vj_wipe_mask(float w_field, float w_progress, float w_softness) {
    float s = max(w_softness, 1e-4);
    float edge = w_progress * (1.0 + s);
    return 1.0 - smoothstep(edge - s, edge, w_field);
}

// 1 on a band of `w_width` (in field units) just ahead of the edge, 0 elsewhere.
float vj_wipe_border(float w_field, float w_progress, float w_softness, float w_width) {
    if (w_width <= 0 || w_progress <= 0 || w_progress >= 1) return 0;
    float s = max(w_softness, 1e-4);
    float edge = w_progress * (1.0 + s) - s * 0.5;
    float x = w_field - edge;
    return smoothstep(-w_width - 0.002, -w_width, x) * (1.0 - smoothstep(w_width, w_width + 0.002, x));
}
