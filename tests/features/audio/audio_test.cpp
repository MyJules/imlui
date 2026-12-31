// The audio feature, alone (imlui_add_feature_tests: the core and this feature, no other): the decoders on tiny files
// (data/, a quarter second of a 440 Hz tone at 22050 Hz, mono, in each format), the mixer on synthetic sources
// (gain, pan, sums and the clamp, fades, stop with a fade, loop, pause, seek, the hold, the end reports),
// the service offline, the Lua functions (playSound and its handles, preloadSound, ui.audio) and the AudioPlayer element
// in the headless harness, and a real device on miniaudio's null backend.
#include <gtest/gtest.h>

import std;

import imgui;
import imlui.features.audio.decoders;
import imlui.features.audio.mixer;
import imlui.features.audio.player;
import imlui.features.audio.service;
import imlui.features.audio.transport;
import imlui.features.linked;
import imlui.lua.errors;
import imlui.resources;
import imlui.resources.directory_mount;
import imlui.runtime.frame_request;
import imlui.runtime.main_thread;
import imlui.skin;
import imlui.test.headless_frame;
import imlui.test.last_item_probe;
import imlui.test.temp_dir;
import imlui.ui.elements.slider;
import imlui.types.element;
import imlui.types.frame;
import imlui.types.registry;
import imlui.types.script_object;
import imlui.types.type_builder;

using namespace imlui;
using namespace imlui::audio;
using namespace std::literals;

namespace {

const std::filesystem::path dataDir{IMLUI_AUDIO_TEST_DATA};

std::shared_ptr<const std::vector<std::byte>> readFile(const std::string& name) {
    std::ifstream in{dataDir / name, std::ios::binary};
    std::vector<char> chars{std::istreambuf_iterator<char>{in}, {}};
    auto bytes = std::make_shared<std::vector<std::byte>>(chars.size());
    std::memcpy(bytes->data(), chars.data(), chars.size());
    return bytes;
}

/// A source of `frames` frames of `left`, `right`.
class ConstSource final : public Source {
public:
    ConstSource(std::uint64_t frames, float left, float right) : m_frames{frames}, m_left{left}, m_right{right} {}
    std::size_t read(float* out, std::size_t frames) override {
        const auto n = static_cast<std::size_t>(std::min<std::uint64_t>(frames, m_frames - m_at));
        for (std::size_t i = 0; i < n; ++i) {
            out[i * 2] = m_left;
            out[i * 2 + 1] = m_right;
        }
        m_at += n;
        return n;
    }
    bool seek(std::uint64_t frame) override {
        m_at = std::min(frame, m_frames);
        return true;
    }
    [[nodiscard]] std::optional<std::uint64_t> length() const override { return m_frames; }

private:
    std::uint64_t m_frames;
    float m_left;
    float m_right;
    std::uint64_t m_at = 0;
};

std::unique_ptr<Source> constant(std::uint64_t frames, float value = 0.5f) {
    return std::make_unique<ConstSource>(frames, value, value);
}

std::vector<float> render(Mixer& mixer, std::size_t frames) {
    std::vector<float> out(frames * 2);
    mixer.render(out.data(), frames);
    return out;
}

/// The mixer with its ended reports recorded.
struct MixerTest : ::testing::Test {
    Mixer mixer;
    std::vector<VoiceId> ended;
    void SetUp() override {
        mixer.setEndedHandler([this](std::span<const VoiceId> ids) { ended.insert(ended.end(), ids.begin(), ids.end()); });
    }
};

int zeroCrossings(const std::vector<float>& samples, int channels) {
    int n = 0;
    for (std::size_t i = static_cast<std::size_t>(channels); i < samples.size(); i += static_cast<std::size_t>(channels))
        if ((samples[i - static_cast<std::size_t>(channels)] < 0) != (samples[i] < 0)) ++n;
    return n;
}

} // namespace

// ------------------------------------------------------------------------------------------------------------ decoders

TEST(AudioDecoders, TellTheFormatByTheFirstBytes) {
    // The bytes as they are: a copy through memcpy gave it an empty vector's data(), null, which glibc declares
    // nonnull (UBSan stopped there on Linux).
    const auto format = [](std::string_view s) { return detectFormat(std::as_bytes(std::span{s})); };
    EXPECT_EQ(format("RIFF\0\0\0\0WAVEfmt "sv), Format::Wav);
    EXPECT_EQ(format("OggS\0"sv), Format::Vorbis);
    EXPECT_EQ(format("fLaC\0"sv), Format::Flac);
    EXPECT_EQ(format("ID3\4"sv), Format::Mp3);
    EXPECT_EQ(format("\xFF\xFB\x90"sv), Format::Mp3);
    EXPECT_EQ(format("\xFF\xE0"sv), std::nullopt); // a sync word with the reserved layer
    EXPECT_EQ(format("RIFF\0\0\0\0AVI "sv), std::nullopt);
    EXPECT_EQ(format("hello"sv), std::nullopt);
    EXPECT_EQ(format(""sv), std::nullopt);
}

TEST(AudioDecoders, EachFormatDecodesTheTone) {
    for (const std::string name : {"tone.wav", "tone.ogg", "tone.mp3", "tone.flac"}) {
        SCOPED_TRACE(name);
        auto decoder = openDecoder(readFile(name));
        ASSERT_TRUE(decoder) << decoder.error();
        Decoder& d = **decoder;
        EXPECT_EQ(d.channels(), 1);
        EXPECT_EQ(d.rate(), 22050);
        ASSERT_TRUE(d.frames());
        // A quarter second; MP3 and Vorbis may pad by an encoder delay's worth.
        EXPECT_NEAR(static_cast<double>(*d.frames()), 5512.0, 1200.0);
        std::vector<float> samples(*d.frames() + 100);
        const std::size_t got = d.read(samples.data(), samples.size());
        EXPECT_EQ(got, *d.frames());
        samples.resize(got);
        float peak = 0;
        for (float s : samples) peak = std::max(peak, std::abs(s));
        EXPECT_GT(peak, 0.05f);
        EXPECT_LE(peak, 1.0f);
        // 440 Hz for 0.25 s: about 220 zero crossings (the lossy ones a little blurred at the ends).
        EXPECT_NEAR(zeroCrossings(samples, 1), 220, 25);
        // Seek to the middle: the rest is about half.
        ASSERT_TRUE(d.seek(*d.frames() / 2));
        std::vector<float> rest(*d.frames());
        EXPECT_NEAR(static_cast<double>(d.read(rest.data(), rest.size())), static_cast<double>(*d.frames()) / 2, 64.0);
    }
}

TEST(AudioDecoders, EachFormatConvertsToTheMixersFormat) {
    for (const std::string name : {"tone.wav", "tone.ogg", "tone.mp3", "tone.flac"}) {
        SCOPED_TRACE(name);
        auto decoder = openDecoder(readFile(name), DecoderOutput{.channels = 2, .rate = 48000});
        ASSERT_TRUE(decoder) << decoder.error();
        Decoder& d = **decoder;
        EXPECT_EQ(d.channels(), 2);
        EXPECT_EQ(d.rate(), 48000);
        EXPECT_EQ(d.fileChannels(), 1);
        EXPECT_EQ(d.fileRate(), 22050);
        ASSERT_TRUE(d.frames());
        EXPECT_NEAR(static_cast<double>(*d.frames()), 12000.0, 2700.0); // a quarter second at 48 kHz
        std::vector<float> samples((*d.frames() + 100) * 2);
        const std::size_t got = d.read(samples.data(), *d.frames() + 100);
        EXPECT_NEAR(static_cast<double>(got), static_cast<double>(*d.frames()), 2.0);
        samples.resize(got * 2);
        // Mono to stereo: both sides the same; 440 Hz still about 220 crossings on each.
        for (std::size_t i = 0; i + 1 < samples.size(); i += 2) ASSERT_FLOAT_EQ(samples[i], samples[i + 1]);
        std::vector<float> left;
        for (std::size_t i = 0; i < samples.size(); i += 2) left.push_back(samples[i]);
        EXPECT_NEAR(zeroCrossings(left, 1), 220, 25);
    }
}

TEST(AudioDecoders, DamagedOrUnknownFilesAreErrorsNotCrashes) {
    const auto bytes = [](std::string_view s) {
        auto b = std::make_shared<std::vector<std::byte>>(s.size());
        std::memcpy(b->data(), s.data(), s.size());
        return b;
    };
    EXPECT_FALSE(openDecoder(bytes("not a sound")));
    EXPECT_FALSE(openDecoder(nullptr));
    EXPECT_FALSE(openDecoder(bytes(std::string_view{"RIFF\0\0\0\0WAVE", 12})));
    EXPECT_FALSE(openDecoder(bytes("OggS garbage that isn't vorbis")));
    EXPECT_FALSE(openDecoder(bytes("fLaC")));
    const auto opus = openDecoder(bytes("OggS\0\2\0\0\0\0\0\0\0\0abcd\0\0\0\0abcd\1\x13OpusHead\1\2\0\0"sv));
    ASSERT_FALSE(opus);
    EXPECT_TRUE(opus.error().contains("no decoder for Opus")) << opus.error();
    // Each real file cut short still opens or fails cleanly, and reads what it has.
    for (const std::string name : {"tone.wav", "tone.ogg", "tone.mp3", "tone.flac"}) {
        auto whole = readFile(name);
        for (std::size_t cut : {std::size_t{16}, whole->size() / 3, whole->size() - 7}) {
            auto part = std::make_shared<std::vector<std::byte>>(whole->begin(),
                                                                 whole->begin() + static_cast<std::ptrdiff_t>(cut));
            if (auto d = openDecoder(part)) {
                std::vector<float> buffer(4096 * static_cast<std::size_t>((*d)->channels()));
                for (int i = 0; i < 100 && (*d)->read(buffer.data(), 4096) > 0; ++i) {
                }
            }
        }
    }
}

// --------------------------------------------------------------------------------------------------------------- mixer

TEST_F(MixerTest, GainPanAndTheSum) {
    mixer.play(constant(1000), {.gain = 0.5f});
    auto out = render(mixer, 10);
    EXPECT_FLOAT_EQ(out[0], 0.25f);
    EXPECT_FLOAT_EQ(out[1], 0.25f);

    Mixer panned;
    panned.play(constant(1000, 1.0f), {.pan = 1});
    out = render(panned, 4);
    EXPECT_FLOAT_EQ(out[0], 0.0f);
    EXPECT_FLOAT_EQ(out[1], 1.0f);
    Mixer half;
    half.play(constant(1000, 1.0f), {.pan = -0.5f});
    out = render(half, 4);
    EXPECT_FLOAT_EQ(out[0], 1.0f);
    EXPECT_FLOAT_EQ(out[1], 0.5f);

    // Two voices add up, and the sum is clamped.
    Mixer two;
    two.play(constant(1000, 0.4f), {});
    two.play(constant(1000, 0.4f), {});
    out = render(two, 4);
    EXPECT_FLOAT_EQ(out[0], 0.8f);
    two.play(constant(1000, 0.4f), {});
    out = render(two, 4);
    EXPECT_FLOAT_EQ(out[0], 1.0f);
    two.setMasterGain(0.5f);
    out = render(two, 4);
    EXPECT_FLOAT_EQ(out[0], 0.6f);
}

TEST_F(MixerTest, FadesGoInAStraightLine) {
    // 0.01 s fade in = 480 frames.
    mixer.play(constant(10000, 1.0f), {.gain = 1, .fadeIn = 0.01f});
    auto out = render(mixer, 960);
    EXPECT_LT(out[0], 0.01f);
    EXPECT_NEAR(out[240 * 2], 0.5f, 0.01f);
    EXPECT_NEAR(out[479 * 2], 1.0f, 0.01f);
    EXPECT_FLOAT_EQ(out[700 * 2], 1.0f);
}

TEST_F(MixerTest, StopWithAFadeEndsWhenSilentAndReportsOnce) {
    auto [id, state] = mixer.play(constant(100000, 1.0f), {});
    render(mixer, 100);
    mixer.stop(id, 0.01f);
    auto out = render(mixer, 960);
    EXPECT_NEAR(out[0], 1.0f, 0.01f);
    EXPECT_NEAR(out[240 * 2], 0.5f, 0.01f);
    EXPECT_FLOAT_EQ(out[600 * 2], 0.0f);
    EXPECT_FALSE(state->playing.load());
    EXPECT_EQ(ended, std::vector<VoiceId>{id});
    EXPECT_EQ(mixer.voiceCount(), 0u);
    render(mixer, 100);
    EXPECT_EQ(ended.size(), 1u);
}

TEST_F(MixerTest, AVoiceEndsAtItsSourcesEndUnlessItLoops) {
    auto [once, onceState] = mixer.play(constant(150, 1.0f), {});
    auto [looping, loopState] = mixer.play(constant(150, 0.25f), {.loop = true});
    auto out = render(mixer, 400);
    EXPECT_FLOAT_EQ(out[149 * 2], 1.25f > 1 ? 1.0f : 1.25f);
    EXPECT_FLOAT_EQ(out[200 * 2], 0.25f); // only the loop
    EXPECT_FLOAT_EQ(out[399 * 2], 0.25f); // still: no gap at the wrap
    EXPECT_EQ(ended, std::vector<VoiceId>{once});
    EXPECT_FALSE(onceState->playing.load());
    EXPECT_TRUE(loopState->playing.load());
    EXPECT_EQ(loopState->position.load(), 400u % 150u);
    EXPECT_EQ(onceState->length, 150u);
    // Looping off: it ends at its next end.
    mixer.setLoop(looping, false);
    render(mixer, 400);
    EXPECT_EQ(ended.size(), 2u);
}

TEST_F(MixerTest, AnEmptySourceEndsEvenWhenLooping) {
    auto [id, state] = mixer.play(constant(0), {.loop = true});
    render(mixer, 100);
    EXPECT_EQ(ended, std::vector<VoiceId>{id});
}

TEST_F(MixerTest, PauseKeepsThePlaceAndSeekMovesIt) {
    auto [id, state] = mixer.play(constant(10000, 1.0f), {});
    render(mixer, 100);
    mixer.pause(id);
    auto out = render(mixer, 100);
    EXPECT_FLOAT_EQ(out[0], 0.0f);
    EXPECT_EQ(state->position.load(), 100u);
    EXPECT_TRUE(state->paused.load());
    mixer.resume(id);
    render(mixer, 50);
    EXPECT_EQ(state->position.load(), 150u);
    mixer.seek(id, 9990);
    render(mixer, 100);
    EXPECT_EQ(ended, std::vector<VoiceId>{id});
    // A voice paused from the start, then stopped at once, ends too.
    auto [p, pState] = mixer.play(constant(10000), {.paused = true});
    render(mixer, 10);
    EXPECT_EQ(pState->position.load(), 0u);
    mixer.stop(p);
    render(mixer, 10);
    EXPECT_EQ(ended.back(), p);
}

TEST_F(MixerTest, APausedVoiceStoppedWithAFadeEndsAtOnce) {
    // Paused, the voice is silent and render() skips it: a fade would never finish, and the voice would stay forever.
    auto [id, state] = mixer.play(constant(10000, 1.0f), {});
    render(mixer, 100);
    mixer.pause(id);
    render(mixer, 10);
    mixer.stop(id, 0.5f);
    auto out = render(mixer, 10);
    EXPECT_FLOAT_EQ(out[0], 0.0f);
    EXPECT_EQ(ended, std::vector<VoiceId>{id});
    EXPECT_FALSE(state->playing.load());
    EXPECT_FALSE(state->paused.load()); // ended, not paused
    EXPECT_EQ(mixer.voiceCount(), 0u);
    // Paused while fading out to stop: ends at once too.
    auto [fading, fadingState] = mixer.play(constant(100000, 1.0f), {});
    render(mixer, 10);
    mixer.stop(fading, 1.0f);
    render(mixer, 10);
    EXPECT_TRUE(fadingState->playing.load());
    mixer.pause(fading);
    render(mixer, 10);
    EXPECT_EQ(ended.back(), fading);
    EXPECT_FALSE(fadingState->playing.load());
    EXPECT_FALSE(fadingState->paused.load());
    EXPECT_EQ(mixer.voiceCount(), 0u);
    EXPECT_EQ(ended.size(), 2u);
}

TEST_F(MixerTest, HeldIsSilentAndWaits) {
    auto [id, state] = mixer.play(constant(1000, 1.0f), {});
    mixer.setHeld(true);
    auto out = render(mixer, 100);
    EXPECT_FLOAT_EQ(out[0], 0.0f);
    EXPECT_EQ(state->position.load(), 0u);
    mixer.setHeld(false);
    out = render(mixer, 100);
    EXPECT_FLOAT_EQ(out[0], 1.0f);
}

TEST_F(MixerTest, StopAllDropsEveryVoiceWithoutReports) {
    mixer.play(constant(1000), {});
    mixer.play(constant(1000), {});
    render(mixer, 10);
    mixer.stopAll();
    auto out = render(mixer, 10);
    EXPECT_FLOAT_EQ(out[0], 0.0f);
    EXPECT_EQ(mixer.voiceCount(), 0u);
    EXPECT_TRUE(ended.empty());
}

TEST_F(MixerTest, MainThreadCommandsWhileTheAudioThreadRenders) {
    std::atomic<bool> done{false};
    std::thread audioThread{[&] {
        std::vector<float> out(256 * 2);
        while (!done.load()) mixer.render(out.data(), 256);
    }};
    std::vector<VoiceId> ids;
    for (int i = 0; i < 200; ++i) {
        auto [id, state] = mixer.play(constant(300), {.loop = i % 3 == 0});
        ids.push_back(id);
        if (i % 2 == 0) mixer.fade(id, 0.2f, 0.001f);
        if (i % 5 == 0) mixer.stop(ids[static_cast<std::size_t>(i / 2)], 0.001f);
    }
    mixer.stopAll();
    done = true;
    audioThread.join();
}

// ------------------------------------------------------------------------------------------------------------- service

namespace {

struct ServiceTest : ::testing::Test {
    void SetUp() override {
        newState();
        setOffline(true);
        clearPosted();
    }
    void TearDown() override {
        newState();
        clearPosted();
    }
};

} // namespace

TEST_F(ServiceTest, ShortSoundsAreDecodedAtLoadLongOnesStream) {
    auto wav = readFile("tone.wav");
    auto decoded = load(*wav, "tone.wav", std::nullopt);
    ASSERT_TRUE(decoded) << decoded.error();
    auto info = soundInfo(*decoded);
    ASSERT_TRUE(info);
    EXPECT_FALSE(info->streamed);
    EXPECT_NEAR(*info->duration, 0.25, 0.01);
    auto streamed = load(*readFile("tone.ogg"), "tone.ogg", true);
    ASSERT_TRUE(streamed);
    EXPECT_TRUE(soundInfo(*streamed)->streamed);
    EXPECT_FALSE(load({}, "empty", std::nullopt));
    const auto bad = load(std::vector<std::byte>(10, std::byte{7}), "x.wav", std::nullopt);
    ASSERT_FALSE(bad);
    EXPECT_TRUE(bad.error().contains("x.wav")) << bad.error();
}

TEST_F(ServiceTest, EachFormatPlaysToItsEndDecodedOrStreamed) {
    for (const std::string name : {"tone.wav", "tone.ogg", "tone.mp3", "tone.flac"}) {
        for (const bool stream : {false, true}) {
            SCOPED_TRACE(std::format("{} stream={}", name, stream));
            auto sound = load(*readFile(name), name, stream);
            ASSERT_TRUE(sound) << sound.error();
            auto voice = play(*sound, {});
            ASSERT_TRUE(voice) << voice.error();
            auto first = renderOffline(4800); // 0.1 s
            float peak = 0;
            for (float s : first) peak = std::max(peak, std::abs(s));
            EXPECT_GT(peak, 0.05f);
            // Converted to 48 kHz stereo: the tone is the same in both channels, 440 crossings a second.
            EXPECT_FLOAT_EQ(first[1001], first[1000]);
            EXPECT_NEAR(zeroCrossings(first, 2), 88, 6);
            auto info = voiceInfo(*voice);
            ASSERT_TRUE(info);
            EXPECT_TRUE(info->playing);
            EXPECT_NEAR(info->position, 0.1, 0.001);
            EXPECT_NEAR(info->duration.value_or(0), 0.25, 0.03);
            (void)renderOffline(48000 / 4);
            EXPECT_EQ(takeEnded(), std::vector<VoiceId>{*voice});
            EXPECT_FALSE(voiceInfo(*voice)); // forgotten once taken
            runPosted();
        }
    }
}

TEST_F(ServiceTest, SeekAndStopOnAStream) {
    auto sound = load(*readFile("tone.flac"), "tone.flac", true);
    ASSERT_TRUE(sound);
    auto voice = play(*sound, {});
    ASSERT_TRUE(voice);
    (void)renderOffline(100);
    seek(*voice, 0.2);
    (void)renderOffline(100);
    EXPECT_NEAR(voiceInfo(*voice)->position, 0.2 + 100.0 / mixRate, 0.002);
    stop(*voice, 0);
    (void)renderOffline(100);
    EXPECT_EQ(takeEnded().size(), 1u);
}

TEST_F(ServiceTest, AnEndAsksForAFrame) {
    // The loop renders no frame for a wake that isn't input, and the end is read by a frame's tick: what the audio
    // thread posts must ask for one, or an idle app's onEnded waits for the next mouse move.
    auto sound = load(*readFile("tone.wav"), "tone.wav", false);
    ASSERT_TRUE(sound);
    auto voice = play(*sound, {});
    ASSERT_TRUE(voice);
    clearFrameRequests();
    (void)renderOffline(48000 / 2);
    EXPECT_TRUE(std::isinf(secondsUntilFrame()));
    EXPECT_GE(runPosted(), 1u);
    EXPECT_EQ(secondsUntilFrame(), 0.0);
    EXPECT_EQ(takeEnded(), std::vector<VoiceId>{*voice});
    clearFrameRequests();
}

// A sound that isn't a file's (a video's): mixed, paused and stopped like the others, and let go by the audio thread.
TEST_F(ServiceTest, ASourceOfTheCallersPlays) {
    auto alive = std::make_shared<int>(0);
    const std::weak_ptr<int> watch = alive;
    /// Live: what it doesn't have yet is silence, until it says it is over.
    class Live final : public Source {
    public:
        explicit Live(std::shared_ptr<int> left) : m_left{std::move(left)} {}
        std::size_t read(float* out, std::size_t frames) override {
            if (*m_left < 0) return 0;
            const auto n = std::min(frames, static_cast<std::size_t>(*m_left));
            std::fill_n(out, n * 2, 0.5f);
            std::fill_n(out + n * 2, (frames - n) * 2, 0.0f);
            *m_left -= static_cast<int>(n);
            return frames;
        }
        bool seek(std::uint64_t) override { return false; }
        [[nodiscard]] std::optional<std::uint64_t> length() const override { return std::nullopt; }

    private:
        std::shared_ptr<int> m_left;
    };
    *alive = 150;
    const auto voice = play(std::make_unique<Live>(alive), {.gain = 0.5f, .paused = true});
    ASSERT_TRUE(voice) << voice.error();
    EXPECT_TRUE(hasOutput());
    EXPECT_FLOAT_EQ(renderOffline(100)[0], 0.0f);
    EXPECT_EQ(*alive, 150) << "paused, it isn't read";
    resume(*voice);
    EXPECT_FLOAT_EQ(renderOffline(100)[0], 0.25f);
    fade(*voice, 1, 0);
    const auto out = renderOffline(100);
    EXPECT_FLOAT_EQ(out[2 * 49], 0.5f);
    EXPECT_FLOAT_EQ(out[2 * 50], 0.0f) << "it ran dry";
    EXPECT_TRUE(voiceInfo(*voice)->playing) << "but isn't over";
    *alive = -1;
    alive.reset();
    (void)renderOffline(100);
    EXPECT_EQ(takeEnded(), std::vector<VoiceId>{*voice});
    EXPECT_TRUE(watch.expired());
    EXPECT_FALSE(play(std::unique_ptr<Source>{}, {}));
}

TEST_F(ServiceTest, ANewStateStopsEverything) {
    auto sound = load(*readFile("tone.wav"), "tone.wav", false);
    ASSERT_TRUE(sound);
    ASSERT_TRUE(play(*sound, {.loop = true}));
    newState();
    auto out = renderOffline(100);
    EXPECT_FLOAT_EQ(*std::ranges::max_element(out), 0.0f);
    EXPECT_FALSE(soundInfo(*sound));
    EXPECT_TRUE(takeEnded().empty());
}

TEST_F(ServiceTest, ARealDeviceOnMiniaudiosNullBackend) {
    useNullBackend(true);
    setOffline(false);
    auto sound = load(*readFile("tone.wav"), "tone.wav", false);
    ASSERT_TRUE(sound);
    auto voice = play(*sound, {});
    ASSERT_TRUE(voice) << voice.error();
    EXPECT_FALSE(outputs().empty());
    EXPECT_EQ(output(), std::nullopt);
    // The null backend consumes in real time: the quarter second ends within a few.
    const auto start = std::chrono::steady_clock::now();
    std::vector<VoiceId> ended;
    while (ended.empty() && std::chrono::steady_clock::now() - start < std::chrono::seconds{5}) {
        std::this_thread::sleep_for(std::chrono::milliseconds{10});
        ended = takeEnded();
    }
    EXPECT_EQ(ended, std::vector<VoiceId>{*voice});
    const auto first = outputs().front();
    EXPECT_TRUE(setOutput(first.id));
    EXPECT_EQ(output().value_or(Output{}).id, first.id);
    EXPECT_TRUE(setOutput(std::nullopt));
    EXPECT_FALSE(setOutput(0xFFFFFFF0u));
    EXPECT_TRUE(std::ranges::any_of(outputs(), &Output::isDefault));
    // Watching the device list: nothing changes on the null backend; it stops cleanly.
    watchDevices(true);
    std::this_thread::sleep_for(std::chrono::milliseconds{50});
    watchDevices(false);
    EXPECT_FALSE(takeDevicesChanged());
    shutdown();
    useNullBackend(false);
    setOffline(true);
}

namespace {

/// Devices on miniaudio's null backend, which take sound in real time and play nothing, with a tone on one of them.
struct DeviceTest : ServiceTest {
    void SetUp() override {
        ServiceTest::SetUp();
        useNullBackend(true);
        setOffline(false);
        const auto sound = load(*readFile("tone.wav"), "tone.wav", false);
        ASSERT_TRUE(sound);
        const auto played = play(*sound, {.loop = true});
        ASSERT_TRUE(played) << played.error();
        voice = *played;
        ASSERT_TRUE(goesOn());
    }
    void TearDown() override {
        setDeadDevices(DeadDevices::None);
        failToOpen(0);
        shutdown();
        useNullBackend(false);
        ServiceTest::TearDown();
    }
    [[nodiscard]] double position() const {
        const auto info = voiceInfo(voice);
        return info ? info->position : -1;
    }
    /// An app's frames, until `done`.
    static bool framesUntil(const std::function<bool()>& done, std::chrono::seconds most = std::chrono::seconds{10}) {
        const auto until = std::chrono::steady_clock::now() + most;
        while (std::chrono::steady_clock::now() < until) {
            changes += takeDevicesChanged() ? 1 : 0;
            if (done()) return true;
            std::this_thread::sleep_for(std::chrono::milliseconds{10});
        }
        return false;
    }
    [[nodiscard]] bool goesOn() const {
        const double before = position();
        return framesUntil([&] { return position() != before; });
    }

    VoiceId voice = 0;
    static inline int changes = 0;
};

} // namespace

// Android disconnects a stream whose output changed while the app was away: one that is only stopped and started again
// stays silent for good.
TEST_F(DeviceTest, TheBackgroundClosesTheDeviceAndAFreshOneOpensAfter) {
    setDeadDevices(DeadDevices::OpenOne); // what happens to it meanwhile
    enterBackground();
    const double before = position();
    EXPECT_TRUE(hasOutput()) << "there will be one";
    const auto other = load(*readFile("tone.wav"), "tone.wav", false);
    ASSERT_TRUE(other);
    EXPECT_TRUE(play(*other, {})) << "it waits for the foreground";
    std::this_thread::sleep_for(std::chrono::milliseconds{100});
    EXPECT_EQ(position(), before);
    enterForeground();
    changes = 0;
    EXPECT_TRUE(goesOn());
    EXPECT_EQ(changes, 0);
}

// Android disconnects a fresh stream as well while it moves the sound to another output.
TEST_F(DeviceTest, OneThatDoesntStartGetsMoreTries) {
    enterBackground();
    failToOpen(3);
    enterForeground();
    EXPECT_TRUE(hasOutput()) << "one is to come";
    EXPECT_TRUE(goesOn());

    enterBackground();
    failToOpen(1000);
    enterForeground();
    EXPECT_TRUE(framesUntil([] { return !hasOutput(); })) << "not for ever";
    failToOpen(0);
    resume(voice);
    EXPECT_TRUE(goesOn());

    shutdown(); // the first play of all
    failToOpen(3);
    const auto sound = load(*readFile("tone.wav"), "tone.wav", false);
    ASSERT_TRUE(sound);
    const auto played = play(*sound, {.loop = true});
    ASSERT_TRUE(played) << played.error();
    voice = *played;
    EXPECT_TRUE(goesOn());
}

TEST_F(DeviceTest, OpensNoneAfterTheBackgroundWhenThereWasNone) {
    shutdown();
    enterBackground();
    EXPECT_FALSE(hasOutput());
    enterForeground();
    EXPECT_FALSE(hasOutput());
}

TEST_F(DeviceTest, OneThatTakesNoSoundIsOpenedAgain) {
    changes = 0;
    ASSERT_TRUE(goesOn());
    EXPECT_EQ(changes, 0) << "one that works is left alone";
    setDeadDevices(DeadDevices::OpenOne);
    std::this_thread::sleep_for(std::chrono::milliseconds{50}); // a mix under way
    EXPECT_TRUE(goesOn());
    EXPECT_EQ(changes, 1);
}

TEST_F(DeviceTest, IsGivenUpWhenAnotherTakesNoneEitherAndTriedAtTheNextPlay) {
    setDeadDevices(DeadDevices::All);
    EXPECT_TRUE(framesUntil([] { return !hasOutput(); }));
    setDeadDevices(DeadDevices::None);
    resume(voice);
    EXPECT_TRUE(hasOutput());
    EXPECT_TRUE(goesOn());
}

/// The PC slept, or the app rendered nothing for a while: that alone isn't a device that stands.
TEST_F(DeviceTest, ALongTimeWithoutAFrameIsNoDeadDevice) {
    changes = 0;
    setDeadDevices(DeadDevices::OpenOne);
    std::this_thread::sleep_for(std::chrono::milliseconds{1500});
    EXPECT_FALSE(takeDevicesChanged());
    setDeadDevices(DeadDevices::None);
    EXPECT_TRUE(goesOn());
    EXPECT_EQ(changes, 0);
}

// ------------------------------------------------------------------------------------------------------------- the Lua

namespace {

class LuaAudioTest : public ServiceTest {
protected:
    LuaAudioTest() { m_h.registerType<test::LastItemProbe>("Last"); }
    void SetUp() override {
        ServiceTest::SetUp();
        luaui::clearErrors();
        m_h.resources().mount("app:/", std::make_shared<DirectoryMount>(dataDir));
        run("native.audioOffline(true); root = Column {}");
    }
    void TearDown() override {
        EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front();
        ServiceTest::TearDown();
    }
    void run(std::string_view code) { ASSERT_EQ(m_h.run(code), "") << code; }
    void check(std::string_view condition) {
        EXPECT_EQ(m_h.run(std::format("assert({0}, [[failed: {0}]])", condition)), "") << condition;
    }
    void frames(int n) { m_h.renderFrames("root", n); }
    /// The error `code` raises ("" when none).
    std::string error(std::string_view code) { return m_h.run(code); }

    test::HeadlessFrame m_h{test::HeadlessFrame::Options{.builtins = true}};
};

} // namespace

TEST_F(LuaAudioTest, PlaySoundAndItsHandle) {
    check("table.concat(features(), ',') == 'audio'");
    run(R"(ended = {}
           s = playSound("tone.wav", { volume = 0.5, onEnded = function(h) ended[#ended + 1] = h end }))");
    check("s.playing == true and s.paused == false and s.position == 0");
    check("math.abs(s.duration - 0.25) < 0.01");
    check("s.loop == false and s.pan == 0");
    check("tostring(s) == 'Sound(app:/tone.wav)'");
    run("l, r = native.audioRenderOffline(4800)");
    check("l > 0.02 and math.abs(l - r) < 1e-6");
    check("math.abs(s.position - 0.1) < 0.001");
    run("s:pause()");
    run("native.audioRenderOffline(100)");
    check("s.paused == true and math.abs(s.position - 0.1) < 0.001");
    run("s:resume(); s.pan = 1; l, r = native.audioRenderOffline(100)");
    check("l == 0 and r > 0");
    run("native.audioRenderOffline(48000)");
    check("#ended == 0"); // at the next frame
    m_h.renderFrame("root");
    check("#ended == 1 and ended[1] == s");
    check("s.playing == false and s.position == s.duration");
    run("s:stop(); s:fade(1, 1); s.volume = 0.3"); // ended: nothing happens
}

TEST_F(LuaAudioTest, LoopFadeAndStop) {
    run(R"(n = 0
           s = playSound("tone.ogg", { loop = true, fadeIn = 0.05, onEnded = function() n = n + 1 end }))");
    run("native.audioRenderOffline(48000)");
    check("s.playing and s.volume == 1");
    run("s.loop = false");
    run("native.audioRenderOffline(48000)");
    m_h.renderFrame("root");
    check("n == 1 and not s.playing");

    run("t = playSound('tone.ogg', { loop = true }); t:fade(0.25, 0)");
    run("native.audioRenderOffline(10)");
    check("t.volume == 0.25");
    run("t:stop(0.01); native.audioRenderOffline(960)");
    m_h.renderFrame("root");
    check("not t.playing");
}

TEST_F(LuaAudioTest, StreamedAndSeek) {
    run("s = playSound('tone.mp3', { stream = true, paused = true })");
    check("s.paused");
    run("s:seek(0.2); s:resume(); native.audioRenderOffline(480)");
    check("math.abs(s.position - 0.21) < 0.002");
    run("preloadSound('tone.flac'); preloadSound('tone.flac', { stream = true })");
}

TEST_F(LuaAudioTest, BadArgumentsRaiseAtTheCallersLine) {
    EXPECT_TRUE(error("playSound(42)").contains("a sound's resource name or full path expected"))
        << error("playSound(42)");
    EXPECT_TRUE(error("playSound('missing.wav')").contains("missing.wav"));
    EXPECT_TRUE(error("playSound('tone.wav', { volum = 1 })").contains("unknown option 'volum'"));
    EXPECT_TRUE(error("playSound('tone.wav', { volume = -1 })").contains("volume"));
    EXPECT_TRUE(error("playSound('tone.wav', { pan = 2 })").contains("pan"));
    EXPECT_TRUE(error("playSound('tone.wav', { onEnded = 1 })").contains("onEnded"));
    EXPECT_TRUE(error("s = playSound('tone.wav'); s.speed = 2").contains("no field 'speed'"));
    EXPECT_TRUE(error("audio.speed = 1").contains("no field 'speed'"));
    EXPECT_TRUE(error("audio.volume = 'loud'").contains("audio.volume must be a number"));
    EXPECT_TRUE(error("audio.output = 'No such device'").contains("no output device named"));
    const std::string notSound = error("local s, err = native.audioLoad('hello', 'x.txt'); error(err)");
    EXPECT_TRUE(notSound.contains("x.txt") && notSound.contains("not a WAV")) << notSound;
    EXPECT_TRUE(error("playSound('tone.wav')\nplaySound(nil)").contains(":2:"));
}

TEST_F(LuaAudioTest, AFullPathIsAFilesSound) {
    run(std::format("path = [[{}]]", (dataDir / "tone.ogg").generic_string()));
    run("s = playSound(path); l = native.audioRenderOffline(4800)");
    check("s.playing and l > 0.02 and math.abs(s.duration - 0.25) < 0.06 and tostring(s) == 'Sound(' .. path .. ')'");
    // Streamed, it plays on without the sound it was loaded as.
    run("s = playSound(path, { stream = true, loop = true }); native.audioRenderOffline(48000)");
    run("l = native.audioRenderOffline(4800); s:stop()");
    check("l > 0.02");
    run("preloadSound(path); s = playSound(path)");
    check("s.playing");
    run(R"(p = AudioPlayer { path, autoplay = true }
           root = Column { p })");
    frames(1);
    check("p.playing and math.abs(p.duration - 0.25) < 0.06");
    run("native.audioRenderOffline(960); l = native.audioRenderOffline(960)");
    check("l > 0.02");
    // What can't be loaded: as with a resource.
    const std::string missing = error("playSound('C:/no such folder/a.ogg', { volume = 1 })");
    EXPECT_TRUE(missing.starts_with("test:1:") && missing.contains("sound 'C:/no such folder/a.ogg': no such file"))
        << missing;
    const std::string folder = error(std::format("playSound([[{}]])", dataDir.generic_string()));
    EXPECT_TRUE(folder.contains("it is a folder")) << folder;
    const std::string script = error(std::format("playSound([[{}/sub/player.lua]])", dataDir.generic_string()));
    EXPECT_TRUE(script.contains("not a WAV")) << script;
    EXPECT_TRUE(error("playSound(path, { stream = false, pan = 2 })").contains("`pan` must be from -1 to 1"));
}

TEST_F(LuaAudioTest, AFilesSoundIsLetGoAfterItsUse) {
    run(std::format("path = [[{}]]", (dataDir / "tone.wav").generic_string()));
    // The ids of sounds are given in order: the one a playing or a player loaded is the one before the next.
    const auto isKept = [&](std::string_view use) {
        run(std::format("local id = native.audioLoadFile(path); native.audioRelease(id); {}; last = id + 1", use));
        return error("assert(native.audioSoundInfo(last))").empty();
    };
    EXPECT_FALSE(isKept("playSound(path)"));
    EXPECT_FALSE(isKept("pcall(playSound, path, { volume = -1 })"));
    EXPECT_TRUE(isKept("playSound('tone.wav')")) << "a resource";
    run("p = AudioPlayer { path }; root = Column { p }");
    run("before = native.audioLoadFile(path)");
    frames(1);
    check("native.audioSoundInfo(before + 1) ~= nil");
    run("p.source = 'tone.ogg'");
    frames(1);
    check("native.audioSoundInfo(before + 1) == nil");
    // A preloaded one is everyone's.
    run("preloadSound(path); kept = before + 3; assert(native.audioSoundInfo(kept)); p.source = path");
    frames(1);
    run("p.source = ''; playSound(path)");
    frames(1);
    check("native.audioSoundInfo(kept) ~= nil");
}

TEST_F(LuaAudioTest, MasterVolume) {
    check("audio.volume == 1");
    run("audio.volume = 0.5; s = playSound('tone.wav'); l = native.audioRenderOffline(4800)");
    check("audio.volume == 0.5");
    run("audio.volume = 1; l2 = native.audioRenderOffline(4800)");
    check("math.abs(l2 / l - 2) < 0.1");
    check("audio.output == nil");
    check("type(audio.outputs()) == 'table'");
}

TEST_F(LuaAudioTest, AReloadStopsTheOldStatesSounds) {
    run("s = playSound('tone.wav', { loop = true })");
    ASSERT_EQ(m_h.reload("native.audioOffline(true); root = Column {}"), "");
    run("l, r = native.audioRenderOffline(100)");
    check("l == 0 and r == 0");
    run("s = playSound('tone.wav'); l = native.audioRenderOffline(100)");
    check("l > 0");
}

TEST_F(LuaAudioTest, DeviceChangesCallTheHandlers) {
    run(R"(n = 0
           stop = onAudioDevicesChanged(function() n = n + 1 end))");
    m_h.renderFrame("root");
    check("n == 0");
}

// ----------------------------------------------------------------------------------------------------------- AudioPlayer

TEST_F(LuaAudioTest, ThePlayersPropertiesFollowItsVoice) {
    run(R"(p = AudioPlayer { "tone.wav" }
           root = Column { p })");
    frames(1);
    check("p.playing == false and p.position == 0 and math.abs(p.duration - 0.25) < 0.01");
    run("l = native.audioRenderOffline(480)");
    check("l == 0"); // not playing yet
    run("p.playing = true");
    frames(1);
    run("l1 = native.audioRenderOffline(4800)");
    check("l1 > 0.02");
    frames(6); // the position is read about 15 times a second
    check("math.abs(p.position - 0.1) < 0.002");
    run("p.volume = 0.5");
    frames(1);
    run("l2 = native.audioRenderOffline(480)");
    check("math.abs(l2 / l1 - 0.5) < 0.05");
    run("p:pause()");
    frames(1);
    check("p.playing == false");
    run("l = native.audioRenderOffline(480)");
    frames(6);
    check("l == 0 and math.abs(p.position - 0.11) < 0.002"); // paused where it was
    run("p.playing = true");
    frames(1);
    run("l = native.audioRenderOffline(480)");
    check("l > 0");
    run("p:stop()");
    frames(1);
    check("p.playing == false and p.position == 0");
    run("l = native.audioRenderOffline(480)");
    check("l == 0");
}

TEST_F(LuaAudioTest, SettingThePositionSeeks) {
    run(R"(p = AudioPlayer { "tone.wav", stream = true }
           root = Column { p })");
    frames(1);
    run("p.position = 0.2; p:play()"); // sought before it plays: it starts there
    frames(1);
    run("native.audioRenderOffline(480)");
    frames(6);
    check("math.abs(p.position - 0.21) < 0.002");
    run("p.position = 0.05");
    frames(6);
    check("p.position == 0.05"); // the mixer hasn't applied it yet: the position asked for stays
    run("native.audioRenderOffline(480)");
    frames(6);
    check("math.abs(p.position - 0.06) < 0.002");
    run("p:pause(); p.position = 5");
    frames(1);
    check("p.position == p.duration"); // clamped, and written back
    run("p.position = -1");
    frames(1);
    check("p.position == 0");
}

TEST_F(LuaAudioTest, ASliderBoundToThePlayerIsASeekBar) {
    run(R"(p = AudioPlayer { "tone.wav" }
           s = Slider { id = "s", value = bind(p, "position"), max = bind(p, "duration") }
           root = Column { p, Last { id = "last", s } })");
    const auto slider = [&] { return m_h.instance<Slider>("s"); };
    frames(2);
    ASSERT_NE(slider(), nullptr);
    EXPECT_NEAR(slider()->max(), 0.25, 0.01);
    EXPECT_EQ(slider()->value(), 0.0);
    run("p:play()");
    frames(1);
    run("native.audioRenderOffline(4800)");
    frames(6);
    EXPECT_NEAR(slider()->value(), 0.1, 0.002);
    // A click at 80% of the slider writes the player's position (two-way), which seeks there (about 0.2 s).
    const test::LastItemProbe* last = m_h.instance<test::LastItemProbe>("last");
    ASSERT_NE(last, nullptr);
    m_h.click("root", last->min().x + last->size().x * 0.8f, last->center().y, 2);
    run("native.audioRenderOffline(480)");
    frames(6);
    check("p.position > 0.17 and p.position < 0.24");
    EXPECT_GT(slider()->value(), 0.17);
}

TEST_F(LuaAudioTest, ThePlayersPropertiesBindToState) {
    run(R"(st = state { pos = 0, on = false }
           p = AudioPlayer { "tone.wav", position = bind(st, "pos"), playing = bind(st, "on") }
           root = Column { p })");
    frames(2);
    run("st.on = true");
    frames(1);
    run("native.audioRenderOffline(4800)");
    frames(6);
    check("math.abs(st.pos - 0.1) < 0.002");
    run("st.pos = 0.2"); // the state seeks the player
    frames(1);
    run("native.audioRenderOffline(480)");
    frames(6);
    check("math.abs(st.pos - 0.21) < 0.002");
    run("native.audioRenderOffline(48000)");
    frames(6);
    check("st.on == false and st.pos == 0"); // ended: written back through the bindings
}

TEST_F(LuaAudioTest, OnEndedAndAutoplay) {
    run(R"(n = 0
           p = AudioPlayer { "tone.ogg", autoplay = true, onEnded = function(self) n = n + 1; who = self end }
           root = Column { p })");
    frames(1);
    check("p.playing == true");
    run("native.audioRenderOffline(48000)");
    frames(6);
    check("n == 1 and who == p and p.playing == false and p.position == 0");
    // Played again from the start; a looping one never ends.
    run("p.loop = true; p:play()");
    frames(1);
    run("native.audioRenderOffline(48000)");
    frames(6);
    check("n == 1 and p.playing == true");
    run("p.source = 'tone.wav'"); // a new source: the old sound stops, autoplay starts the new one, no onEnded
    frames(1);
    check("n == 1 and p.playing == true and math.abs(p.duration - 0.25) < 0.01");
    run("p:stop()");
    frames(1);
    check("n == 1");
}

TEST_F(LuaAudioTest, AFunctionBoundPlayingStaysStoppedAfterTheEnd) {
    run(R"(want = true
           p = AudioPlayer { "tone.wav", playing = function() return want end }
           root = Column { p })");
    frames(1);
    run("native.audioRenderOffline(48000)");
    frames(6);
    run("l = native.audioRenderOffline(480)"); // ended; the function still returns true, it doesn't start over
    check("l == 0");
    run("want = false");
    frames(1);
    run("want = true");
    frames(1);
    run("l = native.audioRenderOffline(480)");
    check("l > 0");
}

TEST_F(LuaAudioTest, APlayerRemovedMidPlayStops) {
    run(R"(s = state { count = 2 }
           root = Column { Repeater { model = function() return s.count end, delegate = function(i)
               return AudioPlayer { "tone.wav", loop = true, autoplay = i == 2 } end } })");
    frames(3);
    run("l = native.audioRenderOffline(480)");
    check("l > 0");
    run("s.count = 1");
    frames(2); // dropped, then collected before the ticks
    run("native.audioRenderOffline(480); l = native.audioRenderOffline(480)");
    check("l == 0");
}

TEST_F(LuaAudioTest, APlayerItsContainerDropsStopsAlsoWhenAVariableHoldsIt) {
    // The second delegate's player is inside a Column (found through its parents), the first one is the delegate.
    run(R"(s = state { count = 2 }
           held = {}
           root = Column { Repeater { model = function() return s.count end, delegate = function(i)
               local p = AudioPlayer { "tone.wav", loop = true, autoplay = true }
               held[i] = p
               if i == 2 then return Column { p } end
               return p end } })");
    frames(3);
    run("l = native.audioRenderOffline(480)");
    check("l > 0");
    run("s.count = 0");
    frames(2);
    run("native.audioRenderOffline(480); l = native.audioRenderOffline(480)");
    check("l == 0");
    check("held[1].playing == false and held[2].playing == false");
    check("held[2].position > 0"); // where it was
    // Played again by the script that holds it: it plays.
    run("held[2]:play()");
    frames(1);
    run("l = native.audioRenderOffline(480)");
    check("l > 0 and held[1].playing == false");
}

TEST_F(LuaAudioTest, APlayerNeverInTheTreeIsNeverDropped) {
    run(R"(s = state { count = 2 }
           p = AudioPlayer { "tone.wav", loop = true }
           root = Column { Repeater { model = function() return s.count end, delegate = function(i)
               return Text { tostring(i) } end } })");
    frames(1);
    run("p:play()");
    frames(2);
    run("s.count = 1"); // a drop elsewhere
    frames(2);
    run("l = native.audioRenderOffline(480)");
    check("l > 0 and p.playing == true");
}

TEST_F(LuaAudioTest, AComponentsPlayerResolvesAgainstItsFolder) {
    // sub/player.lua: `return AudioPlayer { "../tone.wav" }`, a tail call. Against the main script's folder the name
    // would leave the resources (an error); against the component's it is app:/tone.wav.
    run(R"(ui.__dir = "app:/" -- where require finds components, as ui.__load("app:/main.lua") sets it
           p = require("sub.player")
           root = Column { p })");
    frames(2);
    check("p.__base:find('app:/sub/', 1, true) == 1");
    check("math.abs(p.duration - 0.25) < 0.01");
}

TEST_F(LuaAudioTest, AReloadStopsThePlayer) {
    run(R"(p = AudioPlayer { "tone.wav", loop = true, autoplay = true }
           root = Column { p })");
    frames(1);
    ASSERT_EQ(m_h.reload("native.audioOffline(true); p = AudioPlayer { 'tone.wav' }; root = Column { p }"), "");
    run("l = native.audioRenderOffline(480)");
    check("l == 0");
    frames(1);
    check("p.playing == false and math.abs(p.duration - 0.25) < 0.01");
    run("p:play()");
    frames(1);
    run("l = native.audioRenderOffline(480)");
    check("l > 0");
}

TEST_F(LuaAudioTest, APlayerAsksForFramesOnlyWhilePlaying) {
    run(R"(p = AudioPlayer { "tone.wav", loop = true }
           root = Column { p })");
    frames(4);
    EXPECT_TRUE(std::isinf(secondsUntilFrame())) << secondsUntilFrame();
    run("p:play()");
    frames(4);
    EXPECT_LE(secondsUntilFrame(), 1.0 / 15.0 + 1e-6);
    run("p:pause()");
    frames(4);
    EXPECT_TRUE(std::isinf(secondsUntilFrame())) << secondsUntilFrame();
}

TEST_F(LuaAudioTest, ABadSourceIsReportedOnce) {
    run(R"(p = AudioPlayer { "missing.wav" }
           root = Column { p })");
    frames(3);
    ASSERT_EQ(luaui::errors().size(), 1u);
    EXPECT_TRUE(luaui::errors().front().contains("AudioPlayer") && luaui::errors().front().contains("missing.wav"))
        << luaui::errors().front();
    luaui::clearErrors();
    check("p.duration == 0");
    run("p.source = 'tone.wav'");
    frames(1);
    check("math.abs(p.duration - 0.25) < 0.01");
}

TEST_F(LuaAudioTest, ItsPropertiesReadBeforeTheFirstFrame) {
    run(R"(changes = 0
           p = AudioPlayer { "tone.wav", onPlayingChanged = function() changes = changes + 1 end })");
    check("p.playing == false and p.position == 0 and p.duration == 0");
    run("q = AudioPlayer { 'tone.wav', playing = true, position = 0.1 }");
    check("q.playing == true and q.position == 0.1");
    run("root = Column { p, q }");
    frames(1);
    check("changes == 0 and p.playing == false and q.playing == true");
}

TEST_F(LuaAudioTest, PlayTriesAFileThatFailedAgain) {
    const test::TempDir dir;
    const std::filesystem::path file = dir.path() / "late.wav";
    run(std::format("path = [[{}]]", file.generic_string()));
    run("p = AudioPlayer { path, autoplay = true }; root = Column { p }");
    frames(3);
    ASSERT_EQ(luaui::errors().size(), 1u);
    EXPECT_TRUE(luaui::errors().front().contains("no such file")) << luaui::errors().front();
    luaui::clearErrors();
    check("p.playing == false");
    run("p:play()"); // still not there: told again
    frames(3);
    EXPECT_EQ(luaui::errors().size(), 1u);
    luaui::clearErrors();
    check("p.playing == false");
    std::filesystem::copy_file(dataDir / "tone.wav", file);
    run("p:play()");
    frames(1);
    check("p.playing and math.abs(p.duration - 0.25) < 0.01");
    // While a function says it plays: once, and again for another source.
    run(R"(st = state { file = "missing.wav" }
           p = AudioPlayer { source = bind(st, "file"), playing = function() return true end }
           root = Column { p })");
    frames(3);
    EXPECT_EQ(luaui::errors().size(), 1u);
    luaui::clearErrors();
    run("st.file = 'tone.wav'");
    frames(1);
    run("native.audioRenderOffline(960); l = native.audioRenderOffline(960)");
    check("l > 0");
}

TEST_F(LuaAudioTest, APlayerTellsAnError) {
    const test::TempDir dir;
    const std::filesystem::path file = dir.path() / "late.wav";
    run(std::format("path = [[{}]]", file.generic_string()));
    run(R"(errors = {}; statuses = {}
           p = AudioPlayer { path, autoplay = true,
                             onError = function(self, message) errors[#errors + 1] = message; who = self end,
                             onStatusChanged = function(_, s) statuses[#statuses + 1] = s end }
           root = Column { p })");
    check("p.status == 'loading'"); // at once
    frames(3);
    check("#errors == 1 and errors[1]:find('no such file', 1, true) and who == p");
    check("p.status == 'error' and p.playing == false");
    run("p:play()");
    frames(3);
    check("#errors == 2 and p.status == 'error'");
    std::filesystem::copy_file(dataDir / "tone.wav", file);
    run("p:play()");
    frames(1);
    check("p.playing and p.status == 'ready' and #errors == 2");
    run("p.source = ''");
    frames(1);
    check("p.status == 'empty'");
    check("table.concat(statuses, ' ') == 'error ready empty'");
    // Without a source it is empty from the start, also with a binding to none.
    run(R"(st = state { file = "" }
           p = AudioPlayer {}; q = AudioPlayer { source = bind(st, "file") }; root = Column { p, q })");
    check("p.status == 'empty'");
    frames(1);
    check("p.status == 'empty' and q.status == 'empty'");
}

TEST_F(LuaAudioTest, TheTransportTriesAFileThatFailedAgain) {
    const test::TempDir dir;
    const std::filesystem::path file = dir.path() / "late.wav";
    run(std::format("path = [[{}]]", file.generic_string()));
    run(R"(errors = 0
           p = AudioPlayer { path, controls = true, onError = function() errors = errors + 1 end }
           root = Column { Last { id = "last", p } })");
    frames(2);
    check("errors == 1");
    const test::LastItemProbe* last = m_h.instance<test::LastItemProbe>("last");
    ASSERT_NE(last, nullptr);
    const float y = last->center().y;
    m_h.click("root", last->center().x, y, 2); // the slider is disabled
    check("errors == 1 and p.position == 0 and p.playing == false");
    m_h.click("root", last->min().x + 18.0f, y, 2);
    check("errors == 2 and p.playing == false");
    std::filesystem::copy_file(dataDir / "tone.wav", file);
    m_h.click("root", last->min().x + 18.0f, y, 2);
    check("errors == 2 and p.playing == true and p.status == 'ready'");
    // Without a source there is nothing to try.
    run("p.source = ''; p:stop()");
    frames(2);
    m_h.click("root", last->min().x + 18.0f, y, 2);
    check("p.playing == false and errors == 2");
}

TEST_F(LuaAudioTest, TheTransportPlaysAndPauses) {
    run(R"(p = AudioPlayer { "tone.wav", controls = true, loop = true }
           root = Column { Last { id = "last", p } })");
    frames(2);
    const test::LastItemProbe* last = m_h.instance<test::LastItemProbe>("last");
    ASSERT_NE(last, nullptr);
    EXPECT_FLOAT_EQ(last->size().x, 320.0f); // its natural width, at scale 1
    EXPECT_GE(last->size().y, 32.0f);
    const float buttonX = last->min().x + 18.0f; // inside the play button, whatever the skin's size
    m_h.click("root", buttonX, last->center().y, 2);
    check("p.playing == true");
    m_h.click("root", buttonX, last->center().y, 2);
    check("p.playing == false");
    // Headless: no space.
    run("p.controls = false");
    frames(2);
    EXPECT_FLOAT_EQ(last->size().x, 0.0f);
}

TEST_F(LuaAudioTest, TheTransportSetsTheVolume) {
    run(R"(heard = {}
           p = AudioPlayer { "tone.wav", controls = true, loop = true, width = 480,
                             onMutedChanged = function(self, muted) heard[#heard + 1] = tostring(muted) end }
           root = Column { Last { id = "last", p } })");
    frames(2);
    const test::LastItemProbe* last = m_h.instance<test::LastItemProbe>("last");
    ASSERT_NE(last, nullptr);
    const float y = last->center().y;
    // At the right: the slider of 72, and the mute button before it.
    const float right = last->max().x;
    const float mute = right - 72.0f - 20.0f;
    m_h.click("root", mute, y, 2);
    check("p.muted == true and p.volume == 1 and #heard == 1 and heard[1] == 'true'");
    m_h.click("root", mute, y, 2);
    check("p.muted == false and p.volume == 1");
    m_h.click("root", right - 36.0f, y, 2);
    check("p.volume > 0.3 and p.volume < 0.7 and p.muted == false");
    // Its lowest end mutes and keeps the volume; moved up again it is heard.
    run("before = p.volume");
    m_h.click("root", right - 71.5f, y, 2);
    check("p.muted == true and p.volume == before");
    m_h.click("root", right - 36.0f, y, 2);
    check("p.muted == false and p.volume > 0.3");
    // The app's 0: the button has no volume to go back to but the whole.
    run("p.volume = 0");
    frames(2);
    m_h.click("root", mute, y, 2);
    check("p.volume == 1 and p.muted == false");
    // Narrow: the button alone, then none.
    run("p.width = 200");
    frames(2);
    m_h.click("root", last->max().x - 20.0f, y, 2);
    check("p.muted == true");
    run("p.width = 100; p.muted = false");
    frames(2);
    m_h.click("root", last->max().x - 20.0f, y, 2);
    check("p.muted == false and p.position > 0");
}

TEST_F(LuaAudioTest, ThePlayersRateAndMuted) {
    run(R"(p = AudioPlayer { "tone.wav", playbackRate = 0.5 }
           q = AudioPlayer { "tone.wav" }
           ended = 0; p.onEnded = function() ended = ended + 1 end
           root = Column { p, q })");
    check("p.playbackRate == 0.5 and q.playbackRate == 1 and q.muted == false and q.volume == 1");
    frames(1);
    run("p.playing = true");
    frames(1);
    run("l = native.audioRenderOffline(4800)"); // 0.1 s: 0.05 of the sound's
    check("l > 0.02");
    frames(6);
    check("math.abs(p.position - 0.05) < 0.002 and math.abs(p.duration - 0.25) < 0.01");
    run("p.playbackRate = 2");
    frames(1);
    run("l = native.audioRenderOffline(2400)");
    check("l > 0.02");
    frames(6);
    check("math.abs(p.position - 0.15) < 0.002");
    run("p.muted = true");
    frames(1);
    run("l = native.audioRenderOffline(480)");
    check("l == 0 and p.volume == 1 and p.playing");
    run("p.muted = false; p.playbackRate = 1000"); // held to 4
    frames(1);
    run("native.audioRenderOffline(240)");
    frames(6);
    check("p.position < 0.2 and ended == 0");
    run("native.audioRenderOffline(4800)");
    frames(2);
    check("ended == 1 and p.playing == false and p.position == 0");
}

TEST(AudioPlayerTransport, TimeLabels) {
    EXPECT_EQ(timeLabel(0, 0), "0:00");
    EXPECT_EQ(timeLabel(61.9, 185), "1:01");
    EXPECT_EQ(timeLabel(5, 3600), "0:00:05");
    EXPECT_EQ(timeLabel(3725, 3725), "1:02:05");
    EXPECT_EQ(timeLabel(-3, 10), "0:00");
}

TEST(AudioPlayerTransport, TheFeatureListsItForTheKit) {
    const auto it = std::ranges::find(linkedFeatures(), std::string_view{"audio"}, &LinkedFeature::name);
    ASSERT_NE(it, linkedFeatures().end());
    ASSERT_NE(it->registerTypes, nullptr);
    ASSERT_NE(it->controls, nullptr);
    EXPECT_EQ(it->controls().size(), 2u);
    EXPECT_TRUE(it->sampleElements.contains("AudioPlayer { id = \"k_AudioPlayer\""));
}

// A linked feature's Lua names are its own: an app's singleton or element type of one is refused, naming the feature
// (the feature's would hide the app's, or the app's replace the feature's), and the feature keeps working. A name of a
// feature the program doesn't link (the charts' Plot: this program links audio alone) is the app's to take, and its
// scripts reach the app's type, not the "isn't linked" stub.
TEST(AudioFeatureNames, AnAppsSingletonHidesALinkedFeaturesNameButNotUi) {
    class Mixer final : public ScriptObject {
    public:
        static void declare(TypeBuilder<Mixer>& t) { t.method("level", &Mixer::level); }
        [[nodiscard]] int level() const { return 7; }
    } mixer;
    class AppBox final : public Element {
    public:
        static void declare(TypeBuilder<AppBox>&) {}
        void render(Frame&) override {}
    };
    // A dev build (the whole debug library) says once that the app's name hides the feature's.
    test::HeadlessFrame h{test::HeadlessFrame::Options{.builtins = true, .fullDebug = true}};
    const auto refusal = [](auto&& registration) -> std::string {
        try {
            registration();
        } catch (const std::invalid_argument& e) {
            return e.what();
        }
        return "";
    };
    // A singleton of a linked feature's name is allowed; an element type isn't (one set of type names).
    EXPECT_EQ(refusal([&] { h.types().registerSingleton("audio", mixer); }), "");
    EXPECT_EQ(refusal([&] { h.registerType<AppBox>("AudioPlayer"); }),
              "registerType(\"AudioPlayer\"): AudioPlayer is the audio feature's, which this program links (FEATURES "
              "audio): element types share one set of names, so give yours another name, or leave audio out of the "
              "program's FEATURES");
    EXPECT_EQ(refusal([&] { h.registerType<AppBox>("Plot"); }), "");
    h.reload();
    EXPECT_EQ(h.run(R"(
        local native = require("imlui").native
        local logged, log = {}, native.log
        native.log = function(level, msg) logged[#logged + 1] = level .. ": " .. msg end
        assert(audio:level() == 7, "the bare name isn't the app's")
        assert(audio:level() == 7)
        native.log = log
        assert(type(ui.audio.outputs) == "function", "ui.audio isn't the feature's")
        assert(type(playSound) == "function", "the feature's other names are gone")
        assert(#logged == 1, "warned " .. #logged .. " times")
        assert(logged[1] == "warn: audio (the app's) hides imlui's audio (the audio feature): scripts reach imlui's "
            .. "as ui.audio", logged[1])
        local p = Plot { }
        assert(p.__type == "Plot", "the app's Plot isn't reached")
    )"),
              "");
}
