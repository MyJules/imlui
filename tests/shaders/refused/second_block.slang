// refused: is a second block of constants
import shader_picture;

[[vk::binding(0, 3)]] cbuffer Constants : register(b0, space3) { float strength; };
[[vk::binding(1, 3)]] cbuffer More : register(b1, space3) { float gray; };

[shader("fragment")]
float4 main(Pixel pixel) : SV_Target {
    return pixel.tint * strength * gray;
}
