// How many bits a second a recording gets for its `quality`.
export module imlui.features.recording.bit_rates;

import std;

import imlui.features.camera.recording;

export namespace imlui::recording {

/// Bits a second.
struct BitRates {
    int video = 0;
    int sound = 0;
};
[[nodiscard]] BitRates bitRates(const camera::QualityChoice& quality, int width, int height, double frameRate);

} // namespace imlui::recording

module :private;

namespace imlui::recording {

using camera::Quality;

namespace {

/// Bits for a pixel of a picture, in H.264: medium is about what phones and webcams' own apps write (1280 x 720 at 30
/// a second: 4 million a second).
constexpr double bitsOfPixel(Quality quality) {
    switch (quality) {
    case Quality::Low: return 0.07;
    case Quality::Medium: break;
    case Quality::High: return 0.28;
    }
    return 0.14;
}
constexpr double fewestBits = 100'000;
constexpr double mostBits = 100'000'000;

/// AAC's, of those every encoder has.
constexpr int soundBits(Quality quality) {
    switch (quality) {
    case Quality::Low: return 96'000;
    case Quality::Medium: break;
    case Quality::High: return 192'000;
    }
    return 128'000;
}

} // namespace

BitRates bitRates(const camera::QualityChoice& quality, int width, int height, double frameRate) {
    const auto held = [](double bits) { return static_cast<int>(std::clamp(bits, fewestBits, mostBits)); };
    if (const double* const bits = std::get_if<double>(&quality))
        return {.video = held(*bits), .sound = soundBits(Quality::Medium)};
    const Quality word = std::get<Quality>(quality);
    return {.video = held(bitsOfPixel(word) * width * height * frameRate), .sound = soundBits(word)};
}

} // namespace imlui::recording
