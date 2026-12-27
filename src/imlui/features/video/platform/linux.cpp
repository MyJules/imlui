// imlui.features.video.platform on Linux: the system's FFmpeg, whichever version it has. libavformat takes the file
// apart (or the address: its own http and https), a libavcodec decoder for each of the two streams, on the player's
// decode thread.
//
// The pictures are decoded on the GPU, by VA-API or on NVIDIA's by its own, and copied back to memory. Whatever fails
// there, from the device to a picture in the middle, the next way is tried and at the end software: the packets since
// the last key frame are kept for it, so nothing is read again and no picture is missing.
//
// The libraries are loaded when a video opens, not linked, and nothing of FFmpeg's is needed to build: an app with
// videos starts on a system without them, where its videos say what to install. The functions are called by their
// names; the few fields read from its structs are where `layouts` says. FFmpeg moves them with a major version, and
// only then, so a major that isn't in the table is refused. tools/ffmpeg/offsets.c prints a new one's row.
//
// The packets come in the file's order, not quite that of their times, and a decoder holds several pictures back until
// it got more. So the next item of each stream is decoded ahead, and the packets the other stream isn't ready for wait
// in a queue. A stream that is shorter than the other gets its end as soon as the file is read past it; one with a long
// gap is read ahead for no further than mostAhead, after which it is taken for silent.
//
// Another track of sound gets a decoder of its own; its packets come from the next seek on.
//
// A connection may stall any call: FFmpeg asks `interrupted` every 100 ms whether to give up. It doesn't while the
// system looks for a server's address, which cancel() can't cut short either.
module;

#include <dlfcn.h>
#include <errno.h>
#include <stdio.h> // SEEK_SET and its like
#include <unistd.h>

module imlui.features.video.platform;

import std;

import imlui.features.audio.converter;
import imlui.features.audio.mixer;
import imlui.features.video.decoder;
import imlui.features.video.frame;
import imlui.features.video.linux_gpu;
import imlui.log;

namespace imlui::video {

namespace {

constexpr double never = -std::numeric_limits<double>::infinity();
/// How far the file is read, past what waits of the one stream and the last packet of the other, for the other's next.
constexpr double mostAhead = 10;
/// How far the file is read past a stream's length before it is over, seconds: files say their lengths roughly.
constexpr double pastItsEnd = 1;
/// The errors in a row, nothing decoded between them, after which a stream is given up: a damaged one goes on.
constexpr int mostSpoiled = 100;
/// How far a sound's time may be from the end of the one before, seconds, and still go on from it: files round them.
constexpr double soundSeam = 0.02;
/// How much of a URL's end may be missing: files say their length roughly.
constexpr double lengthSlack = 2;
/// How long before its place a seek starts the sound, seconds: a codec's first packet after one only primes it.
constexpr double soundLead = 0.1;
/// How far a key frame's time may be after the place it is for, seconds: files round them.
constexpr double timeRounding = 0.002;
/// Where a seek to the start goes, seconds before it: an encoder's sound begins there (a seek to 0 leaves out the
/// packet that primes the codec, and a loop would have a gap).
constexpr double beforeStart = 1;
/// The threads that decode one video's pictures, at most.
constexpr unsigned mostThreads = 8;
/// Seconds a picture lasts, from which on one thread decodes them: each holds a picture back.
constexpr double slowPictures = 0.2;
constexpr int mostSide = 32768;
/// The packets a GPU's decoder may take before its first picture.
constexpr std::size_t mostBeforeAPicture = 100;
/// The bytes of packets kept for another decoder, at most: with more since a key frame, it starts at the next one.
constexpr std::size_t mostKept = std::size_t{32} << 20U;

// FFmpeg's structs, seen by their pointers only.
struct FormatContext;
struct IoContext;
struct CodecContext;
struct Codec;
struct CodecParameters;
struct AvStream;
struct AvProgram;
struct AvPacket;
struct AvFrame;
struct Dictionary;
struct Buffer;

struct Rational {
    int numerator;
    int denominator;
};
/// AVIOInterruptCB.
struct Interrupt {
    int (*callback)(void*);
    void* opaque;
};
using ReadPacket = int (*)(void*, std::uint8_t*, int);
using SeekPacket = std::int64_t (*)(void*, std::int64_t, int);

/// Where a major version has the fields that move, on a 64-bit system.
struct Layout {
    int major;                                              ///< libavformat's and libavcodec's
    int util;                                               ///< libavutil's
    std::size_t start, interrupt;                           ///< AVFormatContext's start_time, interrupt_callback
    std::size_t parameters, timeBase;                       ///< AVStream's codecpar, time_base
    std::size_t pixelFormat, storedChannels;                ///< AVCodecParameters' format, count of channels
    std::size_t bestTime, sampleRate, channels, colorRange; ///< AVFrame's
    std::size_t gpu;                                        ///< AVCodecContext's hw_device_ctx
};
// clang-format off
/// The newest first: the one taken when there are several.
constexpr std::array<Layout, 6> layouts{{
    // FFmpeg 9
    {.major = 63, .util = 61, .start = 96, .interrupt = 216, .parameters = 16, .timeBase = 32, .pixelFormat = 44,
     .storedChannels = 132, .bestTime = 304, .sampleRate = 180, .channels = 388, .colorRange = 280,
     .gpu = 560},
    // FFmpeg 8
    {.major = 62, .util = 60, .start = 96, .interrupt = 216, .parameters = 16, .timeBase = 32, .pixelFormat = 44,
     .storedChannels = 132, .bestTime = 304, .sampleRate = 180, .channels = 388, .colorRange = 280,
     .gpu = 560},
    // FFmpeg 7
    {.major = 61, .util = 59, .start = 96, .interrupt = 216, .parameters = 16, .timeBase = 32, .pixelFormat = 44,
     .storedChannels = 132, .bestTime = 320, .sampleRate = 192, .channels = 412, .colorRange = 296,
     .gpu = 560},
    // FFmpeg 6
    {.major = 60, .util = 58, .start = 64, .interrupt = 200, .parameters = 16, .timeBase = 32, .pixelFormat = 28,
     .storedChannels = 112, .bestTime = 344, .sampleRate = 208, .channels = 380, .colorRange = 320,
     .gpu = 864},
    // FFmpeg 5
    {.major = 59, .util = 57, .start = 64, .interrupt = 200, .parameters = 208, .timeBase = 16, .pixelFormat = 28,
     .storedChannels = 112, .bestTime = 344, .sampleRate = 208, .channels = 380, .colorRange = 320,
     .gpu = 872},
    // FFmpeg 4
    {.major = 58, .util = 56, .start = 1088, .interrupt = 1224, .parameters = 208, .timeBase = 24, .pixelFormat = 28,
     .storedChannels = 112, .bestTime = 408, .sampleRate = 272, .channels = 444, .colorRange = 384,
     .gpu = 1032},
}};
// clang-format on
/// The majors after the table's that are looked for, to say that one is there.
constexpr int newerMajors = 6;
/// From this major on a stream's side data is in its parameters.
constexpr int sideDataInParameters = 61;

// What no version has moved (tools/ffmpeg/offsets.c checks it).
namespace format_context {
constexpr std::size_t demuxer = 8, io = 32, flags = 40, streamCount = 44, streams = 48;
constexpr std::size_t durationAfterStart = 8;
} // namespace format_context
namespace io_context {
constexpr std::size_t buffer = 8, seekable = 144;
}
namespace av_program {
constexpr std::size_t streams = 16, streamCount = 24;
}
namespace av_stream { // from its time base on
constexpr std::size_t duration = 16, disposition = 32, discard = 36, metadata = 48, frameRate = 56;
}
namespace codec_parameters {
constexpr std::size_t kind = 0, codec = 4, sideData = 32, sideDataCount = 40;
constexpr std::size_t widthAfterFormat = 28, heightAfterFormat = 32;
} // namespace codec_parameters
namespace av_packet {
constexpr std::size_t time = 8, decodeTime = 16, size = 32, stream = 36, flags = 40;
}
namespace av_frame {
constexpr std::size_t data = 0, strides = 64, allData = 96, width = 104, height = 108, samples = 112, format = 116;
constexpr std::size_t transferAfterRange = 8, matrixAfterRange = 12;
} // namespace av_frame
namespace mastering_display { // AVMasteringDisplayMetadata
constexpr std::size_t peak = 72, hasPeak = 84;
}
namespace dolby_vision { // AVDOVIDecoderConfigurationRecord
constexpr std::size_t profile = 2, shownWithoutIt = 7;
constexpr std::size_t size = 8;
} // namespace dolby_vision

// FFmpeg's numbers.
constexpr std::int64_t noTime = std::numeric_limits<std::int64_t>::min();
constexpr double ticksPerSecond = 1e6; ///< a container's own times
constexpr int videoStream = 0;
constexpr int audioStream = 1;
constexpr int displayMatrix = 5;
constexpr int dolbyVision = 29;
constexpr int frameMasteringDisplay = 11;
constexpr int frameLightLevel = 14;
constexpr int attachedPicture = 0x400;
constexpr int discardNothing = 0;
constexpr int discardAll = 48;
constexpr int keyFrame = 1;
constexpr int seekBackward = 1;
constexpr int formatUnseekable = 2; ///< of AVFormatContext's flags
constexpr int askForSize = 0x10000;
constexpr int forceSeek = 0x20000;
constexpr int logInfo = 32;
constexpr int logQuiet = -8;
constexpr int fullRange = 2;
constexpr int byDevice = 1;   ///< AVCodecHWConfig's methods: a codec gets the device alone
constexpr int toThePixel = 1; ///< av_frame_apply_cropping's flags

/// A tag of four characters as an error.
constexpr int tagged(int a, char b, char c, char d) { return -(a | b << 8 | c << 16 | d << 24); }
constexpr int httpTag = 0xF8;
constexpr int endOfFile = tagged('E', 'O', 'F', ' ');
constexpr int invalidData = tagged('I', 'N', 'D', 'A');
constexpr int noProtocol = tagged(httpTag, 'P', 'R', 'O');
constexpr int again = -EAGAIN;

template <class T>
T field(const void* object, std::size_t offset) {
    T value;
    std::memcpy(&value, static_cast<const std::byte*>(object) + offset, sizeof value);
    return value;
}
template <class T>
void setField(void* object, std::size_t offset, T value) {
    std::memcpy(static_cast<std::byte*>(object) + offset, &value, sizeof value);
}

/// FFmpeg's functions, and where its fields are.
struct FFmpeg {
    Layout at{};

    unsigned (*formatVersion)() = nullptr;
    int (*networkInit)() = nullptr;
    FormatContext* (*allocFormat)() = nullptr;
    int (*openInput)(FormatContext**, const char*, const void*, Dictionary**) = nullptr;
    void (*closeInput)(FormatContext**) = nullptr;
    int (*findStreamInfo)(FormatContext*, Dictionary**) = nullptr;
    int (*findBestStream)(FormatContext*, int, int, int, const Codec**, int) = nullptr;
    AvProgram* (*programOf)(FormatContext*, AvProgram*, int) = nullptr;
    int (*readFrame)(FormatContext*, AvPacket*) = nullptr;
    int (*seekFrame)(FormatContext*, int, std::int64_t, int) = nullptr;
    IoContext* (*allocIo)(std::uint8_t*, int, int, void*, ReadPacket, ReadPacket, SeekPacket) = nullptr;
    void (*freeIo)(IoContext**) = nullptr;
    std::uint8_t* (*streamSideData)(const AvStream*, int, std::size_t*) = nullptr; ///< before sideDataInParameters
    Rational (*pixelAspect)(FormatContext*, AvStream*, AvFrame*) = nullptr;

    unsigned (*codecVersion)() = nullptr;
    const Codec* (*findDecoder)(int) = nullptr;
    const char* (*codecName)(int) = nullptr;
    CodecContext* (*allocCodec)(const Codec*) = nullptr;
    void (*freeCodec)(CodecContext**) = nullptr;
    int (*takeParameters)(CodecContext*, const CodecParameters*) = nullptr;
    int (*openCodec)(CodecContext*, const Codec*, Dictionary**) = nullptr;
    int (*sendPacket)(CodecContext*, const AvPacket*) = nullptr;
    int (*receiveFrame)(CodecContext*, AvFrame*) = nullptr;
    void (*flushCodec)(CodecContext*) = nullptr;
    AvPacket* (*allocPacket)() = nullptr;
    void (*freePacket)(AvPacket**) = nullptr;
    const void* (*findSideData)(const void*, int, int) = nullptr; ///< from sideDataInParameters on
    const Codec* (*findNamedDecoder)(const char*) = nullptr;
    const HwConfig* (*codecConfig)(const Codec*, int) = nullptr;

    unsigned (*utilVersion)() = nullptr;
    AvFrame* (*allocFrame)() = nullptr;
    void (*freeFrame)(AvFrame**) = nullptr;
    void* (*allocate)(std::size_t) = nullptr;
    void (*freePointer)(void*) = nullptr; ///< takes the pointer's address
    int (*setText)(void*, const char*, const char*, int) = nullptr;
    int (*setInteger)(void*, const char*, std::int64_t, int) = nullptr;
    int (*setRational)(void*, const char*, Rational, int) = nullptr;
    int (*setEntry)(Dictionary**, const char*, const char*, int) = nullptr;
    const void* (*findEntry)(const Dictionary*, const char*, const void*, int) = nullptr;
    void (*freeDictionary)(Dictionary**) = nullptr;
    int (*errorText)(int, char*, std::size_t) = nullptr;
    const char* (*pixelFormatName)(int) = nullptr;
    const void* (*frameSideData)(const AvFrame*, int) = nullptr;
    double (*rotation)(const std::int32_t*) = nullptr;
    int (*logLevel)() = nullptr;
    void (*setLogLevel)(int) = nullptr;
    int (*deviceType)(const char*) = nullptr;
    int (*createDevice)(Buffer**, int, const char*, Dictionary*, int) = nullptr;
    int (*transfer)(AvFrame*, const AvFrame*, int) = nullptr;
    int (*copyProperties)(AvFrame*, const AvFrame*) = nullptr;
    int (*crop)(AvFrame*, int) = nullptr;
};

void* openLibrary(std::string_view name, int major) {
    const std::string file = std::format("lib{}.so.{}", name, major);
    void* const library = dlopen(file.c_str(), RTLD_NOW | RTLD_LOCAL);
    // One that is there and lacks another says so.
    if (!library)
        if (const char* why = dlerror(); why && !std::string_view{why}.starts_with(file)) log::warn("video: {}", why);
    return library;
}

/// nullopt when this major isn't there, whole. Once loaded, the libraries stay.
std::optional<FFmpeg> loadFFmpeg(const Layout& layout) {
    void* const format = openLibrary("avformat", layout.major);
    if (!format) return std::nullopt;
    void* const codec = openLibrary("avcodec", layout.major);
    void* const util = openLibrary("avutil", layout.util);
    if (!codec || !util) return std::nullopt;

    bool complete = true;
    const auto find = [&complete]<class Fn>(void* library, const char* name, Fn*& fn) {
        fn = reinterpret_cast<Fn*>(dlsym(library, name));
        if (fn) return;
        log::warn("video: FFmpeg has no {}", name);
        complete = false;
    };
    FFmpeg f{.at = layout};
    find(format, "avformat_version", f.formatVersion);
    find(format, "avformat_network_init", f.networkInit);
    find(format, "avformat_alloc_context", f.allocFormat);
    find(format, "avformat_open_input", f.openInput);
    find(format, "avformat_close_input", f.closeInput);
    find(format, "avformat_find_stream_info", f.findStreamInfo);
    find(format, "av_find_best_stream", f.findBestStream);
    find(format, "av_find_program_from_stream", f.programOf);
    find(format, "av_read_frame", f.readFrame);
    find(format, "av_seek_frame", f.seekFrame);
    find(format, "avio_alloc_context", f.allocIo);
    find(format, "avio_context_free", f.freeIo);
    find(format, "av_guess_sample_aspect_ratio", f.pixelAspect);
    find(codec, "avcodec_version", f.codecVersion);
    find(codec, "avcodec_find_decoder", f.findDecoder);
    find(codec, "avcodec_get_name", f.codecName);
    find(codec, "avcodec_alloc_context3", f.allocCodec);
    find(codec, "avcodec_free_context", f.freeCodec);
    find(codec, "avcodec_parameters_to_context", f.takeParameters);
    find(codec, "avcodec_open2", f.openCodec);
    find(codec, "avcodec_send_packet", f.sendPacket);
    find(codec, "avcodec_receive_frame", f.receiveFrame);
    find(codec, "avcodec_flush_buffers", f.flushCodec);
    find(codec, "av_packet_alloc", f.allocPacket);
    find(codec, "av_packet_free", f.freePacket);
    find(codec, "avcodec_find_decoder_by_name", f.findNamedDecoder);
    find(codec, "avcodec_get_hw_config", f.codecConfig);
    if (layout.major >= sideDataInParameters)
        find(codec, "av_packet_side_data_get", f.findSideData);
    else
        find(format, "av_stream_get_side_data", f.streamSideData);
    find(util, "avutil_version", f.utilVersion);
    find(util, "av_frame_alloc", f.allocFrame);
    find(util, "av_frame_free", f.freeFrame);
    find(util, "av_malloc", f.allocate);
    find(util, "av_freep", f.freePointer);
    find(util, "av_opt_set", f.setText);
    find(util, "av_opt_set_int", f.setInteger);
    find(util, "av_opt_set_q", f.setRational);
    find(util, "av_dict_set", f.setEntry);
    find(util, "av_dict_get", f.findEntry);
    find(util, "av_dict_free", f.freeDictionary);
    find(util, "av_strerror", f.errorText);
    find(util, "av_get_pix_fmt_name", f.pixelFormatName);
    find(util, "av_frame_get_side_data", f.frameSideData);
    find(util, "av_display_rotation_get", f.rotation);
    find(util, "av_log_get_level", f.logLevel);
    find(util, "av_log_set_level", f.setLogLevel);
    find(util, "av_hwdevice_find_type_by_name", f.deviceType);
    find(util, "av_hwdevice_ctx_create", f.createDevice);
    find(util, "av_hwframe_transfer_data", f.transfer);
    find(util, "av_frame_copy_props", f.copyProperties);
    find(util, "av_frame_apply_cropping", f.crop);
    if (!complete) return std::nullopt;

    const auto major = [](unsigned version) { return static_cast<int>(version >> 16U); };
    if (major(f.formatVersion()) != layout.major || major(f.codecVersion()) != layout.major ||
        major(f.utilVersion()) != layout.util) {
        log::warn("video: FFmpeg's libraries of version {} aren't what they are named", layout.major);
        return std::nullopt;
    }
    // Its messages would go to stderr, over a terminal app's screen; what matters comes back as errors.
    if (f.logLevel() == logInfo) f.setLogLevel(logQuiet);
    (void)f.networkInit();
    return f;
}

std::string whyNoFFmpeg() {
    for (int major = layouts.front().major + 1; major <= layouts.front().major + newerMajors; ++major) {
        void* const library = dlopen(std::format("libavcodec.so.{}", major).c_str(), RTLD_LAZY | RTLD_LOCAL);
        if (!library) continue;
        dlclose(library);
        return std::format("video needs FFmpeg's libraries in a version this app knows (libavcodec {} to {}), and "
                           "this system has a newer one ({})",
                           layouts.back().major, layouts.front().major, major);
    }
    return "video needs FFmpeg's libraries (libavformat, libavcodec), which this system doesn't have: install ffmpeg";
}

/// Set once, by the first ensureFFmpeg() that finds it, and only read after it.
FFmpeg av;

/// Before anything of `av` is used, on the decode thread: the libraries and what they need are many files.
std::expected<void, std::string> ensureFFmpeg() {
    static std::mutex mutex;
    const std::scoped_lock lock{mutex};
    if (av.at.major != 0) return {};
    if constexpr (sizeof(void*) != 8) {
        return std::unexpected{std::string{"video isn't supported on a 32-bit Linux"}};
    } else {
        for (const Layout& layout : layouts) {
            const std::optional<FFmpeg> loaded = loadFFmpeg(layout);
            if (!loaded) continue;
            av = *loaded;
            log::debug("video: FFmpeg's libavcodec {}", layout.major);
            return {};
        }
        return std::unexpected{whyNoFFmpeg()}; // looked for again by the next video: it may be installed by then
    }
}

struct FFmpegDeleter {
    void operator()(FormatContext* format) const { av.closeInput(&format); }
    void operator()(IoContext* io) const {
        av.freePointer(reinterpret_cast<std::byte*>(io) + io_context::buffer);
        av.freeIo(&io);
    }
    void operator()(CodecContext* codec) const { av.freeCodec(&codec); }
    void operator()(AvPacket* packet) const { av.freePacket(&packet); }
    void operator()(AvFrame* frame) const { av.freeFrame(&frame); }
};
template <class T>
using Owned = std::unique_ptr<T, FFmpegDeleter>;

std::string describe(int error, bool url) {
    if (error == -ENOENT || error == -ENOTDIR) return "no such file";
    if (error == invalidData) return "not a video or sound FFmpeg can read";
    if (error == noProtocol) return "this system's FFmpeg can't read such an address";
    const int tag = -error;
    const char digit = static_cast<char>(tag >> 8 & 0xFF);
    if ((tag & 0xFF) == httpTag && (digit == '4' || digit == '5'))
        return std::format("the server answers {}{}{}", digit, static_cast<char>(tag >> 16 & 0xFF),
                           static_cast<char>(tag >> 24 & 0xFF));
    if (url && error == -EIO) return "no connection"; // also when there is no such server
    std::array<char, 256> text{};
    (void)av.errorText(error, text.data(), text.size());
    return text.data();
}

/// A resource's bytes, for FFmpeg to read as a file.
struct Bytes {
    std::span<const std::byte> bytes{};
    std::shared_ptr<const void> keepAlive{};
    std::size_t at = 0;
};

int readBytes(void* opaque, std::uint8_t* out, int size) {
    auto& from = *static_cast<Bytes*>(opaque);
    const std::size_t count = std::min(static_cast<std::size_t>(std::max(0, size)), from.bytes.size() - from.at);
    if (count == 0) return endOfFile;
    std::memcpy(out, from.bytes.data() + from.at, count);
    from.at += count;
    return static_cast<int>(count);
}

std::int64_t seekBytes(void* opaque, std::int64_t offset, int whence) {
    auto& from = *static_cast<Bytes*>(opaque);
    const auto size = static_cast<std::int64_t>(from.bytes.size());
    switch (whence & ~forceSeek) {
    case askForSize: return size;
    case SEEK_SET: break;
    case SEEK_CUR: offset += static_cast<std::int64_t>(from.at); break;
    case SEEK_END: offset += size; break;
    default: return -EINVAL;
    }
    if (offset < 0 || offset > size) return -EINVAL;
    from.at = static_cast<std::size_t>(offset);
    return offset;
}

/// FFmpeg's pixel formats by their names: the numbers move with its versions.
struct PictureFormat {
    std::string_view name;
    PixelLayout layout;
    int planes;
    int bits = 8;
    bool fullRange = false;
};
constexpr std::array<PictureFormat, 17> pictureFormats{{
    {.name = "yuv420p", .layout = PixelLayout::I420, .planes = 3},
    {.name = "yuv420p10le", .layout = PixelLayout::I420, .planes = 3, .bits = 10},
    {.name = "yuvj420p", .layout = PixelLayout::I420, .planes = 3, .fullRange = true},
    {.name = "yuv422p", .layout = PixelLayout::I422, .planes = 3},
    {.name = "yuv422p10le", .layout = PixelLayout::I422, .planes = 3, .bits = 10},
    {.name = "yuvj422p", .layout = PixelLayout::I422, .planes = 3, .fullRange = true},
    {.name = "yuv444p", .layout = PixelLayout::I444, .planes = 3},
    {.name = "yuv444p10le", .layout = PixelLayout::I444, .planes = 3, .bits = 10},
    {.name = "yuvj444p", .layout = PixelLayout::I444, .planes = 3, .fullRange = true},
    {.name = "yuv420p12le", .layout = PixelLayout::I420, .planes = 3, .bits = 12},
    {.name = "yuv422p12le", .layout = PixelLayout::I422, .planes = 3, .bits = 12},
    {.name = "yuv444p12le", .layout = PixelLayout::I444, .planes = 3, .bits = 12},
    {.name = "nv12", .layout = PixelLayout::Nv12, .planes = 2},
    {.name = "p010le", .layout = PixelLayout::Nv12, .planes = 2, .bits = 16}, // the high 10 of them
    {.name = "yuyv422", .layout = PixelLayout::Yuy2, .planes = 1},
    {.name = "bgra", .layout = PixelLayout::Bgra, .planes = 1},
    {.name = "rgba", .layout = PixelLayout::Rgba, .planes = 1},
}};

/// The message when imlui has no conversion for it.
std::expected<PictureFormat, std::string> pictureFormat(int format) {
    const char* const said = av.pixelFormatName(format);
    const std::string_view name = said ? said : "nobody knows";
    const auto* const found = std::ranges::find(pictureFormats, name, &PictureFormat::name);
    if (found != pictureFormats.end()) return *found;
    return std::unexpected{std::format("it has pictures in the format {}, which imlui can't show", name)};
}

/// What a stream says of itself beside its packets, empty when it says nothing.
std::span<const std::uint8_t> sideDataOf(const AvStream* stream, int type) {
    struct SideData {
        const std::uint8_t* data;
        std::size_t size;
    };
    SideData found{};
    if (av.streamSideData) {
        found.data = av.streamSideData(stream, type, &found.size); // FFmpeg 4 writes an int there
    } else {
        const auto* const parameters = field<const void*>(stream, av.at.parameters);
        const void* const entry = av.findSideData(field<const void*>(parameters, codec_parameters::sideData),
                                                  field<int>(parameters, codec_parameters::sideDataCount), type);
        if (entry) found = field<SideData>(entry, 0);
    }
    return found.data ? std::span{found.data, found.size} : std::span<const std::uint8_t>{};
}

/// What the file says of a stream in words (AVDictionaryEntry's `value`), "" when it doesn't.
std::string textOf(const AvStream* stream, const char* key) {
    constexpr std::size_t value = 8;
    const void* const entry =
        av.findEntry(field<const Dictionary*>(stream, av.at.timeBase + av_stream::metadata), key, nullptr, 0);
    return entry ? field<const char*>(entry, value) : "";
}

/// AVFrameSideData's `data`; nullptr when the frame has none of it.
const void* sideDataOf(const AvFrame* frame, int type) {
    constexpr std::size_t data = 8;
    const void* const entry = av.frameSideData(frame, type);
    return entry ? field<const void*>(entry, data) : nullptr;
}

/// `T` samples, a plane for each channel, one after the other.
template <class T, class Out = T>
void interleave(const std::uint8_t* const* planes, std::size_t channels, std::size_t frames, bool planar,
                std::vector<std::byte>& out) {
    out.resize(frames * channels * sizeof(Out));
    for (std::size_t c = 0; c < channels; ++c)
        for (std::size_t i = 0; i < frames; ++i) {
            const T sample =
                planar ? field<T>(planes[c], i * sizeof(T)) : field<T>(planes[0], (i * channels + c) * sizeof(T));
            setField(out.data(), (i * channels + c) * sizeof(Out), static_cast<Out>(sample));
        }
}

/// A GPU's decoder as FFmpeg reaches it.
struct GpuWay {
    const char* type;   ///< of FFmpeg's device
    std::string name{}; ///< which one; "": FFmpeg's choice
};

std::string nameOf(const GpuWay& way) { return way.name.empty() ? way.type : way.type + (" on " + way.name); }

/// In the order they are tried: VA-API on each GPU (one of two may have no driver for it, or not the codec), by the X
/// server where none may be opened (`problem`: why not), then NVIDIA's, whose driver has no VA-API.
std::vector<GpuWay> gpuWays(std::string& problem) {
    constexpr int firstNode = 128;
    constexpr int mostNodes = 8;
    std::vector<GpuWay> ways;
    for (int i = firstNode; i < firstNode + mostNodes; ++i)
        if (std::string node = std::format("/dev/dri/renderD{}", i); access(node.c_str(), R_OK | W_OK) == 0)
            ways.push_back({.type = "vaapi", .name = std::move(node)});
        else if (errno == EACCES)
            problem = "no permission for " + node;
    if (ways.empty()) ways.push_back({.type = "vaapi"});
    ways.push_back({.type = "cuda"});
    return ways;
}

/// The format of the pictures `codec` leaves on a device of this type; nullopt when it can't.
std::optional<int> gpuFormat(const Codec* codec, int type) {
    const auto config = [codec](int i) {
        return gpuSeam().codecConfig ? gpuSeam().codecConfig(codec, i) : av.codecConfig(codec, i);
    };
    for (int i = 0; const HwConfig* const found = config(i); ++i)
        if (found->deviceType == type && (found->methods & byDevice) != 0) return found->pixelFormat;
    return std::nullopt;
}

class LinuxDecoder final : public Decoder {
public:
    explicit LinuxDecoder(bool gpu) : m_gpu{gpu} {}
    std::expected<MediaInfo, std::string> open(const MediaSource& source) override;
    std::expected<MediaItem, std::string> next() override;
    bool seek(double seconds) override;
    bool seekable() const override;
    bool chooseSound(std::size_t track) override;
    double loadedUntil() override;
    void dropPictures() override;
    /// The GPU once a picture of its came; software once no way of the GPU's is left.
    [[nodiscard]] Decoding decoding() const override {
        return m_gpuProven ? Decoding::Gpu : m_way.empty() ? Decoding::Software : Decoding::Unknown;
    }
    void cancel() override { m_cancelled = true; }

private:
    struct Item {
        double time = 0;
        MediaItem data;
    };
    /// One of the two streams: its next item is decoded ahead, so the earlier of both can be given first.
    struct Stream {
        AvStream* stream = nullptr; ///< the file's; nullptr: not there, or not wanted
        int index = -1;
        Rational timeBase{.numerator = 0, .denominator = 1};
        Owned<CodecContext> codec{};
        std::deque<Owned<AvPacket>> packets{}; ///< read, and not the codec's yet
        std::optional<Item> waiting{};
        double length = 0;   ///< seconds, as the file says; 0 when it doesn't
        double read = never; ///< the last packet's time
        double given = 0;    ///< the last item's time
        int spoiled = 0;     ///< errors since the last item
        bool over = true;
        bool silent = false; ///< nothing of it for a while (mostAhead): not waited for until a packet comes
        bool endSent = false;
    };

    static int interrupted(void* decoder) { return static_cast<const LinuxDecoder*>(decoder)->m_cancelled ? 1 : 0; }

    [[nodiscard]] std::expected<void, std::string> connect(const MediaSource& source);
    [[nodiscard]] AvStream* streamAt(int index) const {
        return field<AvStream**>(m_format.get(), format_context::streams)[index];
    }
    /// The file's best stream of a kind; nullopt when it has none.
    [[nodiscard]] std::optional<int> best(int type) const;
    [[nodiscard]] Stream streamOf(int index) const;
    /// Whether a stream may go with `chosen`: they share a program, or it is in none. A program is a broadcast's channel,
    /// or one of the qualities a stream (HLS) comes in.
    [[nodiscard]] bool goesWith(int index, int chosen) const;
    /// The file's tracks of sound that go with its pictures; nothing when it has none.
    void listSounds(MediaInfo& info);
    [[nodiscard]] static std::expected<void, std::string> startCodec(Stream& stream, unsigned threads);
    /// The same with a decoder on the GPU, whose pictures are in m_gpuFormat.
    [[nodiscard]] std::expected<void, std::string> startGpu(const GpuWay& way);
    /// A decoder for the pictures: the next of m_ways that starts, else software. The message when that doesn't either.
    [[nodiscard]] std::expected<void, std::string> startPictures();
    /// Has another decoder make the pictures, after the last one given.
    [[nodiscard]] std::expected<void, std::string> leaveGpu(const std::string& why);
    /// The pictures' decoder is the GPU's, and what happened is a reason to leave it.
    [[nodiscard]] bool gpuFailed(int result);
    /// A picture of the GPU's in memory.
    [[nodiscard]] std::expected<Owned<AvFrame>, std::string> broughtBack(const AvFrame* frame) const;
    /// Keeps a packet the GPU's decoder got.
    void keep(Owned<AvPacket> packet);
    /// A picture came: lets go of the packets before the key frame it needs.
    void letGo(double time);
    void decided(bool gpu, const std::string& how);
    [[nodiscard]] double timeOfPacket(const Stream& stream, const AvPacket* packet) const;
    [[nodiscard]] static std::expected<void, std::string> checkPictures(const Stream& stream);
    [[nodiscard]] static Rotation rotationOf(const Stream& stream);
    /// Decodes the stream's next item from what is read; false when that takes more packets.
    [[nodiscard]] std::expected<bool, std::string> advance(Stream& stream);
    [[nodiscard]] std::expected<void, std::string> readPacket();
    /// What the pictures' decoder gave, wherever that is.
    [[nodiscard]] std::expected<void, std::string> pictureOf(Owned<AvFrame> frame);
    [[nodiscard]] std::expected<void, std::string> picture(Owned<AvFrame> frame);
    [[nodiscard]] ColorSpec colorOf(const AvFrame* frame, int height);
    [[nodiscard]] std::expected<void, std::string> sound(const AvFrame* frame);
    /// The stream to wait for before anything can be given; nullptr when there is none.
    [[nodiscard]] Stream* missing();
    /// No packet of it is to come.
    [[nodiscard]] bool allRead(const Stream& stream) const;
    [[nodiscard]] bool readFarAhead(const Stream& stream) const;
    [[nodiscard]] MediaItem earlier();
    /// Has the file go on from the last key frame of `by` at or before `seconds`, the other stream from about there.
    [[nodiscard]] bool go(const Stream& by, double seconds);
    /// Reads up to the pictures' next key frame: its time, or `never` when there is none before `until`.
    [[nodiscard]] std::expected<double, std::string> firstKeyFrame(double until);
    [[nodiscard]] double secondsOf(const Stream& stream, std::int64_t time) const;
    /// The time of a frame; where the one before was, and `otherwise` on, when it has none.
    [[nodiscard]] double timeOf(const Stream& stream, const AvFrame* frame, double otherwise) const;

    bool m_gpu; ///< DecoderOptions::gpu
    std::atomic<bool> m_cancelled = false;
    // In this order: the file is closed before what it reads from goes.
    std::unique_ptr<Bytes> m_bytes;
    Owned<IoContext> m_io;
    Owned<FormatContext> m_format;
    Stream m_video;
    Stream m_audio;
    std::vector<int> m_sounds;  ///< the file's numbers of MediaInfo::soundTracks
    double m_start = 0;         ///< the file's time that is the video's 0
    double m_readUntil = never; ///< the last packet's time
    double m_length = 0;
    double m_interval = MediaInfo{}.frameInterval;
    bool m_isUrl = false;
    bool m_allRead = false;
    bool m_refuses = false; ///< a seek said that it can't
    Rotation m_rotation = Rotation::None;
    float m_peak = usualPeak; ///< of HDR pictures: said with some of them, for those after it too

    // The pictures' decoder on the GPU.
    std::vector<GpuWay> m_ways;         ///< those left to try, the last first
    std::string m_way;                  ///< the one in use; "" in software
    int m_gpuFormat = -1;               ///< its pictures'
    bool m_gpuProven = false;           ///< a picture of it came
    std::string m_whySoftware;          ///< what was wrong with each way tried
    std::deque<Owned<AvPacket>> m_kept; ///< what it got since a key frame, for the decoder after it
    std::size_t m_keptBytes = 0;
    bool m_untilKeyFrame = false; ///< m_kept was too much: pictures start again at the next one
    double m_lastPicture = never; ///< since the last seek
    double m_skipTo = never;      ///< what isn't after it was given by the decoder before

    // The sound's conversion, and where on its stream's clock it is.
    std::unique_ptr<audio::StreamConverter> m_converter;
    std::array<int, 3> m_soundFormat{}; ///< the converter's: samples, channels, rate
    std::vector<std::byte> m_samples;
    double m_soundFrom = never;
    std::uint64_t m_soundFrames = 0; ///< the codec's, since m_soundFrom
    std::uint64_t m_soundMade = 0;   ///< the mixer's
};

std::expected<void, std::string> LinuxDecoder::connect(const MediaSource& source) {
    const std::string what = "can't open '" + source.name + "'";
    FormatContext* format = av.allocFormat();
    if (!format) return std::unexpected{what + ": out of memory"};
    setField(format, av.at.interrupt, Interrupt{.callback = &interrupted, .opaque = this});
    Dictionary* options = nullptr;
    std::string address;
    switch (source.kind) {
    case MediaSource::Kind::File: address = "file:" + source.path.string(); break; // a name may look like an address
    case MediaSource::Kind::Url:
        m_isUrl = true;
        address = source.name;
        // A server closes the connection of a video that is paused for long.
        (void)av.setEntry(&options, "reconnect", "1", 0);
        (void)av.setEntry(&options, "reconnect_delay_max", "4", 0);
        // A server that doesn't answer, microseconds.
        (void)av.setEntry(&options, "rw_timeout", "30000000", 0);
        break;
    case MediaSource::Kind::Memory: {
        constexpr int bufferSize = 32768;
        m_bytes = std::make_unique<Bytes>(Bytes{.bytes = source.bytes, .keepAlive = source.keepAlive});
        auto* buffer = static_cast<std::uint8_t*>(av.allocate(bufferSize));
        m_io.reset(av.allocIo(buffer, bufferSize, 0, m_bytes.get(), &readBytes, nullptr, &seekBytes));
        if (!m_io) {
            av.freePointer(&buffer);
            av.closeInput(&format);
            return std::unexpected{what + ": out of memory"};
        }
        setField(format, format_context::io, m_io.get());
        (void)av.setEntry(&options, "protocol_whitelist", "data", 0); // a list in it opens no files
        break;
    }
    }
    int result = av.openInput(&format, address.c_str(), nullptr, &options); // frees it when it can't
    av.freeDictionary(&options);
    if (result >= 0) {
        m_format.reset(format);
        result = av.findStreamInfo(format, nullptr);
    }
    if (m_cancelled) return std::unexpected{std::string{"cancelled"}};
    if (result < 0) return std::unexpected{what + ": " + describe(result, m_isUrl)};
    return {};
}

std::optional<int> LinuxDecoder::best(int type) const {
    const int index = av.findBestStream(m_format.get(), type, -1, m_video.index, nullptr, 0);
    if (index < 0) return std::nullopt;
    const int disposition = field<int>(streamAt(index), av.at.timeBase + av_stream::disposition);
    if ((disposition & attachedPicture) != 0) return std::nullopt; // an album's cover
    return index;
}

LinuxDecoder::Stream LinuxDecoder::streamOf(int index) const {
    const std::size_t from = av.at.timeBase;
    Stream stream{.stream = streamAt(index), .index = index};
    stream.timeBase = field<Rational>(stream.stream, from);
    if (stream.timeBase.denominator <= 0) stream.timeBase = {.numerator = 0, .denominator = 1};
    if (const auto length = field<std::int64_t>(stream.stream, from + av_stream::duration); length > 0)
        stream.length = static_cast<double>(length) * stream.timeBase.numerator / stream.timeBase.denominator;
    return stream;
}

bool LinuxDecoder::goesWith(int index, int chosen) const {
    bool inNone = true;
    for (AvProgram* program = nullptr; (program = av.programOf(m_format.get(), program, index)) != nullptr;) {
        inNone = false;
        const auto* const streams = field<const unsigned*>(program, av_program::streams);
        if (std::ranges::contains(std::span{streams, field<unsigned>(program, av_program::streamCount)},
                                  static_cast<unsigned>(chosen)))
            return true;
    }
    return inNone;
}

void LinuxDecoder::listSounds(MediaInfo& info) {
    const std::optional<int> preferred = best(audioStream);
    if (!preferred) return;
    const auto count = static_cast<int>(field<unsigned>(m_format.get(), format_context::streamCount));
    for (int i = 0; i < count; ++i) {
        const AvStream* const stream = streamAt(i);
        const auto* const parameters = field<const void*>(stream, av.at.parameters);
        if (field<int>(parameters, codec_parameters::kind) != audioStream) continue;
        // The preferred one is the pictures' program's, unless that has none: then it is the only one.
        if (i != *preferred && !goesWith(i, *preferred)) continue;
        if (i == *preferred) info.soundTrack = m_sounds.size();
        m_sounds.push_back(i);
        info.soundTracks.push_back({.language = textOf(stream, "language"),
                                    .label = textOf(stream, "title"),
                                    .channels = field<int>(parameters, av.at.storedChannels)});
    }
}

/// Opens `codec` for a stream, on `device` when there is one, which it takes. FFmpeg's error, or 0.
int openCodec(Owned<CodecContext>& context, const Codec* codec, const AvStream* stream, Rational timeBase,
              unsigned threads, Buffer* device = nullptr) {
    const auto* const parameters = field<const CodecParameters*>(stream, av.at.parameters);
    context.reset(av.allocCodec(codec));
    // FFmpeg then has the codec's pictures made there, where it can.
    if (context && device) setField(context.get(), av.at.gpu, device);
    int result = context ? av.takeParameters(context.get(), parameters) : -ENOMEM;
    if (result >= 0) {
        (void)av.setInteger(context.get(), "threads", threads, 0);
        (void)av.setText(context.get(), "flags", "+unaligned", 0); // a crop to the pixel
        // What an encoder put before a sound's start is left out by its time.
        (void)av.setRational(context.get(), "pkt_timebase", timeBase, 0);
        result = av.openCodec(context.get(), codec, nullptr);
    }
    return std::min(result, 0);
}

int codecOf(const AvStream* stream) {
    return field<int>(field<const void*>(stream, av.at.parameters), codec_parameters::codec);
}

std::expected<void, std::string> LinuxDecoder::startCodec(Stream& stream, unsigned threads) {
    const int id = codecOf(stream.stream);
    const Codec* const codec = av.findDecoder(id);
    if (!codec)
        return std::unexpected{std::format("this system's FFmpeg has no decoder for it ({})", av.codecName(id))};
    Owned<CodecContext> context;
    if (const int result = openCodec(context, codec, stream.stream, stream.timeBase, threads); result < 0)
        return std::unexpected{
            std::format("FFmpeg's decoder doesn't take it ({}): {}", av.codecName(id), describe(result, false))};
    stream.codec = std::move(context);
    stream.over = false;
    return {};
}

std::expected<void, std::string> LinuxDecoder::startGpu(const GpuWay& way) {
    // By its name: the first decoder of a codec may be a library that has software only (AV1's).
    const char* const name = av.codecName(codecOf(m_video.stream));
    const Codec* const codec = av.findNamedDecoder(name);
    const int type = av.deviceType(way.type);
    const auto format = codec ? gpuFormat(codec, type) : std::nullopt;
    if (!format) return std::unexpected{std::format("this system's FFmpeg can't do that with {}", name)};
    Buffer* device = nullptr;
    const char* const which = way.name.empty() ? nullptr : way.name.c_str();
    const int made = gpuSeam().createDevice
                         ? gpuSeam().createDevice(reinterpret_cast<void**>(&device), type, which, nullptr, 0)
                         : av.createDevice(&device, type, which, nullptr, 0);
    if (made < 0) return std::unexpected{"no such device, or no driver: " + describe(made, false)};
    Owned<CodecContext> context;
    // One thread: more only hold pictures back.
    if (const int result = openCodec(context, codec, m_video.stream, m_video.timeBase, 1, device); result < 0)
        return std::unexpected{describe(result, false)};
    m_video.codec = std::move(context);
    m_video.over = false;
    m_gpuFormat = *format;
    return {};
}

void LinuxDecoder::decided(bool gpu, const std::string& how) {
    log::info("video: its pictures are decoded {}{}", gpu ? "on the GPU, by " : "in software: ", how);
    if (gpuSeam().decided) gpuSeam().decided(gpu, how);
}

std::expected<void, std::string> LinuxDecoder::startPictures() {
    m_gpuProven = false;
    while (!m_ways.empty() && !m_cancelled) {
        const GpuWay way = std::move(m_ways.back());
        m_ways.pop_back();
        const auto started = startGpu(way);
        m_way = nameOf(way);
        if (started) return {};
        m_whySoftware += std::format("{}{}: {}", m_whySoftware.empty() ? "" : "; ", m_way, started.error());
    }
    m_way.clear();
    if (m_cancelled) return std::unexpected{std::string{"cancelled"}};
    decided(false, m_whySoftware);
    return startCodec(
        m_video, m_interval > slowPictures ? 1U : std::clamp(std::thread::hardware_concurrency(), 1U, mostThreads));
}

std::expected<void, std::string> LinuxDecoder::leaveGpu(const std::string& why) {
    m_whySoftware += std::format("{}{}: {}", m_whySoftware.empty() ? "" : "; ", m_way, why);
    // One that worked and stopped has a reason the others are likely to share (the driver was reset).
    if (m_gpuProven) m_ways.clear();
    m_video.codec.reset();
    m_untilKeyFrame = m_kept.empty() && m_lastPicture != never;
    std::ranges::move(m_video.packets, std::back_inserter(m_kept));
    m_video.packets = std::exchange(m_kept, {});
    m_keptBytes = 0;
    m_video.endSent = false;
    m_video.spoiled = 0;
    m_skipTo = m_lastPicture;
    return startPictures();
}

bool LinuxDecoder::gpuFailed(int result) {
    if (m_way.empty()) return false;
    if (result == endOfFile) return !m_gpuProven;
    // A damaged packet is no reason once it works, but many are: software gets more out of them.
    return result != invalidData || !m_gpuProven || m_video.spoiled >= mostSpoiled;
}

std::expected<Owned<AvFrame>, std::string> LinuxDecoder::broughtBack(const AvFrame* frame) const {
    // FFmpeg goes on in software by itself, on this one thread.
    if (field<int>(frame, av_frame::format) != m_gpuFormat)
        return std::unexpected{std::string{"it doesn't decode this kind of picture"}};
    Owned<AvFrame> copy{av.allocFrame()};
    int result = -ENOMEM;
    if (copy)
        result = gpuSeam().transfer ? gpuSeam().transfer(copy.get(), frame, 0) : av.transfer(copy.get(), frame, 0);
    if (result >= 0) result = av.copyProperties(copy.get(), frame);
    if (result >= 0) result = av.crop(copy.get(), toThePixel);
    if (result < 0) return std::unexpected{"its picture can't be had: " + describe(result, false)};
    if (auto known = pictureFormat(field<int>(copy.get(), av_frame::format)); !known)
        return std::unexpected{std::move(known.error())};
    return copy;
}

double LinuxDecoder::timeOfPacket(const Stream& stream, const AvPacket* packet) const {
    auto time = field<std::int64_t>(packet, av_packet::time);
    if (time == noTime) time = field<std::int64_t>(packet, av_packet::decodeTime);
    return time == noTime ? never : secondsOf(stream, time);
}

void LinuxDecoder::keep(Owned<AvPacket> packet) {
    const bool key = (field<int>(packet.get(), av_packet::flags) & keyFrame) != 0;
    // Without the key frame before them the others are of no use; a file may not mark its first ones.
    if (m_kept.empty() && !key && m_lastPicture != never) return;
    // Nor without a time: which of their pictures were given couldn't be told.
    if (m_gpuProven && timeOfPacket(m_video, packet.get()) == never) return;
    m_keptBytes += static_cast<std::size_t>(std::max(0, field<int>(packet.get(), av_packet::size)));
    m_kept.push_back(std::move(packet));
    if (m_keptBytes <= mostKept || !m_gpuProven) return;
    m_kept.clear();
    m_keptBytes = 0;
}

void LinuxDecoder::letGo(double time) {
    const auto needed = std::ranges::find_if(m_kept | std::views::reverse, [&](const Owned<AvPacket>& packet) {
        return (field<int>(packet.get(), av_packet::flags) & keyFrame) != 0 &&
               timeOfPacket(m_video, packet.get()) <= time;
    });
    if (needed == std::ranges::rend(m_kept)) return;
    const auto from = std::prev(needed.base());
    for (auto packet = m_kept.begin(); packet != from; ++packet)
        m_keptBytes -= static_cast<std::size_t>(std::max(0, field<int>(packet->get(), av_packet::size)));
    m_kept.erase(m_kept.begin(), from);
}

std::expected<void, std::string> LinuxDecoder::checkPictures(const Stream& stream) {
    // One whose pictures are in Dolby's own colors, with nothing in them for a screen without it.
    const auto dolby = sideDataOf(stream.stream, dolbyVision);
    if (dolby.size() >= dolby_vision::size && dolby[dolby_vision::shownWithoutIt] == 0)
        return std::unexpected{std::format("it is Dolby Vision alone (profile {}), which imlui can't show",
                                           int{dolby[dolby_vision::profile]})};
    const int format = field<int>(field<const void*>(stream.stream, av.at.parameters), av.at.pixelFormat);
    if (format < 0) return {}; // the pictures will say
    if (auto known = pictureFormat(format); !known) return std::unexpected{std::move(known.error())};
    return {};
}

Rotation LinuxDecoder::rotationOf(const Stream& stream) {
    const auto found = sideDataOf(stream.stream, displayMatrix);
    std::array<std::int32_t, 9> matrix{};
    if (found.size() < sizeof matrix) return Rotation::None;
    std::memcpy(matrix.data(), found.data(), sizeof matrix);
    const double degrees = -av.rotation(matrix.data()); // clockwise
    if (!std::isfinite(degrees)) return Rotation::None;
    switch ((std::lround(degrees / 90) % 4 + 4) % 4) {
    case 1: return Rotation::Clockwise90;
    case 2: return Rotation::Clockwise180;
    case 3: return Rotation::Clockwise270;
    default: return Rotation::None;
    }
}

std::expected<MediaInfo, std::string> LinuxDecoder::open(const MediaSource& source) {
    if (m_cancelled) return std::unexpected{std::string{"cancelled"}};
    if (auto there = ensureFFmpeg(); !there) return std::unexpected{std::move(there.error())};
    if (auto connected = connect(source); !connected) return std::unexpected{std::move(connected.error())};

    const std::string what = "can't play '" + source.name + "'";
    MediaInfo info;
    if (const auto index = best(videoStream)) {
        m_video = streamOf(*index);
        info.hasVideo = true;
    }
    listSounds(info);
    info.hasAudio = !m_sounds.empty();
    if (!info.hasVideo && !info.hasAudio) return std::unexpected{what + ": nothing in it to play"};
    if (info.hasVideo) {
        const auto* const parameters = field<const void*>(m_video.stream, av.at.parameters);
        const auto aspect = av.pixelAspect(m_format.get(), m_video.stream, nullptr);
        std::tie(info.width, info.height) =
            displaySize(field<int>(parameters, av.at.pixelFormat + codec_parameters::widthAfterFormat),
                        field<int>(parameters, av.at.pixelFormat + codec_parameters::heightAfterFormat),
                        aspect.numerator, aspect.denominator);
        const auto rate = field<Rational>(m_video.stream, av.at.timeBase + av_stream::frameRate);
        if (rate.numerator > 0 && rate.denominator > 0)
            m_interval = info.frameInterval = static_cast<double>(rate.denominator) / rate.numerator;
        info.rotation = m_rotation = rotationOf(m_video);
        info.planes = true;
        if (m_gpu) {
            m_ways = gpuWays(m_whySoftware);
            std::ranges::reverse(m_ways);
        } else {
            m_whySoftware = "asked for";
        }
        auto started = checkPictures(m_video);
        if (started) started = startPictures();
        if (!started) return std::unexpected{what + ", its pictures: " + started.error()};
    }
    if (info.hasAudio) {
        m_audio = streamOf(m_sounds[info.soundTrack]);
        auto started = startCodec(m_audio, 1);
        for (std::size_t i = 0; !started && i < m_sounds.size(); ++i)
            if (Stream other = streamOf(m_sounds[i]); startCodec(other, 1)) {
                info.soundTrack = i;
                m_audio = std::move(other);
                started = {};
            }
        if (!started) {
            if (!info.hasVideo) return std::unexpected{what + ", its sound: " + started.error()};
            log::warn("video: '{}' plays without its sound: {}", source.name, started.error());
            m_audio = Stream{};
            info.hasAudio = false;
            info.soundTracks.clear();
            m_sounds.clear();
        }
    }

    FormatContext* const format = m_format.get();
    const auto count = static_cast<int>(field<unsigned>(format, format_context::streamCount));
    for (int i = 0; i < count; ++i)
        if (i != m_video.index && i != m_audio.index)
            setField(streamAt(i), av.at.timeBase + av_stream::discard, discardAll);
    // A recording cut from a broadcast starts at any time.
    if (const auto start = field<std::int64_t>(format, av.at.start); start > 0)
        m_start = static_cast<double>(start) / ticksPerSecond;
    const auto duration = field<std::int64_t>(format, av.at.start + format_context::durationAfterStart);
    info.duration =
        duration > 0 ? static_cast<double>(duration) / ticksPerSecond : std::max(m_video.length, m_audio.length);
    m_length = info.duration;
    return info;
}

bool LinuxDecoder::chooseSound(std::size_t track) {
    if (track >= m_sounds.size()) return false;
    if (m_sounds[track] == m_audio.index) return true;
    Stream other = streamOf(m_sounds[track]);
    if (!startCodec(other, 1)) return false;
    setField(m_audio.stream, av.at.timeBase + av_stream::discard, discardAll);
    setField(other.stream, av.at.timeBase + av_stream::discard, discardNothing);
    m_audio = std::move(other);
    return true;
}

double LinuxDecoder::loadedUntil() {
    // FFmpeg keeps no more of a connection than what it reads next.
    return m_isUrl && !m_allRead ? m_readUntil : std::numeric_limits<double>::infinity();
}

double LinuxDecoder::secondsOf(const Stream& stream, std::int64_t time) const {
    return static_cast<double>(time) * stream.timeBase.numerator / stream.timeBase.denominator - m_start;
}

double LinuxDecoder::timeOf(const Stream& stream, const AvFrame* frame, double otherwise) const {
    const auto time = field<std::int64_t>(frame, av.at.bestTime);
    return time == noTime ? stream.given + otherwise : secondsOf(stream, time);
}

std::expected<void, std::string> LinuxDecoder::readPacket() {
    Owned<AvPacket> packet{av.allocPacket()};
    if (!packet) return std::unexpected{std::string{"out of memory"}};
    const int result = av.readFrame(m_format.get(), packet.get());
    if (result == again) return {};
    if (result < 0) {
        m_allRead = true;
        // The end and a lost connection may look alike.
        if (m_isUrl && m_length > 0 && std::max(m_readUntil, 0.0) < m_length - lengthSlack)
            return std::unexpected{std::string{"the connection was lost"}};
        if (result == endOfFile) return {};
        if (result != invalidData) return std::unexpected{describe(result, m_isUrl)};
        log::warn("video: a file is damaged, or cut short: it ends there");
        return {};
    }
    const int index = field<int>(packet.get(), av_packet::stream);
    if (index != m_video.index && index != m_audio.index) return {};
    Stream& stream = index == m_video.index ? m_video : m_audio;
    if (stream.endSent || stream.over) return {};
    if (const double seconds = timeOfPacket(stream, packet.get()); seconds != never) {
        m_readUntil = std::max(m_readUntil, seconds);
        stream.read = std::max(stream.read, seconds);
    }
    stream.silent = false;
    stream.packets.push_back(std::move(packet));
    return {};
}

std::expected<bool, std::string> LinuxDecoder::advance(Stream& stream) {
    while (!stream.waiting && !stream.over && !m_cancelled) {
        Owned<AvFrame> frame{av.allocFrame()};
        int result = frame ? av.receiveFrame(stream.codec.get(), frame.get()) : -ENOMEM;
        if (result >= 0) {
            stream.spoiled = 0;
            if (auto made = &stream == &m_video ? pictureOf(std::move(frame)) : sound(frame.get()); !made)
                return std::unexpected{std::move(made.error())};
            continue;
        }
        const bool onGpu = &stream == &m_video && !m_way.empty();
        if (result == endOfFile && !(onGpu && gpuFailed(result))) {
            stream.over = true;
            break;
        }
        if (result == again) {
            if (onGpu && !m_gpuProven && (m_kept.size() >= mostBeforeAPicture || m_keptBytes > mostKept)) {
                result = endOfFile; // it takes everything and gives nothing
            } else if (!stream.packets.empty()) {
                Owned<AvPacket> packet = std::move(stream.packets.front());
                stream.packets.pop_front();
                if (&stream == &m_video && m_untilKeyFrame) {
                    if ((field<int>(packet.get(), av_packet::flags) & keyFrame) == 0) continue;
                    m_untilKeyFrame = false;
                }
                result = av.sendPacket(stream.codec.get(), packet.get());
                if (onGpu) keep(std::move(packet));
            } else if (!stream.endSent && allRead(stream)) {
                stream.endSent = true;
                result = av.sendPacket(stream.codec.get(), nullptr);
            } else {
                return false;
            }
            if (result >= 0) continue;
        }
        if (onGpu && gpuFailed(result)) {
            auto left = leaveGpu(result == endOfFile ? "it gives no picture" : describe(result, false));
            if (!left) return std::unexpected{std::move(left.error())};
            continue;
        }
        if (result != invalidData || ++stream.spoiled > mostSpoiled)
            return std::unexpected{"FFmpeg's decoder failed: " +
                                   (result == invalidData ? "the file is damaged" : describe(result, false))};
    }
    return true;
}

ColorSpec LinuxDecoder::colorOf(const AvFrame* frame, int height) {
    ColorSpec color{.fullRange = field<int>(frame, av.at.colorRange) == fullRange};
    switch (field<int>(frame, av.at.colorRange + av_frame::matrixAfterRange)) { // AVColorSpace
    case 2: color.matrix = height >= 720 ? ColorMatrix::Bt709 : ColorMatrix::Bt601; break;
    case 4:
    case 5:
    case 6: color.matrix = ColorMatrix::Bt601; break;
    case 9:
    case 10: color.matrix = ColorMatrix::Bt2020; break;
    default: color.matrix = ColorMatrix::Bt709; break;
    }
    switch (field<int>(frame, av.at.colorRange + av_frame::transferAfterRange)) { // AVColorTransferCharacteristic
    case 16: color.transfer = Transfer::Pq; break;
    case 18: color.transfer = Transfer::Hlg; break;
    default: return color;
    }
    double screen = 0;
    if (const void* const mastering = sideDataOf(frame, frameMasteringDisplay);
        mastering && field<int>(mastering, mastering_display::hasPeak) != 0)
        if (const auto peak = field<Rational>(mastering, mastering_display::peak); peak.denominator > 0)
            screen = static_cast<double>(peak.numerator) / peak.denominator;
    const void* const light = sideDataOf(frame, frameLightLevel); // MaxCLL is its first
    const double pixel = light ? field<unsigned>(light, 0) : 0;
    if (screen > 0 || pixel > 0) m_peak = hdrPeak(pixel, screen);
    color.peak = m_peak;
    return color;
}

std::expected<void, std::string> LinuxDecoder::pictureOf(Owned<AvFrame> frame) {
    if (!m_way.empty()) {
        auto copy = broughtBack(frame.get());
        if (!copy) return leaveGpu(copy.error());
        frame = std::move(*copy);
        if (!m_gpuProven) decided(true, m_way);
        m_gpuProven = true;
    }
    const double time = timeOf(m_video, frame.get(), m_interval);
    if (time <= m_skipTo) return {};
    m_skipTo = never;
    m_lastPicture = time;
    if (!m_way.empty()) letGo(time);
    return picture(std::move(frame));
}

std::expected<void, std::string> LinuxDecoder::picture(Owned<AvFrame> frame) {
    const AvFrame* const from = frame.get();
    const auto format = pictureFormat(field<int>(from, av_frame::format));
    if (!format) return std::unexpected{format.error()};
    Frame made{.time = timeOf(m_video, from, m_interval),
               .width = field<int>(from, av_frame::width),
               .height = field<int>(from, av_frame::height),
               .layout = format->layout,
               .bits = format->bits,
               .rotation = m_rotation};
    if (made.width <= 0 || made.height <= 0 || made.width > mostSide || made.height > mostSide)
        return std::unexpected{std::format("it has pictures of {} x {}", made.width, made.height)};
    const auto planes = field<std::array<const std::uint8_t*, 3>>(from, av_frame::data);
    const auto strides = field<std::array<int, 3>>(from, av_frame::strides);
    for (std::size_t i = 0; i < static_cast<std::size_t>(format->planes); ++i)
        made.planes[i] = {.data = planes[i], .stride = strides[i]};
    made.color = colorOf(from, made.height);
    made.color.fullRange |= format->fullRange;
    made.keepAlive = std::shared_ptr<AvFrame>{std::move(frame)};
    m_video.waiting = Item{.time = made.time, .data = std::move(made)};
    return {};
}

std::expected<void, std::string> LinuxDecoder::sound(const AvFrame* frame) {
    const std::array wanted{field<int>(frame, av_frame::format), field<int>(frame, av.at.channels),
                            field<int>(frame, av.at.sampleRate)};
    const auto [samples, channels, rate] = wanted;
    // AVSampleFormat: 8, 16 and 32 bits, float, double, then the same with a plane for each channel.
    constexpr int kinds = 5;
    constexpr std::array<audio::SampleFormat, kinds> formats{audio::SampleFormat::U8, audio::SampleFormat::S16,
                                                             audio::SampleFormat::S32, audio::SampleFormat::F32,
                                                             audio::SampleFormat::F32};
    if (!m_converter || m_soundFormat != wanted) {
        const bool known = samples >= 0 && samples < 2 * kinds;
        m_converter =
            known ? audio::makeStreamConverter(formats[static_cast<std::size_t>(samples % kinds)], channels, rate)
                  : nullptr;
        if (!m_converter)
            return std::unexpected{
                std::format("its sound has {} channels at {} Hz (sample format {}), which imlui can't play", channels,
                            rate, samples)};
        m_soundFormat = wanted;
        m_soundFrom = never;
    }
    const auto count = static_cast<std::size_t>(std::max(0, field<int>(frame, av_frame::samples)));
    const auto wide = static_cast<std::size_t>(channels);
    const auto* const planes = field<const std::uint8_t* const*>(frame, av_frame::allData);
    const bool planar = samples >= kinds;
    switch (samples % kinds) {
    case 0: interleave<std::uint8_t>(planes, wide, count, planar, m_samples); break;
    case 1: interleave<std::int16_t>(planes, wide, count, planar, m_samples); break;
    case 2: interleave<std::int32_t>(planes, wide, count, planar, m_samples); break;
    case 3: interleave<float>(planes, wide, count, planar, m_samples); break;
    default: interleave<double, float>(planes, wide, count, planar, m_samples); break;
    }

    // The converter's sound has no seams, so its time is counted, and the file's only tells where there is a gap.
    const double counted = m_soundFrom + static_cast<double>(m_soundFrames) / rate;
    const double time = field<std::int64_t>(frame, av.at.bestTime) == noTime && m_soundFrom != never
                            ? counted
                            : timeOf(m_audio, frame, 0);
    if (std::abs(time - counted) > soundSeam) {
        m_converter->reset();
        m_soundFrom = time;
        m_soundFrames = m_soundMade = 0;
    }
    SoundChunk chunk{.time = m_soundFrom + static_cast<double>(m_soundMade) / audio::mixRate};
    m_soundFrames += m_converter->convert(m_samples, chunk.samples);
    m_soundMade += chunk.samples.size() / static_cast<std::size_t>(audio::mixChannels);
    if (!chunk.samples.empty()) m_audio.waiting = Item{.time = chunk.time, .data = std::move(chunk)};
    return {};
}

LinuxDecoder::Stream* LinuxDecoder::missing() {
    Stream* silent = nullptr;
    for (Stream* stream : {&m_audio, &m_video}) {
        if (stream->waiting || stream->over) continue;
        if (!stream->silent) return stream;
        silent = stream;
    }
    return m_video.waiting || m_audio.waiting ? nullptr : silent;
}

bool LinuxDecoder::allRead(const Stream& stream) const {
    return m_allRead || (stream.length > 0 && m_readUntil > std::max(stream.length, stream.read) + pastItsEnd);
}

bool LinuxDecoder::readFarAhead(const Stream& stream) const {
    const Stream& other = &stream == &m_video ? m_audio : m_video;
    return other.waiting && m_readUntil > std::max(other.waiting->time, stream.read) + mostAhead;
}

MediaItem LinuxDecoder::earlier() {
    if (!m_video.waiting && !m_audio.waiting) return MediaEnd{};
    const bool video = m_video.waiting && (!m_audio.waiting || m_video.waiting->time < m_audio.waiting->time);
    Stream& stream = video ? m_video : m_audio;
    Item item = std::move(*stream.waiting);
    stream.waiting.reset();
    stream.given = item.time;
    return std::move(item.data);
}

std::expected<MediaItem, std::string> LinuxDecoder::next() {
    while (!m_cancelled) {
        Stream* const stream = missing();
        if (!stream) return earlier();
        const auto advanced = advance(*stream);
        std::expected<void, std::string> done;
        if (!advanced)
            done = std::unexpected{advanced.error()};
        else if (!*advanced && readFarAhead(*stream))
            stream->silent = true;
        else if (!*advanced)
            done = readPacket();
        if (m_cancelled) break; // that is why
        if (!done) return std::unexpected{"it broke off: " + done.error()};
    }
    return std::unexpected{std::string{"cancelled"}};
}

void LinuxDecoder::dropPictures() {
    if (!m_video.stream) return;
    setField(m_video.stream, av.at.timeBase + av_stream::discard, discardAll);
    m_video = Stream{};
    m_way.clear();
    m_kept.clear();
}

bool LinuxDecoder::go(const Stream& by, double seconds) {
    if (by.timeBase.numerator <= 0) return false;
    const double ticks = (seconds + m_start) * by.timeBase.denominator / by.timeBase.numerator;
    if (const int result = av.seekFrame(m_format.get(), by.index, std::llround(ticks), seekBackward); result < 0) {
        m_refuses = result == -ENOSYS;
        return false;
    }
    m_readUntil = never;
    m_allRead = false;
    m_soundFrom = m_lastPicture = m_skipTo = never;
    m_kept.clear();
    m_keptBytes = 0;
    m_untilKeyFrame = false;
    for (Stream* stream : {&m_video, &m_audio}) {
        if (!stream->stream) continue;
        av.flushCodec(stream->codec.get());
        stream->packets.clear();
        stream->waiting.reset();
        stream->over = stream->silent = stream->endSent = false;
        stream->spoiled = 0;
        stream->read = never;
        stream->given = std::max(0.0, seconds);
    }
    return true;
}

std::expected<double, std::string> LinuxDecoder::firstKeyFrame(double until) {
    std::size_t seen = 0;
    while (!m_allRead && !m_cancelled && m_readUntil < until) {
        if (auto read = readPacket(); !read) return std::unexpected{std::move(read.error())};
        if (m_video.packets.size() == seen) continue;
        seen = m_video.packets.size();
        const AvPacket* const packet = m_video.packets.back().get();
        const auto time = field<std::int64_t>(packet, av_packet::time);
        if ((field<int>(packet, av_packet::flags) & keyFrame) != 0 && time != noTime) return secondsOf(m_video, time);
    }
    return never;
}

bool LinuxDecoder::seekable() const {
    if (m_refuses) return false;
    const FormatContext* const format = m_format.get();
    if (!format) return true;
    if ((field<int>(format, format_context::flags) & formatUnseekable) != 0) return false;
    // A list of other addresses (HLS, DASH) needs nothing more of its own connection.
    const std::string_view demuxer = field<const char*>(field<const void*>(format, format_context::demuxer), 0);
    if (demuxer.starts_with("hls") || demuxer.starts_with("dash")) return true;
    const auto* const io = field<const void*>(format, format_context::io);
    return !io || field<int>(io, io_context::seekable) != 0;
}

bool LinuxDecoder::seek(double seconds) {
    if (m_cancelled || !seekable()) return false;
    const Stream& by = m_video.stream ? m_video : m_audio;
    if (!by.stream) return true; // a silent video whose pictures aren't wanted
    if (seconds <= 0) return go(by, -beforeStart) || go(by, 0);
    if (!m_video.stream) return go(by, std::max(0.0, seconds - soundLead));
    // A file without an index (MPEG-TS) is entered at the place, and its next key frame may be after it.
    for (double back = 0; seconds - back > 0; back = back * 2 + 1) {
        if (!go(m_video, seconds - back)) return false;
        const auto first = firstKeyFrame(seconds + mostAhead);
        if (!first || m_cancelled) return false;
        if (*first <= seconds + timeRounding) return true;
    }
    return seek(0);
}

} // namespace

std::expected<std::unique_ptr<Decoder>, std::string> platformDecoder(DecoderOptions options) {
    return std::make_unique<LinuxDecoder>(options.gpu);
}

} // namespace imlui::video
