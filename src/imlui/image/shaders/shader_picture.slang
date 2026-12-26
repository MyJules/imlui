// What a shader of a picture's (imlui.image.shader_picture) is given, for `import shader_picture;`: the picture's planes
// and, for each pixel, what ImGui's vertices say of it. No module is made of this file itself. The places are the ones
// the renderers bind them at (SDL_GPU's for a fragment shader: textures in set 2, constants in set 3).
//
// A shader's own constants are one block of floats, ShaderPicture::Constants: at most four rows of four, each full before
// the next one starts (docs/development.md, "Writing a shader"):
//
//     [[vk::binding(0, 3)]] cbuffer Constants : register(b0, space3) { float strength; ... };
module shader_picture;

// As many as the picture has. A place after its last one has the last one again.
[[vk::binding(0, 2)]] public Sampler2D plane0 : register(t0, space2) : register(s0, space2);
[[vk::binding(1, 2)]] public Sampler2D plane1 : register(t1, space2) : register(s1, space2);
[[vk::binding(2, 2)]] public Sampler2D plane2 : register(t2, space2) : register(s2, space2);

public struct Pixel {
    public float4 tint : TEXCOORD0; // opacity and the disabled look too: the result is multiplied by it
    public float2 uv : TEXCOORD1; // where in the picture it is
};
