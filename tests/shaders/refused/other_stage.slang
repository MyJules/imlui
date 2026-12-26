// refused: entry point stage mismatch
import shader_picture;

[shader("compute")]
float4 main(Pixel pixel) : SV_Target { return pixel.tint; }
