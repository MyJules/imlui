// refused: fine and coarse derivatives
import shader_picture;

[shader("fragment")]
float4 main(Pixel pixel) : SV_Target {
    return pixel.tint * ddx_fine(pixel.uv.x);
}
