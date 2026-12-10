/*@vjjjj
{ "type": "vjjjj.fx.multi_picture", "name": "Multi Picture", "category": "Time", "history": 64, "history_scale": 0.5,
  "description": "The screen split into 4, 9 or 16 pictures from a frame memory: a delay cascade, or tiles captured one after another like a digital effects unit",
  "tags": ["multi picture", "multi screen", "split", "grid", "tiles", "strobe", "sony", "z10000", "dse", "delay"],
  "inputs": ["src"],
  "params": [
    { "key": "grid", "type": "enum", "options": ["2 x 2", "3 x 3", "4 x 4"], "default": 0 },
    { "key": "mode", "type": "enum", "options": ["Delay cascade", "Capture one by one", "Live + stills"], "default": 1 },
    { "key": "interval", "type": "float", "default": 4, "min": 1, "max": 21, "label": "interval (1/60 s)" },
    { "key": "beat_sync", "type": "bool", "default": false, "label": "capture on the beat" },
    { "key": "border", "type": "float", "default": 0.004, "min": 0, "max": 0.03 },
    { "key": "border_color", "type": "color", "default": [0, 0, 0, 1] },
    { "key": "order", "type": "enum", "options": ["Rows", "Snake", "Random"], "default": 0 }
  ] }
*/
// The history ring holds 64 frames (just over a second). Ages that would need more are clamped,
// so long intervals on a 4 x 4 grid repeat the oldest frame.
#include "vj.hlsli"

float4 main(VJ_PSIn i) : SV_Target {
    int n = grid + 2;
    float2 cell = floor(i.uv * n);
    float2 local = frac(i.uv * n);
    int idx = (int)(cell.y * n + cell.x);
    if (order == 1 && ((int)cell.y % 2) == 1) idx = (int)(cell.y * n + (n - 1 - cell.x));
    int tiles = n * n;
    if (order == 2) idx = (int)(vj_hash12(cell + 7.0) * tiles) % tiles;
    float age;
    float iv = max(interval, 1.0);
    if (mode == 0) {
        age = idx * iv;
    } else {
        // the capture clock: tile k was written the last time the clock pointed at it
        float clock = beat_sync ? vj_time.z * 4.0 : vj_time.x * 60.0 / iv;
        float slot = floor(clock);
        float cur = fmod(slot, tiles);
        float since = fmod(cur - idx + tiles, tiles); // captures since this tile was written
        float slot_len = beat_sync ? 15.0 / max(vj_time.w, 1.0) * 60.0 : iv; // frames per capture
        age = (since + frac(clock)) * slot_len;
        if (mode == 2 && idx == 0) age = 0; // the first tile stays live
    }
    float4 c = age < 0.5 ? vj_sample(src, local) : vj_history_frame(local, min(age, 63.0));
    float2 e = min(local, 1.0 - local);
    if (border > 0 && min(e.x, e.y) < border * n * 0.5) c = border_color;
    return c;
}
