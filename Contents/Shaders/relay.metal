#include <metal_stdlib>
using namespace metal;

struct MeshInput {
    float3 world [[attribute(0)]];
    float4 tint [[attribute(1)]];
};
struct MeshOutput {
    float4 clip [[position]];
    float4 rgb;
    float viewDepth;
};

vertex MeshOutput relayVertex(MeshInput v [[stage_in]],
                               constant float4x4 &viewProjection [[buffer(0)]]) {
    float4 clip = viewProjection * float4(v.world, 1.0);
    return {clip, v.tint, clip.w};
}
fragment float4 relayFragment(MeshOutput v [[stage_in]]) {
    float haze = smoothstep(11.0, 95.0, v.viewDepth);
    float3 atmosphere = float3(0.275, 0.403, 0.521);
    return float4(mix(v.rgb.rgb, atmosphere, haze * 0.82), 1.0);
}
