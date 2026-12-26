// ImGui's vertices for a picture's fragment shader on Direct3D 12: what imgui_impl_sdlgpu3's own vertex shader does, in
// DXIL. That one is DXBC, and Direct3D 12 takes no pipeline of one kind and the other. The constants are the ones ImGui's
// backend has set; the module made of it is ../picture_vertex_code.cppm (docs/development.md, "Shaders").
[[vk::binding(0, 1)]] cbuffer Constants : register(b0, space1) {
    float2 scale;
    float2 translation;
};

struct Vertex {
    float2 position : TEXCOORD0;
    float2 uv : TEXCOORD1;
    float4 color : TEXCOORD2;
};
// The fragment shader's parts first, at the places it has them.
struct Result {
    float4 tint : TEXCOORD0;
    float2 uv : TEXCOORD1;
    float4 position : SV_Position;
};

[shader("vertex")]
Result main(Vertex vertex) {
    Result result;
    result.tint = vertex.color;
    result.uv = vertex.uv;
    result.position = float4((vertex.position * scale + translation) * float2(1.0, -1.0), 0.0, 1.0);
    return result;
}
