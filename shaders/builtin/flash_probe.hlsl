/*@vjjjj
{ "name": "Flash probe", "internal": true, "inputs": ["src"], "params": [] }
*/
// Flash guard (FX_LIBRARY.md §6): each pixel of the 8x8 target averages the relative luminance
// of its 1/8 x 1/8 region of the program output (4x4 bilinear taps = 8x8 texels).
float4 main(VJ_PSIn i) : SV_Target {
    float2 cell = floor(i.uv * 8.0);
    float acc = 0.0;
    for (int y = 0; y < 4; ++y)
        for (int x = 0; x < 4; ++x) {
            float2 uv = (cell + (float2(x, y) + 0.5) / 4.0) / 8.0;
            float3 c = saturate(src.SampleLevel(vj_clamp, uv, 0).rgb);
            acc += dot(c, float3(0.2126, 0.7152, 0.0722));
        }
    return float4(acc / 16.0, 0, 0, 1);
}
