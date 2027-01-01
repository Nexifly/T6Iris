#pragma once

namespace IWXMVM::Components::ExternalPropRenderer::Shaders
{
    inline constexpr char Source[] = R"HLSL(
cbuffer DrawConstants : register(b0)
{
    float4 modelX, modelY, modelZ, modelOrigin;
    float4 eye, forward, leftAxis, upAxis;
    float4 tint;
    // inverse target dimensions, near distance, reversed depth
    float4 depth;
    float4 normalOptions;
    float4 uvMapping;  // U/V repeat, U/V offset in artist (V up) coordinates
};

Texture2D<float> worldDepth : register(t0);
Texture2DMS<float> multisampleDepth : register(t1);
Texture2D<float4> albedo : register(t2);
Texture2D<float4> normalMap : register(t3);
SamplerState materialSampler : register(s0);

float4 SeedVS(uint id : SV_VertexID) : SV_Position
{
    float2 uv = float2((id << 1) & 2, id & 2);
    return float4(uv * float2(2, -2) + float2(-1, 1), 0, 1);
}
float SeedPS(float4 pixel : SV_Position) : SV_Depth
{
    uint w, h;
    worldDepth.GetDimensions(w, h);
    uint2 source = min(uint2(pixel.xy * depth.xy * float2(w, h)), uint2(w - 1, h - 1));
    return worldDepth.Load(int3(source, 0));
}
float NearestSample(float4 pixel)
{
    uint w, h, samples;
    multisampleDepth.GetDimensions(w, h, samples);
    uint2 source = min(uint2(pixel.xy * depth.xy * float2(w, h)), uint2(w - 1, h - 1));
    float nearest = multisampleDepth.Load(source, 0);
    for (uint i = 1; i < samples; ++i)
    {
        float other = multisampleDepth.Load(source, i);
        nearest = depth.w > 0.5 ? max(nearest, other) : min(nearest, other);
    }
    return nearest;
}
float SeedMS(float4 pixel : SV_Position) : SV_Depth { return NearestSample(pixel); }
float ResolveMS(float4 pixel : SV_Position) : SV_Target { return NearestSample(pixel); }

struct Vertex { float3 position : POSITION; float3 normal : NORMAL; float2 uv : TEXCOORD0; };
struct Projected
{
    float4 position : SV_Position;
    float3 normal : NORMAL;
    float2 uv : TEXCOORD0;
    float3 world : TEXCOORD1;
};
Projected MeshVS(Vertex v)
{
    Projected o;
    float3 world = modelOrigin.xyz + v.position.x * modelX.xyz + v.position.y * modelY.xyz + v.position.z * modelZ.xyz;
    float3 delta = world - eye.xyz;
    float distance = dot(delta, forward.xyz);
    o.position = float4(-dot(delta, leftAxis.xyz) * leftAxis.w, dot(delta, upAxis.xyz) * upAxis.w,
                        depth.w > 0.5 ? depth.z : distance - depth.z, distance);
    o.normal = v.normal.x * modelX.xyz + v.normal.y * modelY.xyz + v.normal.z * modelZ.xyz;
    o.uv = float2(v.uv.x * uvMapping.x + uvMapping.z,
                  1.0 - ((1.0 - v.uv.y) * uvMapping.y + uvMapping.w));
    o.world = world;
    return o;
}
float SurfaceShade(Projected p)
{
    float3 n = normalize(p.normal);
    if (normalOptions.x > 0)
    {
        float3 dx = ddx(p.world);
        float3 dy = ddy(p.world);
        float2 ux = ddx(p.uv);
        float2 uy = ddy(p.uv);
        float3 t = dx * uy.y - dy * ux.y;
        float3 uvBitangent = dy * ux.x - dx * uy.x;
        t -= n * dot(n, t);
        float determinant = ux.x * uy.y - ux.y * uy.x;
        if (abs(determinant) > 1e-10 && dot(t, t) > 1e-10)
        {
            t = normalize(t) * sign(determinant);
            float3 b = cross(n, t);
            b *= dot(b, uvBitangent) * determinant < 0 ? -1.0 : 1.0;
            float3 detail = normalMap.SampleLevel(materialSampler, p.uv, 0).xyz;
            if (normalOptions.y < 0.5)
                detail = detail * 2.0 - 1.0;
            else
            {
                // BC5 stores tangent XY only. UNORM needs remapping; SNORM is already signed.
                if (normalOptions.y < 1.5) detail.xy = detail.xy * 2.0 - 1.0;
                detail.z = sqrt(saturate(1.0 - dot(detail.xy, detail.xy)));
            }
            detail.xy *= normalOptions.x;
            detail.z = max(detail.z, 0.001);
            n = normalize(detail.x * t + detail.y * b + detail.z * n);
        }
    }
    return 0.45 + 0.55 * saturate(dot(n, normalize(float3(0.4, -0.3, 0.85))));
}
float4 MeshPS(Projected p) : SV_Target
{
    float4 color = tint * albedo.Sample(materialSampler, p.uv);
    clip(color.a - 0.5);
    return float4(color.rgb * SurfaceShade(p), 1);
}
float4 TransparentMeshPS(Projected p) : SV_Target
{
    float4 color = tint * albedo.Sample(materialSampler, p.uv);
    return float4(color.rgb * SurfaceShade(p), color.a);
}
)HLSL";
}
