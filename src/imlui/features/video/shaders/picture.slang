// A video's picture from its planes: what imlui.features.video.convert does on the CPU, whose comment says why, with the
// same numbers. The constants are filled by shaderConstants() of imlui.features.video.color, the module made of it is
// ../picture_shader_code.cppm (docs/development.md, "Shaders").
import shader_picture;

// What `transfer` is.
public static const float transferNone = 0.0; // shown as it is
public static const float transferColors = 1.0; // no HDR, but BT.2020's colors
public static const float transferPq = 2.0;
public static const float transferHlg = 3.0;

[[vk::binding(0, 3)]] cbuffer Constants : register(b0, space3) {
    float lumaScale; // Y's factor, and what is added to it
    float lumaOffset;
    float chromaCenter; // of U and V
    float transfer;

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

static const float screenGamma = 2.2;
static const float screenWhite = 203.0; // ITU-R BT.2408: nits of paper white

float power(float base, float by) { return pow(max(base, 0.0), by); }
float3 power(float3 base, float by) { return pow(max(base, 0.0), by); }

// SMPTE ST 2084 (PQ), with the names it has for its numbers.
static const float pqMost = 10000.0; // nits
static const float m1 = 0.1593017578125;
static const float m2 = 78.84375;
static const float c1 = 0.8359375;
static const float c2 = 18.8515625;
static const float c3 = 18.6875;
// Nits of a number of 0 to 1, and back.
float3 pqLight(float3 number) {
    float3 p = power(number, 1.0 / m2);
    return pqMost * power((p - c1) / (c2 - c3 * p), 1.0 / m1);
}
float pqNumber(float nits) {
    float p = power(nits / pqMost, m1);
    return pow((c1 + c2 * p) / (1.0 + c3 * p), m2); // never of less than c1
}

// ITU-R BT.2100 (HLG): the scene's light of a number, both 0 to 1, and the system's gamma for a screen of 1000 nits.
static const float hlgSystemGamma = 1.2;
float hlgScene(float number) {
    return number <= 0.5 ? number * number / 3.0 : (exp((number - 0.55991073) / 0.17883277) + 0.28466892) / 12.0;
}

// ITU-R BT.2390's curve (its EETF, with its names): nits of the video as the screen's.
float toneMapped(float nits) {
    float e = min(pqNumber(nits) / peakNumber, 1.0);
    float t = max(e - knee, 0.0) / max(1.0 - knee, 0.0001); // a knee of 1: nothing is bent
    float t2 = t * t;
    float t3 = t2 * t;
    float bent = (2.0 * t3 - 3.0 * t2 + 1.0) * knee + (t3 - 2.0 * t2 + t) * (1.0 - knee) + (3.0 * t2 - 2.0 * t3) * white;
    return e <= knee ? nits : pqLight(bent * peakNumber).x;
}

// The factor from the video's light, shares of its peak, to the screen's: of the luminance, so that the color stays.
float toneGain(float3 light) {
    float luminance = dot(light, float3(0.2126, 0.7152, 0.0722)); // ITU-R BT.709's weights, and BT.2020's
    if (wideColors > 0.5) luminance = dot(light, float3(0.2627, 0.6780, 0.0593));
    luminance = clamp(luminance, 0.0000001, 1.0); // 0 has no factor
    float nits = peak * (transfer == transferHlg ? pow(luminance, hlgSystemGamma) : luminance);
    return toneMapped(nits) / screenWhite / luminance;
}

// ITU-R BT.2087: BT.2020's primaries in BT.709's.
float3 narrowed(float3 light) {
    return float3(dot(light, float3(1.6605, -0.5876, -0.0728)), dot(light, float3(-0.1246, 1.1329, -0.0083)),
                  dot(light, float3(-0.0182, -0.1006, 1.1187)));
}

float3 throughLight(float3 number) {
    float3 light;
    if (transfer == transferHlg)
        light = float3(hlgScene(number.x), hlgScene(number.y), hlgScene(number.z));
    else if (transfer == transferPq)
        light = pqLight(number) / peak;
    else
        light = power(number, screenGamma);
    if (transfer != transferColors) light *= toneGain(light);
    if (wideColors > 0.5) light = narrowed(light);
    return power(min(light, 1.0), 1.0 / screenGamma);
}

float3 pictureColor(float2 uv) {
    float2 chroma = plane1.Sample(uv * chromaShare).xy;
    if (separateV > 0.5) chroma.y = plane2.Sample(uv * chromaShare).x;
    chroma -= chromaCenter;
    float luma = plane0.Sample(uv).x * lumaScale + lumaOffset;
    float3 color = float3(luma + chroma.y * redV, luma + chroma.x * greenU + chroma.y * greenV, luma + chroma.x * blueU);
    color = clamp(color, 0.0, 1.0);
    return transfer == transferNone ? color : throughLight(color);
}

[shader("fragment")]
float4 main(Pixel pixel) : SV_Target { return pixel.tint * float4(pictureColor(pixel.uv), 1.0); }
