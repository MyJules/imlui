// A video's picture from its planes: what imlui.features.video.convert does on the CPU, with the same numbers
// (imlui.features.video.color, whose shaderConstants() fills the constants). ../picture_shader_code.cppm is made of it,
// by the target imlui_shaders, to be built after every change (docs/development.md, "Shaders").
import shader_picture;

[[vk::binding(0, 3)]] cbuffer Constants : register(b0, space3) {
    float lumaScale; // Y's factor, and what is added to it
    float lumaOffset;
    float chromaCenter; // of U and V
    float transfer; // 0: shown as it is, 1: BT.2020's colors alone, 2: PQ, 3: HLG
    float redV; // V in red, U in green, V in green, U in blue
    float greenU;
    float greenV;
    float blueU;
    float2 chromaShare; // the uv of U and V for the picture's
    float separateV; // 1 when U and V have a plane each
    float wideColors; // 1 for BT.2020's
    float peak; // the tone mapping: the video's peak in nits, and as PQ's number
    float peakNumber;
    float white; // the screen's white and the knee, shares of it
    float knee;
};

float3 power(float3 base, float by) { return pow(max(base, 0.0), by); }

// SMPTE ST 2084: nits of a number of 0 to 1.
float3 pqLight(float3 number) {
    float3 p = power(number, 1.0 / 78.84375);
    return 10000.0 * power(max(p - 0.8359375, 0.0) / (18.8515625 - 18.6875 * p), 1.0 / 0.1593017578125);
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
    float e = min(pqNumber(nits) / peakNumber, 1.0);
    float t = max(e - knee, 0.0) / max(1.0 - knee, 0.0001);
    float t2 = t * t;
    float t3 = t2 * t;
    float bent = (2.0 * t3 - 3.0 * t2 + 1.0) * knee + (t3 - 2.0 * t2 + t) * (1.0 - knee) + (3.0 * t2 - 2.0 * t3) * white;
    float number = bent * peakNumber;
    return e <= knee ? nits : pqLight(number).x;
}

float3 throughLight(float3 number) {
    float3 light = power(number, 2.2);
    if (transfer > 2.5)
        light = float3(hlgScene(number.x), hlgScene(number.y), hlgScene(number.z));
    else if (transfer > 1.5)
        light = pqLight(number) / peak;
    bool wide = wideColors > 0.5;
    if (transfer > 1.5) {
        // Of the luminance, so that the color stays. In the dark it is a factor alone: 0 is left out.
        float luminance = dot(light, wide ? float3(0.2627, 0.6780, 0.0593) : float3(0.2126, 0.7152, 0.0722));
        luminance = clamp(luminance, 0.0000001, 1.0);
        float nits = transfer > 2.5 ? 1000.0 * pow(luminance, 1.2) : luminance * peak;
        light = light * (toneMapped(nits) / 203.0 / luminance);
    }
    if (wide)
        light = float3(dot(light, float3(1.6605, -0.5876, -0.0728)), dot(light, float3(-0.1246, 1.1329, -0.0083)),
                       dot(light, float3(-0.0182, -0.1006, 1.1187)));
    return power(min(light, 1.0), 1.0 / 2.2);
}

float4 picture(float2 at) {
    float2 chroma = plane1.Sample(at * chromaShare).xy;
    if (separateV > 0.5) chroma.y = plane2.Sample(at * chromaShare).x;
    chroma = chroma - chromaCenter;
    float luma = plane0.Sample(at).x * lumaScale + lumaOffset;
    float3 color = float3(luma + chroma.y * redV, luma + chroma.x * greenU + chroma.y * greenV, luma + chroma.x * blueU);
    color = clamp(color, 0.0, 1.0);
    if (transfer > 0.5) color = throughLight(color);
    return float4(color, 1.0);
}

[shader("fragment")]
float4 main(Pixel pixel) : SV_Target { return pixel.tint * picture(pixel.uv); }
