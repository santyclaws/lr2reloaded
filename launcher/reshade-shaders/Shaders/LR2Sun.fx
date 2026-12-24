/*
   LR2Sun.fx - LR2 Reloaded (MIT licence)

   Light shafts: finds the brightest part of the sky each frame (smoothed over time) and streaks its light across
   the picture, warm-tinted, like sun through haze. Screen-space only - no depth needed.
*/
#include "ReShade.fxh"

uniform float RayStrength < ui_type = "slider"; ui_min = 0.0; ui_max = 2.0; ui_label = "Light shaft strength"; > = 0.7;
uniform float Threshold < ui_type = "slider"; ui_min = 0.3; ui_max = 0.98; ui_label = "Brightness that casts shafts"; > = 0.72;
uniform float RayLength < ui_type = "slider"; ui_min = 0.2; ui_max = 1.0; ui_label = "Shaft length"; > = 0.8;
uniform float3 RayColor < ui_type = "color"; ui_label = "Shaft colour"; > = float3(1.0, 0.9, 0.72);
uniform float LR2_SunFrameTime < source = "frametime"; >;

namespace LR2Sun
{
    texture BrightTex { Width = 64; Height = 36; Format = RGBA16F; };
    sampler BrightSampler { Texture = BrightTex; AddressU = BORDER; AddressV = BORDER; };
    texture SunTex { Format = RGBA32F; };
    sampler SunSampler { Texture = SunTex; };
    texture SunPrevTex { Format = RGBA32F; };
    sampler SunPrevSampler { Texture = SunPrevTex; };
    texture RayTex { Width = BUFFER_WIDTH / 4; Height = BUFFER_HEIGHT / 4; Format = RGBA16F; };
    sampler RaySampler { Texture = RayTex; };

    float4 PS_Bright(float4 pos : SV_Position, float2 uv : TEXCOORD) : SV_Target
    {
        float2 o = float2(0.25 / 64.0, 0.25 / 36.0);
        float3 c = (tex2D(ReShade::BackBuffer, uv + float2(-o.x, -o.y)).rgb + tex2D(ReShade::BackBuffer, uv + float2(o.x, -o.y)).rgb +
                    tex2D(ReShade::BackBuffer, uv + float2(-o.x, o.y)).rgb + tex2D(ReShade::BackBuffer, uv + float2(o.x, o.y)).rgb) * 0.25;
        float l = dot(c, float3(0.2126, 0.7152, 0.0722));
        float b = saturate((l - Threshold) / (1.0 - Threshold)) * saturate(1.25 - uv.y * 1.5);   // mostly the sky, upper screen
        return float4(c * b, b);
    }
    float4 PS_Find(float4 pos : SV_Position, float2 uv : TEXCOORD) : SV_Target
    {
        float3 acc = 0;
        [loop] for (int y = 0; y < 36; y++)
        [loop] for (int x = 0; x < 64; x++)
        {
            float2 p = (float2(x, y) + 0.5) / float2(64.0, 36.0);
            float w = tex2Dlod(BrightSampler, float4(p, 0, 0)).a; w *= w; w *= w;
            acc += float3(p * w, w);
        }
        float2 sun = acc.z > 1e-4 ? acc.xy / acc.z : float2(0.5, 0.1);
        float vis = saturate(acc.z / 6.0);
        float4 prev = tex2D(SunPrevSampler, float2(0.5, 0.5));
        float k = saturate(LR2_SunFrameTime * 0.006);
        if (prev.w < 0.5) return float4(sun, vis, 1.0);
        return float4(lerp(prev.xy, sun, k), lerp(prev.z, vis, k), 1.0);
    }
    float4 PS_Keep(float4 pos : SV_Position, float2 uv : TEXCOORD) : SV_Target
    {
        return tex2D(SunSampler, float2(0.5, 0.5));
    }
    float4 PS_Rays(float4 pos : SV_Position, float2 uv : TEXCOORD) : SV_Target
    {
        float4 sun = tex2D(SunSampler, float2(0.5, 0.5));
        float2 dstep = (uv - sun.xy) * RayLength / 48.0;
        float2 p = uv; float decay = 1.0; float3 sum = 0;
        [loop] for (int i = 0; i < 48; i++)
        {
            p -= dstep;
            sum += tex2Dlod(BrightSampler, float4(p, 0, 0)).rgb * decay;
            decay *= 0.965;
        }
        return float4(sum / 48.0 * sun.z, 1.0);
    }
    float3 PS_Mix(float4 pos : SV_Position, float2 uv : TEXCOORD) : SV_Target
    {
        float3 c = tex2D(ReShade::BackBuffer, uv).rgb;
        float3 r = tex2D(RaySampler, uv).rgb * RayColor * RayStrength * 3.0;
        return c + r * (1.0 - c * 0.5);
    }
}

technique LR2_Sun < ui_tooltip = "Light shafts from the brightest part of the sky."; >
{
    pass { VertexShader = PostProcessVS; PixelShader = LR2Sun::PS_Bright; RenderTarget = LR2Sun::BrightTex; }
    pass { VertexShader = PostProcessVS; PixelShader = LR2Sun::PS_Find; RenderTarget = LR2Sun::SunTex; }
    pass { VertexShader = PostProcessVS; PixelShader = LR2Sun::PS_Keep; RenderTarget = LR2Sun::SunPrevTex; }
    pass { VertexShader = PostProcessVS; PixelShader = LR2Sun::PS_Rays; RenderTarget = LR2Sun::RayTex; }
    pass { VertexShader = PostProcessVS; PixelShader = LR2Sun::PS_Mix; }
}
