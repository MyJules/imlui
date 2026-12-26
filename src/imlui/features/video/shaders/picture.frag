// A video's picture from its planes: what imlui.features.video.convert does on the CPU, with the same numbers
// (imlui.features.video.color, whose shaderConstants() fills C). One source for every renderer, in what GLSL and HLSL
// have in common; tools/shaders/build.ps1 makes ../picture_shader_code.cppm of it, to be run after every change.
//
// The names a fragment shader of imlui.image.shader_picture has: the constants C, the planes behind TAKE0 to TAKE2 (0 to
// 1 a channel), the vertices' tint and uv.
#if defined(IMLUI_HLSL)
cbuffer Constants : register(b0, space3) { float4 C[4]; };
Texture2D<float4> T0 : register(t0, space2);
Texture2D<float4> T1 : register(t1, space2);
Texture2D<float4> T2 : register(t2, space2);
SamplerState S0 : register(s0, space2);
SamplerState S1 : register(s1, space2);
SamplerState S2 : register(s2, space2);
#define TAKE0(at) T0.Sample(S0, at)
#define TAKE1(at) T1.Sample(S1, at)
#define TAKE2(at) T2.Sample(S2, at)
#define vec2 float2
#define vec3 float3
#define vec4 float4
#elif defined(IMLUI_SPIRV)
layout(set = 3, binding = 0) uniform Constants { vec4 C[4]; };
layout(set = 2, binding = 0) uniform sampler2D T0;
layout(set = 2, binding = 1) uniform sampler2D T1;
layout(set = 2, binding = 2) uniform sampler2D T2;
layout(location = 0) in struct { vec4 tint; vec2 uv; } vertex;
layout(location = 0) out vec4 result;
#define TAKE0(at) texture(T0, at)
#define TAKE1(at) texture(T1, at)
#define TAKE2(at) texture(T2, at)
#else // OpenGL: the renderer puts #version and the precision in front
uniform vec4 C[4];
uniform sampler2D T0;
uniform sampler2D T1;
uniform sampler2D T2;
in vec4 tint;
in vec2 uv;
out vec4 result;
#define TAKE0(at) texture(T0, at)
#define TAKE1(at) texture(T1, at)
#define TAKE2(at) texture(T2, at)
#endif

// C[0]: Y's factor and what is added to it, U's and V's center, the transfer (0: shown as it is, 1: BT.2020's colors
//       alone, 2: PQ, 3: HLG)
// C[1]: V in red, U in green, V in green, U in blue
// C[2]: the uv of U and V for the picture's, 1 when they have a plane each, 1 for BT.2020's colors
// C[3]: the tone mapping: the video's peak in nits, and as PQ's number; the screen's white and the knee, shares of it

vec3 power(vec3 base, float by) { return pow(max(base, vec3(0.0, 0.0, 0.0)), vec3(by, by, by)); }

// SMPTE ST 2084: nits of a number of 0 to 1.
vec3 pqLight(vec3 number) {
    vec3 p = power(number, 1.0 / 78.84375);
    vec3 none = vec3(0.8359375, 0.8359375, 0.8359375);
    return 10000.0 * power(max(p - none, vec3(0.0, 0.0, 0.0)) / (18.8515625 - 18.6875 * p), 1.0 / 0.1593017578125);
}
float pqNumber(float nits) {
    float p = pow(max(nits, 0.0) / 10000.0, 0.1593017578125);
    return pow((0.8359375 + 18.8515625 * p) / (1.0 + 18.6875 * p), 78.84375);
}

// ITU-R BT.2100: the scene's light of a number, both 0 to 1.
float hlgScene(float number) {
    return number <= 0.5 ? number * number / 3.0 : (exp((number - 0.55991073) / 0.17883277) + 0.28466892) / 12.0;
}

// ITU-R BT.2390's curve.
float toneMapped(float nits) {
    float e = min(pqNumber(nits) / C[3].y, 1.0);
    float most = C[3].z;
    float knee = C[3].w;
    float t = max(e - knee, 0.0) / max(1.0 - knee, 0.0001);
    float t2 = t * t;
    float t3 = t2 * t;
    float bent = (2.0 * t3 - 3.0 * t2 + 1.0) * knee + (t3 - 2.0 * t2 + t) * (1.0 - knee) + (3.0 * t2 - 2.0 * t3) * most;
    float number = bent * C[3].y;
    return e <= knee ? nits : pqLight(vec3(number, number, number)).x;
}

vec3 throughLight(vec3 number) {
    vec3 light = power(number, 2.2);
    if (C[0].w > 2.5)
        light = vec3(hlgScene(number.x), hlgScene(number.y), hlgScene(number.z));
    else if (C[0].w > 1.5)
        light = pqLight(number) / C[3].x;
    bool wide = C[2].w > 0.5;
    if (C[0].w > 1.5) {
        // Of the luminance, so that the color stays. In the dark it is a factor alone: 0 is left out.
        float luminance = clamp(wide ? dot(light, vec3(0.2627, 0.6780, 0.0593)) : dot(light, vec3(0.2126, 0.7152, 0.0722)),
                                0.0000001, 1.0);
        float nits = C[0].w > 2.5 ? 1000.0 * pow(luminance, 1.2) : luminance * C[3].x;
        light = light * (toneMapped(nits) / 203.0 / luminance);
    }
    if (wide)
        light = vec3(dot(light, vec3(1.6605, -0.5876, -0.0728)), dot(light, vec3(-0.1246, 1.1329, -0.0083)),
                     dot(light, vec3(-0.0182, -0.1006, 1.1187)));
    return power(min(light, vec3(1.0, 1.0, 1.0)), 1.0 / 2.2);
}

vec4 picture(vec2 at) {
    vec2 chroma = TAKE1(at * C[2].xy).xy;
    if (C[2].z > 0.5) chroma.y = TAKE2(at * C[2].xy).x;
    chroma = chroma - vec2(C[0].z, C[0].z);
    float luma = TAKE0(at).x * C[0].x + C[0].y;
    vec3 color = vec3(luma + chroma.y * C[1].x, luma + chroma.x * C[1].y + chroma.y * C[1].z, luma + chroma.x * C[1].w);
    color = clamp(color, vec3(0.0, 0.0, 0.0), vec3(1.0, 1.0, 1.0));
    if (C[0].w > 0.5) color = throughLight(color);
    return vec4(color, 1.0);
}

#if defined(IMLUI_HLSL)
float4 main(float4 tint : TEXCOORD0, float2 uv : TEXCOORD1) : SV_Target { return tint * picture(uv); }
#elif defined(IMLUI_SPIRV)
void main() { result = vertex.tint * picture(vertex.uv); }
#else
void main() { result = tint * picture(uv); }
#endif