// The audio feature, alone (imlui_add_feature_tests: the core and this feature, no other): the decoders on tiny files
// (data/, a quarter second of a 440 Hz tone at 22050 Hz, mono, in each format), the mixer on synthetic sources
// (gain, pan, sums and the clamp, fades, stop with a fade, loop, pause, seek, the hold, the end reports),
// the service offline, the Lua functions (playSound and its handles, preloadSound, ui.audio) in the headless harness,
// and a real device on miniaudio's null backend.
#include <gtest/gtest.h>

import std;

import imlui.features.audio.decoders;
import imlui.features.audio.mixer;
import imlui.features.audio.service;
import imlui.lua.errors;
import imlui.resources;
import imlui.resources.directory_mount;
import imlui.runtime.main_thread;
import imlui.test.headless_frame;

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
    const auto format = [](std::string_view s) {
        std::vector<std::byte> b(s.size());
        std::memcpy(b.data(), s.data(), s.size());
        return detectFormat(b);
    };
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

// ------------------------------------------------------------------------------------------------------------- the Lua

namespace {

class LuaAudioTest : public ServiceTest {
protected:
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
    EXPECT_TRUE(error("playSound(42)").contains("a sound's resource name expected")) << error("playSound(42)");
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
