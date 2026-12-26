// refused: the texture `mask` is the shader's own
import shader_picture;

[[vk::binding(3, 2)]] Sampler2D mask : register(t3, space2) : register(s3, space2);

[shader("fragment")]
float4 main(Pixel pixel) : SV_Target {
    return pixel.tint * mask.Sample(pixel.uv);
}
