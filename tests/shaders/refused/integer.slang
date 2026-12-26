// refused: the constant `mode` is neither a float
import shader_picture;

[[vk::binding(0, 3)]] cbuffer Constants : register(b0, space3) { int mode; };

[shader("fragment")]
float4 main(Pixel pixel) : SV_Target {
    return pixel.tint * float(mode);
}
