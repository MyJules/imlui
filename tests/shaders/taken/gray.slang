// A picture in gray, or its light areas alone. Its constants are filled by grayConstants() of <module>, the module made
// of it is ../gray_shader_code.cppm. (The example of docs/development.md, "Writing a shader", which has this text.)
import shader_picture;

public static const float modeGray = 1.0;
public static const float modeLight = 2.0;

[[vk::binding(0, 3)]] cbuffer Constants : register(b0, space3) {
    float strength; // 0: the picture as it is, 1: the mode's alone
    float mode;
};

// ITU-R BT.709's.
float luma(float3 color) { return dot(color, float3(0.2126, 0.7152, 0.0722)); }

[shader("fragment")]
float4 main(Pixel pixel) : SV_Target {
    float4 color = plane0.Sample(pixel.uv);
    float shown = luma(color.rgb);
    if (mode == modeLight) shown = shown * shown;
    color.rgb = lerp(color.rgb, float3(shown), strength);
    return color * pixel.tint;
}
