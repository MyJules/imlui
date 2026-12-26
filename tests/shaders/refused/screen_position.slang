// refused: something like SV_Position
import shader_picture;

[shader("fragment")]
float4 main(Pixel pixel, float4 at : SV_Position) : SV_Target {
    return pixel.tint * frac(at.y * 0.1);
}
