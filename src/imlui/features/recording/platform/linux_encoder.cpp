// imlui.features.recording.platform_encoder on Linux: the system's FFmpeg, loaded as the video feature's decoder loads
// it (imlui.features.video.linux_ffmpeg): an H.264 encoder of libavcodec's and its AAC one, and libavformat's MP4 file.
//
// Which H.264 encoder there is depends on how the system's FFmpeg was built and on the GPU: VA-API's and NVIDIA's own
// on the GPU, x264 and OpenH264 in software. In that order each is tried until one works. One of the GPU's may open and
// fail only with pictures, and a file can't change its encoder: so it encodes a few before the recording begins, which
// nobody sees.
//
// A distribution's FFmpeg may have an encoder's name without the encoder (Fedora's libopenh264, until the user installs
// OpenH264), so only opening one tells.
//
// The encoders are told that no picture may refer to a later one (no B-frames): the first picture would come late. The
// last packet of the pictures is held back, as its duration is known only when the next one or the end comes.
module;

#include <errno.h>

module imlui.features.recording.platform_encoder;

import std;

import imlui.features.audio.mix_format;
import imlui.features.recording.encoder;
import imlui.features.video.frame;
import imlui.features.video.linux_ffmpeg;
import imlui.features.video.linux_gpu;
import imlui.log;

namespace imlui::recording {

using namespace video::ffmpeg;

namespace {

struct OutputFormat;

/// Where a major version has the fields that move and that the encoder alone needs, on a 64-bit system.
struct EncoderLayout {
    int major;             ///< Layout's
    std::size_t frameRate; ///< AVCodecContext's framerate
    std::size_t gpuFrames; ///< AVCodecContext's hw_frames_ctx
    std::size_t gpuFormat; ///< AVHWFramesContext's format
};
constexpr std::array<EncoderLayout, 6> encoderLayouts{{
    {.major = 63, .frameRate = 100, .gpuFrames = 552, .gpuFormat = 60},  // FFmpeg 9
    {.major = 62, .frameRate = 100, .gpuFrames = 552, .gpuFormat = 60},  // FFmpeg 8
    {.major = 61, .frameRate = 100, .gpuFrames = 552, .gpuFormat = 60},  // FFmpeg 7
    {.major = 60, .frameRate = 704, .gpuFrames = 840, .gpuFormat = 68},  // FFmpeg 6
    {.major = 59, .frameRate = 712, .gpuFrames = 848, .gpuFormat = 68},  // FFmpeg 5
    {.major = 58, .frameRate = 872, .gpuFrames = 1008, .gpuFormat = 68}, // FFmpeg 4
}};
/// From this major on a layout of channels is a struct (AVChannelLayout), whose second field is their count.
constexpr int channelsInLayout = 61;

// What no version has moved (tools/ffmpeg/offsets.c checks it).
namespace gpu_frames { // AVHWFramesContext's, from its format on
constexpr std::size_t softwareFormat = 4, width = 8, height = 12;
}
constexpr std::size_t bufferData = 8;      ///< AVBufferRef's
constexpr std::size_t frameTime = 136;     ///< AVFrame's pts
constexpr std::size_t packetDuration = 64; ///< AVPacket's
constexpr std::size_t layoutAfterRate = 8; ///< AVFrame's channel_layout after its sample_rate, before channelsInLayout
constexpr std::size_t countInLayout = 4;   ///< AVChannelLayout's nb_channels

// FFmpeg's numbers.
constexpr int h264 = 27;
constexpr int aac = 86018;
constexpr int floatPlanes = 8;  ///< AV_SAMPLE_FMT_FLTP, which FFmpeg's AAC encoder takes
constexpr int openToWrite = 2;  ///< AVIO_FLAG_WRITE
constexpr int inTheEncoder = 1; ///< AV_OPT_SEARCH_CHILDREN: an option of one encoder's
constexpr int limitedRange = 1; ///< AVCOL_RANGE_MPEG
constexpr int matrixBt709 = 1;  ///< AVColorSpace's
constexpr int matrixBt601 = 6;
constexpr std::int64_t monoLayout = 4;
constexpr std::int64_t stereoLayout = 3;

/// The pictures' clock: of 90000 a second, as MPEG's.
constexpr Rational pictureTicks{.numerator = 1, .denominator = 90000};
constexpr Rational soundTicks{.numerator = 1, .denominator = audio::mixRate};
/// A key frame this often (seconds): what a seek in the file goes to.
constexpr double keyFrameEvery = 2;
/// The samples of an AAC packet.
constexpr std::size_t packetSamples = 1024;
/// The threads that encode in software, at most: more hold more pictures.
constexpr unsigned mostThreads = 8;
/// What an encoder of the GPU's encodes before it is trusted.
constexpr int provingPictures = 3;

constexpr const char* aacEncoder = "aac";
constexpr const char* onVaApi = "h264_vaapi";
constexpr const char* onNvidia = "h264_nvenc";
constexpr const char* byX264 = "libx264";
constexpr const char* byOpenH264 = "libopenh264";

/// FFmpeg's functions that the decoder has no use for.
struct WriterFunctions {
    const EncoderLayout* at = nullptr; ///< nullptr: something is missing

    int (*allocOutput)(FormatContext**, const OutputFormat*, const char*, const char*) = nullptr;
    void (*freeFormat)(FormatContext*) = nullptr;
    const OutputFormat* (*guessFormat)(const char*, const char*, const char*) = nullptr;
    AvStream* (*addStream)(FormatContext*, const Codec*) = nullptr;
    int (*writeHeader)(FormatContext*, Dictionary**) = nullptr;
    int (*writePacket)(FormatContext*, AvPacket*) = nullptr;
    int (*writeTrailer)(FormatContext*) = nullptr;
    int (*openFile)(IoContext**, const char*, int) = nullptr;
    int (*closeFile)(IoContext**) = nullptr;
    std::uint8_t* (*addStreamSideData)(AvStream*, int, std::size_t) = nullptr; ///< before sideDataInParameters

    const Codec* (*findEncoder)(const char*) = nullptr;
    int (*sendFrame)(CodecContext*, const AvFrame*) = nullptr;
    int (*receivePacket)(CodecContext*, AvPacket*) = nullptr;
    CodecParameters* (*allocParameters)() = nullptr;
    void (*freeParameters)(CodecParameters**) = nullptr;
    int (*parametersOf)(CodecParameters*, const CodecContext*) = nullptr;
    void (*rescale)(AvPacket*, Rational, Rational) = nullptr;
    void* (*addSideData)(void*, int*, int, std::size_t, int) = nullptr; ///< from sideDataInParameters on

    int (*frameBuffer)(AvFrame*, int) = nullptr;
    int (*makeWritable)(AvFrame*) = nullptr;
    int (*pixelFormat)(const char*) = nullptr;
    void (*setRotation)(std::int32_t*, double) = nullptr;
    Buffer* (*hold)(const Buffer*) = nullptr;
    void (*letGoOf)(Buffer**) = nullptr;
    Buffer* (*allocGpuFrames)(Buffer*) = nullptr;
    int (*startGpuFrames)(Buffer*) = nullptr;
    int (*gpuFrame)(Buffer*, AvFrame*, int) = nullptr;
    void (*defaultLayout)(void*, int) = nullptr; ///< from channelsInLayout on
};

WriterFunctions findWriter() {
    WriterFunctions f;
    bool complete = true;
    const auto find = [&complete](void* library, const char* name, auto*& fn) {
        complete &= findFunction(library, name, fn);
    };
    find(av.format, "avformat_alloc_output_context2", f.allocOutput);
    find(av.format, "avformat_free_context", f.freeFormat);
    find(av.format, "av_guess_format", f.guessFormat);
    find(av.format, "avformat_new_stream", f.addStream);
    find(av.format, "avformat_write_header", f.writeHeader);
    find(av.format, "av_interleaved_write_frame", f.writePacket);
    find(av.format, "av_write_trailer", f.writeTrailer);
    find(av.format, "avio_open", f.openFile);
    find(av.format, "avio_closep", f.closeFile);
    find(av.codec, "avcodec_find_encoder_by_name", f.findEncoder);
    find(av.codec, "avcodec_send_frame", f.sendFrame);
    find(av.codec, "avcodec_receive_packet", f.receivePacket);
    find(av.codec, "avcodec_parameters_alloc", f.allocParameters);
    find(av.codec, "avcodec_parameters_free", f.freeParameters);
    find(av.codec, "avcodec_parameters_from_context", f.parametersOf);
    find(av.codec, "av_packet_rescale_ts", f.rescale);
    find(av.util, "av_frame_get_buffer", f.frameBuffer);
    find(av.util, "av_frame_make_writable", f.makeWritable);
    find(av.util, "av_get_pix_fmt", f.pixelFormat);
    find(av.util, "av_display_rotation_set", f.setRotation);
    find(av.util, "av_buffer_ref", f.hold);
    find(av.util, "av_buffer_unref", f.letGoOf);
    find(av.util, "av_hwframe_ctx_alloc", f.allocGpuFrames);
    find(av.util, "av_hwframe_ctx_init", f.startGpuFrames);
    find(av.util, "av_hwframe_get_buffer", f.gpuFrame);
    if (av.at.major >= sideDataInParameters)
        find(av.codec, "av_packet_side_data_new", f.addSideData);
    else
        find(av.format, "av_stream_new_side_data", f.addStreamSideData);
    if (av.at.major >= channelsInLayout) find(av.util, "av_channel_layout_default", f.defaultLayout);
    const auto* const row = std::ranges::find(encoderLayouts, av.at.major, &EncoderLayout::major);
    if (complete && row != encoderLayouts.end()) f.at = row;
    return f;
}

/// After ensureFFmpeg() found it.
const WriterFunctions& writer() {
    static const WriterFunctions found = findWriter();
    return found;
}

std::unexpected<std::string> cannot(std::string_view what, int error) {
    switch (error) {
    case -ENOSPC: return std::unexpected{std::format("{}: the disk is full", what)};
    case -ENOENT:
    case -ENOTDIR: return std::unexpected{std::format("{}: no such folder", what)};
    case -EACCES:
    case -EPERM:
    case -EROFS: return std::unexpected{std::format("{}: it isn't allowed there", what)};
    default: return std::unexpected{std::format("{}: {}", what, errorText(error))};
    }
}

/// An encoder of FFmpeg's to try.
struct Way {
    std::string encoder;
    std::optional<GpuWay> gpu{}; ///< none: in software
};

std::string nameOfWay(const Way& way) {
    return way.gpu && !way.gpu->name.empty() ? way.encoder + " on " + way.gpu->name : way.encoder;
}

/// Those this FFmpeg has, in the order they are tried. The GPU's as the decoder does: VA-API, on whichever GPU of
/// several has it, then NVIDIA's own, whose driver has no VA-API to encode by. x264 before OpenH264: it makes more of
/// the bits. `problem`: why a GPU may not be opened.
std::vector<Way> encodingWays(bool gpu, std::string& problem) {
    std::vector<Way> ways;
    if (gpu)
        for (const GpuWay& device : gpuWays(problem))
            ways.push_back({.encoder = std::string_view{device.type} == "vaapi" ? onVaApi : onNvidia, .gpu = device});
    ways.push_back({.encoder = byX264});
    ways.push_back({.encoder = byOpenH264});
    std::erase_if(ways, [](const Way& way) { return !writer().findEncoder(way.encoder.c_str()); });
    return ways;
}

struct FFmpegDeleter {
    void operator()(CodecContext* codec) const { av.freeCodec(&codec); }
    void operator()(AvPacket* packet) const { av.freePacket(&packet); }
    void operator()(AvFrame* frame) const { av.freeFrame(&frame); }
    void operator()(CodecParameters* parameters) const { writer().freeParameters(&parameters); }
    void operator()(Buffer* buffer) const { writer().letGoOf(&buffer); }
};
template <class T>
using Owned = std::unique_ptr<T, FFmpegDeleter>;

/// A context for `encoder`, of this kind, with what FFmpeg has no options for; nullptr: no memory. `side` is of
/// pictures.
Owned<CodecContext> makeContext(const char* encoder, int kind, int codec, int format, std::pair<int, int> side = {}) {
    // Through the parameters, whose fields move less than the context's.
    const Owned<CodecParameters> parameters{writer().allocParameters()};
    Owned<CodecContext> context{av.allocCodec(writer().findEncoder(encoder))};
    if (!parameters || !context) return nullptr;
    setField(parameters.get(), codec_parameters::kind, kind);
    setField(parameters.get(), codec_parameters::codec, codec);
    setField(parameters.get(), av.at.pixelFormat, format);
    setField(parameters.get(), av.at.pixelFormat + codec_parameters::widthAfterFormat, side.first);
    setField(parameters.get(), av.at.pixelFormat + codec_parameters::heightAfterFormat, side.second);
    if (av.takeParameters(context.get(), parameters.get()) < 0) return nullptr;
    // An MP4 has what a decoder starts with beside the packets.
    (void)av.setText(context.get(), "flags", "+global_header", 0);
    return context;
}

/// H.264 of NV12 pictures, by one of the ways.
class PictureEncoder {
public:
    /// The message when that way doesn't take the plan, or not a picture.
    [[nodiscard]] std::expected<void, std::string> open(const Way& way, const EncoderPlan& plan);
    /// A picture, copied; FFmpeg's error, or 0. Its packets are to be taken before the next.
    [[nodiscard]] int send(const video::Frame& picture, std::int64_t time);
    /// No picture is to come.
    [[nodiscard]] int end() { return writer().sendFrame(m_context.get(), nullptr); }
    [[nodiscard]] int receive(AvPacket* packet) { return writer().receivePacket(m_context.get(), packet); }
    [[nodiscard]] const CodecContext* context() const { return m_context.get(); }

private:
    [[nodiscard]] std::expected<void, std::string> start(const Way& way, const EncoderPlan& plan);
    /// The same on the GPU, and that it works.
    [[nodiscard]] std::expected<void, std::string> startProven(const Way& way, const EncoderPlan& plan);
    /// Encodes a few pictures that are thrown away, and says what is wrong. Afterwards it is to start again.
    [[nodiscard]] std::expected<void, std::string> prove();
    /// The memory on the device that its pictures are copied to.
    [[nodiscard]] int makeGpuFrames();
    void copy(const video::Frame& picture);

    Owned<Buffer> m_device; ///< none: in software
    Owned<CodecContext> m_context;
    Owned<AvFrame> m_frame; ///< used again where the encoder is done with it
    int m_width = 0;
    int m_height = 0;
    bool m_lowPower = false; ///< by VA-API's other entry to a GPU's encoder
    bool m_uploads = false;  ///< its pictures are to be on the GPU
    bool m_planar = false;   ///< it takes no NV12, but U and V apart
};

std::expected<void, std::string> PictureEncoder::open(const Way& way, const EncoderPlan& plan) {
    m_context.reset();
    m_device.reset();
    m_width = plan.width;
    m_height = plan.height;
    m_uploads = way.encoder == onVaApi;
    m_planar = way.encoder == byOpenH264;
    m_lowPower = false;
    if (!way.gpu) return start(way, plan);
    const auto device = openGpu(*way.gpu);
    if (!device) return std::unexpected{device.error()};
    m_device.reset(*device);
    auto opened = startProven(way, plan);
    if (opened || !m_uploads) return opened;
    m_lowPower = true; // some GPUs have that one alone
    return startProven(way, plan) ? std::expected<void, std::string>{} : opened;
}

std::expected<void, std::string> PictureEncoder::startProven(const Way& way, const EncoderPlan& plan) {
    auto started = start(way, plan);
    if (started) started = prove();
    return started ? start(way, plan) : started;
}

int PictureEncoder::makeGpuFrames() {
    Owned<Buffer> frames{writer().allocGpuFrames(m_device.get())};
    if (!frames) return -ENOMEM;
    void* const about = field<void*>(frames.get(), bufferData);
    const std::size_t from = writer().at->gpuFormat;
    setField(about, from, writer().pixelFormat("vaapi"));
    setField(about, from + gpu_frames::softwareFormat, writer().pixelFormat("nv12"));
    setField(about, from + gpu_frames::width, m_width);
    setField(about, from + gpu_frames::height, m_height);
    const int result = writer().startGpuFrames(frames.get());
    if (result >= 0) setField(m_context.get(), writer().at->gpuFrames, frames.release()); // the context's from here on
    return std::min(result, 0);
}

std::expected<void, std::string> PictureEncoder::start(const Way& way, const EncoderPlan& plan) {
    m_frame.reset(av.allocFrame());
    const int inMemory = writer().pixelFormat(m_planar ? "yuv420p" : "nv12");
    m_context = makeContext(way.encoder.c_str(), videoStream, h264,
                            m_uploads ? writer().pixelFormat("vaapi") : inMemory, {plan.width, plan.height});
    CodecContext* const context = m_context.get();
    if (!context || !m_frame) return std::unexpected{std::string{"out of memory"}};

    constexpr int rateScale = 1000;
    setField(
        context, writer().at->frameRate,
        Rational{.numerator = static_cast<int>(std::lround(plan.frameRate * rateScale)), .denominator = rateScale});
    (void)av.setRational(context, "time_base", pictureTicks, 0);
    (void)av.setInteger(context, "b", plan.videoBits, 0);
    (void)av.setInteger(context, "g", std::max(1L, std::lround(plan.frameRate * keyFrameEvery)), 0);
    (void)av.setInteger(context, "bf", 0, 0);
    (void)av.setInteger(context, "color_range", limitedRange, 0);
    (void)av.setInteger(context, "colorspace",
                        plan.color.matrix == video::ColorMatrix::Bt709 ? matrixBt709 : matrixBt601, 0);
    if (!way.gpu)
        (void)av.setInteger(context, "threads", std::clamp(std::thread::hardware_concurrency(), 1U, mostThreads), 0);
    // A camera doesn't wait: x264's own choice may be too slow for a large picture.
    if (way.encoder == byX264) (void)av.setText(context, "preset", "veryfast", inTheEncoder);
    if (m_lowPower) (void)av.setInteger(context, "low_power", 1, inTheEncoder);
    int result = 0;
    if (m_uploads)
        result = makeGpuFrames();
    else if (m_device)
        setField(context, av.at.gpu, writer().hold(m_device.get()));
    if (result >= 0) result = av.openCodec(context, nullptr, nullptr);

    setField(m_frame.get(), av_frame::format, inMemory);
    setField(m_frame.get(), av_frame::width, plan.width);
    setField(m_frame.get(), av_frame::height, plan.height);
    setField(m_frame.get(), av.at.colorRange, limitedRange);
    if (result >= 0) result = writer().frameBuffer(m_frame.get(), 0);
    if (result < 0) return std::unexpected{errorText(result)};
    return {};
}

void PictureEncoder::copy(const video::Frame& picture) {
    const auto planes = field<std::array<std::uint8_t*, 3>>(m_frame.get(), av_frame::data);
    const auto strides = field<std::array<int, 3>>(m_frame.get(), av_frame::strides);
    const auto width = static_cast<std::size_t>(m_width);
    const auto row = [](auto* first, std::ptrdiff_t stride, int y) { return first + stride * y; };
    for (int y = 0; y < m_height; ++y)
        std::memcpy(row(planes[0], strides[0], y), row(picture.planes[0].data, picture.planes[0].stride, y), width);
    for (int y = 0; y < m_height / 2; ++y) {
        const std::uint8_t* const from = row(picture.planes[1].data, picture.planes[1].stride, y);
        std::uint8_t* const first = row(planes[1], strides[1], y);
        if (!m_planar) {
            std::memcpy(first, from, width);
            continue;
        }
        std::uint8_t* const second = row(planes[2], strides[2], y);
        for (std::size_t x = 0; x < width / 2; ++x) {
            first[x] = from[x * 2];
            second[x] = from[x * 2 + 1];
        }
    }
}

int PictureEncoder::send(const video::Frame& picture, std::int64_t time) {
    if (const int result = writer().makeWritable(m_frame.get()); result < 0) return result;
    copy(picture);
    AvFrame* frame = m_frame.get();
    Owned<AvFrame> uploaded;
    if (m_uploads) {
        uploaded.reset(av.allocFrame());
        if (!uploaded) return -ENOMEM;
        auto* const frames = field<Buffer*>(m_context.get(), writer().at->gpuFrames);
        int result = writer().gpuFrame(frames, uploaded.get(), 0);
        if (result >= 0) result = av.transfer(uploaded.get(), frame, 0);
        if (result < 0) return result;
        setField(uploaded.get(), av.at.colorRange, limitedRange);
        frame = uploaded.get();
    }
    setField(frame, frameTime, time);
    if (m_device && video::gpuSeam().encode) return video::gpuSeam().encode(m_context.get(), frame);
    return writer().sendFrame(m_context.get(), frame);
}

std::expected<void, std::string> PictureEncoder::prove() {
    const std::vector<std::uint8_t> black(static_cast<std::size_t>(m_width), 16);
    const std::vector<std::uint8_t> gray(static_cast<std::size_t>(m_width), 128);
    const video::Frame picture{
        .width = m_width, .height = m_height, .planes = {{{.data = black.data()}, {.data = gray.data()}}}};
    const Owned<AvPacket> packet{av.allocPacket()};
    if (!packet) return std::unexpected{std::string{"out of memory"}};
    int packets = 0;
    bool playable = false; // it begins with a key frame
    for (int i = 0; i <= provingPictures; ++i) {
        int result = i < provingPictures ? send(picture, std::int64_t{i} * pictureTicks.denominator / 30) : end();
        while (result >= 0) {
            result = receive(packet.get()); // lets go of the one before
            if (result >= 0 && packets++ == 0) playable = (field<int>(packet.get(), av_packet::flags) & keyFrame) != 0;
        }
        if (result != again && result != endOfFile) return std::unexpected{"it fails: " + errorText(result)};
    }
    if (packets != provingPictures || !playable)
        return std::unexpected{std::format("it makes {} of {} pictures", packets, provingPictures)};
    return {};
}

class LinuxEncoder final : public Encoder {
public:
    explicit LinuxEncoder(PlatformEncoderOptions options) : m_options{options} {}
    ~LinuxEncoder() override;
    LinuxEncoder(const LinuxEncoder&) = delete;
    LinuxEncoder& operator=(const LinuxEncoder&) = delete;

    std::expected<void, std::string> open(const EncoderPlan& plan) override;
    std::expected<void, std::string> picture(const video::Frame& picture) override;
    std::expected<void, std::string> sound(std::span<const std::int16_t> samples) override;
    std::expected<void, std::string> finish(double duration) override;
    std::expected<void, std::string> rescue() override;
    [[nodiscard]] bool onGpu() const override { return m_onGpu; }

private:
    /// Has m_pictures be the first of the ways that works.
    [[nodiscard]] std::expected<void, std::string> openPictures();
    [[nodiscard]] int openSound();
    /// The file's stream for what `codec` makes; FFmpeg's error, or 0.
    [[nodiscard]] int addStream(AvStream*& stream, const CodecContext* codec, Rational ticks) const;
    [[nodiscard]] int sayRotation() const;
    [[nodiscard]] int write(AvStream* stream, int index, AvPacket* packet, Rational ticks) const;
    /// Writes the pictures that are encoded, all but the last.
    [[nodiscard]] int takePictures();
    [[nodiscard]] int writeHeld(std::int64_t until);
    /// Encodes that many samples of m_samples, from `from` on.
    [[nodiscard]] int encodeSound(std::size_t from, std::size_t frames);
    [[nodiscard]] int takeSound();
    [[nodiscard]] int closeFile();

    PlatformEncoderOptions m_options;
    EncoderPlan m_plan;
    FormatContext* m_format = nullptr;
    PictureEncoder m_pictures;
    bool m_onGpu = false;
    int m_count = 0; ///< the pictures that came
    // What failed, which rescue() leaves alone.
    bool m_picturesFailed = false;
    bool m_soundFailed = false;
    bool m_going = false; ///< the file has its header and is without its index
    AvStream* m_video = nullptr;
    Owned<AvPacket> m_held; ///< the pictures' last
    Owned<CodecContext> m_soundCodec;
    AvStream* m_sound = nullptr;
    std::vector<std::int16_t> m_samples; ///< less than a packet's
    std::int64_t m_soundFrames = 0;      ///< encoded
};

LinuxEncoder::~LinuxEncoder() {
    if (!m_format) return;
    (void)closeFile();
    writer().freeFormat(m_format);
}

int LinuxEncoder::closeFile() {
    auto* io = field<IoContext*>(m_format, format_context::io);
    setField<IoContext*>(m_format, format_context::io, nullptr);
    return io ? writer().closeFile(&io) : 0;
}

std::expected<void, std::string> LinuxEncoder::openPictures() {
    std::string problems;
    for (const Way& way : encodingWays(m_options.gpu, problems)) {
        if (const auto opened = m_pictures.open(way, m_plan); !opened) {
            problems += std::format("{}{}: {}", problems.empty() ? "" : "; ", nameOfWay(way), opened.error());
            continue;
        }
        if (!way.gpu && !problems.empty()) log::info("recording: not encoded on the GPU: {}", problems);
        log::info("recording: {} x {}, {} kbit/s, encoded by {} ({})", m_plan.width, m_plan.height,
                  m_plan.videoBits / 1000, way.gpu ? "the GPU" : "software", nameOfWay(way));
        m_onGpu = way.gpu.has_value();
        if (video::gpuSeam().decided) video::gpuSeam().decided(way.gpu.has_value(), nameOfWay(way));
        return {};
    }
    return std::unexpected{
        std::format("the file can't be written: no H.264 encoder of this system's FFmpeg makes "
                    "pictures of {} x {} ({}){}",
                    m_plan.width, m_plan.height, problems,
                    writer().findEncoder(byX264) ? "" : ": install an ffmpeg with libx264, or OpenH264")};
}

int LinuxEncoder::openSound() {
    m_soundCodec = makeContext(aacEncoder, audioStream, aac, floatPlanes);
    CodecContext* const context = m_soundCodec.get();
    if (!context) return -ENOMEM;
    (void)av.setRational(context, "time_base", soundTicks, 0);
    (void)av.setInteger(context, "ar", audio::mixRate, 0);
    (void)av.setInteger(context, "b", m_plan.soundBits, 0);
    if (av.at.major >= channelsInLayout) {
        (void)av.setText(context, "ch_layout", m_plan.channels == 1 ? "mono" : "stereo", 0);
    } else {
        (void)av.setInteger(context, "ac", m_plan.channels, 0);
        (void)av.setInteger(context, "channel_layout", m_plan.channels == 1 ? monoLayout : stereoLayout, 0);
    }
    return std::min(av.openCodec(context, nullptr, nullptr), 0);
}

int LinuxEncoder::addStream(AvStream*& stream, const CodecContext* codec, Rational ticks) const {
    stream = writer().addStream(m_format, nullptr);
    if (!stream) return -ENOMEM;
    setField(stream, av.at.timeBase, ticks); // a wish: the file may have its own
    return std::min(writer().parametersOf(field<CodecParameters*>(stream, av.at.parameters), codec), 0);
}

/// As the matrix of the video's track, by which a player turns the picture.
int LinuxEncoder::sayRotation() const {
    double degrees = 0; // clockwise
    switch (m_plan.rotation) {
    case video::Rotation::None: return 0;
    case video::Rotation::Clockwise90: degrees = 90; break;
    case video::Rotation::Clockwise180: degrees = 180; break;
    case video::Rotation::Clockwise270: degrees = 270; break;
    }
    std::array<std::int32_t, 9> matrix{};
    writer().setRotation(matrix.data(), degrees);
    void* data = nullptr;
    if (writer().addStreamSideData) {
        data = writer().addStreamSideData(m_video, displayMatrix, sizeof matrix);
    } else {
        auto* const parameters = field<std::byte*>(m_video, av.at.parameters);
        const void* const entry = writer().addSideData(
            parameters + codec_parameters::sideData,
            reinterpret_cast<int*>(parameters + codec_parameters::sideDataCount), displayMatrix, sizeof matrix, 0);
        if (entry) data = field<void*>(entry, 0);
    }
    if (!data) return -ENOMEM;
    std::memcpy(data, matrix.data(), sizeof matrix);
    return 0;
}

std::expected<void, std::string> LinuxEncoder::open(const EncoderPlan& plan) {
    constexpr std::string_view what = "the file can't be written";
    m_plan = plan;
    const std::string address = "file:" + plan.path.string(); // a name may look like an address
    if (const int result = writer().allocOutput(&m_format, nullptr, "mp4", address.c_str()); result < 0)
        return cannot(what, result);
    IoContext* io = nullptr;
    if (const int result = writer().openFile(&io, address.c_str(), openToWrite); result < 0)
        return cannot(what, result);
    setField(m_format, format_context::io, io);

    if (auto opened = openPictures(); !opened) return opened;
    int result = addStream(m_video, m_pictures.context(), pictureTicks);
    if (result >= 0) result = sayRotation();
    if (result >= 0 && plan.channels > 0) {
        if (!writer().findEncoder(aacEncoder))
            return std::unexpected{std::string{"the sound can't be written: this system's FFmpeg has no AAC encoder"}};
        if (result = openSound(); result < 0) return cannot("the sound can't be written", result);
        result = addStream(m_sound, m_soundCodec.get(), soundTicks);
    }
    // The index comes behind the pictures, as Media Foundation's: before them, FFmpeg would write the file a second
    // time at the end, minutes of a long one, while the app may be about to close.
    if (result >= 0) result = writer().writeHeader(m_format, nullptr);
    if (result < 0) return cannot(what, result);
    m_going = true;
    return {};
}

int LinuxEncoder::write(AvStream* stream, int index, AvPacket* packet, Rational ticks) const {
    setField(packet, av_packet::stream, index);
    writer().rescale(packet, ticks, field<Rational>(stream, av.at.timeBase));
    return std::min(writer().writePacket(m_format, packet), 0);
}

int LinuxEncoder::writeHeld(std::int64_t until) {
    if (!m_held) return 0;
    const Owned<AvPacket> packet = std::move(m_held);
    const auto time = field<std::int64_t>(packet.get(), av_packet::time);
    setField(packet.get(), packetDuration, std::max(std::int64_t{1}, until - time));
    return write(m_video, 0, packet.get(), pictureTicks);
}

int LinuxEncoder::takePictures() {
    for (;;) {
        Owned<AvPacket> packet{av.allocPacket()};
        if (!packet) return -ENOMEM;
        if (const int result = m_pictures.receive(packet.get()); result < 0) {
            m_picturesFailed = result != again && result != endOfFile;
            return m_picturesFailed ? result : 0;
        }
        if (const int result = writeHeld(field<std::int64_t>(packet.get(), av_packet::time)); result < 0) return result;
        m_held = std::move(packet);
    }
}

std::expected<void, std::string> LinuxEncoder::picture(const video::Frame& picture) {
    const bool broken = m_options.breaksAt > 0 && ++m_count >= m_options.breaksAt;
    int result = broken ? -EIO : m_pictures.send(picture, std::llround(picture.time * pictureTicks.denominator));
    m_picturesFailed = result < 0;
    if (result >= 0) result = takePictures();
    if (result < 0) return cannot("a picture can't be written", result);
    return {};
}

int LinuxEncoder::takeSound() {
    const Owned<AvPacket> packet{av.allocPacket()};
    if (!packet) return -ENOMEM;
    for (;;) {
        int result = writer().receivePacket(m_soundCodec.get(), packet.get());
        if (result == again || result == endOfFile) return 0;
        if (result >= 0) result = write(m_sound, 1, packet.get(), soundTicks);
        if (result < 0) return result;
    }
}

int LinuxEncoder::encodeSound(std::size_t from, std::size_t frames) {
    const Owned<AvFrame> frame{av.allocFrame()};
    if (!frame) return -ENOMEM;
    setField(frame.get(), av_frame::format, floatPlanes);
    setField(frame.get(), av_frame::samples, static_cast<int>(frames));
    setField(frame.get(), av.at.sampleRate, int{audio::mixRate});
    if (writer().defaultLayout) {
        writer().defaultLayout(reinterpret_cast<std::byte*>(frame.get()) + av.at.channels - countInLayout,
                               m_plan.channels);
    } else {
        setField(frame.get(), av.at.channels, m_plan.channels);
        setField(frame.get(), av.at.sampleRate + layoutAfterRate, m_plan.channels == 1 ? monoLayout : stereoLayout);
    }
    if (const int result = writer().frameBuffer(frame.get(), 0); result < 0) return result;
    setField(frame.get(), frameTime, m_soundFrames);
    const auto channels = static_cast<std::size_t>(m_plan.channels);
    const auto* const planes = field<std::uint8_t* const*>(frame.get(), av_frame::allData);
    constexpr float loudest = 32768;
    for (std::size_t c = 0; c < channels; ++c)
        for (std::size_t i = 0; i < frames; ++i)
            setField(planes[c], i * sizeof(float), static_cast<float>(m_samples[(from + i) * channels + c]) / loudest);
    m_soundFrames += static_cast<std::int64_t>(frames);
    const int result = writer().sendFrame(m_soundCodec.get(), frame.get());
    return result < 0 ? result : takeSound();
}

std::expected<void, std::string> LinuxEncoder::sound(std::span<const std::int16_t> samples) {
    m_samples.insert(m_samples.end(), samples.begin(), samples.end());
    const auto channels = static_cast<std::size_t>(m_plan.channels);
    std::size_t done = 0;
    for (; m_samples.size() / channels - done >= packetSamples; done += packetSamples)
        if (const int result = encodeSound(done, packetSamples); result < 0) {
            m_soundFailed = true;
            return cannot("the sound can't be written", result);
        }
    m_samples.erase(m_samples.begin(), m_samples.begin() + static_cast<std::ptrdiff_t>(done * channels));
    return {};
}

std::expected<void, std::string> LinuxEncoder::finish(double duration) {
    int result = m_pictures.end();
    if (result >= 0) result = takePictures();
    if (result >= 0) result = writeHeld(std::llround(duration * pictureTicks.denominator));
    if (result >= 0 && m_soundCodec) {
        if (!m_samples.empty()) result = encodeSound(0, m_samples.size() / static_cast<std::size_t>(m_plan.channels));
        if (result >= 0) result = writer().sendFrame(m_soundCodec.get(), nullptr);
        if (result >= 0) result = takeSound();
    }
    if (result >= 0) {
        m_going = false;
        result = writer().writeTrailer(m_format);
        if (const int closed = closeFile(); result >= 0) result = closed;
    }
    if (result < 0) return cannot("the file can't be finished", result);
    return {};
}

std::expected<void, std::string> LinuxEncoder::rescue() {
    constexpr std::string_view what = "the file can't be finished";
    if (!m_going) return std::unexpected{std::string{what}};
    // What the encoders that work still hold. An error here is the file's, whose trailer has it too, or no news.
    if (!m_picturesFailed) {
        (void)m_pictures.end();
        (void)takePictures();
    }
    if (m_soundCodec && !m_soundFailed) {
        if (!m_samples.empty()) (void)encodeSound(0, m_samples.size() / static_cast<std::size_t>(m_plan.channels));
        (void)writer().sendFrame(m_soundCodec.get(), nullptr);
        (void)takeSound();
    }
    // The last picture stands while there is sound.
    if (m_held) {
        const auto last = static_cast<double>(field<std::int64_t>(m_held.get(), av_packet::time));
        const double step = pictureTicks.denominator / m_plan.frameRate;
        const double sound = static_cast<double>(m_soundFrames) / audio::mixRate * pictureTicks.denominator;
        (void)writeHeld(std::llround(std::max(last + step, sound)));
    }
    m_going = false;
    int result = writer().writeTrailer(m_format);
    if (const int closed = closeFile(); result >= 0) result = closed;
    if (result < 0) return cannot("the file can't be finished", result);
    return {};
}

} // namespace

std::expected<std::unique_ptr<Encoder>, std::string> platformEncoder(PlatformEncoderOptions options) {
    if (auto there = ensureFFmpeg("recording"); !there) return std::unexpected{std::move(there.error())};
    if (!writer().at || !writer().guessFormat("mp4", nullptr, nullptr))
        return std::unexpected{
            std::string{"recording needs an FFmpeg that writes MP4 files, and this system's doesn't: "
                        "install the whole ffmpeg"}};
    if (std::string problem; encodingWays(options.gpu, problem).empty())
        return std::unexpected{
            std::string{"recording needs an H.264 encoder, and this system's FFmpeg has none: install "
                        "an ffmpeg with libx264 or libopenh264"}};
    return std::make_unique<LinuxEncoder>(options);
}

} // namespace imlui::recording
