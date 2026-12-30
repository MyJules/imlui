// imlui.features.recording.platform_encoder on Android: the NDK's codecs (AMediaCodec), one that encodes H.264 and one
// AAC, and its muxer (AMediaMuxer), which writes the MP4. Used synchronously on the recording's thread, pictures from
// memory: no surface, as a recording's pictures are there already.
//
// Pictures come as NV12 and go into the codec's own input buffer in the layout it says it has
// (imlui.features.recording.codec_input). Several ways lead to an encoder: the device's or Android's own in software,
// whichever was asked for first, each with interleaved chroma, with planes, and with what it chooses itself
// ("flexible"). One that refuses the size or the layout makes way for the next; the size is never changed.
//
// The muxer starts once it knows both formats, which each encoder tells with its first output. What the other gave
// before waits here: no more than the recorder lets the sound and the pictures be apart.
//
// AAC begins with what only primes a decoder, 2048 samples with Android's own encoder, and neither the codec nor the
// muxer says so: a player would have all the sound 43 ms after its picture. Those two packets are left out. The others
// follow each other without a gap, so their times are counted: the codec's own are those of its input buffers.
//
// The muxer writes through a file that is open already, on a thread of its own, and Android 10's doesn't say when a
// write failed: whether the file is all there is looked at in the end (imlui.features.recording.whole_mp4).
module;

#include <errno.h>
#include <fcntl.h>
#include <media/NdkMediaCodec.h>
#include <media/NdkMediaError.h>
#include <media/NdkMediaFormat.h>
#include <media/NdkMediaMuxer.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>

module imlui.features.recording.platform_encoder;

import std;

import imlui.features.audio.mix_format;
import imlui.features.recording.codec_input;
import imlui.features.recording.encoder;
import imlui.features.recording.whole_mp4;
import imlui.features.video.codec_picture;
import imlui.features.video.frame;
import imlui.log;

namespace imlui::recording {

namespace {

constexpr double microseconds = 1e6;
/// How long one wait for a codec lasts, before the other's output is looked for.
constexpr std::int64_t waitMicroseconds = 5'000;
/// A codec that neither takes nor gives anything for this long is given up.
constexpr std::chrono::seconds stuckAfter{8};
/// A key frame this often (seconds): what a seek in the file goes to.
constexpr std::int32_t keyFrameEvery = 2;
/// The muxer's offsets have 32 bits and the NDK has no way to ask for more: past 4 GB it drops what it gets. A
/// recording ends before that, with room for the file's index.
constexpr std::int64_t mostBytes = 3'900'000'000;

constexpr const char* pictureMime = "video/avc";
constexpr const char* soundMime = "audio/mp4a-latm";

// MediaCodecInfo.CodecCapabilities' color formats, MediaFormat's color standards, transfers and ranges,
// CodecProfileLevel's AAC.
constexpr std::int32_t semiPlanarYuv420 = 21;
constexpr std::int32_t planarYuv420 = 19;
constexpr std::int32_t flexibleYuv420 = 0x7F420888;
constexpr std::int32_t standardBt709 = 1;
constexpr std::int32_t standardBt601Ntsc = 4;
constexpr std::int32_t transferSdr = 3;
constexpr std::int32_t rangeLimited = 2;
constexpr std::int32_t aacLowComplexity = 2;

/// Of a packet of AAC-LC, for one channel.
constexpr std::int64_t samplesOfPacket = 1024;
constexpr std::int64_t primingPackets = 2;

struct EncoderDeleter {
    void operator()(AMediaFormat* format) const { AMediaFormat_delete(format); }
    void operator()(AMediaCodec* codec) const { AMediaCodec_delete(codec); }
    void operator()(AMediaMuxer* muxer) const { AMediaMuxer_delete(muxer); }
};
using TrackFormat = std::unique_ptr<AMediaFormat, EncoderDeleter>;
using EncodingCodec = std::unique_ptr<AMediaCodec, EncoderDeleter>;
using Muxer = std::unique_ptr<AMediaMuxer, EncoderDeleter>;
using Done = std::expected<void, std::string>;

std::int32_t numberOf(const TrackFormat& format, const char* key, std::int32_t otherwise = 0) {
    std::int32_t value = 0;
    return format && AMediaFormat_getInt32(format.get(), key, &value) ? value : otherwise;
}

/// The file being written, closed at the end.
class WrittenFile {
public:
    WrittenFile() = default;
    ~WrittenFile() {
        if (m_number >= 0) close(m_number);
    }
    WrittenFile(const WrittenFile&) = delete;
    WrittenFile& operator=(const WrittenFile&) = delete;

    /// Makes it anew: 0, or why not (errno).
    [[nodiscard]] int open(const std::filesystem::path& path) {
        constexpr mode_t everybodyByUmask = 0666;
        m_number = ::open(path.c_str(), O_CREAT | O_TRUNC | O_RDWR | O_CLOEXEC, everybodyByUmask);
        return m_number < 0 ? errno : 0;
    }
    [[nodiscard]] int number() const { return m_number; }
    [[nodiscard]] bool whole() const {
        struct stat about{};
        return fstat(m_number, &about) == 0 &&
               isWholeMp4(static_cast<std::uint64_t>(about.st_size), [this](std::uint64_t offset,
                                                                            std::span<std::uint8_t> out) {
                   return pread64(m_number, out.data(), out.size(), static_cast<off64_t>(offset)) == std::ssize(out);
               });
    }
    [[nodiscard]] bool diskFull() const {
        constexpr std::uint64_t next = 1024 * 1024; // a large picture, which the muxer writes at once
        struct statvfs disk{};
        return fstatvfs(m_number, &disk) == 0 && std::uint64_t{disk.f_bavail} * disk.f_frsize < next;
    }

private:
    int m_number = -1;
};

/// One of Android's own encoders, in software, which every device has: by its name, or the one Android 10 may have it
/// under.
EncodingCodec softwareEncoder(const char* name, const char* before) {
    EncodingCodec codec{AMediaCodec_createCodecByName(name)};
    if (!codec) codec.reset(AMediaCodec_createCodecByName(before));
    return codec;
}

std::string codecName(AMediaCodec* codec) {
    char* name = nullptr;
    if (AMediaCodec_getName(codec, &name) != AMEDIA_OK || !name) return "an encoder";
    const std::string said{name};
    AMediaCodec_releaseName(codec, name);
    return said;
}

int degreesOf(video::Rotation rotation) {
    switch (rotation) {
    case video::Rotation::None: break;
    case video::Rotation::Clockwise90: return 90;
    case video::Rotation::Clockwise180: return 180;
    case video::Rotation::Clockwise270: return 270;
    }
    return 0;
}

std::unexpected<std::string> failure(std::string_view what, media_status_t status) {
    return std::unexpected{std::format("{} ({})", what, static_cast<int>(status))};
}

class AndroidEncoder final : public Encoder {
public:
    explicit AndroidEncoder(PlatformEncoderOptions options) : m_gpu{options.gpu}, m_breaksAt{options.breaksAt} {}

    Done open(const EncoderPlan& plan) override;
    Done picture(const video::Frame& picture) override;
    Done sound(std::span<const std::int16_t> samples) override;
    Done finish(double duration) override;
    Done rescue() override;
    [[nodiscard]] bool onGpu() const override { return m_onDevice; }
    [[nodiscard]] bool full() const override { return m_put >= mostBytes; }

private:
    /// One of the file's two, from its encoder on.
    struct Track {
        EncodingCodec codec{};  ///< none: not there
        TrackFormat format{};   ///< the encoder's, as soon as it told it
        std::size_t number = 0; ///< the muxer's
        std::int64_t last = -1; ///< the last sample's time
        bool ended = false;     ///< it gave its last
        [[nodiscard]] bool there() const { return codec != nullptr; }
    };
    /// What an encoder gave before the muxer could start.
    struct Sample {
        Track* track = nullptr;
        std::vector<std::uint8_t> bytes{};
        AMediaCodecBufferInfo about{};
    };
    struct Input {
        std::size_t index = 0;
        std::span<std::uint8_t> buffer{};
    };

    [[nodiscard]] Done openPictures();
    [[nodiscard]] Done startPictures(EncodingCodec codec, std::int32_t colors);
    [[nodiscard]] Done openSound();
    /// The next input buffer of the track's codec. What both give meanwhile is taken, as neither goes on without.
    [[nodiscard]] std::expected<Input, std::string> input(Track& track);
    [[nodiscard]] Done queue(Track& track, const Input& input, std::size_t bytes, double time);
    [[nodiscard]] Done end(Track& track, double time);
    /// Takes what the track's encoder has, waiting for the first of it; whether there was something.
    [[nodiscard]] std::expected<bool, std::string> take(Track& track, std::int64_t wait);
    [[nodiscard]] Done takeBoth();
    /// The time of the sound encoder's next packet; false for one that isn't the recording's.
    [[nodiscard]] bool timePacket(AMediaCodecBufferInfo& about);
    [[nodiscard]] Done startMuxer();
    /// The file's end, its last picture seen until then (microseconds).
    [[nodiscard]] Done close(std::int64_t until);
    [[nodiscard]] Done put(Track& track, const std::uint8_t* bytes, const AMediaCodecBufferInfo& about);
    /// The message for a muxer that failed.
    [[nodiscard]] std::unexpected<std::string> notWritten(std::string_view what, media_status_t status) const;

    bool m_gpu;
    bool m_onDevice = false; ///< the encoder is the device's own, not one of Android's in software
    int m_breaksAt;
    int m_count = 0; ///< the pictures that came
    EncoderPlan m_plan;
    WrittenFile m_file; ///< goes after the muxer
    Muxer m_muxer;
    bool m_started = false;
    Track m_pictures;
    Track m_sound;
    video::CodecPicture m_layout; ///< of the pictures' input buffers
    std::deque<Sample> m_waiting;
    std::int64_t m_put = 0;                                             ///< bytes the muxer got
    std::int64_t m_packets = 0;                                         ///< of the sound, that its encoder gave
    std::int64_t m_soundFrames = 0;                                     ///< that it got
    std::int64_t m_soundEnd = std::numeric_limits<std::int64_t>::max(); ///< the recording's, once it is over
};

Done AndroidEncoder::open(const EncoderPlan& plan) {
    m_plan = plan;
    if (const int reason = m_file.open(plan.path); reason != 0) {
        constexpr std::string_view what = "the file can't be written: ";
        switch (reason) {
        case ENOENT:
        case ENOTDIR: return std::unexpected{std::format("{}no such folder", what)};
        case EACCES:
        case EPERM:
        case EROFS: return std::unexpected{std::format("{}it isn't allowed there", what)};
        case ENOSPC: return std::unexpected{std::format("{}the disk is full", what)};
        default: return std::unexpected{std::format("{}{}", what, std::generic_category().message(reason))};
        }
    }
    m_muxer.reset(AMediaMuxer_new(m_file.number(), AMEDIAMUXER_OUTPUT_FORMAT_MPEG_4));
    if (!m_muxer) return std::unexpected{std::string{"the file can't be written: Android has no muxer for it"}};
    if (const media_status_t status = AMediaMuxer_setOrientationHint(m_muxer.get(), degreesOf(plan.rotation));
        status != AMEDIA_OK)
        return failure("the file can't say how its picture is turned", status);
    if (Done opened = openPictures(); !opened) return opened;
    return plan.channels > 0 ? openSound() : Done{};
}

Done AndroidEncoder::openPictures() {
    std::string why;
    for (const bool software : {!m_gpu, m_gpu})
        for (const std::int32_t colors : {semiPlanarYuv420, planarYuv420, flexibleYuv420}) {
            Done started = startPictures(software ? softwareEncoder("c2.android.avc.encoder", "OMX.google.h264.encoder")
                                                  : EncodingCodec{AMediaCodec_createEncoderByType(pictureMime)},
                                         colors);
            if (!started) {
                if (why.empty()) why = std::move(started.error()); // the wanted one's own reason
                continue;
            }
            if (software == m_gpu) log::info("recording: another encoder: {}", why);
            const std::string name = codecName(m_pictures.codec.get());
            m_onDevice = !software && !name.starts_with("c2.android.") && !name.starts_with("OMX.google.");
            log::info("recording: {} x {}, {} kbit/s, encoded by {}, color format {}", m_plan.width, m_plan.height,
                      m_plan.videoBits / 1000, name, colors);
            return {};
        }
    return std::unexpected{std::move(why)};
}

Done AndroidEncoder::startPictures(EncodingCodec codec, std::int32_t colors) {
    if (!codec) return std::unexpected{std::string{"Android has no encoder for H.264"}};
    const TrackFormat format{AMediaFormat_new()};
    AMediaFormat* const f = format.get();
    AMediaFormat_setString(f, AMEDIAFORMAT_KEY_MIME, pictureMime);
    AMediaFormat_setInt32(f, AMEDIAFORMAT_KEY_WIDTH, m_plan.width);
    AMediaFormat_setInt32(f, AMEDIAFORMAT_KEY_HEIGHT, m_plan.height);
    AMediaFormat_setInt32(f, AMEDIAFORMAT_KEY_COLOR_FORMAT, colors);
    AMediaFormat_setInt32(f, AMEDIAFORMAT_KEY_BIT_RATE, m_plan.videoBits);
    AMediaFormat_setInt32(f, AMEDIAFORMAT_KEY_FRAME_RATE,
                          std::max(1, static_cast<std::int32_t>(std::lround(m_plan.frameRate))));
    AMediaFormat_setInt32(f, AMEDIAFORMAT_KEY_I_FRAME_INTERVAL, keyFrameEvery);
    AMediaFormat_setInt32(f, "max-bframes", 0); // the muxer's times are those the pictures are seen at
    AMediaFormat_setInt32(f, AMEDIAFORMAT_KEY_COLOR_STANDARD,
                          m_plan.color.matrix == video::ColorMatrix::Bt709 ? standardBt709 : standardBt601Ntsc);
    AMediaFormat_setInt32(f, AMEDIAFORMAT_KEY_COLOR_TRANSFER, transferSdr);
    AMediaFormat_setInt32(f, AMEDIAFORMAT_KEY_COLOR_RANGE, rangeLimited);
    media_status_t status = AMediaCodec_configure(codec.get(), f, nullptr, nullptr, AMEDIACODEC_CONFIGURE_FLAG_ENCODE);
    if (status == AMEDIA_OK) status = AMediaCodec_start(codec.get());
    if (status != AMEDIA_OK)
        return failure(std::format("Android's encoder ({}) doesn't take pictures of {} x {}", codecName(codec.get()),
                                   m_plan.width, m_plan.height),
                       status);

    // How it wants them: padded, in one of its own layouts where it was free to choose.
    const TrackFormat given{AMediaCodec_getInputFormat(codec.get())};
    void* image = nullptr;
    std::size_t imageSize = 0;
    if (given && !AMediaFormat_getBuffer(given.get(), "image-data", &image, &imageSize)) image = nullptr;
    auto layout = video::codecPicture({.colorFormat = numberOf(given, AMEDIAFORMAT_KEY_COLOR_FORMAT, colors),
                                       .width = m_plan.width,
                                       .height = m_plan.height,
                                       .stride = numberOf(given, AMEDIAFORMAT_KEY_STRIDE),
                                       .sliceHeight = numberOf(given, AMEDIAFORMAT_KEY_SLICE_HEIGHT),
                                       .imageData = image ? std::span{static_cast<const std::byte*>(image), imageSize}
                                                          : std::span<const std::byte>{}});
    if (!layout)
        return std::unexpected{std::format("Android's encoder ({}) wants {}", codecName(codec.get()), layout.error())};
    m_layout = *layout;
    m_pictures.codec = std::move(codec);
    return {};
}

Done AndroidEncoder::openSound() {
    // Android's own, whose priming is known (primingPackets); it is little work.
    EncodingCodec codec = softwareEncoder("c2.android.aac.encoder", "OMX.google.aac.encoder");
    if (!codec) codec.reset(AMediaCodec_createEncoderByType(soundMime));
    if (!codec) return std::unexpected{std::string{"Android has no encoder for AAC"}};
    const TrackFormat format{AMediaFormat_new()};
    AMediaFormat* const f = format.get();
    AMediaFormat_setString(f, AMEDIAFORMAT_KEY_MIME, soundMime);
    AMediaFormat_setInt32(f, AMEDIAFORMAT_KEY_SAMPLE_RATE, audio::mixRate);
    AMediaFormat_setInt32(f, AMEDIAFORMAT_KEY_CHANNEL_COUNT, m_plan.channels);
    AMediaFormat_setInt32(f, AMEDIAFORMAT_KEY_BIT_RATE, m_plan.soundBits);
    AMediaFormat_setInt32(f, AMEDIAFORMAT_KEY_AAC_PROFILE, aacLowComplexity);
    media_status_t status = AMediaCodec_configure(codec.get(), f, nullptr, nullptr, AMEDIACODEC_CONFIGURE_FLAG_ENCODE);
    if (status == AMEDIA_OK) status = AMediaCodec_start(codec.get());
    if (status != AMEDIA_OK) return failure("Android's encoder doesn't take the sound", status);
    m_sound.codec = std::move(codec);
    return {};
}

std::unexpected<std::string> AndroidEncoder::notWritten(std::string_view what, media_status_t status) const {
    if (m_file.diskFull()) return std::unexpected{std::format("{}: the disk is full", what)};
    return failure(what, status);
}

Done AndroidEncoder::put(Track& track, const std::uint8_t* bytes, const AMediaCodecBufferInfo& about) {
    if (const media_status_t status = AMediaMuxer_writeSampleData(m_muxer.get(), track.number, bytes, &about);
        status != AMEDIA_OK)
        return notWritten("the file can't be written", status);
    m_put += about.size;
    return {};
}

Done AndroidEncoder::startMuxer() {
    for (Track* track : {&m_pictures, &m_sound}) {
        if (!track->there()) continue;
        const ssize_t number = AMediaMuxer_addTrack(m_muxer.get(), track->format.get());
        if (number < 0)
            return failure("the file doesn't take what Android's encoder makes", static_cast<media_status_t>(number));
        track->number = static_cast<std::size_t>(number);
    }
    if (const media_status_t status = AMediaMuxer_start(m_muxer.get()); status != AMEDIA_OK)
        return notWritten("the file can't be written", status);
    m_started = true;
    for (const Sample& sample : std::exchange(m_waiting, {}))
        if (Done written = put(*sample.track, sample.bytes.data(), sample.about); !written) return written;
    return {};
}

std::expected<bool, std::string> AndroidEncoder::take(Track& track, std::int64_t wait) {
    bool some = false;
    while (track.there() && !track.ended) {
        AMediaCodecBufferInfo about{};
        const ssize_t index = AMediaCodec_dequeueOutputBuffer(track.codec.get(), &about, std::exchange(wait, 0));
        if (index == AMEDIACODEC_INFO_TRY_AGAIN_LATER) break;
        some = true;
        if (index == AMEDIACODEC_INFO_OUTPUT_BUFFERS_CHANGED) continue;
        if (index == AMEDIACODEC_INFO_OUTPUT_FORMAT_CHANGED) {
            if (m_started) continue; // the file has the first one
            track.format.reset(AMediaCodec_getOutputFormat(track.codec.get()));
            if (m_pictures.format && (!m_sound.there() || m_sound.format))
                if (Done started = startMuxer(); !started) return std::unexpected{std::move(started.error())};
            continue;
        }
        std::size_t room = 0;
        const std::uint8_t* const buffer =
            index < 0 ? nullptr
                      : AMediaCodec_getOutputBuffer(track.codec.get(), static_cast<std::size_t>(index), &room);
        if (!buffer) return failure("Android's encoder failed", static_cast<media_status_t>(index));
        track.ended = (about.flags & AMEDIACODEC_BUFFER_FLAG_END_OF_STREAM) != 0;
        Done written;
        // The codec's configuration is in its format too.
        if (about.size > 0 && (about.flags & AMEDIACODEC_BUFFER_FLAG_CODEC_CONFIG) == 0 &&
            (&track == &m_pictures || timePacket(about))) {
            about.flags &= ~std::uint32_t{AMEDIACODEC_BUFFER_FLAG_END_OF_STREAM}; // said on its own (finish())
            track.last = about.presentationTimeUs;
            if (m_started) {
                written = put(track, buffer, about);
            } else {
                const std::uint8_t* const from = buffer + about.offset;
                about.offset = 0;
                m_waiting.push_back({.track = &track, .bytes = {from, from + about.size}, .about = about});
            }
        }
        AMediaCodec_releaseOutputBuffer(track.codec.get(), static_cast<std::size_t>(index), false);
        if (!written) return std::unexpected{std::move(written.error())};
    }
    return some;
}

bool AndroidEncoder::timePacket(AMediaCodecBufferInfo& about) {
    const std::int64_t from = (m_packets++ - primingPackets) * samplesOfPacket;
    if (from < 0 || from >= m_soundEnd) return false;
    about.presentationTimeUs = from * static_cast<std::int64_t>(microseconds) / audio::mixRate;
    return true;
}

Done AndroidEncoder::takeBoth() {
    for (Track* track : {&m_pictures, &m_sound})
        if (const auto taken = take(*track, 0); !taken) return std::unexpected{taken.error()};
    return {};
}

std::expected<AndroidEncoder::Input, std::string> AndroidEncoder::input(Track& track) {
    const auto until = std::chrono::steady_clock::now() + stuckAfter;
    for (;;) {
        if (Done taken = takeBoth(); !taken) return std::unexpected{std::move(taken.error())};
        const ssize_t index = AMediaCodec_dequeueInputBuffer(track.codec.get(), waitMicroseconds);
        if (index == AMEDIACODEC_INFO_TRY_AGAIN_LATER) {
            if (std::chrono::steady_clock::now() > until)
                return std::unexpected{std::string{"Android's encoder takes nothing any more"}};
            continue;
        }
        std::size_t room = 0;
        std::uint8_t* const buffer =
            index < 0 ? nullptr : AMediaCodec_getInputBuffer(track.codec.get(), static_cast<std::size_t>(index), &room);
        if (!buffer) return failure("Android's encoder failed", static_cast<media_status_t>(index));
        return Input{.index = static_cast<std::size_t>(index), .buffer = {buffer, room}};
    }
}

Done AndroidEncoder::queue(Track& track, const Input& input, std::size_t bytes, double time) {
    if (const media_status_t status = AMediaCodec_queueInputBuffer(
            track.codec.get(), input.index, 0, bytes, static_cast<std::uint64_t>(std::llround(time * microseconds)), 0);
        status != AMEDIA_OK)
        return failure("Android's encoder failed", status);
    return takeBoth();
}

Done AndroidEncoder::picture(const video::Frame& picture) {
    if (++m_count == m_breaksAt) (void)AMediaCodec_stop(m_pictures.codec.get());
    const auto room = input(m_pictures);
    if (!room) return std::unexpected{room.error()};
    if (!fillCodecInput(picture, m_layout, room->buffer))
        return std::unexpected{std::string{"Android's encoder has too little room for a picture"}};
    return queue(m_pictures, *room, std::min(codecInputSize(m_layout), room->buffer.size()), picture.time);
}

Done AndroidEncoder::sound(std::span<const std::int16_t> samples) {
    const auto channels = static_cast<std::size_t>(m_plan.channels);
    while (!samples.empty()) {
        const auto room = input(m_sound);
        if (!room) return std::unexpected{room.error()};
        const std::size_t count =
            std::min(samples.size(), room->buffer.size() / sizeof(std::int16_t) / channels * channels);
        if (count == 0) return std::unexpected{std::string{"Android's encoder has no room for the sound"}};
        std::memcpy(room->buffer.data(), samples.data(), count * sizeof(std::int16_t));
        if (Done queued = queue(m_sound, *room, count * sizeof(std::int16_t),
                                static_cast<double>(m_soundFrames) / audio::mixRate);
            !queued)
            return queued;
        m_soundFrames += static_cast<std::int64_t>(count / channels);
        samples = samples.subspan(count);
    }
    return {};
}

Done AndroidEncoder::end(Track& track, double time) {
    const auto room = input(track);
    if (!room) return std::unexpected{room.error()};
    if (const media_status_t status = AMediaCodec_queueInputBuffer(
            track.codec.get(), room->index, 0, 0, static_cast<std::uint64_t>(std::llround(time * microseconds)),
            AMEDIACODEC_BUFFER_FLAG_END_OF_STREAM);
        status != AMEDIA_OK)
        return failure("Android's encoder failed", status);
    return {};
}

Done AndroidEncoder::finish(double duration) {
    if (m_sound.there()) {
        m_soundEnd = m_soundFrames;
        // Android 10's encoder keeps the last of it, as much as its priming, unless more comes.
        const std::vector<std::int16_t> silence(
            static_cast<std::size_t>(primingPackets * samplesOfPacket * m_plan.channels));
        if (Done given = sound(silence); !given) return given;
        if (Done ended = end(m_sound, static_cast<double>(m_soundFrames) / audio::mixRate); !ended) return ended;
    }
    if (Done ended = end(m_pictures, duration); !ended) return ended;
    auto until = std::chrono::steady_clock::now() + stuckAfter;
    for (Track* track : {&m_pictures, &m_sound})
        while (track->there() && !track->ended) {
            const auto taken = take(*track, waitMicroseconds);
            if (!taken) return std::unexpected{taken.error()};
            if (*taken) until = std::chrono::steady_clock::now() + stuckAfter;
            if (std::chrono::steady_clock::now() > until)
                return std::unexpected{std::string{"Android's encoder doesn't come to its end"}};
        }
    if (!m_started) return std::unexpected{std::string{"Android's encoder made nothing of it"}};
    return close(std::llround(duration * microseconds));
}

Done AndroidEncoder::rescue() {
    if (!m_started) return std::unexpected{std::string{"Android's encoder made nothing of it yet"}};
    // The encoders gave what they had with each call. The last picture stands while there is sound.
    const std::int64_t picture = std::llround(microseconds / m_plan.frameRate);
    const std::int64_t packet = samplesOfPacket * static_cast<std::int64_t>(microseconds) / audio::mixRate;
    return close(std::max(m_pictures.last + picture, m_sound.last >= 0 ? m_sound.last + packet : 0));
}

Done AndroidEncoder::close(std::int64_t until) {
    // An empty sample at the end tells how long the last picture is seen.
    const AMediaCodecBufferInfo last{.offset = 0,
                                     .size = 0,
                                     .presentationTimeUs = std::max(m_pictures.last + 1, until),
                                     .flags = AMEDIACODEC_BUFFER_FLAG_END_OF_STREAM};
    constexpr std::uint8_t nothing = 0;
    if (Done written = put(m_pictures, &nothing, last); !written) return written;
    if (const media_status_t status = AMediaMuxer_stop(m_muxer.get()); status != AMEDIA_OK)
        return notWritten("the file can't be finished", status);
    if (!m_file.whole()) return notWritten("the file can't be finished", AMEDIA_ERROR_IO);
    return {};
}

} // namespace

std::expected<std::unique_ptr<Encoder>, std::string> platformEncoder(PlatformEncoderOptions options) {
    return std::make_unique<AndroidEncoder>(options);
}

} // namespace imlui::recording
