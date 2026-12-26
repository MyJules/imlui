// refused: the constants are at register(b0, space0)
import shader_picture;

[[vk::binding(0, 3)]] cbuffer Constants { float strength; };

[shader("fragment")]
float4 main(Pixel pixel) : SV_Target {
    return pixel.tint * strength;
}
