// refused: the constant `turn` is neither a float
import shader_picture;

[[vk::binding(0, 3)]] cbuffer Constants : register(b0, space3) { float4x4 turn; };

[shader("fragment")]
float4 main(Pixel pixel) : SV_Target {
    return mul(turn, pixel.tint);
}
