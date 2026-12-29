// The system's FFmpeg, whichever version it has, for what decodes with it (platform/linux.cpp) and what encodes (the
// recording feature's platform/linux_encoder.cpp): its libraries, loaded the first time they are asked for and not
// linked, and nothing of FFmpeg's is needed to build: an app starts on a system without them, and says what to install
// when it needs them. The functions are called by their names; the few fields read from its structs are where `layouts`
// says. FFmpeg moves them with a major version, and only then, so a major that isn't in the table is refused.
// tools/ffmpeg/offsets.c prints a new one's row.
//
// Here is what the decoder calls, and what both do: what the encoder alone needs it finds itself (findFunction), so
// that an app which only plays doesn't have it.
module;

#include <dlfcn.h>
#include <errno.h>
#include <unistd.h>

export module imlui.features.video.linux_ffmpeg;

import std;

import imlui.features.video.linux_gpu;
import imlui.log;

export namespace imlui::video::ffmpeg {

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

/// AVIOInterruptCB, AVIOContext's callbacks.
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

// What no version has moved, of what both use (tools/ffmpeg/offsets.c checks it).
namespace format_context {
constexpr std::size_t io = 32;
}
namespace av_stream { // from its time base on
constexpr std::size_t frameRate = 56;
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

// FFmpeg's numbers.
constexpr int videoStream = 0;
constexpr int audioStream = 1;
constexpr int displayMatrix = 5;
constexpr int keyFrame = 1;

/// A tag of four characters as an error.
constexpr int tagged(int a, char b, char c, char d) { return -(a | b << 8 | c << 16 | d << 24); }
constexpr int endOfFile = tagged('E', 'O', 'F', ' ');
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
    void* format = nullptr; ///< the libraries, for findFunction()
    void* codec = nullptr;
    void* util = nullptr;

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

/// Filled by the first ensureFFmpeg() that finds it, and only read after it.
extern FFmpeg av;

/// Before anything of `av` is used. The message when it isn't there says what `what` ("video") needs. Any thread,
/// better not the main one: the libraries and what they need are many files.
[[nodiscard]] std::expected<void, std::string> ensureFFmpeg(std::string_view what);

/// The function `name` of one of av's libraries. False, and in the log, when it isn't there.
template <class Fn>
bool findFunction(void* library, const char* name, Fn*& fn);

/// FFmpeg's words for an error.
[[nodiscard]] std::string errorText(int error);

struct FFmpegDeleter {
    void operator()(CodecContext* codec) const { av.freeCodec(&codec); }
    void operator()(AvPacket* packet) const { av.freePacket(&packet); }
    void operator()(AvFrame* frame) const { av.freeFrame(&frame); }
};
template <class T>
using Owned = std::unique_ptr<T, FFmpegDeleter>;

/// A GPU's codecs as FFmpeg reaches them.
struct GpuWay {
    const char* type;   ///< of FFmpeg's device
    std::string name{}; ///< which one; "": FFmpeg's choice
};

[[nodiscard]] std::string nameOf(const GpuWay& way);
/// In the order they are tried: VA-API on each GPU (one of two may have no driver for it, or not the codec), by the X
/// server where none may be opened (`problem`: why not), then NVIDIA's, whose driver has no VA-API.
[[nodiscard]] std::vector<GpuWay> gpuWays(std::string& problem);
/// FFmpeg's device for it, the caller's to give to a codec; the message when there is none.
[[nodiscard]] std::expected<Buffer*, std::string> openGpu(const GpuWay& way);

} // namespace imlui::video::ffmpeg

namespace imlui::video::ffmpeg {

void* symbolOf(void* library, const char* name);

template <class Fn>
bool findFunction(void* library, const char* name, Fn*& fn) {
    fn = reinterpret_cast<Fn*>(symbolOf(library, name));
    return fn != nullptr;
}

} // namespace imlui::video::ffmpeg

module :private;

namespace imlui::video::ffmpeg {

FFmpeg av;

void* symbolOf(void* library, const char* name) {
    void* const found = dlsym(library, name);
    if (!found) log::warn("FFmpeg has no {}", name);
    return found;
}

namespace {

// Of its log.
constexpr int logInfo = 32;
constexpr int logQuiet = -8;

void* openLibrary(std::string_view name, int major) {
    const std::string file = std::format("lib{}.so.{}", name, major);
    void* const library = dlopen(file.c_str(), RTLD_NOW | RTLD_LOCAL);
    // One that is there and lacks another says so.
    if (!library)
        if (const char* why = dlerror(); why && !std::string_view{why}.starts_with(file)) log::warn("FFmpeg: {}", why);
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
        complete &= findFunction(library, name, fn);
    };
    FFmpeg f{.at = layout, .format = format, .codec = codec, .util = util};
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
        log::warn("FFmpeg's libraries of version {} aren't what they are named", layout.major);
        return std::nullopt;
    }
    // Its messages would go to stderr, over a terminal app's screen; what matters comes back as errors.
    if (f.logLevel() == logInfo) f.setLogLevel(logQuiet);
    (void)f.networkInit();
    return f;
}

std::string whyNoFFmpeg(std::string_view what) {
    for (int major = layouts.front().major + 1; major <= layouts.front().major + newerMajors; ++major) {
        void* const library = dlopen(std::format("libavcodec.so.{}", major).c_str(), RTLD_LAZY | RTLD_LOCAL);
        if (!library) continue;
        dlclose(library);
        return std::format("{} needs FFmpeg's libraries in a version this app knows (libavcodec {} to {}), and "
                           "this system has a newer one ({})",
                           what, layouts.back().major, layouts.front().major, major);
    }
    return std::format("{} needs FFmpeg's libraries (libavformat, libavcodec), which this system doesn't have: install "
                       "ffmpeg",
                       what);
}

} // namespace

std::expected<void, std::string> ensureFFmpeg(std::string_view what) {
    static std::mutex mutex;
    const std::scoped_lock lock{mutex};
    if (av.at.major != 0) return {};
    if constexpr (sizeof(void*) != 8) {
        return std::unexpected{std::format("{} isn't supported on a 32-bit Linux", what)};
    } else {
        for (const Layout& layout : layouts) {
            const std::optional<FFmpeg> loaded = loadFFmpeg(layout);
            if (!loaded) continue;
            av = *loaded;
            log::debug("FFmpeg's libavcodec {}", layout.major);
            return {};
        }
        return std::unexpected{whyNoFFmpeg(what)}; // looked for again next time: it may be installed by then
    }
}

std::string errorText(int error) {
    std::array<char, 256> text{};
    (void)av.errorText(error, text.data(), text.size());
    return text.data();
}

std::string nameOf(const GpuWay& way) { return way.name.empty() ? way.type : way.type + (" on " + way.name); }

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

std::expected<Buffer*, std::string> openGpu(const GpuWay& way) {
    const int type = av.deviceType(way.type);
    const char* const which = way.name.empty() ? nullptr : way.name.c_str();
    Buffer* device = nullptr;
    const int made = gpuSeam().createDevice
                         ? gpuSeam().createDevice(reinterpret_cast<void**>(&device), type, which, nullptr, 0)
                         : av.createDevice(&device, type, which, nullptr, 0);
    if (made < 0) return std::unexpected{"no such device, or no driver: " + errorText(made)};
    return device;
}

} // namespace imlui::video::ffmpeg
