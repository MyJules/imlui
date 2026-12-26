// refused: main returns a color
import shader_picture;

[shader("fragment")]
float4 main(Pixel pixel, out float depth : SV_Depth) : SV_Target {
    depth = 0.5;
    return pixel.tint;
}
