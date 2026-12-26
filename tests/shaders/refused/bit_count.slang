// refused: OpenGL 3.3 and ES 3.0 have to take it too
import shader_picture;

[shader("fragment")]
float4 main(Pixel pixel) : SV_Target {
    return pixel.tint * float(countbits(uint(pixel.uv.x * 255.0)));
}
