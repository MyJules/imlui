// refused: the constant `share` leaves a gap before it
import shader_picture;

[[vk::binding(0, 3)]] cbuffer Constants : register(b0, space3) { float strength; float2 share; };

[shader("fragment")]
float4 main(Pixel pixel) : SV_Target {
    return pixel.tint * strength * share.y;
}
