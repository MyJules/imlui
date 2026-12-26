// The numbers of a video's colors, for the two that turn them into the screen's: imlui.features.video.convert on the
// CPU, whose comment says what is done, and shaders/picture.slang on the GPU, whose constants are made here.
export module imlui.features.video.color;

import std;

import imlui.features.video.frame;
import imlui.features.video.picture_shader_code;
import imlui.features.video.planes;
import imlui.image.picture_vertex_code;
import imlui.image.shader_picture;

export namespace imlui::video {

/// The weights of red, green and blue in the luma: what tells the matrices apart.
struct LumaWeights {
    double red;
    double green;
    double blue;
};
[[nodiscard]] constexpr LumaWeights lumaWeights(ColorMatrix matrix) {
    switch (matrix) {
    case ColorMatrix::Bt601: return {.red = 0.299, .green = 0.587, .blue = 0.114};
    case ColorMatrix::Bt709: break;
    case ColorMatrix::Bt2020: return {.red = 0.2627, .green = 0.6780, .blue = 0.0593};
    }
    return {.red = 0.2126, .green = 0.7152, .blue = 0.0722};
}

/// The factors of a YUV pixel's parts in its RGB of 0 to 1, and where the parts are 0, for samples of `bits`.
struct YuvShares {
    double yOffset;
    double center; ///< of U and V
    double y;
    double redV;
    double greenU;
    double greenV;
    double blueU;
};
[[nodiscard]] constexpr YuvShares yuvShares(ColorSpec color, int bits) {
    const auto [red, green, blue] = lumaWeights(color.matrix);
    const int step = 1 << (bits - 8); // of one in 8 bits
    const double full = (1 << bits) - 1;
    const double c = 1 / (color.fullRange ? full : 224.0 * step);
    return {.yOffset = color.fullRange ? 0.0 : 16.0 * step,
            .center = 128.0 * step,
            .y = 1 / (color.fullRange ? full : 219.0 * step),
            .redV = c * 2.0 * (1.0 - red),
            .greenU = c * -2.0 * (1.0 - blue) * blue / green,
            .greenV = c * -2.0 * (1.0 - red) * red / green,
            .blueU = c * 2.0 * (1.0 - blue)};
}

/// What a screen without HDR can't show as it is.
[[nodiscard]] constexpr bool needsLight(ColorSpec color) {
    return color.transfer != Transfer::Sdr || color.matrix == ColorMatrix::Bt2020;
}

/// The light of the screen's white, nits, and of the brightest of HLG's standard screen.
inline constexpr double screenWhite = 203;
inline constexpr double hlgPeak = 1000;

/// SMPTE ST 2084: the light of a number of 0 to 1, nits, and back.
namespace pq {
[[nodiscard]] double toLight(double number);
[[nodiscard]] double toNumber(double nits);
} // namespace pq

/// ITU-R BT.2390's tone mapping (its EETF, black left at 0), for a video whose brightest is `peak` nits: in PQ's
/// numbers, shares of the peak's.
struct ToneCurve {
    explicit ToneCurve(double peak);
    double whole = 1; ///< the peak's number
    double most = 1;  ///< the screen's white
    double knee = 1;  ///< up to here as it is; 1 for a video no brighter than the screen
};

/// shaders/picture.slang in every form this platform's renderers take.
extern const PictureShader pictureShader;
/// Its constants for the planes of `frame`.
[[nodiscard]] ShaderPicture::Constants shaderConstants(const StoredFrame& frame);

} // namespace imlui::video

module :private;

namespace imlui::video {

namespace pq {

namespace {
constexpr double most = 10000;
constexpr double m1 = 2610.0 / 16384;
constexpr double m2 = 2523.0 / 4096 * 128;
constexpr double c1 = 3424.0 / 4096;
constexpr double c2 = 2413.0 / 4096 * 32;
constexpr double c3 = 2392.0 / 4096 * 32;
} // namespace

double toLight(double number) {
    const double p = std::pow(number, 1 / m2);
    return most * std::pow(std::max(0.0, p - c1) / (c2 - c3 * p), 1 / m1);
}
double toNumber(double nits) {
    const double p = std::pow(nits / most, m1);
    return std::pow((c1 + c2 * p) / (1 + c3 * p), m2);
}

} // namespace pq

ToneCurve::ToneCurve(double peak) : whole{pq::toNumber(peak)} {
    if (peak <= screenWhite) return;
    most = pq::toNumber(screenWhite) / whole;
    knee = 1.5 * most - 0.5;
}

constinit const PictureShader pictureShader{.name = "video",
                                            .spirv = picture_shader_code::spirv,
#if defined(_WIN32)
                                            .dxil = picture_shader_code::dxil,
                                            .dxilVertices = picture_vertex_code::dxil,
#else
                                            .dxil = {},
                                            .dxilVertices = {},
#endif
                                            .glsl = picture_shader_code::glsl,
                                            .textures = picture_shader_code::textures};

ShaderPicture::Constants shaderConstants(const StoredFrame& frame) {
    const YuvShares shares = yuvShares(frame.color, frame.bits);
    const double sample = frame.bits > 8 ? 65535 : 255; // a texture's 1
    const auto formats = planeFormats(frame.layout, frame.width, frame.height, frame.bits);
    const ChromaBlock block = chromaBlock(frame.layout);
    // An odd side's last U and V are for one pixel, not two.
    const auto share = [](int pixels, int covered) { return static_cast<double>(pixels) / covered; };
    const float transfer = frame.color.transfer == Transfer::Pq    ? picture_shader_code::transferPq
                           : frame.color.transfer == Transfer::Hlg ? picture_shader_code::transferHlg
                           : needsLight(frame.color)               ? picture_shader_code::transferColors
                                                                   : picture_shader_code::transferNone;
    const double peak = frame.color.transfer == Transfer::Hlg ? hlgPeak : static_cast<double>(frame.color.peak);
    const ToneCurve curve{peak};
    // The rows of the shader's block, in its order.
    const std::array<std::array<double, 4>, ShaderPicture::mostConstants> exact{
        {{shares.y * sample, -shares.yOffset * shares.y, shares.center / sample, static_cast<double>(transfer)},
         {shares.redV * sample, shares.greenU * sample, shares.greenV * sample, shares.blueU * sample},
         {share(frame.width, formats[1].width * block.across), share(frame.height, formats[1].height * block.down),
          formats.size() > 2 ? 1.0 : 0.0, frame.color.matrix == ColorMatrix::Bt2020 ? 1.0 : 0.0},
         {peak, curve.whole, curve.most, curve.knee}}};
    ShaderPicture::Constants constants{};
    for (std::size_t i = 0; i < constants.size(); ++i)
        std::ranges::transform(exact[i], constants[i].begin(), [](double v) { return static_cast<float>(v); });
    return constants;
}

} // namespace imlui::video