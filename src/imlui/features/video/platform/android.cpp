// imlui.features.video.platform on Android: the NDK's extractor (AMediaExtractor), which takes the file apart, and a
// codec (AMediaCodec) for each of its two streams, used synchronously on the player's decode thread and into memory:
// no surface, so nothing of a video ends when the app's window goes to the background.
//
// One extractor gives the packets of both streams in the order of their times. A codec takes only so many, and a
// device's may hold several pictures back until it got more, so the packets the other stream isn't ready for wait in
// a queue. A stream that is shorter than the other gets its codec's end as soon as the file is read past it, so the
// codec gives what it holds back in time; one with a long gap is read ahead for no further than mostAhead, after which
// it is taken for silent.
//
// A picture is copied out of its codec's buffer (imlui.features.video.codec_picture), which goes back at once: a
// device has few of them, and a seek takes them all, also those a Frame would still point into. Its colors stay as they
// are (MediaInfo::planes): the renderer's shader converts them.
//
// Several ways lead to the pictures (Way): the device's decoder or Android's own in software, whichever was asked for
// first, each with 10 bits and with 8. One that fails before its first picture makes way for the next. So does one that
// takes packet after packet and gives no picture and no error, as Android's own do with what they can't decode: nothing
// else tells it from a slow one, and the sound would play on without a picture.
//
// A codec slower than the video: the sound goes ahead (Pace), and the pictures go on from the newest key frame that is
// due, so they are fewer but never far behind.
//
// Another track of sound gets a codec of its own; its packets come from the extractor's next seek on. The extractor
// doesn't tell which is the default: an MP4's is read here (imlui.features.video.mp4_edits), but not from a server; of
// other files the first plays.
//
// No Java of imlui's. The system reads URLs through its own, so a thread that opens, reads or closes one is attached to
// the Java VM (SDL does that, and detaches it at the thread's end). The system tries an address that doesn't answer
// for half a minute and then doesn't say why, so it is asked for once before, with Java's HttpURLConnection. That also
// tells whether the server gives parts of the file, without which the source can't seek: the extractor finds it out by
// a seek that fails, and has lost its place then. All that may stall: an open runs on a thread of its own, which
// cancel() leaves to itself, and a stalled read ends when its source is closed. A content:// URI (what the system's
// file picker and the gallery give) is opened there too, by the app's ContentResolver: the provider behind it may have
// to download the file first.
//
// A codec that is made, started or flushed can't be cut short, nor can a file's read: cancel() is looked for before
// each such step (goesOn()), and only the one under way is waited for. A wait for a codec's next item is a short one,
// again and again, and cancel() is looked for in between.
module;

#include <SDL3/SDL.h>
#include <android/api-level.h>
#include <errno.h>
#include <fcntl.h>
#include <jni.h>
#include <media/NdkMediaCodec.h>
#include <media/NdkMediaDataSource.h>
#include <media/NdkMediaError.h>
#include <media/NdkMediaExtractor.h>
#include <media/NdkMediaFormat.h>
#include <sys/stat.h>
#include <unistd.h>

module imlui.features.video.platform;

import std;

import imlui.features.audio.converter;
import imlui.features.audio.mixer;
import imlui.features.video.codec_picture;
import imlui.features.video.decoder;
import imlui.features.video.frame;
import imlui.features.video.mp4_edits;
import imlui.log;

namespace imlui::video {

namespace {

constexpr double microseconds = 1e6;
constexpr double never = -std::numeric_limits<double>::infinity();
/// How long a wait for a codec lasts before cancel() is looked for again.
constexpr std::int64_t waitMicroseconds = 10'000;
/// How far the file is read, past what waits of the one stream and the last packet of the other, for the other's next.
constexpr double mostAhead = 10;
/// How far the file is read past a stream's length before it is over, seconds: files say their lengths roughly.
constexpr double pastItsEnd = 1;
/// The waits after which a stream without packets that far is silent: its codec has nothing left either.
constexpr int silentAfter = 5;
/// The waits after which a codec that has packets and gives nothing is given up.
constexpr int stuckAfter = 500;
/// The same for one without a picture yet, where another can be tried: the sound plays over nothing meanwhile.
constexpr int stuckAtFirst = 200;
/// The packets a codec takes at most before its first picture. Codecs hold back 16 for their order, and a few they work
/// on.
constexpr int mostUnanswered = 64;
/// How often a codec that failed is started again before the next item, where there is no other way.
constexpr int mostRestarts = 2;
/// How far a sound's time may be from the end of the one before, seconds, and still go on from it: files round them.
constexpr double soundSeam = 0.02;
/// How far a sound's counted time may be behind the file's for the same sound, seconds.
constexpr double soundRounding = 0.002;
/// How much of a URL's end may be missing: files say their length roughly.
constexpr double lengthSlack = 2;
/// How long before its place a seek starts the sound, seconds: a codec's first packet after one only primes it.
constexpr double soundLead = 0.1;

// android.media.AudioFormat's encodings, MediaFormat's color standards, transfers and ranges, CodecCapabilities' color
// formats.
constexpr std::int32_t pcm16 = 2;
constexpr std::int32_t pcm8 = 3;
constexpr std::int32_t pcmFloat = 4;
constexpr std::int32_t pcm24 = 21;
constexpr std::int32_t pcm32 = 22;
constexpr std::int32_t standardBt601Pal = 2;
constexpr std::int32_t standardBt601Ntsc = 4;
constexpr std::int32_t standardBt2020 = 6;
constexpr std::int32_t transferPq = 6;
constexpr std::int32_t transferHlg = 7;
constexpr std::int32_t rangeFull = 1;
constexpr std::int32_t flexibleYuv420 = 0x7F420888;
constexpr std::int32_t yuvP010 = 54;
/// The first Android whose codecs give 10 bits into memory: before, they make 8 of them.
constexpr int firstWithP010 = 33;

struct MediaDeleter {
    void operator()(AMediaFormat* format) const { AMediaFormat_delete(format); }
    void operator()(AMediaCodec* codec) const { AMediaCodec_delete(codec); }
    void operator()(AMediaExtractor* extractor) const { AMediaExtractor_delete(extractor); }
};
using MediaFormat = std::unique_ptr<AMediaFormat, MediaDeleter>;
using MediaCodec = std::unique_ptr<AMediaCodec, MediaDeleter>;
using MediaExtractor = std::unique_ptr<AMediaExtractor, MediaDeleter>;

std::int32_t number(const MediaFormat& format, const char* key, std::int32_t otherwise = 0) {
    std::int32_t value = 0;
    return format && AMediaFormat_getInt32(format.get(), key, &value) ? value : otherwise;
}

std::string text(const MediaFormat& format, const char* key) {
    const char* value = nullptr;
    return format && AMediaFormat_getString(format.get(), key, &value) && value ? std::string{value} : std::string{};
}

/// The stream's pictures have more than 8 bits, by what its file says.
bool isDeep(const MediaFormat& format, std::string_view mime) {
    if (const auto transfer = number(format, AMEDIAFORMAT_KEY_COLOR_TRANSFER);
        transfer == transferPq || transfer == transferHlg)
        return true;
    // MediaCodecInfo.CodecProfileLevel's bits, those with HDR10 from 0x1000 on.
    constexpr std::int32_t hdrProfiles = 0xF000;
    struct Deep {
        std::string_view mime;
        std::int32_t profiles;
    };
    constexpr std::array<Deep, 4> known{{{"video/avc", 0x10},
                                         {"video/hevc", 0x2 | hdrProfiles},
                                         {"video/x-vnd.on2.vp9", 0x4 | 0x8 | hdrProfiles},
                                         {"video/av01", 0x2 | hdrProfiles}}};
    const auto* const found = std::ranges::find(known, mime, &Deep::mime);
    return found != known.end() && (number(format, AMEDIAFORMAT_KEY_PROFILE) & found->profiles) != 0;
}

/// The profiles of H.264 with 4:2:2 or 4:4:4 (MediaCodecInfo.CodecProfileLevel): no codec's plain layouts have them,
/// and some decode them as if they were 4:2:0.
bool isFine(const MediaFormat& format, std::string_view mime) {
    constexpr std::int32_t fineProfiles = 0x20 | 0x40;
    return mime == "video/avc" && (number(format, AMEDIAFORMAT_KEY_PROFILE) & fineProfiles) != 0;
}

/// What the pictures' numbers mean, by the first of the formats that says it: the codec's, then the file's.
ColorSpec colorOf(const MediaFormat& codec, const MediaFormat& file, int height) {
    const auto said = [&](const char* key) { return number(codec, key, number(file, key)); };
    ColorSpec color{.fullRange = said(AMEDIAFORMAT_KEY_COLOR_RANGE) == rangeFull};
    switch (said(AMEDIAFORMAT_KEY_COLOR_STANDARD)) {
    case 0: color.matrix = height >= 720 ? ColorMatrix::Bt709 : ColorMatrix::Bt601; break;
    case standardBt601Pal:
    case standardBt601Ntsc: color.matrix = ColorMatrix::Bt601; break;
    case standardBt2020: color.matrix = ColorMatrix::Bt2020; break;
    default: color.matrix = ColorMatrix::Bt709; break;
    }
    switch (said(AMEDIAFORMAT_KEY_COLOR_TRANSFER)) {
    case transferPq: color.transfer = Transfer::Pq; break;
    case transferHlg: color.transfer = Transfer::Hlg; break;
    default: return color;
    }
    for (const MediaFormat* format : {&codec, &file}) {
        void* data = nullptr;
        std::size_t size = 0;
        // CTA-861.3's: a byte for its kind, the primaries and white, then in nits what follows.
        constexpr std::size_t screen = 17;
        constexpr std::size_t brightestPixel = 21;
        constexpr std::size_t whole = 25;
        if (!*format || !AMediaFormat_getBuffer(format->get(), AMEDIAFORMAT_KEY_HDR_STATIC_INFO, &data, &size) ||
            !data || size < whole)
            continue;
        const auto nits = [&](std::size_t at) {
            std::uint16_t value = 0;
            std::memcpy(&value, static_cast<const std::byte*>(data) + at, sizeof value);
            return static_cast<double>(value);
        };
        color.peak = hdrPeak(nits(brightestPixel), nits(screen));
        break;
    }
    return color;
}

/// Android's own decoder, in software, for a stream of pictures; nullptr when there is none. Every device has them, but
/// only Java can list them: by their names, the second where the first isn't in use yet (Android 10).
MediaCodec softwareDecoder(std::string_view mime) {
    struct Names {
        std::string_view mime;
        const char* name;
        const char* before;
    };
    constexpr std::array<Names, 5> known{{
        {"video/avc", "c2.android.avc.decoder", "OMX.google.h264.decoder"},
        {"video/hevc", "c2.android.hevc.decoder", "OMX.google.hevc.decoder"},
        {"video/x-vnd.on2.vp8", "c2.android.vp8.decoder", "OMX.google.vp8.decoder"},
        {"video/x-vnd.on2.vp9", "c2.android.vp9.decoder", "OMX.google.vp9.decoder"},
        {"video/av01", "c2.android.av1.decoder", "c2.android.av1-dav1d.decoder"},
    }};
    const auto* const found = std::ranges::find(known, mime, &Names::mime);
    if (found == known.end()) return nullptr;
    MediaCodec codec{AMediaCodec_createCodecByName(found->name)};
    if (!codec) codec.reset(AMediaCodec_createCodecByName(found->before));
    return codec;
}

/// The calling thread may use Java from here on; nullptr when there is none (a program that is no app).
JNIEnv* attachToJava() { return static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv()); }

/// Takes back what Java threw: its message, "" when it threw nothing, `otherwise` when it said nothing.
std::string takeException(JNIEnv* env, std::string otherwise) {
    jthrowable thrown = env->ExceptionOccurred();
    if (!thrown) return {};
    env->ExceptionClear();
    std::string why = std::move(otherwise);
    jclass type = env->GetObjectClass(thrown);
    auto* words = static_cast<jstring>(
        env->CallObjectMethod(thrown, env->GetMethodID(type, "getMessage", "()Ljava/lang/String;")));
    if (env->ExceptionCheck() == JNI_TRUE) {
        env->ExceptionClear();
    } else if (words) {
        if (const char* chars = env->GetStringUTFChars(words, nullptr)) {
            why = chars;
            env->ReleaseStringUTFChars(words, chars);
        }
    }
    return why;
}

/// What the codec of this name decodes with. Android's own, `c2.android.` and `OMX.google.` something, are software. Of
/// any other the name tells nothing, a device's maker may add software ones too: Android's list of codecs says it, by
/// what the maker declared. Unknown when that can't be asked.
Decoding decodingOf(const std::string& codec) {
    if (codec.starts_with("c2.android.") || codec.starts_with("OMX.google.")) return Decoding::Software;
    JNIEnv* const env = attachToJava();
    if (!env) return Decoding::Unknown;
    if (env->PushLocalFrame(16) != 0) {
        env->ExceptionClear();
        return Decoding::Unknown;
    }
    const auto failed = [env] { return env->ExceptionCheck() == JNI_TRUE; };
    auto decoding = Decoding::Unknown;
    // Each step only after one that threw nothing: JNI allows no other call then.
    [&] {
        jclass listType = env->FindClass("android/media/MediaCodecList");
        if (failed()) return;
        jclass type = env->FindClass("android/media/MediaCodecInfo");
        if (failed()) return;
        jmethodID getName = env->GetMethodID(type, "getName", "()Ljava/lang/String;");
        if (failed()) return;
        jmethodID isHardware = env->GetMethodID(type, "isHardwareAccelerated", "()Z"); // API 29, imlui's least
        if (failed()) return;
        constexpr jint allCodecs = 1; // MediaCodecList.ALL_CODECS
        jobject list = env->NewObject(listType, env->GetMethodID(listType, "<init>", "(I)V"), allCodecs);
        if (failed()) return;
        auto* infos = static_cast<jobjectArray>(env->CallObjectMethod(
            list, env->GetMethodID(listType, "getCodecInfos", "()[Landroid/media/MediaCodecInfo;")));
        if (failed() || !infos) return;
        const jsize count = env->GetArrayLength(infos);
        for (jsize i = 0; i < count && decoding == Decoding::Unknown; ++i) {
            jobject info = env->GetObjectArrayElement(infos, i);
            auto* name = static_cast<jstring>(env->CallObjectMethod(info, getName));
            if (failed()) return;
            const char* const chars = env->GetStringUTFChars(name, nullptr);
            if (!chars) return;
            const bool found = codec == chars;
            env->ReleaseStringUTFChars(name, chars);
            if (found) {
                const bool hardware = env->CallBooleanMethod(info, isHardware) == JNI_TRUE;
                if (failed()) return;
                decoding = hardware ? Decoding::Gpu : Decoding::Software;
            }
            env->DeleteLocalRef(name);
            env->DeleteLocalRef(info);
        }
    }();
    (void)takeException(env, {});
    env->PopLocalFrame(nullptr);
    return decoding;
}

/// How long a server may take to answer, milliseconds.
constexpr jint answerTimeout = 15'000;

struct Answer {
    /// Why the URL can't be had, empty when it can: what the server answers, or Java's words (no such host, no internet
    /// permission, http that the app's manifest doesn't allow).
    std::string why{};
    bool parts = false; ///< the server gives a part of the file when asked for one
};

/// Asks for `url` from its second byte on, as the system does after a seek. On a thread attached to Java.
Answer askFor(JNIEnv* env, const std::string& url) {
    if (env->PushLocalFrame(16) != 0) {
        env->ExceptionClear();
        return {};
    }
    const auto failed = [env] { return env->ExceptionCheck() == JNI_TRUE; };
    // Each step only after one that threw nothing: JNI allows no other call then.
    jint code = 0;
    [&] {
        jclass urlType = env->FindClass("java/net/URL");
        if (failed()) return;
        jclass type = env->FindClass("java/net/HttpURLConnection");
        if (failed()) return;
        jstring text = env->NewStringUTF(url.c_str());
        if (failed()) return;
        jobject address = env->NewObject(urlType, env->GetMethodID(urlType, "<init>", "(Ljava/lang/String;)V"), text);
        if (failed()) return;
        jobject connection =
            env->CallObjectMethod(address, env->GetMethodID(urlType, "openConnection", "()Ljava/net/URLConnection;"));
        if (failed()) return;
        env->CallVoidMethod(connection, env->GetMethodID(type, "setConnectTimeout", "(I)V"), answerTimeout);
        env->CallVoidMethod(connection, env->GetMethodID(type, "setReadTimeout", "(I)V"), answerTimeout);
        jstring range = env->NewStringUTF("Range");
        jstring rest = env->NewStringUTF("bytes=1-");
        if (failed()) return;
        env->CallVoidMethod(connection,
                            env->GetMethodID(type, "setRequestProperty", "(Ljava/lang/String;Ljava/lang/String;)V"),
                            range, rest);
        if (failed()) return;
        code = env->CallIntMethod(connection, env->GetMethodID(type, "getResponseCode", "()I"));
        if (failed()) return;
        env->CallVoidMethod(connection, env->GetMethodID(type, "disconnect", "()V"));
    }();
    constexpr jint partial = 206;
    constexpr jint noSuchPart = 416; // it may have the whole
    Answer answer{.why = takeException(env, "no connection"), .parts = code == partial};
    if (answer.why.empty() && code >= 400 && code != noSuchPart)
        answer.why = std::format("the server answers {}", code);
    env->PopLocalFrame(nullptr);
    return answer;
}

/// A file being read, closed at the end.
class OpenFile {
public:
    explicit OpenFile(int number) : m_number{number} {}
    ~OpenFile() {
        if (m_number >= 0) close(m_number);
    }
    OpenFile(const OpenFile&) = delete;
    OpenFile& operator=(const OpenFile&) = delete;
    OpenFile(OpenFile&&) = delete;
    OpenFile& operator=(OpenFile&&) = delete;
    [[nodiscard]] int number() const { return m_number; }

private:
    int m_number;
};

/// The file behind a content:// URI, or why there is none in Java's words (no permission, gone). On a thread attached
/// to Java.
std::expected<int, std::string> openContent(JNIEnv* env, const std::string& uri) {
    if (env->PushLocalFrame(16) != 0) {
        env->ExceptionClear();
        return std::unexpected{std::string{"out of memory"}};
    }
    const auto failed = [env] { return env->ExceptionCheck() == JNI_TRUE; };
    int file = -1;
    // Each step only after one that threw nothing: JNI allows no other call then.
    [&] {
        auto* activity = static_cast<jobject>(SDL_GetAndroidActivity());
        if (!activity) return;
        jclass context = env->FindClass("android/content/Context");
        jclass resolverType = env->FindClass("android/content/ContentResolver");
        jclass uriType = env->FindClass("android/net/Uri");
        jclass fileType = env->FindClass("android/os/ParcelFileDescriptor");
        if (failed()) return;
        jstring text = env->NewStringUTF(uri.c_str());
        jstring mode = env->NewStringUTF("r");
        if (failed()) return;
        jobject address = env->CallStaticObjectMethod(
            uriType, env->GetStaticMethodID(uriType, "parse", "(Ljava/lang/String;)Landroid/net/Uri;"), text);
        if (failed()) return;
        jobject resolver = env->CallObjectMethod(
            activity, env->GetMethodID(context, "getContentResolver", "()Landroid/content/ContentResolver;"));
        if (failed()) return;
        jobject opened = env->CallObjectMethod(
            resolver,
            env->GetMethodID(resolverType, "openFileDescriptor",
                             "(Landroid/net/Uri;Ljava/lang/String;)Landroid/os/ParcelFileDescriptor;"),
            address, mode);
        if (failed() || !opened) return;
        file = env->CallIntMethod(opened, env->GetMethodID(fileType, "detachFd", "()I"));
    }();
    std::string why = takeException(env, "Android doesn't open it");
    env->PopLocalFrame(nullptr);
    if (!why.empty()) return std::unexpected{std::move(why)};
    if (file < 0) return std::unexpected{std::string{"nothing gives this file"}};
    return file;
}

/// Where the extractor reads: the data source of a URL or of bytes, or nothing for a file.
struct Reading {
    std::shared_ptr<AMediaDataSource> source{};
    MediaExtractor extractor{}; ///< goes before its source
    std::span<const std::byte> bytes{};
    std::shared_ptr<const void> keepAlive{};
    Mp4Starts mp4{};     ///< for the default sound
    bool onlyOn = false; ///< it can't seek: a server that gives no parts of the file
};

/// Has the extractor read `file`, of which it keeps its own number. The message when it can't.
std::string readFile(Reading& reading, const OpenFile& file) {
    struct stat about{};
    const bool known = fstat(file.number(), &about) == 0 && S_ISREG(about.st_mode);
    if (!known ||
        AMediaExtractor_setDataSourceFd(reading.extractor.get(), file.number(), 0, about.st_size) != AMEDIA_OK)
        return "not a video or sound Android can read";
    reading.mp4 =
        mp4Starts(static_cast<std::uint64_t>(about.st_size), [&](std::uint64_t offset, std::span<std::uint8_t> out) {
            return pread64(file.number(), out.data(), out.size(), static_cast<off64_t>(offset)) == std::ssize(out);
        });
    return {};
}

/// AMediaDataSource's callbacks, on any thread of the system's.
ssize_t readBytes(void* reading, off64_t offset, void* out, size_t size) {
    const std::span<const std::byte> bytes = static_cast<const Reading*>(reading)->bytes;
    if (offset < 0) return -1;
    // Nothing at the end, as a file gives: the documented -1 loses the read before it too, whose rest was asked for.
    if (static_cast<std::uint64_t>(offset) >= bytes.size()) return 0;
    const std::size_t count = std::min(size, bytes.size() - static_cast<std::size_t>(offset));
    std::memcpy(out, bytes.data() + offset, count);
    return static_cast<ssize_t>(count);
}
ssize_t sizeOfBytes(void* reading) { return static_cast<ssize_t>(static_cast<const Reading*>(reading)->bytes.size()); }
void closeBytes(void* /*reading*/) {}

constexpr std::string_view contentScheme = "content://";

/// A URL being opened, on a thread of its own.
struct Opening {
    std::string url;
    std::mutex mutex; ///< guards what follows
    std::condition_variable changed;
    bool abandoned = false;
    bool done = false;
    std::string error;
    std::shared_ptr<AMediaDataSource> source; ///< as soon as it is there, to be closed
    std::unique_ptr<Reading> reading;         ///< at the end
};

/// The message when it can't be opened.
std::string openReading(Opening& opening, Reading& reading) {
    JNIEnv* const env = attachToJava();
    if (!env) return "there is no Java VM";
    const auto abandoned = [&] {
        const std::scoped_lock lock{opening.mutex};
        opening.source = reading.source;
        return opening.abandoned;
    };
    if (opening.url.starts_with(contentScheme)) {
        const auto file = openContent(env, opening.url);
        if (!file) return file.error();
        const OpenFile open{*file};
        if (abandoned()) return "cancelled";
        reading.extractor.reset(AMediaExtractor_new());
        return reading.extractor ? readFile(reading, open) : "there is no media extractor";
    }
    Answer answer = askFor(env, opening.url);
    if (!answer.why.empty()) return std::move(answer.why);
    reading.onlyOn = !answer.parts;
    if (abandoned()) return "cancelled";
    // It may connect in here already.
    reading.source = std::shared_ptr<AMediaDataSource>{AMediaDataSource_newUri(opening.url.c_str(), 0, nullptr),
                                                       [](AMediaDataSource* source) {
                                                           if (source) AMediaDataSource_delete(source);
                                                       }};
    reading.extractor.reset(AMediaExtractor_new());
    if (abandoned()) return "cancelled";
    if (!reading.source || !reading.extractor ||
        AMediaExtractor_setDataSourceCustom(reading.extractor.get(), reading.source.get()) != AMEDIA_OK)
        return "not a video or sound Android can read";
    return {};
}

void openUrl(const std::shared_ptr<Opening>& opening) {
    auto reading = std::make_unique<Reading>();
    std::string error = openReading(*opening, *reading);
    {
        const std::scoped_lock lock{opening->mutex};
        opening->error = std::move(error);
        opening->source.reset();
        opening->done = true;
        if (!opening->abandoned) opening->reading = std::move(reading);
    }
    opening->changed.notify_all();
    reading.reset(); // nobody waits any more: closed here
}

/// What went wrong with a codec, or in the file.
struct Failure {
    std::string message;
    bool codec = false; ///< the codec's own, which another one may get past
};

class AndroidDecoder final : public Decoder {
public:
    explicit AndroidDecoder(DecoderOptions options) : m_gpu{options.gpu}, m_step{std::move(options.step)} {}
    ~AndroidDecoder() override {
        if (m_closer.joinable()) m_closer.join();
    }
    AndroidDecoder(const AndroidDecoder&) = delete;
    AndroidDecoder& operator=(const AndroidDecoder&) = delete;
    AndroidDecoder(AndroidDecoder&&) = delete;
    AndroidDecoder& operator=(AndroidDecoder&&) = delete;

    std::expected<MediaInfo, std::string> open(const MediaSource& source) override;
    std::expected<MediaItem, std::string> next() override;
    bool seek(double seconds) override { return seekable() && goTo(seconds); }
    bool seekable() const override { return !m_reading || !m_reading->onlyOn; }
    void setPace(Pace* pace) override { m_pace = pace; }
    bool chooseSound(std::size_t track) override;
    double loadedUntil() override;
    void dropPictures() override;
    [[nodiscard]] Decoding decoding() const override { return m_decoding; }
    void cancel() override;

private:
    /// A sample as the file has it, encoded.
    struct Packet {
        std::int64_t time = 0; ///< microseconds
        std::vector<std::uint8_t> bytes{};
        bool key = false; ///< decoding can start with it
    };
    struct Item {
        double time = 0;
        MediaItem data;
    };
    /// One of the two streams: its next item is decoded ahead, so the earlier of both can be given first.
    struct Stream {
        std::size_t track = 0;
        MediaFormat format{}; ///< the file's; none: not there, or not wanted
        std::string mime{};
        MediaCodec codec{};
        std::deque<Packet> packets{}; ///< read, and not the codec's yet
        std::optional<Item> waiting{};
        double length = 0;     ///< seconds, as the file says; 0 when it doesn't
        double read = never;   ///< the last packet's time
        int waits = 0;         ///< for its codec, since that took or gave something
        int unanswered = 0;    ///< packets the codec took since its last picture
        bool pictured = false; ///< the codec gave a picture since it was started
        Decoding decoding = Decoding::Unknown; ///< the codec's, of pictures
        bool over = true;
        bool silent = false;   ///< nothing of it for a while (mostAhead): not waited for until a packet comes
        bool fed = false;      ///< the codec got something since it was started or flushed
        bool answered = false; ///< it gave something since it was started
        bool endSent = false;
        double given = never;  ///< the last item's time
        double skipTo = never; ///< what isn't after it was given before (restart())
    };

    /// Before each step that may take its time: false after cancel(), and it isn't taken.
    [[nodiscard]] bool goesOn() const {
        if (m_step) m_step();
        return !m_cancelled;
    }
    /// open(), whose result a cancel() on the way makes void.
    [[nodiscard]] std::expected<MediaInfo, std::string> prepare(const MediaSource& source);
    [[nodiscard]] std::expected<void, std::string> connect(const MediaSource& source);
    [[nodiscard]] std::expected<void, std::string> connectUrl(const std::string& url);
    [[nodiscard]] std::expected<void, std::string> connectFile(const MediaSource& source);
    /// A way to decode the pictures.
    struct Way {
        bool software = false; ///< Android's own decoder, else the device's
        bool deep = false;     ///< asked for 10 bits, else for 8
    };

    /// A stream for one of the file's tracks of sound, with its codec started, or why there is none.
    [[nodiscard]] std::expected<Stream, std::string> startSound(std::size_t track) const;
    /// Whether the stream is read, and how long it is.
    [[nodiscard]] bool select(Stream& stream);
    /// The message when there is no codec for the stream, or none that takes it.
    [[nodiscard]] std::expected<void, std::string> startCodec(Stream& stream, MediaCodec codec) const;
    [[nodiscard]] std::expected<void, std::string> startAgain(Stream& stream);
    /// The pictures' codec, by the way in use or the first after it that starts: a device has a few hardware decoders
    /// for all its apps, and may have none left.
    [[nodiscard]] std::expected<void, std::string> startPictures();
    /// Leaves out the pictures before a key frame that is due already, and at the end those the sound is past.
    [[nodiscard]] std::expected<void, Failure> catchUp();
    /// Moves both streams on without waiting; false when there was nothing to do.
    [[nodiscard]] std::expected<bool, Failure> advance();
    [[nodiscard]] std::expected<bool, Failure> feed(Stream& stream);
    [[nodiscard]] std::expected<bool, Failure> take(Stream& stream, std::int64_t wait);
    [[nodiscard]] std::expected<void, Failure> readPacket();
    /// The stream to wait for before anything can be given; nullptr when there is none.
    [[nodiscard]] Stream* missing();
    /// No packet of it is to come.
    [[nodiscard]] bool allRead(const Stream& stream) const;
    [[nodiscard]] bool readFarAhead(const Stream& stream) const;
    [[nodiscard]] std::optional<MediaItem> earlier();
    [[nodiscard]] MediaItem give(Stream& stream);
    /// Codecs in place of ones that failed, at the place they were: the system takes them back from an app in the
    /// background when another needs them. The pictures' that gave nothing yet, or fails a second time, makes way for
    /// the next. False when nothing is left to try.
    [[nodiscard]] bool restart(const std::string& why);
    /// seek(), tried also where the source can't: its start can be had again, and a place the system still has.
    [[nodiscard]] bool goTo(double seconds);
    [[nodiscard]] std::expected<void, std::string> picture(const MediaFormat& format, double time,
                                                           std::span<const std::uint8_t> data);
    [[nodiscard]] std::expected<void, std::string> sound(const MediaFormat& format, double time,
                                                         std::span<const std::uint8_t> data);

    bool m_gpu;                   ///< DecoderOptions::gpu
    std::function<void()> m_step; ///< DecoderOptions::step
    Pace* m_pace = nullptr;
    std::string m_name; ///< the source's
    std::vector<Way> m_ways;
    std::size_t m_way = 0;     ///< the one in use
    bool m_toldDevice = false; ///< in the log: the device's decoder, though software was asked for
    std::atomic<bool> m_cancelled = false;
    std::mutex m_sourceMutex; ///< m_opening and m_urlSource, for cancel()
    std::shared_ptr<Opening> m_opening;
    std::shared_ptr<AMediaDataSource> m_urlSource;
    std::thread m_closer;

    std::unique_ptr<Reading> m_reading;
    Stream m_video;
    Stream m_audio;
    std::vector<std::size_t> m_sounds; ///< the extractor's numbers of MediaInfo::soundTracks
    double m_place = 0;                ///< the last seek's
    double m_readUntil = never;        ///< the last packet's time
    double m_length = 0;
    bool m_isUrl = false;
    bool m_allRead = false;
    int m_restarts = 0; ///< since the last item of the stream that failed
    const Stream* m_failed = nullptr;
    Rotation m_rotation = Rotation::None;
    Decoding m_decoding = Decoding::Unknown; ///< the last picture's

    // The sound's conversion, and where on its stream's clock it is.
    std::unique_ptr<audio::StreamConverter> m_converter;
    std::array<std::int32_t, 3> m_soundFormat{}; ///< the converter's: encoding, channels, rate
    double m_soundFrom = 0;
    std::uint64_t m_soundFrames = 0; ///< the codec's, since m_soundFrom
    std::uint64_t m_soundMade = 0;   ///< the mixer's
};

void AndroidDecoder::cancel() {
    if (m_cancelled.exchange(true)) return;
    const std::scoped_lock lock{m_sourceMutex};
    std::shared_ptr<AMediaDataSource> source = m_urlSource;
    if (m_opening) {
        {
            const std::scoped_lock opening{m_opening->mutex};
            m_opening->abandoned = true;
            source = m_opening->source;
        }
        m_opening->changed.notify_all();
    }
    if (!source) return;
    // It may take its time.
    m_closer = std::thread{[source = std::move(source)] {
        if (attachToJava()) AMediaDataSource_close(source.get());
    }};
}

std::expected<void, std::string> AndroidDecoder::connectUrl(const std::string& url) {
    m_isUrl = !url.starts_with(contentScheme);
    const auto opening = std::make_shared<Opening>();
    opening->url = url;
    {
        const std::scoped_lock lock{m_sourceMutex};
        if (m_cancelled) return std::unexpected{std::string{"cancelled"}};
        m_opening = opening;
    }
    (void)attachToJava(); // for the reads and the end, which are this thread's
    std::thread{&openUrl, opening}.detach();
    {
        std::unique_lock lock{opening->mutex};
        opening->changed.wait(lock, [&] { return opening->done || opening->abandoned; });
        if (opening->abandoned) return std::unexpected{std::string{"cancelled"}};
        m_reading = std::move(opening->reading);
    }
    const std::scoped_lock lock{m_sourceMutex};
    m_opening.reset();
    if (m_cancelled) return std::unexpected{std::string{"cancelled"}};
    if (!opening->error.empty()) return std::unexpected{"can't open '" + url + "': " + opening->error};
    m_urlSource = m_reading->source;
    return {};
}

std::expected<void, std::string> AndroidDecoder::connectFile(const MediaSource& source) {
    const std::string what = "can't open '" + source.name + "'";
    const OpenFile file{::open(source.path.c_str(), O_RDONLY | O_CLOEXEC)};
    if (file.number() < 0) {
        const int reason = errno;
        if (reason == ENOENT || reason == ENOTDIR) return std::unexpected{what + ": no such file"};
        return std::unexpected{what + ": " + std::generic_category().message(reason)};
    }
    if (std::string why = readFile(*m_reading, file); !why.empty()) return std::unexpected{what + ": " + why};
    return {};
}

std::expected<void, std::string> AndroidDecoder::connect(const MediaSource& source) {
    if (source.kind == MediaSource::Kind::Url) return connectUrl(source.name);
    m_reading = std::make_unique<Reading>();
    m_reading->extractor.reset(AMediaExtractor_new());
    if (!m_reading->extractor) return std::unexpected{std::string{"video isn't supported here: no media extractor"}};
    if (source.kind == MediaSource::Kind::File) return connectFile(source);
    m_reading->bytes = source.bytes;
    m_reading->keepAlive = source.keepAlive;
    m_reading->mp4 = mp4Starts(source.bytes.size(), [&](std::uint64_t offset, std::span<std::uint8_t> out) {
        return readBytes(m_reading.get(), static_cast<off64_t>(offset), out.data(), out.size()) == std::ssize(out);
    });
    m_reading->source = std::shared_ptr<AMediaDataSource>{AMediaDataSource_new(), [](AMediaDataSource* data) {
                                                              if (data) AMediaDataSource_delete(data);
                                                          }};
    AMediaDataSource* const data = m_reading->source.get();
    if (data) {
        AMediaDataSource_setUserdata(data, m_reading.get());
        AMediaDataSource_setReadAt(data, &readBytes);
        AMediaDataSource_setGetSize(data, &sizeOfBytes);
        AMediaDataSource_setClose(data, &closeBytes);
    }
    if (!data || AMediaExtractor_setDataSourceCustom(m_reading->extractor.get(), data) != AMEDIA_OK)
        return std::unexpected{"can't open '" + source.name + "': not a video or sound Android can read"};
    return {};
}

std::expected<void, std::string> AndroidDecoder::startCodec(Stream& stream, MediaCodec codec) const {
    if (!codec) return std::unexpected{std::format("Android has no decoder for it ({})", stream.mime)};
    if (!goesOn()) return std::unexpected{std::string{"cancelled"}};
    media_status_t status = AMediaCodec_configure(codec.get(), stream.format.get(), nullptr, nullptr, 0);
    if (status == AMEDIA_OK) status = AMediaCodec_start(codec.get());
    if (status != AMEDIA_OK)
        return std::unexpected{
            std::format("Android's decoder doesn't take it ({}, {})", stream.mime, static_cast<int>(status))};
    stream.decoding = Decoding::Unknown;
    char* name = nullptr;
    if (stream.mime.starts_with("video/") && AMediaCodec_getName(codec.get(), &name) == AMEDIA_OK && name) {
        const std::string codecName{name};
        AMediaCodec_releaseName(codec.get(), name);
        stream.decoding = decodingOf(codecName);
        const char* const with = stream.decoding == Decoding::Gpu        ? "the device's hardware"
                                 : stream.decoding == Decoding::Software ? "software"
                                                                         : "Android doesn't say what";
        log::info("video: its pictures are decoded by {} ({})", codecName, with);
    }
    stream.codec = std::move(codec);
    return {};
}

std::expected<void, std::string> AndroidDecoder::startPictures() {
    std::string why;
    for (;; ++m_way) {
        if (!goesOn()) return std::unexpected{std::string{"cancelled"}};
        const auto [software, deep] = m_ways[m_way];
        AMediaFormat_setInt32(m_video.format.get(), AMEDIAFORMAT_KEY_COLOR_FORMAT, deep ? yuvP010 : flexibleYuv420);
        const auto started =
            startCodec(m_video, software ? softwareDecoder(m_video.mime)
                                         : MediaCodec{AMediaCodec_createDecoderByType(m_video.mime.c_str())});
        if (started) break;
        if (m_cancelled) return started;
        if (why.empty()) why = started.error(); // the wanted one's own reason
        if (m_way + 1 == m_ways.size()) return std::unexpected{std::move(why)};
    }
    if (m_gpu && !why.empty()) log::info("video: another decoder: {}", why);
    if (!m_gpu && m_video.decoding != Decoding::Software && !std::exchange(m_toldDevice, true))
        log::warn(
            "video: '{}' was to be decoded in software, but Android's own decoder doesn't do it ({}): the device's "
            "plays it",
            m_name, m_video.mime);
    return {};
}

std::expected<void, std::string> AndroidDecoder::startAgain(Stream& stream) {
    stream.codec.reset(); // first: a device has few
    stream.fed = stream.answered = stream.pictured = false;
    stream.waits = stream.unanswered = 0;
    if (&stream == &m_video) return startPictures();
    if (!goesOn()) return std::unexpected{std::string{"cancelled"}};
    return startCodec(stream, MediaCodec{AMediaCodec_createDecoderByType(stream.mime.c_str())});
}

std::expected<MediaInfo, std::string> AndroidDecoder::open(const MediaSource& source) {
    auto info = prepare(source);
    if (m_cancelled) return std::unexpected{std::string{"cancelled"}}; // whatever came of it
    return info;
}

std::expected<MediaInfo, std::string> AndroidDecoder::prepare(const MediaSource& source) {
    const auto cancelled = [] { return std::unexpected{std::string{"cancelled"}}; };
    if (!goesOn()) return cancelled();
    if (auto connected = connect(source); !connected) return std::unexpected{std::move(connected.error())};

    m_name = source.name;
    const std::string what = "can't play '" + source.name + "'";
    MediaInfo info;
    AMediaExtractor* const extractor = m_reading->extractor.get();
    const std::size_t tracks = AMediaExtractor_getTrackCount(extractor);
    for (std::size_t i = 0; i < tracks; ++i) {
        MediaFormat format{AMediaExtractor_getTrackFormat(extractor, i)};
        const char* mime = nullptr;
        if (!format || !AMediaFormat_getString(format.get(), AMEDIAFORMAT_KEY_MIME, &mime) || !mime) continue;
        const std::string_view type{mime};
        if (type.starts_with("audio/")) {
            m_sounds.push_back(i);
            info.soundTracks.push_back({.language = text(format, AMEDIAFORMAT_KEY_LANGUAGE),
                                        .channels = number(format, AMEDIAFORMAT_KEY_CHANNEL_COUNT)});
        } else if (type.starts_with("video/") && !m_video.format) { // the first
            m_video.track = i;
            m_video.mime = type;
            m_video.format = std::move(format);
        }
    }
    if (const Mp4Starts& mp4 = m_reading->mp4; mp4.sounds.size() == m_sounds.size())
        info.soundTrack = mp4.defaultSound.value_or(0);

    if (m_video.format) {
        info.hasVideo = true;
        const MediaFormat& format = m_video.format;
        const std::int32_t width = number(format, AMEDIAFORMAT_KEY_WIDTH);
        const std::int32_t height = number(format, AMEDIAFORMAT_KEY_HEIGHT);
        // An MP4 has the pixels' shape, a WebM the size to show.
        std::int64_t across = number(format, AMEDIAFORMAT_KEY_SAR_WIDTH);
        std::int64_t down = number(format, AMEDIAFORMAT_KEY_SAR_HEIGHT);
        if (across <= 0 || down <= 0) {
            across = std::int64_t{number(format, AMEDIAFORMAT_KEY_DISPLAY_WIDTH)} * height;
            down = std::int64_t{number(format, AMEDIAFORMAT_KEY_DISPLAY_HEIGHT)} * width;
        }
        std::tie(info.width, info.height) = displaySize(width, height, across, down);
        if (const std::int32_t rate = number(format, AMEDIAFORMAT_KEY_FRAME_RATE); rate > 0)
            info.frameInterval = 1.0 / rate;
        switch (number(format, AMEDIAFORMAT_KEY_ROTATION)) { // clockwise
        case 90: m_rotation = Rotation::Clockwise90; break;
        case 180: m_rotation = Rotation::Clockwise180; break;
        case 270: m_rotation = Rotation::Clockwise270; break;
        default: break;
        }
        info.rotation = m_rotation;
        info.planes = true; // copyCodecPicture() gives any layout as Nv12 or I420
        if (isFine(format, m_video.mime))
            return std::unexpected{what + ", its pictures: Android has no decoder for it (H.264 with 4:2:2 or 4:4:4)"};
        // One of the plain layouts, whichever the device has, not a vendor's tiles.
        if (android_get_device_api_level() >= firstWithP010 && isDeep(format, m_video.mime))
            m_ways = m_gpu ? std::vector<Way>{{.deep = true}, {.software = true, .deep = true}, {}, {.software = true}}
                           : std::vector<Way>{{.software = true, .deep = true}, {.software = true}, {.deep = true}, {}};
        else
            m_ways = {{.software = !m_gpu}, {.software = m_gpu}};
        if (auto started = startAgain(m_video); !started)
            return std::unexpected{what + ", its pictures: " + started.error()};
    }
    if (!m_sounds.empty()) {
        auto started = startSound(m_sounds[info.soundTrack]);
        for (std::size_t i = 0; !started && !m_cancelled && i < m_sounds.size(); ++i)
            if (auto other = startSound(m_sounds[i])) {
                info.soundTrack = i;
                started = std::move(other);
            }
        info.hasAudio = started.has_value();
        if (started) {
            m_audio = std::move(*started);
        } else {
            if (m_cancelled) return cancelled();
            if (!info.hasVideo) return std::unexpected{what + ", its sound: " + started.error()};
            log::warn("video: '{}' plays without its sound: {}", source.name, started.error());
            info.soundTracks.clear();
            m_sounds.clear();
        }
    }
    if (!info.hasVideo && !info.hasAudio) return std::unexpected{what + ": nothing in it to play"};
    for (Stream* stream : {&m_video, &m_audio}) {
        if (!stream->format) continue;
        if (!goesOn()) return cancelled();
        if (!select(*stream)) return std::unexpected{what + ": its streams can't be read"};
        info.duration = std::max(info.duration, stream->length);
    }
    m_length = info.duration;
    return info;
}

std::expected<AndroidDecoder::Stream, std::string> AndroidDecoder::startSound(std::size_t track) const {
    Stream stream{.track = track,
                  .format = MediaFormat{AMediaExtractor_getTrackFormat(m_reading->extractor.get(), track)}};
    stream.mime = text(stream.format, AMEDIAFORMAT_KEY_MIME);
    if (stream.mime.empty()) return std::unexpected{std::string{"it can't be read"}};
    if (!goesOn()) return std::unexpected{std::string{"cancelled"}};
    AMediaFormat_setInt32(stream.format.get(), AMEDIAFORMAT_KEY_AAC_MAX_OUTPUT_CHANNEL_COUNT, audio::mixChannels);
    if (auto started = startCodec(stream, MediaCodec{AMediaCodec_createDecoderByType(stream.mime.c_str())}); !started)
        return std::unexpected{std::move(started.error())};
    return stream;
}

bool AndroidDecoder::select(Stream& stream) {
    stream.over = false;
    std::int64_t duration = 0;
    if (AMediaFormat_getInt64(stream.format.get(), AMEDIAFORMAT_KEY_DURATION, &duration))
        stream.length = static_cast<double>(duration) / microseconds;
    return AMediaExtractor_selectTrack(m_reading->extractor.get(), stream.track) == AMEDIA_OK;
}

bool AndroidDecoder::chooseSound(std::size_t track) {
    if (track >= m_sounds.size()) return false;
    if (m_sounds[track] == m_audio.track) return true;
    auto started = startSound(m_sounds[track]);
    if (!started || !goesOn() || !select(*started)) return false;
    AMediaExtractor_unselectTrack(m_reading->extractor.get(), m_audio.track);
    m_audio = std::move(*started);
    return true;
}

double AndroidDecoder::loadedUntil() {
    if (!m_isUrl || m_allRead) return std::numeric_limits<double>::infinity();
    const std::int64_t cached = AMediaExtractor_getCachedDuration(m_reading->extractor.get());
    return m_readUntil + static_cast<double>(std::max(std::int64_t{0}, cached)) / microseconds;
}

std::expected<void, Failure> AndroidDecoder::readPacket() {
    AMediaExtractor* const extractor = m_reading->extractor.get();
    const int track = AMediaExtractor_getSampleTrackIndex(extractor);
    const ssize_t size = track < 0 ? -1 : AMediaExtractor_getSampleSize(extractor);
    if (size < 0) {
        m_allRead = true;
        // The end and a lost connection look alike.
        if (m_isUrl && m_length > 0 && std::max(m_readUntil, 0.0) < m_length - lengthSlack)
            return std::unexpected{Failure{.message = "the connection was lost"}};
        return {};
    }
    Packet packet{.time = AMediaExtractor_getSampleTime(extractor)};
    packet.bytes.resize(static_cast<std::size_t>(size));
    const ssize_t read = AMediaExtractor_readSampleData(extractor, packet.bytes.data(), packet.bytes.size());
    const std::uint32_t flags = AMediaExtractor_getSampleFlags(extractor);
    packet.key = (flags & AMEDIAEXTRACTOR_SAMPLE_FLAG_SYNC) != 0;
    if ((flags & AMEDIAEXTRACTOR_SAMPLE_FLAG_ENCRYPTED) != 0)
        return std::unexpected{Failure{.message = "it is copy-protected"}};
    AMediaExtractor_advance(extractor); // at the end the next call finds no sample
    const double time = static_cast<double>(packet.time) / microseconds;
    m_readUntil = std::max(m_readUntil, time);
    Stream& stream = m_video.format && static_cast<std::size_t>(track) == m_video.track ? m_video : m_audio;
    if (read <= 0 || !stream.format || stream.endSent) return {};
    packet.bytes.resize(static_cast<std::size_t>(read));
    stream.read = std::max(stream.read, time);
    stream.silent = false;
    stream.packets.push_back(std::move(packet));
    return {};
}

std::expected<bool, Failure> AndroidDecoder::feed(Stream& stream) {
    AMediaCodec* const codec = stream.codec.get();
    bool moved = false;
    while (!stream.endSent && (!stream.packets.empty() || allRead(stream))) {
        const ssize_t index = AMediaCodec_dequeueInputBuffer(codec, 0);
        if (index == AMEDIACODEC_INFO_TRY_AGAIN_LATER) break;
        std::size_t room = 0;
        std::uint8_t* const buffer =
            index < 0 ? nullptr : AMediaCodec_getInputBuffer(codec, static_cast<std::size_t>(index), &room);
        if (!buffer) return std::unexpected{Failure{.message = "Android's decoder failed", .codec = true}};
        std::size_t size = 0;
        std::uint64_t time = 0;
        std::uint32_t flags = 0;
        if (stream.packets.empty()) {
            flags = AMEDIACODEC_BUFFER_FLAG_END_OF_STREAM;
            stream.endSent = true;
        } else {
            const Packet& packet = stream.packets.front();
            size = packet.bytes.size();
            time = static_cast<std::uint64_t>(packet.time);
            if (size > room) return std::unexpected{Failure{.message = "a part of it is larger than it says"}};
            std::memcpy(buffer, packet.bytes.data(), size);
            stream.packets.pop_front();
            ++stream.unanswered;
        }
        if (AMediaCodec_queueInputBuffer(codec, static_cast<std::size_t>(index), 0, size, time, flags) != AMEDIA_OK)
            return std::unexpected{Failure{.message = "Android's decoder failed", .codec = true}};
        stream.fed = moved = true;
        stream.waits = 0;
    }
    return moved;
}

std::expected<bool, Failure> AndroidDecoder::take(Stream& stream, std::int64_t wait) {
    AMediaCodec* const codec = stream.codec.get();
    AMediaCodecBufferInfo about{};
    const ssize_t index = AMediaCodec_dequeueOutputBuffer(codec, &about, wait);
    const auto givesNone = [&] {
        return std::unexpected{Failure{.message = "Android's decoder makes no pictures of it", .codec = true}};
    };
    if (index == AMEDIACODEC_INFO_TRY_AGAIN_LATER) {
        if (&stream == &m_video && !stream.pictured && stream.unanswered > mostUnanswered) return givesNone();
        return false;
    }
    stream.waits = 0;
    if (index == AMEDIACODEC_INFO_OUTPUT_FORMAT_CHANGED || index == AMEDIACODEC_INFO_OUTPUT_BUFFERS_CHANGED) {
        stream.answered = true;
        return true;
    }
    if (index < 0) return std::unexpected{Failure{.message = "Android's decoder failed", .codec = true}};
    stream.answered = true;
    const auto buffer = static_cast<std::size_t>(index);
    const double time = static_cast<double>(about.presentationTimeUs) / microseconds;
    std::expected<void, std::string> made;
    if (about.size > 0) {
        stream.pictured = true;
        stream.unanswered = 0;
    }
    if (about.size > 0 && (about.flags & AMEDIACODEC_BUFFER_FLAG_CODEC_CONFIG) == 0 && time > stream.skipTo) {
        std::size_t room = 0;
        // At the data: `about.offset` is in it.
        const std::uint8_t* const data = AMediaCodec_getOutputBuffer(codec, buffer, &room);
        MediaFormat format{AMediaCodec_getBufferFormat(codec, buffer)};
        if (!data || !format)
            made = std::unexpected{std::string{"what Android's decoder made can't be read"}};
        else if (&stream == &m_video)
            made = picture(format, time, {data, room});
        else
            made = sound(format, time, {data, std::min(room, static_cast<std::size_t>(about.size))});
    }
    AMediaCodec_releaseOutputBuffer(codec, buffer, false);
    // Pictures that can't be read: another decoder may give them in a plainer layout.
    if (!made) return std::unexpected{Failure{.message = std::move(made.error()), .codec = &stream == &m_video}};
    if ((about.flags & AMEDIACODEC_BUFFER_FLAG_END_OF_STREAM) != 0) {
        if (&stream == &m_video && !stream.pictured && stream.unanswered > 0) return givesNone();
        stream.over = true;
    }
    return true;
}

std::expected<void, std::string> AndroidDecoder::picture(const MediaFormat& format, double time,
                                                         std::span<const std::uint8_t> data) {
    CodecPictureFormat about{.colorFormat = number(format, AMEDIAFORMAT_KEY_COLOR_FORMAT),
                             .width = number(format, AMEDIAFORMAT_KEY_WIDTH),
                             .height = number(format, AMEDIAFORMAT_KEY_HEIGHT),
                             .stride = number(format, AMEDIAFORMAT_KEY_STRIDE),
                             .sliceHeight = number(format, AMEDIAFORMAT_KEY_SLICE_HEIGHT)};
    CodecPictureFormat::Crop crop;
    if (AMediaFormat_getRect(format.get(), AMEDIAFORMAT_KEY_DISPLAY_CROP, &crop.left, &crop.top, &crop.right,
                             &crop.bottom))
        about.crop = crop;
    void* image = nullptr;
    std::size_t imageSize = 0;
    if (AMediaFormat_getBuffer(format.get(), "image-data", &image, &imageSize) && image)
        about.imageData = {static_cast<const std::byte*>(image), imageSize};
    const auto layout = codecPicture(about);
    if (!layout) return std::unexpected{"it has " + layout.error() + ", which imlui can't show"};
    auto frame = copyCodecPicture(*layout, data);
    if (!frame) return std::unexpected{std::string{"a picture is cut short"}};
    frame->time = time;
    frame->rotation = m_rotation;
    frame->color = colorOf(format, m_video.format, layout->height);
    m_video.waiting = Item{.time = time, .data = std::move(*frame)};
    m_decoding = m_video.decoding;
    return {};
}

std::expected<void, std::string> AndroidDecoder::sound(const MediaFormat& format, double time,
                                                       std::span<const std::uint8_t> data) {
    const std::array wanted{number(format, AMEDIAFORMAT_KEY_PCM_ENCODING, pcm16),
                            number(format, AMEDIAFORMAT_KEY_CHANNEL_COUNT),
                            number(format, AMEDIAFORMAT_KEY_SAMPLE_RATE)};
    const auto [encoding, channels, rate] = wanted;
    if (!m_converter || m_soundFormat != wanted) {
        std::optional<audio::SampleFormat> samples;
        switch (encoding) {
        case pcm8: samples = audio::SampleFormat::U8; break;
        case pcm16: samples = audio::SampleFormat::S16; break;
        case pcm24: samples = audio::SampleFormat::S24; break;
        case pcm32: samples = audio::SampleFormat::S32; break;
        case pcmFloat: samples = audio::SampleFormat::F32; break;
        default: break;
        }
        m_converter = samples ? audio::makeStreamConverter(*samples, channels, rate) : nullptr;
        if (!m_converter)
            return std::unexpected{std::format(
                "its sound has {} channels at {} Hz (encoding {}), which imlui can't play", channels, rate, encoding)};
        m_soundFormat = wanted;
        m_soundFrom = never;
    }
    // The converter's sound has no seams, so its time is counted, and the file's only tells where there is a gap.
    if (std::abs(time - (m_soundFrom + static_cast<double>(m_soundFrames) / rate)) > soundSeam) {
        m_converter->reset();
        m_soundFrom = time;
        m_soundFrames = m_soundMade = 0;
    }
    SoundChunk chunk{.time = m_soundFrom + static_cast<double>(m_soundMade) / audio::mixRate};
    m_soundFrames += m_converter->convert(std::as_bytes(data), chunk.samples);
    m_soundMade += chunk.samples.size() / static_cast<std::size_t>(audio::mixChannels);
    if (!chunk.samples.empty()) m_audio.waiting = Item{.time = chunk.time, .data = std::move(chunk)};
    return {};
}

AndroidDecoder::Stream* AndroidDecoder::missing() {
    Stream* silent = nullptr;
    for (Stream* stream : {&m_audio, &m_video}) {
        if (stream->waiting || stream->over) continue;
        if (!stream->silent) return stream;
        silent = stream;
    }
    return m_video.waiting || m_audio.waiting ? nullptr : silent;
}

bool AndroidDecoder::allRead(const Stream& stream) const {
    return m_allRead || (stream.length > 0 && m_readUntil > std::max(stream.length, stream.read) + pastItsEnd);
}

bool AndroidDecoder::readFarAhead(const Stream& stream) const {
    const Stream& other = &stream == &m_video ? m_audio : m_video;
    return other.waiting && m_readUntil > std::max(other.waiting->time, stream.read) + mostAhead;
}

std::expected<bool, Failure> AndroidDecoder::advance() {
    bool moved = false;
    for (Stream* stream : {&m_audio, &m_video}) {
        if (stream->over) continue;
        m_failed = stream; // should it
        if (!stream->waiting) {
            const auto took = take(*stream, 0);
            if (!took) return took;
            moved |= *took;
        }
        if (stream == &m_video)
            if (auto caught = catchUp(); !caught) return std::unexpected{std::move(caught.error())};
        const auto fed = feed(*stream);
        if (!fed) return fed;
        moved |= *fed;
    }
    const Stream* const wanted = missing();
    if (!moved && wanted && wanted->packets.empty() && !allRead(*wanted) && !readFarAhead(*wanted)) {
        if (auto read = readPacket(); !read) return std::unexpected{std::move(read.error())};
        moved = true;
    }
    return moved;
}

std::expected<void, Failure> AndroidDecoder::catchUp() {
    std::deque<Packet>& packets = m_video.packets;
    const double late = m_pace && !packets.empty() ? m_pace->late() : never;
    if (late == never) return {};
    const auto timeOf = [](const Packet& packet) { return static_cast<double>(packet.time) / microseconds; };
    // The end: what is left would be shown when the sound is over.
    if (m_allRead && m_audio.over && !m_audio.waiting && m_video.pictured &&
        std::ranges::all_of(packets, [&](const Packet& packet) { return timeOf(packet) <= late; })) {
        packets.clear();
        return {};
    }
    const auto newest =
        std::ranges::find_last_if(packets, [&](const Packet& packet) { return packet.key && timeOf(packet) <= late; });
    if (newest.empty() || newest.begin() == packets.begin()) return {};
    packets.erase(packets.begin(), newest.begin());
    // What refers to pictures from before it comes earlier than it.
    m_video.skipTo = std::max(m_video.skipTo, timeOf(packets.front()) - 0.5 / microseconds);
    // What the codec still has is late too. One without an answer yet forgets with a flush how the stream is encoded.
    if (m_video.answered && AMediaCodec_flush(m_video.codec.get()) == AMEDIA_OK) {
        m_video.fed = false;
        m_video.unanswered = 0;
        return {};
    }
    if (auto started = startAgain(m_video); !started)
        return std::unexpected{Failure{.message = std::move(started.error()), .codec = true}};
    return {};
}

MediaItem AndroidDecoder::give(Stream& stream) {
    Item item = std::move(*stream.waiting);
    stream.waiting.reset();
    stream.given = item.time;
    if (m_failed == &stream) m_restarts = 0;
    return std::move(item.data);
}

std::optional<MediaItem> AndroidDecoder::earlier() {
    if (missing()) {
        if (m_audio.waiting && !m_video.waiting && m_pace && m_pace->soundFirst()) return give(m_audio);
        return std::nullopt;
    }
    if (!m_video.waiting && !m_audio.waiting) return MediaEnd{};
    const bool video = m_video.waiting && (!m_audio.waiting || m_video.waiting->time < m_audio.waiting->time);
    return give(video ? m_video : m_audio);
}

std::expected<MediaItem, std::string> AndroidDecoder::next() {
    while (!m_cancelled) {
        if (auto item = earlier()) return std::move(*item);
        auto moved = advance();
        if (moved && !*moved) {
            Stream* const stream = missing();
            if (!stream) continue;
            m_failed = stream;
            moved = take(*stream, waitMicroseconds);
            if (moved && !*moved) {
                ++stream->waits;
                if (stream->waits >= silentAfter && stream->packets.empty() && !stream->endSent &&
                    readFarAhead(*stream))
                    stream->silent = true;
                const bool hasOther = stream == &m_video && !m_video.pictured && m_way + 1 < m_ways.size();
                if (stream->waits >= (hasOther ? stuckAtFirst : stuckAfter))
                    moved = std::unexpected{Failure{.message = "Android's decoder doesn't answer", .codec = true}};
            }
        }
        if (moved) continue;
        if (!m_cancelled && moved.error().codec && restart(moved.error().message)) continue;
        if (m_cancelled) break; // that is why
        return std::unexpected{"it broke off: " + moved.error().message};
    }
    return std::unexpected{std::string{"cancelled"}};
}

bool AndroidDecoder::restart(const std::string& why) {
    if (m_failed == &m_video && (m_restarts > 0 || m_video.given == never) && m_way + 1 < m_ways.size()) {
        ++m_way;
        m_restarts = 1;
        log::warn("video: '{}': {}: another decoder is tried", m_name, why);
    } else {
        if (m_restarts++ == mostRestarts) return false;
        log::warn("video: '{}': {}, or the system took it back: starting it again", m_name, why);
    }
    const std::array given{m_video.given, m_audio.given};
    double place = std::numeric_limits<double>::infinity();
    for (Stream* stream : {&m_video, &m_audio}) {
        if (!stream->format) continue;
        place = std::min(place, std::max(stream->given, m_place));
        stream->codec.reset(); // goTo() makes another
    }
    const double asked = m_place;
    if (!goTo(place)) return false;
    m_place = asked;
    m_video.given = m_video.skipTo = given[0];
    m_audio.given = given[1];
    m_audio.skipTo = given[1] + soundRounding;
    return true;
}

void AndroidDecoder::dropPictures() {
    if (!m_video.format) return;
    AMediaExtractor_unselectTrack(m_reading->extractor.get(), m_video.track);
    m_video = Stream{};
    m_decoding = Decoding::Unknown;
}

bool AndroidDecoder::goTo(double seconds) {
    if (!goesOn()) return false;
    if (!m_video.format && !m_audio.format) return true; // a silent video whose pictures aren't wanted
    AMediaExtractor* const extractor = m_reading->extractor.get();
    const auto seekTo = [&](double to) {
        return AMediaExtractor_seekTo(extractor, std::llround(to * microseconds), AMEDIAEXTRACTOR_SEEK_PREVIOUS_SYNC) ==
               AMEDIA_OK;
    };
    const auto go = [&](double to) {
        if (to > 0) return seekTo(to);
        // The start is before 0, where an encoder's sound begins (a seek to 0 leaves out the packet that primes the
        // codec, and a loop would have a gap): the streams' first packets come when they are chosen again.
        bool chosen = true;
        for (const Stream* stream : {&m_video, &m_audio})
            if (stream->format) AMediaExtractor_unselectTrack(extractor, stream->track);
        for (const Stream* stream : {&m_video, &m_audio})
            if (stream->format) chosen = chosen && AMediaExtractor_selectTrack(extractor, stream->track) == AMEDIA_OK;
        // Those of an MPEG-TS or an Ogg go on where they were.
        const bool atStart =
            AMediaExtractor_getSampleTrackIndex(extractor) >= 0 && AMediaExtractor_getSampleTime(extractor) <= 0;
        return chosen && (atStart || seekTo(0));
    };
    if (!go(seconds)) return false;
    // The sound's lead, unless it would take the pictures to the key frame before the one they are at.
    const double at = static_cast<double>(AMediaExtractor_getSampleTime(extractor)) / microseconds;
    const double lead = std::max(0.0, seconds - soundLead);
    if (seconds > 0 && m_audio.format && (!m_video.format || at <= lead) && (!goesOn() || !go(lead))) return false;
    m_place = seconds;
    m_readUntil = never;
    m_allRead = false;
    m_soundFrom = never;
    for (Stream* stream : {&m_video, &m_audio}) {
        if (!stream->format) continue;
        stream->packets.clear();
        stream->waiting.reset();
        stream->over = stream->silent = stream->endSent = false;
        stream->given = stream->skipTo = stream->read = never;
        if (!goesOn()) return false;
        // One flushed before its first answer forgets how the stream is encoded: another instead.
        const bool flushed =
            stream->codec &&
            (!stream->fed || (stream->answered && AMediaCodec_flush(stream->codec.get()) == AMEDIA_OK));
        if (!flushed && !startAgain(*stream)) return false;
        stream->fed = false;
        stream->waits = stream->unanswered = 0;
    }
    return true;
}

} // namespace

std::expected<std::unique_ptr<Decoder>, std::string> platformDecoder(DecoderOptions options) {
    return std::make_unique<AndroidDecoder>(std::move(options));
}

} // namespace imlui::video
