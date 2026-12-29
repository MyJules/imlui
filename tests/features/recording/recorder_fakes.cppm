// What the tests of recordings have in the place of a platform's encoder and of a microphone: an encoder that notes
// what it gets, and is slow or fails as the test says, and sound the test hands over itself.
export module imlui.test.recorder_fakes;

import std;

import imlui.features.audio.capture;
import imlui.features.audio.mix_format;
import imlui.features.recording.encoder;
import imlui.features.recording.recorder;
import imlui.features.video.frame;

export namespace imlui::test {

/// What the encoders of a test got, and how they are to be. Under the mutex, as they run on threads of their own.
class FakeEncoders {
public:
    struct Got {
        recording::EncoderPlan plan{};
        std::vector<double> times{};       ///< the pictures'
        std::vector<int> grays{};          ///< the luma at their top left
        std::vector<int> graysRight{};     ///< and at their top right
        std::vector<std::int16_t> sound{}; ///< one after the other
        std::string order{};               ///< 'p' and 's' as they came
        double leastAhead = 0;             ///< the sound before the pictures' time, the least and the most (seconds)
        double mostAhead = 0;
        double duration = -1; ///< finish()'s; it wasn't called
        bool closed = false;
        std::string wrong{}; ///< against what Encoder promises
    };
    struct Manner {
        std::string none{}; ///< there is no encoder, for this reason
        std::string failsToOpen{};
        std::string failsAtPicture{};
        std::string failsAtSound{};
        std::string failsToFinish{};
        std::chrono::milliseconds opens{0};      ///< open() takes this long
        std::chrono::milliseconds perPicture{0}; ///< and each picture
        bool stuck = false;                      ///< a picture() that comes doesn't end until it is false
        std::size_t fullAfter = 1'000'000;       ///< pictures
    };

    Manner manner{};
    std::vector<Got> got{};

    template <class F>
    auto with(F&& f) {
        const std::scoped_lock lock{m_mutex};
        return f(*this);
    }
    [[nodiscard]] Got last() {
        return with([](const FakeEncoders& e) { return e.got.empty() ? Got{} : e.got.back(); });
    }
    /// The recorder's encoders are `encoders`' from now on.
    static void use(const std::shared_ptr<FakeEncoders>& encoders);

private:
    std::mutex m_mutex;
};

/// Sound the test hands over.
class FakeSound {
public:
    /// Interleaved samples, the first heard at `time`.
    void add(double time, std::size_t frames, std::int16_t value) {
        add(time, std::vector<std::int16_t>(frames, value));
    }
    void add(double time, std::span<const std::int16_t> samples);
    void fail(std::string why);
    /// A microphone that runs, whose sound this is.
    static std::shared_ptr<audio::SoundCapture> capture(std::shared_ptr<FakeSound> sound, int channels = 1);

private:
    friend class FakeFeed;
    std::mutex m_mutex;
    std::condition_variable m_wake;
    std::deque<audio::SoundBlock> m_blocks;
    std::uint64_t m_frame = 0;
    std::string m_failed;
};

} // namespace imlui::test

module :private;

namespace imlui::test {

class FakeEncoder final : public recording::Encoder {
public:
    explicit FakeEncoder(std::shared_ptr<FakeEncoders> all) : m_all{std::move(all)} {}
    ~FakeEncoder() override {
        m_file.close();
        if (m_opened) own([](FakeEncoders::Got& g) { g.closed = true; });
    }

    std::expected<void, std::string> open(const recording::EncoderPlan& plan) override {
        const FakeEncoders::Manner how = manner();
        std::this_thread::sleep_for(how.opens);
        m_index = m_all->with([&](FakeEncoders& e) {
            e.got.push_back({.plan = plan});
            return e.got.size() - 1;
        });
        m_opened = true;
        m_channels = plan.channels;
        if (!how.failsToOpen.empty()) return std::unexpected{how.failsToOpen};
        m_file.open(plan.path, std::ios::binary);
        if (!m_file) return std::unexpected{std::string{"no such folder"}};
        m_file << "pictures";
        return {};
    }
    std::expected<void, std::string> picture(const video::Frame& picture) override {
        FakeEncoders::Manner how = manner();
        std::this_thread::sleep_for(how.perPicture);
        for (; how.stuck; how = manner())
            std::this_thread::sleep_for(std::chrono::milliseconds{1});
        if (!how.failsAtPicture.empty()) return std::unexpected{how.failsAtPicture};
        own([&](FakeEncoders::Got& g) {
            if (picture.layout != video::PixelLayout::Nv12 || picture.width != g.plan.width ||
                picture.height != g.plan.height || picture.color != g.plan.color)
                g.wrong += "another picture than planned; ";
            if (g.times.empty() ? picture.time != 0 : picture.time < g.times.back() + 0.000999)
                g.wrong += std::format("a picture at {}; ", picture.time);
            g.times.push_back(picture.time);
            g.grays.push_back(picture.planes[0].data[0]);
            g.graysRight.push_back(picture.planes[0].data[picture.width - 1]);
            g.order += 'p';
            ahead(g);
        });
        return {};
    }
    std::expected<void, std::string> sound(std::span<const std::int16_t> samples) override {
        if (const std::string why = manner().failsAtSound; !why.empty()) return std::unexpected{why};
        own([&](FakeEncoders::Got& g) {
            if (m_channels == 0 || samples.empty() || g.times.empty()) g.wrong += "sound unasked; ";
            g.sound.insert(g.sound.end(), samples.begin(), samples.end());
            g.order += 's';
            ahead(g);
        });
        return {};
    }
    std::expected<void, std::string> finish(double duration) override {
        if (const std::string why = manner().failsToFinish; !why.empty()) return std::unexpected{why};
        own([&](FakeEncoders::Got& g) {
            if (g.times.empty() || duration <= g.times.back()) g.wrong += "ends before its last picture; ";
            g.duration = duration;
        });
        m_file << " finished";
        return {};
    }
    [[nodiscard]] bool full() const override {
        return m_all->with([&](const FakeEncoders& e) { return e.got[m_index].times.size() >= e.manner.fullAfter; });
    }

private:
    [[nodiscard]] FakeEncoders::Manner manner() const {
        return m_all->with([](const FakeEncoders& e) { return e.manner; });
    }
    void own(const std::function<void(FakeEncoders::Got&)>& f) {
        m_all->with([&](FakeEncoders& e) { f(e.got[m_index]); });
    }
    void ahead(FakeEncoders::Got& g) const {
        if (m_channels == 0) return;
        const double by = static_cast<double>(g.sound.size()) / m_channels / audio::mixRate - g.times.back();
        g.leastAhead = std::min(g.leastAhead, by);
        g.mostAhead = std::max(g.mostAhead, by);
    }

    std::shared_ptr<FakeEncoders> m_all;
    std::size_t m_index = 0;
    bool m_opened = false;
    int m_channels = 0;
    std::ofstream m_file;
};

void FakeEncoders::use(const std::shared_ptr<FakeEncoders>& encoders) {
    recording::setEncoderMaker([encoders]() -> recording::MadeEncoder {
        if (const std::string none = encoders->with([](const FakeEncoders& e) { return e.manner.none; }); !none.empty())
            return std::unexpected{none};
        return std::make_unique<FakeEncoder>(encoders);
    });
}

class FakeFeed final : public audio::SoundFeed {
public:
    explicit FakeFeed(std::shared_ptr<FakeSound> sound) : m_sound{std::move(sound)} {}
    std::expected<std::optional<audio::SoundBlock>, std::string> read(std::chrono::milliseconds wait) override {
        std::unique_lock lock{m_sound->m_mutex};
        m_sound->m_wake.wait_for(lock, wait,
                                 [this] { return !m_sound->m_blocks.empty() || !m_sound->m_failed.empty(); });
        if (m_sound->m_blocks.empty()) {
            if (!m_sound->m_failed.empty()) return std::unexpected{m_sound->m_failed};
            return std::nullopt;
        }
        audio::SoundBlock block = std::move(m_sound->m_blocks.front());
        m_sound->m_blocks.pop_front();
        return block;
    }

private:
    std::shared_ptr<FakeSound> m_sound;
};

class FakeCapture final : public audio::SoundCapture {
public:
    FakeCapture(std::shared_ptr<FakeSound> sound, int channels) : m_sound{std::move(sound)}, m_channels{channels} {}
    [[nodiscard]] State state() override { return {.status = Status::Running, .channels = m_channels}; }
    [[nodiscard]] std::shared_ptr<audio::SoundFeed> listen(int) override { return std::make_shared<FakeFeed>(m_sound); }

private:
    std::shared_ptr<FakeSound> m_sound;
    int m_channels;
};

void FakeSound::add(double time, std::span<const std::int16_t> samples) {
    const auto bytes = std::as_bytes(samples);
    const std::size_t frames = samples.size(); // of a mono one; nobody counts them
    const std::scoped_lock lock{m_mutex};
    m_blocks.push_back({.time = time, .frame = m_frame, .frames = frames, .samples = {bytes.begin(), bytes.end()}});
    m_frame += frames;
    m_wake.notify_all();
}

void FakeSound::fail(std::string why) {
    const std::scoped_lock lock{m_mutex};
    m_failed = std::move(why);
    m_wake.notify_all();
}

std::shared_ptr<audio::SoundCapture> FakeSound::capture(std::shared_ptr<FakeSound> sound, int channels) {
    return std::make_shared<FakeCapture>(std::move(sound), channels);
}

} // namespace imlui::test
