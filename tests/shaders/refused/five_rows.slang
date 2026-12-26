// refused: 17 floats of constants: 16 are the most
import shader_picture;

[[vk::binding(0, 3)]] cbuffer Constants : register(b0, space3) { float4 rows[4]; float over; };

[shader("fragment")]
float4 main(Pixel pixel) : SV_Target {
    return pixel.tint * rows[0] * over;
}
