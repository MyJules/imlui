// Tests for sound at another pace with its own pitch (imlui.features.audio.time_stretch), by measuring what comes out:
// its length, its frequency, its loudness and its steepest step, at several rates; through the mixer too. Nobody listens.
#include <gtest/gtest.h>

import std;

import imlui.features.audio.mixer;
import imlui.features.audio.time_stretch;

using namespace imlui::audio;

namespace {

using Signal = std::function<double(double)>; ///< of the seconds

double toneOf(double hertz, double seconds) { return 0.5 * std::sin(2 * std::numbers::pi * hertz * seconds); }
/// As a voice is made: a fundamental that glides, with overtones that fade.
double voiceOf(double seconds) {
    double sum = 0;
    for (int k = 1; k <= 12; ++k)
        sum += std::sin(2 * std::numbers::pi * k * (140 * seconds + 6 * std::sin(3 * seconds))) / k;
    return 0.25 * sum * (0.6 + 0.4 * std::sin(2 * std::numbers::pi * 4 * seconds));
}

/// `seconds` of a signal on the left, its half on the right; more once `more` goes up.
class SignalSource final : public Source {
public:
    SignalSource(Signal signal, double seconds)
        : m_signal{std::move(signal)}, m_frames{static_cast<std::uint64_t>(seconds * mixRate)} {}
    std::size_t read(float* out, std::size_t frames) override {
        const auto n = static_cast<std::size_t>(std::min<std::uint64_t>(frames, m_frames - m_at));
        for (std::size_t i = 0; i < n; ++i, ++m_at) {
            const auto value = static_cast<float>(m_signal(static_cast<double>(m_at) / mixRate));
            out[2 * i] = value;
            out[2 * i + 1] = value / 2;
        }
        return n;
    }
    bool seek(std::uint64_t frame) override {
        m_at = std::min(frame, m_frames);
        return true;
    }
    [[nodiscard]] std::optional<std::uint64_t> length() const override { return m_frames; }

private:
    Signal m_signal;
    std::uint64_t m_frames;
    std::uint64_t m_at = 0;
};

/// The left channel of all that comes out, asked for in a device's uneven pieces.
std::vector<double> stretched(const Signal& signal, double seconds, double rate) {
    SignalSource source{signal, seconds};
    TimeStretch stretch;
    std::vector<double> out;
    std::vector<float> piece(2 * 777);
    const auto input = [&](float* to, std::size_t frames) { return source.read(to, frames); };
    for (std::size_t ask = 101;; ask = ask * 7 % 777 + 1) {
        const std::size_t got = stretch.read(piece.data(), ask, rate, input, true);
        for (std::size_t i = 0; i < got; ++i) {
            EXPECT_FLOAT_EQ(piece[2 * i + 1], piece[2 * i] / 2) << "the channels stay together";
            out.push_back(static_cast<double>(piece[2 * i]));
        }
        if (got < ask) break;
    }
    EXPECT_EQ(stretch.position(), seconds * mixRate);
    return out;
}

/// The frequency by the zeros crossed upwards, each found between two samples.
double frequency(std::span<const double> samples) {
    double first = -1, last = -1;
    int periods = -1;
    for (std::size_t i = 1; i < samples.size(); ++i) {
        if (!(samples[i - 1] < 0 && samples[i] >= 0)) continue;
        last = static_cast<double>(i) - samples[i] / (samples[i] - samples[i - 1]);
        if (periods < 0) first = last;
        ++periods;
    }
    return periods * mixRate / (last - first);
}

double loudness(std::span<const double> samples) {
    double sum = 0;
    for (const double s : samples) sum += s * s;
    return std::sqrt(sum / static_cast<double>(samples.size()));
}

double steepest(std::span<const double> samples) {
    double most = 0;
    for (std::size_t i = 1; i < samples.size(); ++i) most = std::max(most, std::abs(samples[i] - samples[i - 1]));
    return most;
}

/// The share of the samples' energy at `hertz` (the Goertzel algorithm, in a Hann window).
double shareAt(std::span<const double> samples, double hertz) {
    std::complex<double> sum = 0;
    double energy = 0;
    double window = 0;
    const auto n = static_cast<double>(samples.size());
    for (std::size_t i = 0; i < samples.size(); ++i) {
        const double w = 0.5 - 0.5 * std::cos(2 * std::numbers::pi * static_cast<double>(i) / n);
        sum += w * samples[i] * std::polar(1.0, -2 * std::numbers::pi * hertz * static_cast<double>(i) / mixRate);
        energy += w * samples[i] * samples[i];
        window += w;
    }
    return 2 * std::norm(sum) / (energy * window);
}

/// The pitch of a voice of 100 to 200 Hz around `seconds`: the shift at which 40 ms are most like themselves.
double pitchAt(std::span<const double> samples, double seconds) {
    const auto from = static_cast<std::size_t>(seconds * mixRate);
    constexpr std::size_t window = mixRate / 25;
    double most = 0;
    std::size_t best = 1;
    for (std::size_t shift = mixRate / 200; shift <= mixRate / 100; ++shift) {
        double both = 0, energy = 1e-9;
        for (std::size_t i = from; i < from + window; ++i) {
            both += samples[i] * samples[i + shift];
            energy += samples[i + shift] * samples[i + shift];
        }
        if (both / std::sqrt(energy) <= most) continue;
        most = both / std::sqrt(energy);
        best = shift;
    }
    return static_cast<double>(mixRate) / static_cast<double>(best);
}

/// In the test's report (--gtest_output): what the numbers are, not only that they will do.
void measured(const std::string& what, const std::string& value) { ::testing::Test::RecordProperty(what, value); }

} // namespace

TEST(AudioTimeStretch, HoldsTheRates) {
    EXPECT_EQ(heldRate(1.5), 1.5);
    EXPECT_EQ(heldRate(0), minRate);
    EXPECT_EQ(heldRate(-3), minRate);
    EXPECT_EQ(heldRate(100), maxRate);
    EXPECT_EQ(heldRate(std::numeric_limits<double>::infinity()), maxRate);
    EXPECT_EQ(heldRate(std::numeric_limits<double>::quiet_NaN()), 1);
}

TEST(AudioTimeStretch, AtOneItIsTheSoundItself) {
    const auto out = stretched(&voiceOf, 0.7, 1);
    ASSERT_EQ(out.size(), 33600U);
    for (std::size_t i = 0; i < out.size(); ++i)
        ASSERT_EQ(out[i], static_cast<double>(static_cast<float>(voiceOf(static_cast<double>(i) / mixRate)))) << i;
}

TEST(AudioTimeStretch, ATonesPitchStaysAndItsLengthDoesnt) {
    for (const double hertz : {90.0, 440.0, 1000.0, 3520.0})
        for (const double rate : {0.25, 0.5, 0.8, 1.1, 1.25, 1.5, 2.0, 3.0, 4.0}) {
            SCOPED_TRACE(std::format("{} Hz at {}", hertz, rate));
            const Signal tone = [hertz](double t) { return toneOf(hertz, t); };
            const auto out = stretched(tone, 2, rate);
            EXPECT_NEAR(static_cast<double>(out.size()), 2 * mixRate / rate, 1);
            // Without the end, where the last piece may have nothing to go on with.
            const auto heard = std::span{out}.first(out.size() - mixRate / 25);
            EXPECT_NEAR(frequency(heard) / hertz, 1, 0.005);
            EXPECT_GT(shareAt(heard, hertz), 0.97);
            EXPECT_NEAR(loudness(heard) / (0.5 / std::numbers::sqrt2), 1, 0.03);
            const double steepestStep = 0.5 * 2 * std::numbers::pi * hertz / mixRate;
            EXPECT_LT(steepest(heard), 1.1 * steepestStep) << "a click";
            measured(std::format("tone_{:.0f}_{:.0f}", hertz, rate * 100),
                     std::format("{:.2f} Hz, {:.2f}% of the energy, loudness {:.3f}, steepest {:.3f}", frequency(heard),
                                 shareAt(heard, hertz) * 100, loudness(heard) / (0.5 / std::numbers::sqrt2),
                                 steepest(heard) / steepestStep));
        }
}

TEST(AudioTimeStretch, AVoiceStaysAsLoudAndHasNoClicks) {
    const auto plain = stretched(&voiceOf, 3, 1);
    for (const double rate : {0.5, 0.75, 1.25, 1.5, 2.0}) {
        SCOPED_TRACE(rate);
        const auto out = stretched(&voiceOf, 3, rate);
        const auto heard = std::span{out}.first(out.size() - mixRate / 25);
        EXPECT_NEAR(loudness(heard) / loudness(plain), 1, 0.05);
        EXPECT_LT(steepest(heard), 1.1 * steepest(plain));
        double worst = 0;
        for (double t = 0.1; t < 2.7 / rate; t += 0.05) {
            const double wanted = 140 + 18 * std::cos(3 * t * rate); // voiceOf()'s, at that place of it
            worst = std::max(worst, std::abs(pitchAt(heard, t) / wanted - 1));
        }
        EXPECT_LT(worst, 0.04);
        measured(std::format("voice_{:.0f}", rate * 100),
                 std::format("loudness {:.3f}, steepest {:.3f}, pitch off by {:.2f}% at most",
                             loudness(heard) / loudness(plain), steepest(heard) / steepest(plain), worst * 100));
    }
}

TEST(AudioTimeStretch, AChangeOfTheRateIsNoGapAndNoJump) {
    SignalSource source{[](double t) { return toneOf(440, t); }, 60};
    const auto input = [&](float* to, std::size_t frames) { return source.read(to, frames); };
    TimeStretch stretch;
    std::vector<double> out;
    std::vector<float> piece(2 * 480);
    double before = 0;
    for (int i = 0; i < 400; ++i) {
        const double rate = std::array{1.0, 2.0, 1.0, 0.5, 4.0, 0.25, 1.0, 1.3}[static_cast<std::size_t>(i / 7 % 8)];
        ASSERT_EQ(stretch.read(piece.data(), 480, rate, input, true), 480U);
        const double moved = stretch.position() - before;
        before = stretch.position();
        // The rest of a step made before the change is as it was: none here, as the pieces are steps.
        EXPECT_NEAR(moved, 480 * rate, 1) << i;
        for (std::size_t f = 0; f < 480; ++f) out.push_back(static_cast<double>(piece[2 * f]));
    }
    EXPECT_NEAR(frequency(out), 440, 3);
    EXPECT_LT(steepest(out), 1.1 * 0.5 * 2 * std::numbers::pi * 440 / mixRate);
}

TEST(AudioTimeStretch, ShortOfInputItWaitsOrGoesOnWithWhatThereIs) {
    std::size_t there = 1000;
    double at = 0;
    const auto input = [&](float* to, std::size_t frames) {
        const std::size_t n = std::min(frames, there);
        there -= n;
        for (std::size_t i = 0; i < n; ++i, ++at)
            to[2 * i] = to[2 * i + 1] = static_cast<float>(toneOf(300, at / mixRate));
        return n;
    };
    TimeStretch stretch;
    std::vector<float> out(2 * 4800);
    EXPECT_EQ(stretch.read(out.data(), 480, 2, input, false), 0U);
    EXPECT_EQ(stretch.position(), 0);
    there = 4000;
    const std::size_t got = stretch.read(out.data(), 4800, 2, input, false);
    EXPECT_GT(got, 1000U);
    EXPECT_LT(got, 2500U);
    EXPECT_EQ(stretch.position(), 2.0 * static_cast<double>(got));
    // What it holds comes out when it is told that there is no more for now, and it goes on after it.
    const std::size_t rest = stretch.read(out.data(), 4800, 2, input, true);
    EXPECT_NEAR(static_cast<double>(got + rest), 2500, 1);
    EXPECT_EQ(stretch.position(), 5000);
    there = 20000;
    EXPECT_EQ(stretch.read(out.data(), 4800, 2, input, false), 4800U);
    EXPECT_EQ(stretch.position(), 14600);
}

TEST(AudioTimeStretch, TheMixerPlaysAtARate) {
    Mixer mixer;
    std::vector<float> out(2 * 480);
    const auto play = [&](double seconds) {
        std::vector<double> heard;
        for (int i = 0; i < static_cast<int>(std::lround(seconds * 100)); ++i) {
            mixer.render(out.data(), 480);
            for (std::size_t f = 0; f < 480; ++f) heard.push_back(static_cast<double>(out[2 * f]));
        }
        return heard;
    };
    const Signal tone = [](double t) { return toneOf(500, t); };
    const auto at = [](const VoiceState& voice) { return static_cast<double>(voice.position) / mixRate; };
    const auto [id, voice] = mixer.play(std::make_unique<SignalSource>(tone, 2), {.rate = 2});
    EXPECT_NEAR(frequency(play(0.5)), 500, 3);
    EXPECT_NEAR(at(*voice), 1, 1e-3);
    mixer.setRate(id, 0.5);
    EXPECT_NEAR(frequency(play(0.5)), 500, 3);
    EXPECT_NEAR(at(*voice), 1.25, 1e-3);
    mixer.seek(id, mixRate / 2);
    (void)play(0.5);
    EXPECT_NEAR(at(*voice), 0.75, 1e-3);
    mixer.setRate(id, 1);
    (void)play(1.26);
    EXPECT_FALSE(voice->playing);
    EXPECT_EQ(at(*voice), 2);

    // A loop goes round without a seam: the tone fits into it.
    const auto [loop, round] = mixer.play(std::make_unique<SignalSource>(tone, 0.5), {.loop = true, .rate = 2});
    const auto heard = play(1);
    EXPECT_TRUE(round->playing);
    EXPECT_NEAR(frequency(heard), 500, 3);
    EXPECT_LT(steepest(heard), 1.1 * 0.5 * 2 * std::numbers::pi * 500 / mixRate);
    EXPECT_NEAR(std::remainder(at(*round), 0.5), 0, 1e-3);
    (void)play(0.1);
    EXPECT_NEAR(at(*round), 0.2, 1e-3);
    // Shorter than what is looked at in a step.
    const auto [brief, tiny] = mixer.play(std::make_unique<SignalSource>(tone, 0.004), {.loop = true, .rate = 1.5});
    (void)play(0.2);
    EXPECT_TRUE(tiny->playing);
    const auto [none, empty] = mixer.play(std::make_unique<SignalSource>(tone, 0), {.loop = true, .rate = 1.5});
    (void)play(0.01);
    EXPECT_FALSE(empty->playing);
}
