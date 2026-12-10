/*@vjjjj
{ "name": "History write", "internal": true, "format": "rgba8", "inputs": ["src"], "params": [] }
*/
// Writes input 0, scaled, into one tile of the ring atlas of a history effect
// (GraphRuntime::write_history).
float4 main(VJ_PSIn i) : SV_Target { return saturate(src.SampleLevel(vj_clamp, i.uv, 0)); }
