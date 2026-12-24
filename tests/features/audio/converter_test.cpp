// Tests for the audio feature's converter of samples that come in pieces (imlui.features.audio.converter).
#include <gtest/gtest.h>

import std;

import imlui.features.audio.converter;
import imlui.features.audio.mixer;

using namespace imlui::audio;

TEST(AudioConverter, PutsPiecesTogetherWithoutASeam) {
    constexpr int rate = 44100;
    std::vector<std::int16_t> tone(rate);
    for (std::size_t i = 0; i < tone.size(); ++i)
        tone[i] = static_cast<std::int16_t>(
            std::lround(16384 * std::sin(static_cast<double>(i) * 440 * 2 * std::numbers::pi / rate)));
    const auto converter = makeStreamConverter(SampleFormat::S16, 1, rate);
    ASSERT_TRUE(converter);
    std::vector<float> out;
    std::size_t taken = 0;
    for (std::span<const std::int16_t> left{tone}; !left.empty();) {
        const std::size_t piece = std::min<std::size_t>(left.size(), 1024);
        taken += converter->convert(std::as_bytes(left.first(piece)), out);
        left = left.subspan(piece);
    }
    EXPECT_EQ(taken, tone.size());
    EXPECT_NEAR(static_cast<double>(out.size() / 2), mixRate, 32);
    float peak = 0;
    float step = 0;
    for (std::size_t i = 2; i < out.size(); i += 2) {
        ASSERT_EQ(out[i], out[i + 1]) << "one channel in both";
        peak = std::max(peak, std::abs(out[i]));
        step = std::max(step, std::abs(out[i] - out[i - 2]));
    }
    EXPECT_NEAR(peak, 0.5F, 0.02F);
    EXPECT_LT(step, 0.032F) << "a jump: the tone's steepest is 0.029";
}

TEST(AudioConverter, PassesTheMixersFormatOnAndRefusesNonsense) {
    const std::vector<float> samples{0.1F, -0.2F, 0.3F, -0.4F};
    const auto converter = makeStreamConverter(SampleFormat::F32, mixChannels, mixRate);
    ASSERT_TRUE(converter);
    std::vector<float> out;
    EXPECT_EQ(converter->convert(std::as_bytes(std::span{samples}), out), 2U);
    EXPECT_EQ(out, samples);
    EXPECT_FALSE(makeStreamConverter(SampleFormat::S16, 0, mixRate));
    EXPECT_FALSE(makeStreamConverter(SampleFormat::S16, 2, 0));
}
