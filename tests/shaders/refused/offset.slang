// refused: Sample() with an offset
import shader_picture;

[shader("fragment")]
float4 main(Pixel pixel) : SV_Target {
    return pixel.tint * plane0.Sample(pixel.uv, int2(1, 0));
}
