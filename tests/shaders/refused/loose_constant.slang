// refused: is in set 0, binding 0
import shader_picture;

uniform float strength;

[shader("fragment")]
float4 main(Pixel pixel) : SV_Target {
    return pixel.tint * strength;
}
