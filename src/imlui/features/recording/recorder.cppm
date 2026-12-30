// The recorder of a camera whose frames come in memory (imlui.features.camera.recording): it takes them on the camera's
// thread (FrameTap) and has a thread of its own, one for a recording, that gives them and the microphone's sound to an
// Encoder.
//
// One clock: a picture's time is the camera's own, which a CaptureClock of the recording puts on the steady clock that
// captured sound is timed on. The first picture after the encoder is ready is the recording's 0; sound before it is
// left out.
//
// Whatever is slow, the camera isn't held up and nothing piles up: a few pictures wait for the encoder, and those that
// come while they do are left out, which a player shows as the one before standing longer. Sound is never left out for
// that. Where it is missing (a microphone that says nothing for a moment) there is silence, so that a player has the
// two together.
//
// The file is written next to its place, as `<path>.partial`, and gets its name once it is whole: there is a file that
// plays, or none. A program that crashes leaves the partial one.
//
// An encoder that fails doesn't take the recording with it. A GPU's that does so in the first moment is replaced by the
// one in software, which begins the file anew. Later the recording ends (EndedBy::Failed) with what was in the file:
// its index has one encoder's parameters, so another can't go on with it. A disk that gets full is seen before it is,
// while there is room for that index.
export module imlui.features.recording.recorder;

import std;

import imlui.diag.cache_registry;
import imlui.features.audio.capture;
import imlui.features.audio.capture_clock;
import imlui.features.audio.mix_format;
import imlui.features.camera.recording;
import imlui.features.recording.bit_rates;
import imlui.features.recording.encoder;
import imlui.features.recording.nv12;
import imlui.features.recording.platform_encoder;
import imlui.features.recording.sound_track;
import imlui.features.recording.whole_mp4;
import imlui.features.video.frame;
import imlui.features.video.planes;
import imlui.log;
import imlui.platform.leak_report;
import imlui.runtime.frame_request;
import imlui.runtime.main_thread;

export namespace imlui::recording {

/// Whether `path` can be a recording's: it ends in .mp4, in any case.
[[nodiscard]] bool isRecordingPath(std::string_view path);

using MadeEncoder = std::expected<std::unique_ptr<Encoder>, std::string>;

/// Why nothing can be recorded here; empty: it can.
[[nodiscard]] std::string recorderUnsupported();

/// Starts a recording of the frames its tap gets. `frameRate` as the camera says it, 0: it doesn't. The message when
/// there is no encoder. Main thread.
struct StartedRecording {
    std::shared_ptr<camera::Recording> recording;
    std::shared_ptr<camera::FrameTap> tap;
};
[[nodiscard]] std::expected<StartedRecording, std::string> startRecording(camera::RecordingPlan plan, double frameRate);

/// Waits until the files of the recordings that ended are finished, `most` at most: the app is about to stop for a
/// while (a phone's, in the background). Main thread.
void waitForRecordings(std::chrono::milliseconds most);
/// The program ends: the same, after which a recording whose encoder hangs is left as it is.
void shutdownRecordings();
/// The recordings whose thread isn't done (tests).
[[nodiscard]] std::size_t recordingThreads();

/// Tests: makes the encoders from now on, as platformEncoder() does; null: the platform's.
void setEncoderMaker(std::function<MadeEncoder(PlatformEncoderOptions)> make);
/// Tests: the bytes that are free on every disk from now on; null: what the system says.
void setFreeSpace(std::function<std::uintmax_t()> free);

} // namespace imlui::recording

module :private;

namespace imlui::recording {

using camera::EndedBy;
using camera::RecordedVideo;
using camera::RecordingPlan;

namespace {

/// Pictures that wait for the encoder; at 1920 x 1080 each is 3 MB.
constexpr std::size_t picturesWaiting = 6;
/// The least from a picture to the next (seconds); one that comes sooner is left out.
constexpr double leastStep = 0.001;
/// Sound that is further behind the pictures than this won't come (seconds): silence is put in its place, but for the
/// last of it.
constexpr double soundLate = 0.5;
constexpr double soundLateLeft = 0.25;
/// How much of the sound before the first picture is kept, which came later than it was taken (seconds).
constexpr double soundEarly = 0.5;
/// How long after the sound's end the camera's may come for the same reason.
constexpr std::chrono::milliseconds togetherWait{100};
/// How long the last of the sound is waited for once a recording ends.
constexpr std::chrono::milliseconds lastSoundWait{200};
/// How often the recording's thread looks for sound.
constexpr std::chrono::milliseconds soundLook{10};
/// The last picture is seen for as long as the one before it, but no longer than this (seconds).
constexpr double lastPicture = 0.25;
/// For a camera that doesn't say its rate.
constexpr double guessedRate = 30;
/// A GPU's encoder that fails before this much is recorded (seconds) hands over to software.
constexpr double firstMoment = 1;
/// How often the disk's free space is looked at.
constexpr std::chrono::seconds spaceLook{1};
/// What the disk keeps free for the file's end (bytes): its index, which grows with the time, and what the encoder and
/// the muxer still hold (seconds of it).
constexpr double spaceForTheEnd = 16e6;
constexpr double indexOfASecond = 5000;
constexpr double heldSeconds = 2;
/// shutdownRecordings() waits this long at most.
constexpr std::chrono::seconds shutdownWait{5};

std::function<MadeEncoder(PlatformEncoderOptions)>& encoderMaker() {
    static std::function<MadeEncoder(PlatformEncoderOptions)> maker;
    return maker;
}

MadeEncoder makeEncoder(PlatformEncoderOptions options = {}) {
    return encoderMaker() ? encoderMaker()(options) : platformEncoder(options);
}

std::function<std::uintmax_t()>& freeSpace() {
    static std::function<std::uintmax_t()> free;
    return free;
}

/// Of the disk `file` is on, in bytes; none: the system doesn't know.
std::optional<double> freeSpaceAt(const std::filesystem::path& file) {
    if (freeSpace()) return static_cast<double>(freeSpace()());
    std::error_code ec;
    const std::filesystem::space_info space = std::filesystem::space(file, ec);
    if (ec || space.capacity == 0) return std::nullopt;
    return static_cast<double>(space.available);
}

std::filesystem::path fromUtf8(std::string_view text) { return std::u8string{text.begin(), text.end()}; }

/// Posted from the recording's thread: a wake alone renders no frame.
void askFrameForRecording() { requestFrame(); }

/// What the camera's thread, the recording's and the main one share.
class RecorderState final : public camera::FrameTap {
public:
    RecorderState(RecordingPlan plan, double frameRate, std::unique_ptr<Encoder> encoder,
                  std::shared_ptr<audio::SoundFeed> feed, int channels)
        : m_plan{std::move(plan)}, m_frameRate{frameRate > 0 ? frameRate : guessedRate}, m_encoder{std::move(encoder)},
          m_feed{std::move(feed)}, m_channels{channels} {
        m_zoom = m_plan.zoom;
    }

    // ---- any thread
    void end(EndedBy why, std::string message);
    void setZoom(double zoom) { m_zoom = zoom; }
    [[nodiscard]] bool going() const { return !m_over; }
    [[nodiscard]] double time() const { return m_time; }
    [[nodiscard]] const std::string& path() const { return m_plan.path; }

    // ---- the camera's
    bool frame(const video::Frame& frame, double now) override;

    // ---- the recording's
    void run();

private:
    struct Kind {
        int width = 0;
        int height = 0;
        video::Rotation rotation = video::Rotation::None;
    };
    using Done = std::expected<void, std::string>;

    /// Records until the end, whatever it is, and has the file finished. The message: there is none.
    [[nodiscard]] Done record(const std::filesystem::path& partial);
    /// Has the encoder make the file, for pictures as the first one.
    [[nodiscard]] Done open(const std::filesystem::path& partial);
    /// A file begun anew by the encoder in software, where the GPU's failed for `why`; else that.
    [[nodiscard]] Done beginAgain(const std::filesystem::path& partial, Done why);
    [[nodiscard]] bool mayBeginAgain() const { return m_encoder->onGpu() && m_last < firstMoment; }
    /// After a failure for `why`: a whole file with what is in it. The message: there is none.
    [[nodiscard]] Done rescue(const std::filesystem::path& partial, const std::string& why);
    [[nodiscard]] bool diskFull(const std::filesystem::path& partial);
    [[nodiscard]] Done write(video::StoredFrame picture);
    /// Gives the sound that is there, waiting for the first of it.
    [[nodiscard]] Done writeSound(std::chrono::milliseconds wait);
    void soundLost(const std::string& why);
    [[nodiscard]] Done giveSound();
    [[nodiscard]] Done finishSound();
    [[nodiscard]] std::expected<RecordedVideo, std::string> place(const std::filesystem::path& partial) const;
    [[nodiscard]] bool wanted() const { return !m_plan.cancelled.stop_requested(); }

    RecordingPlan m_plan;
    double m_frameRate;

    mutable std::mutex m_mutex;
    std::condition_variable m_wake;
    // Under the mutex.
    std::optional<Kind> m_kind; ///< the first frame's
    bool m_ready = false;       ///< the encoder is open
    std::deque<video::StoredFrame> m_pictures;
    std::vector<std::vector<std::uint8_t>> m_spare; ///< the pixels of pictures that were written
    EndedBy m_endedBy = EndedBy::Stopped;
    std::string m_message;

    std::atomic<bool> m_over = false; ///< set under it
    std::atomic<double> m_time = 0;
    std::atomic<double> m_zoom = 1; ///< Recording::setZoom()'s

    // The camera's thread alone.
    audio::CaptureClock m_clock;
    double m_missing = 0;              ///< what the camera's clock left out so far
    std::vector<std::uint8_t> m_whole; ///< the pixels of a picture before it was zoomed

    // The recording's.
    std::unique_ptr<Encoder> m_encoder;
    std::shared_ptr<audio::SoundFeed> m_feed; ///< none: no sound, or no more
    int m_channels;                           ///< 0: no sound
    std::optional<SoundTrack> m_track;
    std::vector<std::int16_t> m_samples; ///< for the encoder
    /// What came last before the first picture did: it may be of its time. And while the file may begin anew.
    std::deque<audio::SoundBlock> m_early;
    bool m_written = false; ///< a picture is in the file
    double m_bytes = 0;     ///< a second, about
    std::chrono::steady_clock::time_point m_spaceSeen{};
    std::optional<double> m_start; ///< the first picture's time
    double m_last = 0;             ///< the last one's, from the start
    double m_step = 0;             ///< from the one before to it
    std::atomic<int> m_leftOut = 0;
};

void RecorderState::end(EndedBy why, std::string message) {
    {
        const std::scoped_lock lock{m_mutex};
        if (m_over) return;
        m_endedBy = why;
        m_message = std::move(message);
        m_over = true;
    }
    m_wake.notify_all();
    if (why != EndedBy::Stopped && why != EndedBy::Off) post(&askFrameForRecording); // nobody else knows yet
}

bool RecorderState::frame(const video::Frame& frame, double now) {
    if (m_over) return false;
    const double time = m_clock.at(frame.time + m_missing, now);
    m_missing += m_clock.takeMissing();
    std::vector<std::uint8_t> pixels;
    {
        const std::scoped_lock lock{m_mutex};
        if (!m_kind) {
            m_kind = {.width = frame.width, .height = frame.height, .rotation = frame.rotation};
            m_wake.notify_all();
        }
        if (!m_ready) return true;
        if (m_kind->width == frame.width && m_kind->height == frame.height) {
            if (m_pictures.size() >= picturesWaiting) {
                ++m_leftOut;
                return true;
            }
            if (!m_spare.empty()) {
                pixels = std::move(m_spare.back());
                m_spare.pop_back();
            }
        }
    }
    if (m_kind->width != frame.width || m_kind->height != frame.height) { // written once, by this thread
        end(EndedBy::Changed, "the camera's pictures have another size now");
        return false;
    }
    // The file has one turn, the first picture's: a phone turned since is seen turned, and mirrored the same way.
    video::Frame asFirst = frame;
    asFirst.rotation = m_kind->rotation;
    const double zoom = m_zoom;
    std::optional<video::StoredFrame> picture =
        toNv12(asFirst, m_plan.mirrored, std::move(zoom > 1 ? m_whole : pixels));
    if (!picture) return true; // a damaged one
    if (zoom > 1) {
        video::StoredFrame zoomed = zoomedNv12(*picture, zoom, std::move(pixels));
        m_whole = std::move(picture->pixels);
        picture = std::move(zoomed);
    }
    picture->time = time;
    {
        const std::scoped_lock lock{m_mutex};
        if (m_over) return false;
        m_pictures.push_back(std::move(*picture));
    }
    m_wake.notify_all();
    return true;
}

std::expected<void, std::string> RecorderState::giveSound() {
    if (m_samples.empty()) return {};
    Done given = m_encoder->sound(m_samples);
    m_samples.clear();
    return given;
}

std::expected<void, std::string> RecorderState::writeSound(std::chrono::milliseconds wait) {
    if (!m_feed) return {};
    // Far ahead of pictures that don't come, it waits in the feed.
    while (!m_track || m_track->until() < *m_start + m_last + soundLate) {
        auto block = m_feed->read(wait);
        if (!block) {
            soundLost(block.error());
            break;
        }
        if (!*block) break;
        wait = std::chrono::milliseconds{0};
        if (m_track) m_track->add(**block, m_samples);
        if (m_track && !mayBeginAgain()) {
            m_early.clear();
            continue;
        }
        m_early.push_back(std::move(**block));
        while (m_early.front().time < m_early.back().time - soundEarly)
            m_early.pop_front();
    }
    return giveSound();
}

void RecorderState::soundLost(const std::string& why) {
    m_feed.reset();
    {
        // The microphone goes off with the camera, as the app leaves the foreground: then that is why.
        std::unique_lock lock{m_mutex};
        if (m_wake.wait_for(lock, togetherWait, [this] { return m_over.load(); })) return;
    }
    end(EndedBy::Lost, "the sound ended: " + why);
}

std::expected<void, std::string> RecorderState::write(video::StoredFrame picture) {
    const bool first = !m_start;
    if (first) {
        m_start = picture.time;
        if (m_channels > 0) m_track.emplace(picture.time, m_channels);
        for (const audio::SoundBlock& block : m_early)
            m_track->add(block, m_samples);
    }
    const double time = picture.time - *m_start;
    if (!first && time < m_last + leastStep) return {};
    picture.time = time;
    m_step = time - m_last;
    m_last = time;
    if (Done written = m_encoder->picture(video::planesOf(picture)); !written) return written;
    m_written = true;
    m_time = time;
    {
        const std::scoped_lock lock{m_mutex};
        m_spare.push_back(std::move(picture.pixels));
    }
    if (!m_track || m_track->until() > *m_start + time - soundLate) return {};
    // After pictures that didn't come for a while: it waited for them.
    if (Done given = writeSound(std::chrono::milliseconds{0}); !given) return given;
    if (m_track->until() > *m_start + time - soundLate) return {};
    m_track->silenceUntil(*m_start + time - soundLateLeft, m_samples);
    return giveSound();
}

/// The sound up to where the last picture ends, at least.
std::expected<void, std::string> RecorderState::finishSound() {
    if (!m_track) return {};
    const double end = *m_start + m_last + m_step;
    const auto until = std::chrono::steady_clock::now() + lastSoundWait;
    while (m_feed && m_track->until() < end && std::chrono::steady_clock::now() < until)
        if (Done given = writeSound(soundLook); !given) return given;
    m_track->silenceUntil(end, m_samples);
    return giveSound();
}

bool RecorderState::diskFull(const std::filesystem::path& partial) {
    const auto now = std::chrono::steady_clock::now();
    if (now < m_spaceSeen + spaceLook) return false;
    m_spaceSeen = now;
    const std::optional<double> free = freeSpaceAt(partial);
    return free && *free < spaceForTheEnd + m_time * indexOfASecond + m_bytes * heldSeconds;
}

std::expected<void, std::string> RecorderState::open(const std::filesystem::path& partial) {
    Kind kind;
    {
        const std::scoped_lock lock{m_mutex};
        kind = *m_kind;
    }
    const int width = evenSide(kind.width);
    const int height = evenSide(kind.height);
    const BitRates bits = bitRates(m_plan.quality, width, height, m_frameRate);
    m_bytes = (bits.video + bits.sound) / 8.0;
    return m_encoder->open({.path = partial,
                            .width = width,
                            .height = height,
                            .frameRate = m_frameRate,
                            .color = encodedColor(height),
                            .rotation = kind.rotation,
                            .videoBits = bits.video,
                            .channels = m_channels,
                            .soundBits = bits.sound});
}

std::expected<void, std::string> RecorderState::beginAgain(const std::filesystem::path& partial, Done why) {
    if (!mayBeginAgain() || m_over || !wanted()) return why;
    MadeEncoder software = makeEncoder({.gpu = false});
    if (!software) return why;
    log::warn("recording: the GPU's encoder failed at once, software begins again: {}", why.error());
    m_encoder = std::move(*software); // the one before lets go of the file
    m_start.reset();
    m_track.reset();
    m_samples.clear();
    m_last = 0;
    m_step = 0;
    m_time = 0;
    m_written = false;
    if (Done opened = open(partial); !opened)
        return std::unexpected{std::format("{}; then, in software: {}", why.error(), opened.error())};
    return {};
}

std::expected<void, std::string> RecorderState::rescue(const std::filesystem::path& partial, const std::string& why) {
    {
        const std::scoped_lock lock{m_mutex};
        m_endedBy = EndedBy::Failed; // also of one that was stopped: its last is missing
        m_message = why;
    }
    if (!m_written) return std::unexpected{why};
    Done kept = m_encoder->rescue();
    m_encoder.reset(); // lets go of the file
    const std::optional<double> length = kept ? lengthOfMp4(partial) : std::nullopt;
    if (kept && !(length > 0)) kept = std::unexpected{std::string{"its file isn't whole"}};
    if (!kept) return std::unexpected{std::format("{}; what was recorded before can't be kept: {}", why, kept.error())};
    m_time = *length;
    log::warn("recording: '{}' ends after {:.1f} s: {}", m_plan.path, *length, why);
    return {};
}

std::expected<void, std::string> RecorderState::record(const std::filesystem::path& partial) {
    bool begins = false;
    {
        std::unique_lock lock{m_mutex};
        m_wake.wait(lock, [this] { return m_kind || m_over || !wanted(); });
        begins = m_kind && !m_over && wanted();
    }
    if (begins) {
        if (Done opened = open(partial); !opened) return opened;
        if (diskFull(partial)) return std::unexpected{std::string{"the file can't be written: the disk is full"}};
        const std::scoped_lock lock{m_mutex};
        m_ready = true;
    }
    for (;;) {
        std::optional<video::StoredFrame> picture;
        bool over = false;
        {
            std::unique_lock lock{m_mutex};
            const std::chrono::milliseconds look = m_feed ? soundLook : std::chrono::milliseconds{1000};
            (void)m_wake.wait_for(lock, look, [this] { return !m_pictures.empty() || m_over || !wanted(); });
            if (!wanted()) return {};
            over = m_over;
            if (!m_pictures.empty()) {
                picture = std::move(m_pictures.front());
                m_pictures.pop_front();
            }
        }
        if (!picture && over) break;
        Done done = picture ? write(std::move(*picture)) : Done{};
        if (done) done = writeSound(std::chrono::milliseconds{0});
        if (!done) done = beginAgain(partial, std::move(done));
        if (!done) return done;
        if (m_encoder->full()) end(EndedBy::Failed, "the file is as large as it can get here");
        if (begins && diskFull(partial)) end(EndedBy::Failed, "the disk is full");
    }
    if (!m_start) {
        const std::scoped_lock lock{m_mutex};
        return std::unexpected{m_message.empty() ? std::string{"it was stopped before its first picture"}
                                                 : "it ended before its first picture: " + m_message};
    }
    m_step = m_step > 0 ? std::min(m_step, lastPicture) : 1 / m_frameRate; // 0: there is one picture
    if (Done given = finishSound(); !given) return given;
    m_time = std::max(m_last + m_step, m_track ? m_track->until() - *m_start : 0.0);
    return m_encoder->finish(m_time);
}

/// The whole file gets its name.
std::expected<RecordedVideo, std::string> RecorderState::place(const std::filesystem::path& partial) const {
    std::error_code ec;
    const std::uintmax_t size = std::filesystem::file_size(partial, ec);
    if (!ec) std::filesystem::rename(partial, fromUtf8(m_plan.path), ec);
    if (ec)
        return std::unexpected{
            std::format("it can't be put at '{}' ({}); it is '{}.partial'", m_plan.path, ec.message(), m_plan.path)};
    const std::scoped_lock lock{m_mutex};
    const bool sideways =
        m_kind->rotation == video::Rotation::Clockwise90 || m_kind->rotation == video::Rotation::Clockwise270;
    const int width = evenSide(m_kind->width);
    const int height = evenSide(m_kind->height);
    return RecordedVideo{.path = m_plan.path,
                         .format = "mp4",
                         .duration = m_time,
                         .size = static_cast<std::int64_t>(size),
                         .width = sideways ? height : width,
                         .height = sideways ? width : height,
                         .ended = m_endedBy,
                         .message = m_message};
}

void RecorderState::run() {
    // It may come while this thread waits.
    const std::stop_callback wake{m_plan.cancelled, [this] {
                                      { const std::scoped_lock lock{m_mutex}; } // one about to wait does so first
                                      m_wake.notify_all();
                                  }};
    std::filesystem::path partial;
    std::expected<RecordedVideo, std::string> result;
    bool whole = false; ///< the file: it has its name, or keeps the partial one, as the result says
    try {
        partial = fromUtf8(m_plan.path + ".partial");
        Done done = record(partial);
        if (!done) {
            end(EndedBy::Failed, done.error()); // the camera's pictures aren't wanted meanwhile
            if (wanted()) done = rescue(partial, done.error());
        }
        m_encoder.reset(); // lets go of the file
        whole = done && wanted();
        if (whole)
            result = place(partial);
        else if (!done)
            result = std::unexpected{done.error()};
    } catch (const std::exception& e) { // no memory, a path that isn't UTF-8
        result = std::unexpected{std::string{e.what()}};
        whole = false;
    }
    m_encoder.reset();
    m_feed.reset();
    end(EndedBy::Failed, result ? std::string{} : result.error()); // one that was cancelled, or threw
    if (!whole) {
        std::error_code ec;
        std::filesystem::remove(partial, ec);
    }
    if (const int count = m_leftOut; count > 0)
        log::info("recording: {} pictures left out of the recording '{}': the encoder was slower than the camera",
                  count, m_plan.path);
    if (wanted() && m_plan.finished) m_plan.finished(std::move(result));
    m_plan.finished = nullptr;
}

struct RecordingThread {
    std::thread thread;
    std::shared_ptr<RecorderState> state;
    std::shared_ptr<audio::SoundCapture> sound; ///< let go of on the main thread
    std::shared_ptr<std::atomic<bool>> returning;
};

/// Never deleted: a thread still in it at the program's end must not be destroyed joinable.
std::vector<RecordingThread>& recorders() {
    static auto* const list = platform::newUntilExit<std::vector<RecordingThread>>();
    return *list;
}

const bool recordersRegistered =
    diag::registerCache("recording.threads", diag::Bound::ownedByElement(),
                        [](const diag::CacheContext&) { return diag::CacheSize{.entries = recorders().size()}; });

void joinFinishedRecordings() {
    std::erase_if(recorders(), [](RecordingThread& r) {
        if (!*r.returning) return false;
        r.thread.join();
        return true;
    });
}

void waitForEnded(std::chrono::milliseconds most) {
    const auto until = std::chrono::steady_clock::now() + most;
    const auto finishing = [] {
        joinFinishedRecordings();
        return std::ranges::any_of(recorders(), [](const RecordingThread& r) { return !r.state->going(); });
    };
    while (finishing() && std::chrono::steady_clock::now() < until)
        std::this_thread::sleep_for(std::chrono::milliseconds{2});
}

class FrameRecording final : public camera::Recording {
public:
    explicit FrameRecording(std::shared_ptr<RecorderState> state) : m_state{std::move(state)} {}
    ~FrameRecording() override { m_state->end(EndedBy::Off, "nobody records any more"); }
    void end(EndedBy why, std::string message) override { m_state->end(why, std::move(message)); }
    void setZoom(double zoom) override { m_state->setZoom(zoom); }
    [[nodiscard]] bool going() const override { return m_state->going(); }
    [[nodiscard]] double time() const override { return m_state->time(); }

private:
    std::shared_ptr<RecorderState> m_state;
};

} // namespace

bool isRecordingPath(std::string_view path) {
    constexpr std::string_view extension = ".mp4";
    if (path.size() <= extension.size() || path.contains('\0')) return false;
    return std::ranges::equal(path.substr(path.size() - extension.size()), extension, {},
                              [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; });
}

std::string recorderUnsupported() {
    const MadeEncoder made = makeEncoder();
    return made ? std::string{} : made.error();
}

std::expected<StartedRecording, std::string> startRecording(RecordingPlan plan, double frameRate) {
    MadeEncoder encoder = makeEncoder();
    if (!encoder) return std::unexpected{std::move(encoder.error())};
    if (std::ranges::any_of(recorders(), [&](const RecordingThread& r) { return r.state->path() == plan.path; }))
        return std::unexpected{std::format("the recording before to '{}' isn't finished yet", plan.path)};
    std::shared_ptr<audio::SoundCapture> sound = std::move(plan.sound);
    const int channels = sound ? std::clamp(sound->state().channels, 1, audio::mixChannels) : 0;
    auto state = std::make_shared<RecorderState>(std::move(plan), frameRate, std::move(*encoder),
                                                 sound ? sound->listen(channels) : nullptr, channels);
    auto returning = std::make_shared<std::atomic<bool>>(false);
    recorders().push_back({.thread = std::thread{[state, returning] mutable {
                               state->run();
                               state.reset();
                               *returning = true;
                               post(&joinFinishedRecordings);
                               post(&askFrameForRecording);
                           }},
                           .state = state,
                           .sound = std::move(sound),
                           .returning = returning});
    return StartedRecording{.recording = std::make_shared<FrameRecording>(state), .tap = state};
}

void waitForRecordings(std::chrono::milliseconds most) { waitForEnded(most); }

void shutdownRecordings() {
    for (const RecordingThread& r : recorders())
        r.state->end(EndedBy::Off, "the app ended");
    waitForEnded(shutdownWait);
    for (RecordingThread& r : recorders()) {
        log::warn("recording: '{}' isn't finished: its encoder doesn't end", r.state->path());
        r.thread.detach();
    }
    recorders().clear();
}

std::size_t recordingThreads() { return recorders().size(); }

void setEncoderMaker(std::function<MadeEncoder(PlatformEncoderOptions)> make) { encoderMaker() = std::move(make); }

void setFreeSpace(std::function<std::uintmax_t()> free) { freeSpace() = std::move(free); }

} // namespace imlui::recording
