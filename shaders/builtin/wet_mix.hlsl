/*@vjjjj
{ "name": "Effect amount", "internal": true,
  "inputs": ["dry", "wet"],
  "params": [ { "key": "amount", "type": "float", "default": 1 } ] }
*/
// An effect switched partly on (its on/off amount between 0 and 1, ADR-045): the effect's output
// crossfaded with its input.
float4 main(VJ_PSIn i) : SV_Target {
    return lerp(vj_sample(dry, i.uv), vj_sample(wet, i.uv), saturate(amount));
}
