/*@vjjjj
{ "type": "vjjjj.gen.particles", "name": "Particles", "category": "Generator", "pipeline": "particles",
  "inputs": ["emit_map"],
  "params": [
    { "key": "count", "type": "int", "default": 65536, "min": 256, "max": 1048576 },
    { "key": "emitter", "type": "enum", "options": ["Point", "Line", "Ring", "Screen", "Emit map"], "default": 0 },
    { "key": "emitter_pos", "type": "vec2", "default": [0, -0.6], "min": -1, "max": 1 },
    { "key": "emitter_size", "type": "float", "default": 0.3, "min": 0, "max": 2 },
    { "key": "life", "type": "float", "default": 3, "min": 0.1, "max": 20 },
    { "key": "speed", "type": "float", "default": 0.6, "min": 0, "max": 4 },
    { "key": "direction", "type": "float", "default": 0.25, "min": 0, "max": 1 },
    { "key": "spread", "type": "float", "default": 0.15, "min": 0, "max": 1 },
    { "key": "gravity", "type": "vec2", "default": [0, -0.3], "min": -3, "max": 3 },
    { "key": "turbulence", "type": "float", "default": 0.8, "min": 0, "max": 8 },
    { "key": "turb_scale", "type": "float", "default": 2.5, "min": 0.1, "max": 20 },
    { "key": "drag", "type": "float", "default": 0.4, "min": 0, "max": 5 },
    { "key": "size", "type": "float", "default": 3, "min": 0.5, "max": 64 },
    { "key": "color_start", "type": "color", "default": [1, 0.7, 0.3, 0.6] },
    { "key": "color_end", "type": "color", "default": [0.2, 0.3, 1, 0.0] },
    { "key": "audio_react", "type": "float", "default": 1, "min": 0, "max": 4 }
  ] }
*/
// GPU particle system. Positions are in canvas units: x in [-aspect, aspect], y in [-1, 1] (up).
// cs_main runs once per particle per frame; dead particles respawn at the emitter, so the system
// is self-sustaining and needs no CPU work.
struct Particle {
    float2 pos;
    float2 vel;
    float age;
    float span; // lifetime (not "life": parameter names are macros)
    float seed;
    float alive; // 0 until the first spawn
};
RWStructuredBuffer<Particle> vj_buffer : register(u0);
StructuredBuffer<Particle> vj_particles : register(t6);

float hash11(float p) { p = frac(p * 0.1031); p *= p + 33.33; p *= p + p; return frac(p); }
float2 hash21(float p) { return float2(hash11(p), hash11(p + 17.17)); }

// Smooth 2D noise and its curl: divergence-free swirls.
float n2(float2 p) {
    float2 i = floor(p), f = frac(p);
    f = f * f * (3.0 - 2.0 * f);
    float a = hash11(dot(i, float2(1.0, 57.0)));
    float b = hash11(dot(i + float2(1, 0), float2(1.0, 57.0)));
    float c = hash11(dot(i + float2(0, 1), float2(1.0, 57.0)));
    float d = hash11(dot(i + float2(1, 1), float2(1.0, 57.0)));
    return lerp(lerp(a, b, f.x), lerp(c, d, f.x), f.y);
}
float2 curl(float2 p) {
    const float e = 0.01;
    float dx = n2(p + float2(e, 0)) - n2(p - float2(e, 0));
    float dy = n2(p + float2(0, e)) - n2(p - float2(0, e));
    return float2(dy, -dx) / (2.0 * e);
}

float2 spawn_position(float seed, float aspect) {
    float2 r = hash21(seed * 13.7 + vj_time.x);
    if (emitter == 0) return emitter_pos * float2(aspect, 1) + (r - 0.5) * 0.01;
    if (emitter == 1) return emitter_pos * float2(aspect, 1) + float2((r.x - 0.5) * 2.0 * emitter_size * aspect, 0);
    if (emitter == 2) {
        float a = r.x * 6.2831853;
        return emitter_pos * float2(aspect, 1) + float2(cos(a), sin(a)) * emitter_size;
    }
    if (emitter == 3) return (r * 2.0 - 1.0) * float2(aspect, 1);
    // Emit map: try a few random points, prefer bright ones.
    float2 best = (r * 2.0 - 1.0) * float2(aspect, 1);
    for (int k = 0; k < 6; ++k) {
        float2 q = hash21(seed * 3.1 + k * 7.7 + vj_time.x);
        float l = dot(emit_map.SampleLevel(vj_clamp, float2(q.x, 1.0 - q.y), 0).rgb, float3(0.3, 0.59, 0.11));
        if (l > hash11(seed + k)) { best = (q * 2.0 - 1.0) * float2(aspect, 1); break; }
    }
    return best;
}

[numthreads(256, 1, 1)]
void cs_main(uint3 id : SV_DispatchThreadID) {
    uint n, stride;
    vj_buffer.GetDimensions(n, stride);
    if (id.x >= n) return;
    Particle p = vj_buffer[id.x];
    float aspect = vj_res.x / vj_res.y;
    float dt = clamp(vj_time.y, 0.0, 0.1);
    float boost = 1.0 + audio_react * vj_audio.x;

    if (p.alive < 0.5 || p.age >= p.span) {
        float seed = id.x * 1.618 + vj_time.x * 61.0;
        p.pos = spawn_position(seed, aspect);
        float a = (direction + (hash11(seed + 5.0) - 0.5) * spread) * 6.2831853;
        p.vel = float2(cos(a), sin(a)) * speed * (0.5 + hash11(seed + 9.0)) * boost;
        p.span = life * (0.5 + hash11(seed + 3.0));
        // First spawn: random age so the system starts already "running".
        p.age = p.alive < 0.5 ? hash11(seed + 1.0) * p.span : 0.0;
        p.seed = hash11(seed);
        p.alive = 1.0;
    } else {
        float2 force = gravity + curl(p.pos * turb_scale + vj_time.x * 0.1) * turbulence * boost;
        p.vel += force * dt;
        p.vel *= exp(-drag * dt);
        p.pos += p.vel * dt;
        p.age += dt;
    }
    vj_buffer[id.x] = p;
}

struct VSOut {
    float4 pos : SV_Position;
    float2 corner : TEXCOORD0;
    float4 color : COLOR0;
};

VSOut vs_main(uint vid : SV_VertexID, uint iid : SV_InstanceID) {
    static const float2 corners[6] = { float2(-1, -1), float2(1, -1), float2(1, 1), float2(-1, -1), float2(1, 1), float2(-1, 1) };
    Particle p = vj_particles[iid];
    VSOut o;
    float aspect = vj_res.x / vj_res.y;
    float t = saturate(p.age / max(p.span, 1e-3));
    float fade = smoothstep(0.0, 0.1, t) * (1.0 - smoothstep(0.8, 1.0, t));
    float2 c = corners[vid];
    float2 px = c * size * (0.6 + p.seed * 0.8) * (1.0 + vj_audio.w * audio_react * 0.5);
    float2 ndc = float2(p.pos.x / aspect, p.pos.y) + px * 2.0 / vj_res.xy;
    o.pos = float4(ndc, 0, 1);
    if (p.alive < 0.5) o.pos = float4(2, 2, 2, 1); // outside the clip volume
    o.corner = c;
    float4 col = lerp(color_start, color_end, t);
    o.color = float4(col.rgb * col.a, col.a) * fade;
    return o;
}

float4 ps_main(VSOut i) : SV_Target {
    float r = length(i.corner);
    float a = saturate(1.0 - r);
    a *= a;
    return i.color * a;
}
