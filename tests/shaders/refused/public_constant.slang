// refused: a public constant goes to the C++ too
import shader_picture;

public static const float third = 1.0 / 3.0;

[shader("fragment")]
float4 main(Pixel pixel) : SV_Target {
    return pixel.tint * third;
}
