// refused: no function found matching entry point name
import shader_picture;

[shader("fragment")]
float4 colors(Pixel pixel) : SV_Target { return pixel.tint; }
