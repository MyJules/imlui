// What every form has though it may not look so: an array of rows picked from by a number, a loop as long as a constant
// says, a table, Sample() at a level, derivatives, integers and their bits, discard, a public constant that isn't used.
import shader_picture;

public static const float unused = -0.5;
static const float weights[3] = { 0.25, 0.5, 0.25 };

[[vk::binding(0, 3)]] cbuffer Constants : register(b0, space3) {
    float4 rows[3];
    float3 color;
    float count;
};

[shader("fragment")]
float4 main(Pixel pixel) : SV_Target {
    if (pixel.uv.x > 0.9) discard;
    float4 sum = 0.0;
    for (int i = 0; i < int(count); ++i)
        sum += plane0.SampleLevel(pixel.uv + float(i) * fwidth(pixel.uv), 0.0) * weights[i % 3];
    uint bits = uint(pixel.uv.y * 255.0);
    bits = (bits ^ (bits >> 1)) & 255;
    return pixel.tint * (sum + rows[int(pixel.uv.x * 2.0)] + float4(color * float(bits) + ddx(pixel.uv.x), 1.0));
}
