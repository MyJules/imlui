// refused: GetDimensions() doesn't compile for Direct3D 12
import shader_picture;

[shader("fragment")]
float4 main(Pixel pixel) : SV_Target {
    uint width;
    uint height;
    plane0.GetDimensions(width, height);
    return pixel.tint * plane0.Sample(pixel.uv + 1.0 / float2(width, height));
}
