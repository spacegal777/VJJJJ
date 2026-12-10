/*@vjjjj
{ "type": "vjjjj.fx.pixel_sort", "name": "Pixel Sort", "category": "Glitch", "pipeline": "compute2d",
  "description": "Sorts runs of pixels whose brightness lies between two thresholds, along rows or columns: dripping, streaked glitch",
  "tags": ["pixel sort", "sort", "glitch", "streak", "databend", "breakcore"],
  "inputs": ["src"], "identity": { "amount": 0 },
  "params": [
    { "key": "amount", "type": "float", "default": 1, "min": 0, "max": 1 },
    { "key": "direction", "type": "enum", "options": ["Horizontal", "Vertical"], "default": 1 },
    { "key": "low", "type": "float", "default": 0.25, "min": 0, "max": 1, "label": "threshold low" },
    { "key": "high", "type": "float", "default": 0.85, "min": 0, "max": 1, "label": "threshold high" },
    { "key": "sort_by", "type": "enum", "options": ["Brightness", "Hue", "Saturation"], "default": 0 },
    { "key": "reverse", "type": "bool", "default": false },
    { "key": "max_span", "type": "float", "default": 1, "min": 0.01, "max": 1, "label": "max run (of line)" }
  ] }
*/
#include "vj.hlsli"

// One thread group sorts up to 2048 pixels of one row or column (longer lines in 2048 pieces).
// Keys: run id (11 bits) | sort value (10 bits) | position (11 bits). Pixels outside the
// thresholds form runs of one, so a bitonic sort of the keys sorts each run in place.
groupshared uint gs_key[2048];
groupshared uint gs_scan[2][2048];

float sort_value(float3 c) {
    if (sort_by == 1) return vj_rgb2hsv(saturate(c)).x;
    if (sort_by == 2) return vj_rgb2hsv(saturate(c)).y;
    return vj_luma(c);
}
bool in_range(float3 c) {
    float l = vj_luma(c);
    return l >= low && l <= high;
}

[numthreads(1024, 1, 1)]
void cs_main(uint3 gid : SV_GroupID, uint3 tid : SV_GroupThreadID) {
    uint w = (uint)vj_res.x;
    bool vert = direction == 1;
    uint len = vert ? (uint)vj_res.y : w;
    uint lines = vert ? w : (uint)vj_res.y;
    uint ln = gid.y;
    uint base = gid.x * 2048;
    if (ln >= lines || base >= len) return; // uniform per group
    uint n = min(2048u, len - base);
    uint span_px = max(2u, (uint)(max_span * len));

    for (uint k = tid.x; k < 2048; k += 1024) {
        uint start = 1;
        uint key = 0xFFFFFFFFu;
        if (k < n) {
            uint pos = base + k;
            uint2 p = vert ? uint2(ln, pos) : uint2(pos, ln);
            float3 c = src.Load(int3(p, 0)).rgb;
            bool m = in_range(c);
            bool mprev = false;
            if (k > 0) {
                uint2 q = vert ? uint2(ln, pos - 1) : uint2(pos - 1, ln);
                mprev = in_range(src.Load(int3(q, 0)).rgb);
            }
            start = (!m || !mprev || pos % span_px == 0) ? 1 : 0;
            float v = saturate(sort_value(c));
            if (reverse) v = 1.0 - v;
            key = ((uint)(v * 1023.0 + 0.5) << 11) | k;
        }
        gs_key[k] = key;
        gs_scan[0][k] = k == 0 ? 0 : start;
    }
    GroupMemoryBarrierWithGroupSync();
    uint b = 0;
    for (uint off = 1; off < 2048; off <<= 1) {
        for (uint k2 = tid.x; k2 < 2048; k2 += 1024) {
            uint v = gs_scan[b][k2];
            if (k2 >= off) v += gs_scan[b][k2 - off];
            gs_scan[1 - b][k2] = v;
        }
        GroupMemoryBarrierWithGroupSync();
        b = 1 - b;
    }
    for (uint k3 = tid.x; k3 < n; k3 += 1024) gs_key[k3] |= min(gs_scan[b][k3], 2047u) << 21;
    GroupMemoryBarrierWithGroupSync();
    for (uint size = 2; size <= 2048; size <<= 1) {
        for (uint stride = size >> 1; stride > 0; stride >>= 1) {
            uint i = 2 * tid.x - (tid.x & (stride - 1));
            uint j = i + stride;
            bool asc = (i & size) == 0;
            uint a = gs_key[i], c = gs_key[j];
            if ((a > c) == asc) {
                gs_key[i] = c;
                gs_key[j] = a;
            }
            GroupMemoryBarrierWithGroupSync();
        }
    }
    for (uint k4 = tid.x; k4 < n; k4 += 1024) {
        uint from = base + (gs_key[k4] & 2047u);
        uint2 p = vert ? uint2(ln, base + k4) : uint2(base + k4, ln);
        uint2 q = vert ? uint2(ln, from) : uint2(from, ln);
        vj_buf_out[p.y * w + p.x] = q.y * w + q.x;
    }
}

float4 main(VJ_PSIn i) : SV_Target {
    uint w = (uint)vj_res.x;
    uint2 p = (uint2)i.pos.xy;
    uint s = vj_buf[p.y * w + p.x];
    float4 orig = src.Load(int3(p, 0));
    float4 sorted = src.Load(int3(s % w, s / w, 0));
    return lerp(orig, sorted, amount);
}
