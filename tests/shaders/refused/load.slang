// refused: Load() doesn't compile for Direct3D 12
import shader_picture;

[shader("fragment")]
float4 main(Pixel pixel) : SV_Target {
    return pixel.tint * plane0.Load(int3(0, 0, 0));
}
