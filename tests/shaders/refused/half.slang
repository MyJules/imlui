// refused: half, double and integers
import shader_picture;

[shader("fragment")]
float4 main(Pixel pixel) : SV_Target {
    half x = half(pixel.uv.x);
    return pixel.tint * float(x * x);
}
