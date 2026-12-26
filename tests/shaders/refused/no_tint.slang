// refused: pixel.tint isn't used
import shader_picture;

[shader("fragment")]
float4 main(Pixel pixel) : SV_Target {
    return plane0.Sample(pixel.uv);
}
