/*
   LR2Gate.fx - LR2 Reloaded (MIT licence)

   Shows the effects placed between LR2_Gate_Begin and LR2_Gate_End only while a race is on screen.
   The mod's dinput8.dll holds the virtual F24 key down while racing (the game ignores it); outside
   races (menus, loading screens) the picture from before LR2_Gate_Begin is put back unchanged.
   Order in the preset: ... LR2_Gate_Begin, <race-only effects>, LR2_Gate_End ...
*/
#include "ReShade.fxh"

uniform bool LR2_Racing < source = "key"; keycode = 0x87; mode = ""; >;

namespace LR2Gate
{
    texture BeforeTex { Width = BUFFER_WIDTH; Height = BUFFER_HEIGHT; };
    sampler BeforeSampler { Texture = BeforeTex; };

    float4 PS_Begin(float4 pos : SV_Position, float2 uv : TEXCOORD) : SV_Target
    {
        return tex2D(ReShade::BackBuffer, uv);
    }
    float4 PS_End(float4 pos : SV_Position, float2 uv : TEXCOORD) : SV_Target
    {
        return LR2_Racing ? tex2D(ReShade::BackBuffer, uv) : tex2D(BeforeSampler, uv);
    }
}

technique LR2_Gate_Begin < ui_tooltip = "Put first: remembers the picture before the race-only effects."; >
{
    pass { VertexShader = PostProcessVS; PixelShader = LR2Gate::PS_Begin; RenderTarget = LR2Gate::BeforeTex; }
}
technique LR2_Gate_End < ui_tooltip = "Put after the race-only effects: outside races the remembered picture is shown instead."; >
{
    pass { VertexShader = PostProcessVS; PixelShader = LR2Gate::PS_End; }
}
