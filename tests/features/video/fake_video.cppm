// A video for the tests, without a codec: pictures whose luma is their number, sound whose samples are their time, a
// decoder of them that stalls, fails and is watched as the test says.
export module imlui.test.fake_video;

import std;

import imlui.features.audio.mixer;
import imlui.features.video.decoder;
import imlui.features.video.frame;

export namespace imlui::test {

/// What it is (set before a player opens it) and what became of it. Shared by the test and every decoder made of it.
struct FakeVideo {
    int width = 8;
    int height = 6;
    double rate = 25;
    double seconds = 1;      ///< of the pictures
    double soundSeconds = 1; ///< of the sound, which may end before them or after
    int keyEvery = 5;        ///< a seek lands on each this many pictures
    double duration = 1;     ///< as the file says
    double pictureFrom = 0;  ///< the first picture's time
    video::Rotation rotation = video::Rotation::None;
    bool marked = false; ///< the stored picture's top left quarter is white
    bool quartered = false; ///< each quarter has its luma, `quarterLumas`
    int shownWidth = 0;     ///< for pixels that aren't square; 0: `width`
    bool planes = false;    ///< they may reach the renderer
    bool hasVideo = true;
    bool hasAudio = true;
    std::string openError{};
    /// Left, the second track's sound is the first's upside down; right, they are the same.
    std::vector<video::SoundTrack> soundTracks{video::SoundTrack{}};
    std::size_t defaultTrack = 0;
    std::optional<std::size_t> undecodable{}; ///< the track that has no decoder
    std::atomic<double> loadedUntil = std::numeric_limits<double>::infinity();
    std::atomic<video::Decoding> decoding = video::Decoding::Unknown;
    /// A platform with a GPU: `decoding` is what the decoder was made for. Else it is as set above.
    bool hasGpu = false;
    std::string softwareError{}; ///< with hasGpu: why the decoder without it doesn't open
    enum class Seeks {
        Work,
        Refused,      ///< a live stream: seekable() says so
        RefusedLate,  ///< it does once a seek was tried
        Broken        ///< an error
    };
    Seeks seeking = Seeks::Work;
    /// How long each picture takes to be decoded, on the clock tell() moves; the next is begun when the one before is
    /// done.
    std::atomic<double> pictureTakes = 0;
    bool followsPace = true; ///< with pictureTakes: as Decoder::setPace() says
    bool swallows = false;   ///< it takes the pictures' packets, and gives neither pictures nor an error
    double failsAt = std::numeric_limits<double>::infinity(); ///< next() fails when it gets there

    std::mutex mutex{};
    std::condition_variable wake{};
    bool stallsOpen = false; ///< under the mutex, as what follows
    bool stalls = false;     ///< next() doesn't return
    bool deaf = false;       ///< nor does cancel() wake it
    double now = 0;
    std::vector<double> seeks{};
    std::string opened{}; ///< the source's name
    video::MediaSource::Kind openedAs = video::MediaSource::Kind::File;
    std::string openedBytes{}; ///< a source's in memory

    std::atomic<int> decoders = 0; ///< alive
    std::atomic<int> made = 0;     ///< ever
    std::atomic<int> pictures = 0; ///< made

    void set(bool FakeVideo::* what, bool on) {
        {
            const std::scoped_lock lock{mutex};
            this->*what = on;
        }
        wake.notify_all();
    }
    void tell(double time) {
        {
            const std::scoped_lock lock{mutex};
            now = time;
        }
        wake.notify_all();
    }
    [[nodiscard]] std::vector<double> seeksSoFar() {
        const std::scoped_lock lock{mutex};
        return seeks;
    }
};

/// The luma of the picture numbered `number` from 0, which is its red on screen.
[[nodiscard]] constexpr int lumaOf(int number) { return number % 250 + 5; }
/// The top left, the top right, the bottom left, the bottom right.
constexpr std::array<std::uint8_t, 4> quarterLumas{250, 170, 90, 20};
/// The sample of a time in the sound, and back.
constexpr double secondsPerSample = 10;

class FakeDecoder final : public video::Decoder {
public:
    explicit FakeDecoder(std::shared_ptr<FakeVideo> video, bool gpu = true) : m_video{std::move(video)}, m_gpu{gpu} {
        ++m_video->decoders;
        ++m_video->made;
    }
    ~FakeDecoder() override { --m_video->decoders; }
    FakeDecoder(const FakeDecoder&) = delete;
    FakeDecoder& operator=(const FakeDecoder&) = delete;
    FakeDecoder(FakeDecoder&&) = delete;
    FakeDecoder& operator=(FakeDecoder&&) = delete;

    std::expected<video::MediaInfo, std::string> open(const video::MediaSource& source) override {
        FakeVideo& v = *m_video;
        {
            const std::scoped_lock lock{v.mutex};
            v.opened = source.name;
            v.openedAs = source.kind;
            v.openedBytes.assign(reinterpret_cast<const char*>(source.bytes.data()), source.bytes.size());
        }
        if (!goOn(&FakeVideo::stallsOpen)) return std::unexpected{std::string{"cancelled"}};
        if (!v.openError.empty()) return std::unexpected{v.openError};
        if (!m_gpu && !v.softwareError.empty()) return std::unexpected{v.softwareError};
        m_track = m_wantedTrack = v.defaultTrack;
        return video::MediaInfo{.width = v.shownWidth > 0 ? v.shownWidth : v.width,
                                .height = v.height,
                                .rotation = v.rotation,
                                .duration = v.duration,
                                .frameInterval = 1 / v.rate,
                                .hasVideo = v.hasVideo,
                                .hasAudio = v.hasAudio,
                                .soundTracks = v.hasAudio ? v.soundTracks : std::vector<video::SoundTrack>{},
                                .soundTrack = v.defaultTrack,
                                .planes = v.planes};
    }
    std::expected<video::MediaItem, std::string> next() override {
        FakeVideo& v = *m_video;
        if (!goOn(&FakeVideo::stalls)) return std::unexpected{std::string{"cancelled"}};
        if (m_track != m_wantedTrack) return std::unexpected{std::string{"another sound, and no seek"}};
        const double end = std::numeric_limits<double>::infinity();
        const double picture = v.hasVideo && m_pictures && m_picture < pictureCount()
                                   ? v.pictureFrom + m_picture / v.rate
                                   : end;
        const double sound = v.hasAudio && m_sound < soundFrames() ? static_cast<double>(m_sound) / audio::mixRate : end;
        if (picture == end && sound == end) return video::MediaEnd{};
        if (std::min(picture, sound) >= v.failsAt) return std::unexpected{std::string{"broken data"}};
        if (v.swallows && picture < sound) {
            ++m_picture;
            return next();
        }
        if (picture < sound && v.pictureTakes > 0) return makeSlowly(sound);
        if (picture < sound) return makePicture(picture);
        return makeSound(sound);
    }
    void setPace(video::Pace* pace) override { m_pace = pace; }
    bool seek(double seconds) override {
        FakeVideo& v = *m_video;
        {
            const std::scoped_lock lock{v.mutex};
            v.seeks.push_back(seconds);
        }
        if (v.seeking != FakeVideo::Seeks::Work) {
            m_tried = true;
            return false;
        }
        const int at = static_cast<int>(std::floor((seconds - v.pictureFrom) * v.rate + 1e-6));
        m_picture = std::max(0, std::min(at, pictureCount() - 1) / v.keyEvery * v.keyEvery);
        m_sound = std::min(static_cast<int>(seconds * audio::mixRate) / chunk * chunk, soundFrames());
        m_track = m_wantedTrack;
        m_ready.reset();
        return true;
    }
    bool seekable() const override {
        return m_video->seeking != FakeVideo::Seeks::Refused &&
               !(m_video->seeking == FakeVideo::Seeks::RefusedLate && m_tried);
    }
    bool chooseSound(std::size_t track) override {
        if (track >= m_video->soundTracks.size() || track == m_video->undecodable) return false;
        m_wantedTrack = track;
        return true;
    }
    double loadedUntil() override { return m_video->loadedUntil; }
    void dropPictures() override { m_pictures = false; }
    [[nodiscard]] video::Decoding decoding() const override {
        if (!m_video->hasGpu) return m_video->decoding;
        return m_gpu ? video::Decoding::Gpu : video::Decoding::Software;
    }
    void cancel() override {
        {
            const std::scoped_lock lock{m_video->mutex};
            m_cancelled = true;
        }
        m_video->wake.notify_all();
    }

private:
    static constexpr int chunk = 1024;

    [[nodiscard]] int pictureCount() const { return static_cast<int>(std::lround(m_video->seconds * m_video->rate)); }
    [[nodiscard]] int soundFrames() const {
        return static_cast<int>(std::lround(m_video->soundSeconds * audio::mixRate));
    }
    bool goOn(bool FakeVideo::* stall) {
        FakeVideo& v = *m_video;
        std::unique_lock lock{v.mutex};
        v.wake.wait(lock, [&] { return !(v.*stall) || (m_cancelled && !v.deaf); });
        return !m_cancelled;
    }
    /// The next picture when it is done, or the sound at `sound` where the pace wants that before.
    std::expected<video::MediaItem, std::string> makeSlowly(double sound) {
        FakeVideo& v = *m_video;
        const double never = -std::numeric_limits<double>::infinity();
        video::Pace* const pace = v.followsPace ? m_pace : nullptr;
        std::unique_lock lock{v.mutex};
        while (!m_cancelled) {
            lock.unlock(); // the pace has a lock of its own, which cancel() is called under
            const double late = pace ? pace->late() : never;
            const bool soundFirst = pace && std::isfinite(sound) && pace->soundFirst();
            lock.lock();
            const int due = late == never ? 0 : static_cast<int>(std::floor((late - v.pictureFrom) * v.rate + 1e-6));
            if (const int key = std::min(due, pictureCount() - 1) / v.keyEvery * v.keyEvery; key > m_picture) {
                m_picture = key;
                m_ready.reset();
            }
            if (!std::isfinite(sound) && late >= v.pictureFrom + (pictureCount() - 1) / v.rate) {
                m_picture = pictureCount();
                return video::MediaEnd{};
            }
            if (!m_ready) m_ready = v.now + v.pictureTakes;
            if (v.now >= *m_ready) {
                m_ready.reset();
                return makePicture(v.pictureFrom + m_picture / v.rate);
            }
            if (soundFirst) return makeSound(sound);
            v.wake.wait_for(lock, std::chrono::milliseconds{1});
        }
        return std::unexpected{std::string{"cancelled"}};
    }
    video::MediaItem makePicture(double time) {
        const auto size = static_cast<std::size_t>(m_video->width) * static_cast<std::size_t>(m_video->height);
        auto memory = std::make_shared<std::vector<std::uint8_t>>(size + size / 2, std::uint8_t{128});
        std::fill_n(memory->data(), size, static_cast<std::uint8_t>(lumaOf(m_picture)));
        for (int y = 0; m_video->marked && y < m_video->height / 2; ++y)
            std::fill_n(memory->data() + y * m_video->width, m_video->width / 2, std::uint8_t{255});
        for (int y = 0; m_video->quartered && y < m_video->height; ++y)
            for (int x = 0; x < m_video->width; ++x)
                memory->data()[y * m_video->width + x] =
                    quarterLumas[(y * 2 >= m_video->height ? 2U : 0U) + (x * 2 >= m_video->width ? 1U : 0U)];
        ++m_picture;
        ++m_video->pictures;
        return video::Frame{.time = time,
                            .width = m_video->width,
                            .height = m_video->height,
                            .layout = video::PixelLayout::Nv12,
                            .planes = {{{.data = memory->data(), .stride = m_video->width},
                                        {.data = memory->data() + size, .stride = m_video->width}}},
                            .color = {.fullRange = true},
                            .rotation = m_video->rotation,
                            .keepAlive = memory};
    }
    video::MediaItem makeSound(double time) {
        const int frames = std::min(chunk, soundFrames() - m_sound);
        video::SoundChunk made{.time = time};
        made.samples.reserve(static_cast<std::size_t>(frames) * 2);
        for (int i = 0; i < frames; ++i) {
            const auto value =
                static_cast<float>(static_cast<double>(m_sound + i) / audio::mixRate / secondsPerSample);
            made.samples.push_back(m_track == 0 ? value : -value);
            made.samples.push_back(value);
        }
        m_sound += frames;
        return made;
    }

    std::shared_ptr<FakeVideo> m_video;
    bool m_gpu;
    video::Pace* m_pace = nullptr;
    std::optional<double> m_ready{}; ///< when the picture under way is done, on the test's clock
    int m_picture = 0;
    int m_sound = 0;
    std::size_t m_track = 0;
    std::size_t m_wantedTrack = 0; ///< from the next seek on
    bool m_pictures = true;
    bool m_tried = false; ///< a seek
    bool m_cancelled = false; ///< under the video's mutex
};

} // namespace imlui::test
