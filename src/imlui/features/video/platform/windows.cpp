// imlui.features.video.platform on Windows: Media Foundation's source reader, used synchronously on the player's decode
// thread. It finds the file's parser and the system's decoders, gives pictures as NV12 and converts any sound to the
// mixer's format.
//
// mfplat.dll and mfreadwrite.dll are loaded at the first video, not linked: Windows N has neither until its user
// installs the Media Feature Pack, and an app with videos must start there.
//
// Once started, Media Foundation and COM's multithreaded apartment stay for the program's life. Ended with a video's
// thread, the apartment took the system's network components with it, and the next URL crashed in
// Windows.Networking.Connectivity.dll, which mfnetcore.dll still called (seen on Windows 11 26300).
//
// A connection may stall any call. The open is asynchronous, so cancel() ends the wait for it. Every later wait of the
// reader is for an event of the media source, so cancel() queues it one, an error, from the system's thread pool in
// case the source is busy. (Not from a thread of its own: Media Foundation keeps a few KB for each that ever called
// it.) Shutting the source down instead is no way out: it drops the events the reader is about to wait for and says
// nothing, so a ReadSample, or the reader's release after a seek, now and then never returned (seen on Windows 11
// 26300, on a busy PC). The source is shut down last, by the destructor.
module;

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <mfapi.h>
#include <mferror.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <propvarutil.h>
#include <wrl/client.h> // Microsoft::WRL::ComPtr only

module imlui.features.video.platform;

import std;

import imlui.features.audio.mixer;
import imlui.features.video.decoder;
import imlui.features.video.frame;
import imlui.log;

namespace imlui::video {

namespace {

using Microsoft::WRL::ComPtr;

/// Media Foundation's times are in 100 ns.
constexpr double ticksPerSecond = 1e7;
constexpr GUID noGuid{};

/// The functions of the two DLLs.
struct MediaFoundation {
    decltype(&::MFStartup) startup = nullptr;
    decltype(&::MFCreateSourceResolver) createSourceResolver = nullptr;
    decltype(&::MFCreateMediaType) createMediaType = nullptr;
    decltype(&::MFCreateMFByteStreamOnStream) createByteStream = nullptr;
    decltype(&::MFCreateSourceReaderFromMediaSource) createReader = nullptr;

    [[nodiscard]] bool complete() const {
        return startup && createSourceResolver && createMediaType && createByteStream && createReader;
    }
};

template <class Fn>
void find(HMODULE dll, const char* name, Fn& fn) {
    if (dll) fn = reinterpret_cast<Fn>(reinterpret_cast<void*>(GetProcAddress(dll, name)));
}

const MediaFoundation& mediaFoundation() {
    static const MediaFoundation loaded = [] {
        MediaFoundation mf;
        const HMODULE platform = LoadLibraryExW(L"mfplat.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        const HMODULE reader = LoadLibraryExW(L"mfreadwrite.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        find(platform, "MFStartup", mf.startup);
        find(platform, "MFCreateSourceResolver", mf.createSourceResolver);
        find(platform, "MFCreateMediaType", mf.createMediaType);
        find(platform, "MFCreateMFByteStreamOnStream", mf.createByteStream);
        find(reader, "MFCreateSourceReaderFromMediaSource", mf.createReader);
        return mf;
    }();
    return loaded;
}

/// On the decode thread: it takes tens of milliseconds the first time.
HRESULT ensureStarted() {
    static const HRESULT started = [] {
        CO_MTA_USAGE_COOKIE cookie = nullptr; // never given back
        const HRESULT com = CoIncrementMTAUsage(&cookie);
        return FAILED(com) ? com : mediaFoundation().startup(MF_VERSION, MFSTARTUP_FULL);
    }();
    return started;
}

std::string because(std::string_view what, HRESULT hr) {
    switch (hr) {
    case MF_E_UNSUPPORTED_BYTESTREAM_TYPE:
    case MF_E_UNSUPPORTED_FORMAT:
    case MF_E_INVALID_FILE_FORMAT: return std::format("{}: not a video or sound Windows can read", what);
    case MF_E_TOPO_CODEC_NOT_FOUND:
    case MF_E_INVALIDMEDIATYPE: return std::format("{}: Windows has no decoder for it", what);
    default: break;
    }
    if (hr == HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND) || hr == HRESULT_FROM_WIN32(ERROR_PATH_NOT_FOUND))
        return std::format("{}: no such file", what);
    return std::format("{} (0x{:08X})", what, static_cast<unsigned long>(hr));
}

std::wstring wide(std::string_view text) {
    const int size = static_cast<int>(text.size());
    const int length = MultiByteToWideChar(CP_UTF8, 0, text.data(), size, nullptr, 0);
    std::wstring out(static_cast<std::size_t>(std::max(0, length)), L'\0');
    if (length > 0) MultiByteToWideChar(CP_UTF8, 0, text.data(), size, out.data(), length);
    return out;
}

/// The reference count of the two COM classes below.
template <class Interface>
class Counted : public Interface {
public:
    Counted() = default;
    virtual ~Counted() = default;
    Counted(const Counted&) = delete;
    Counted& operator=(const Counted&) = delete;
    Counted(Counted&&) = delete;
    Counted& operator=(Counted&&) = delete;
    ULONG STDMETHODCALLTYPE AddRef() override { return ++m_references; }
    ULONG STDMETHODCALLTYPE Release() override {
        const ULONG left = --m_references;
        if (left == 0) delete this;
        return left;
    }

private:
    std::atomic<ULONG> m_references = 1;
};

/// A resource's bytes as a stream: read, not copied. MF reads it on threads of its own.
class BytesStream final : public Counted<IStream> {
public:
    BytesStream(std::span<const std::byte> bytes, std::shared_ptr<const void> keepAlive)
        : m_bytes{bytes}, m_keepAlive{std::move(keepAlive)} {}

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** out) override {
        if (iid != IID_IUnknown && iid != IID_ISequentialStream && iid != IID_IStream) {
            *out = nullptr;
            return E_NOINTERFACE;
        }
        *out = static_cast<IStream*>(this);
        AddRef();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Read(void* out, ULONG size, ULONG* read) override {
        const std::scoped_lock lock{m_mutex};
        const std::size_t count = std::min<std::size_t>(size, m_bytes.size() - m_at);
        std::memcpy(out, m_bytes.data() + m_at, count);
        m_at += count;
        if (read) *read = static_cast<ULONG>(count);
        return count == size ? S_OK : S_FALSE;
    }
    HRESULT STDMETHODCALLTYPE Seek(LARGE_INTEGER move, DWORD origin, ULARGE_INTEGER* now) override {
        const std::scoped_lock lock{m_mutex};
        const std::size_t from = origin == STREAM_SEEK_SET ? 0 : origin == STREAM_SEEK_CUR ? m_at : m_bytes.size();
        const long long to = static_cast<long long>(from) + move.QuadPart;
        if (to < 0) return STG_E_INVALIDFUNCTION;
        m_at = std::min(static_cast<std::size_t>(to), m_bytes.size());
        if (now) now->QuadPart = m_at;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Stat(STATSTG* out, DWORD) override {
        *out = {};
        out->type = STGTY_STREAM;
        out->cbSize.QuadPart = m_bytes.size();
        out->grfMode = STGM_READ;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Write(const void*, ULONG, ULONG*) override { return STG_E_ACCESSDENIED; }
    HRESULT STDMETHODCALLTYPE SetSize(ULARGE_INTEGER) override { return STG_E_ACCESSDENIED; }
    HRESULT STDMETHODCALLTYPE CopyTo(IStream*, ULARGE_INTEGER, ULARGE_INTEGER*, ULARGE_INTEGER*) override {
        return E_NOTIMPL;
    }
    HRESULT STDMETHODCALLTYPE Commit(DWORD) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE Revert() override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE LockRegion(ULARGE_INTEGER, ULARGE_INTEGER, DWORD) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE UnlockRegion(ULARGE_INTEGER, ULARGE_INTEGER, DWORD) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE Clone(IStream**) override { return E_NOTIMPL; }

private:
    std::mutex m_mutex;
    std::span<const std::byte> m_bytes;
    std::shared_ptr<const void> m_keepAlive;
    std::size_t m_at = 0;
};

/// The end of an asynchronous open. MF may call it after everyone stopped waiting: it then shuts the source down.
class Opened final : public Counted<IMFAsyncCallback> {
public:
    Opened(ComPtr<IMFSourceResolver> resolver, bool fromBytes)
        : m_resolver{std::move(resolver)}, m_fromBytes{fromBytes}, m_done{CreateEventW(nullptr, TRUE, FALSE, nullptr)} {}
    ~Opened() override {
        if (m_source) m_source->Shutdown();
        if (m_done) CloseHandle(m_done);
    }
    Opened(const Opened&) = delete;
    Opened& operator=(const Opened&) = delete;
    Opened(Opened&&) = delete;
    Opened& operator=(Opened&&) = delete;

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** out) override {
        if (iid != IID_IUnknown && iid != IID_IMFAsyncCallback) {
            *out = nullptr;
            return E_NOINTERFACE;
        }
        *out = static_cast<IMFAsyncCallback*>(this);
        AddRef();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetParameters(DWORD*, DWORD*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE Invoke(IMFAsyncResult* result) override {
        MF_OBJECT_TYPE type = MF_OBJECT_INVALID;
        ComPtr<IUnknown> object;
        m_result = m_fromBytes ? m_resolver->EndCreateObjectFromByteStream(result, &type, &object)
                               : m_resolver->EndCreateObjectFromURL(result, &type, &object);
        if (SUCCEEDED(m_result))
            m_result = object->QueryInterface(IID_IMFMediaSource, reinterpret_cast<void**>(m_source.GetAddressOf()));
        SetEvent(m_done);
        return S_OK;
    }

    [[nodiscard]] HANDLE done() const { return m_done; }
    /// After done().
    [[nodiscard]] HRESULT result() const { return m_result; }
    [[nodiscard]] ComPtr<IMFMediaSource> take() { return std::exchange(m_source, nullptr); }

private:
    ComPtr<IMFSourceResolver> m_resolver;
    bool m_fromBytes;
    HANDLE m_done;
    HRESULT m_result = E_PENDING;
    ComPtr<IMFMediaSource> m_source;
};

/// A decoded picture, its memory locked for as long as a Frame uses it.
class LockedPicture {
public:
    explicit LockedPicture(ComPtr<IMFMediaBuffer> buffer, LONG defaultStride) : m_buffer{std::move(buffer)} {
        if (SUCCEEDED(m_buffer->QueryInterface(IID_IMF2DBuffer, reinterpret_cast<void**>(m_planar.GetAddressOf()))) &&
            SUCCEEDED(m_planar->Lock2D(&m_data, &m_stride)))
            return;
        m_planar.Reset();
        DWORD size = 0;
        if (FAILED(m_buffer->Lock(&m_data, nullptr, &size))) m_data = nullptr;
        m_stride = defaultStride;
    }
    ~LockedPicture() {
        if (!m_data) return;
        if (m_planar)
            m_planar->Unlock2D();
        else
            m_buffer->Unlock();
    }
    LockedPicture(const LockedPicture&) = delete;
    LockedPicture& operator=(const LockedPicture&) = delete;
    LockedPicture(LockedPicture&&) = delete;
    LockedPicture& operator=(LockedPicture&&) = delete;

    [[nodiscard]] const std::uint8_t* data() const { return m_data; }
    [[nodiscard]] std::ptrdiff_t stride() const { return m_stride; }

private:
    ComPtr<IMFMediaBuffer> m_buffer;
    ComPtr<IMF2DBuffer> m_planar;
    BYTE* m_data = nullptr;
    LONG m_stride = 0;
};

class WindowsDecoder final : public Decoder {
public:
    WindowsDecoder() : m_cancelEvent{CreateEventW(nullptr, TRUE, FALSE, nullptr)} {}
    ~WindowsDecoder() override {
        if (m_canceller) {
            WaitForThreadpoolWorkCallbacks(m_canceller, FALSE);
            CloseThreadpoolWork(m_canceller);
        }
        m_video.waiting.reset();
        m_audio.waiting.reset();
        m_reader.Reset();
        if (m_source) m_source->Shutdown();
        m_source.Reset();
        CloseHandle(m_cancelEvent);
    }
    WindowsDecoder(const WindowsDecoder&) = delete;
    WindowsDecoder& operator=(const WindowsDecoder&) = delete;
    WindowsDecoder(WindowsDecoder&&) = delete;
    WindowsDecoder& operator=(WindowsDecoder&&) = delete;

    std::expected<MediaInfo, std::string> open(const MediaSource& source) override;
    std::expected<MediaItem, std::string> next() override;
    bool seek(double seconds) override;
    void dropPictures() override {
        m_reader->SetStreamSelection(videoStream, FALSE);
        m_video = {.over = true, .dropped = true};
    }
    void cancel() override;

private:
    static constexpr auto videoStream = static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM);
    static constexpr auto audioStream = static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM);
    static constexpr auto allStreams = static_cast<DWORD>(MF_SOURCE_READER_ALL_STREAMS);
    static constexpr auto wholeSource = static_cast<DWORD>(MF_SOURCE_READER_MEDIASOURCE);

    struct Sample {
        double time = 0;
        ComPtr<IMFSample> data;
    };
    /// One of the two streams: its next sample is read ahead, so the earlier of both can be given first.
    struct Stream {
        std::optional<Sample> waiting{};
        bool over = false;
        bool dropped = false; ///< for good: not there, or not wanted
    };
    /// The pictures' layout, which may change as they go.
    struct PictureType {
        int width = 0;
        int height = 0;
        int codedHeight = 0; ///< rows in memory: the U and V plane comes after them
        int left = 0;
        int top = 0;
        LONG stride = 0;
        ColorSpec color{};
        double interval = MediaInfo{}.frameInterval;
    };

    [[nodiscard]] bool cancelled() const { return WaitForSingleObject(m_cancelEvent, 0) == WAIT_OBJECT_0; }
    [[nodiscard]] std::expected<void, std::string> connect(const MediaSource& source);
    [[nodiscard]] HRESULT chooseVideo();
    [[nodiscard]] HRESULT chooseAudio();
    [[nodiscard]] HRESULT readPictureType();
    [[nodiscard]] HRESULT readAhead(Stream& stream, DWORD index);
    [[nodiscard]] std::expected<MediaItem, std::string> picture(const Sample& sample);
    [[nodiscard]] std::expected<MediaItem, std::string> sound(const Sample& sample);

    HANDLE m_cancelEvent;
    std::mutex m_sourceMutex; ///< m_source for cancel(), and m_cancelled with it
    ComPtr<IMFMediaSource> m_source;
    bool m_cancelled = false;
    PTP_WORK m_canceller = nullptr;

    ComPtr<IMFSourceReader> m_reader;
    Stream m_video;
    Stream m_audio;
    PictureType m_pictures;
    Rotation m_rotation = Rotation::None;
};

void WindowsDecoder::cancel() {
    const std::scoped_lock lock{m_sourceMutex};
    if (std::exchange(m_cancelled, true)) return;
    SetEvent(m_cancelEvent);
    if (!m_source) return; // connect() sees it
    // The destructor waits for it before it lets the source go.
    const auto queueError = [](PTP_CALLBACK_INSTANCE, void* source, PTP_WORK) {
        static_cast<IMFMediaSource*>(source)->QueueEvent(MEError, noGuid, E_ABORT, nullptr);
    };
    m_canceller = CreateThreadpoolWork(queueError, m_source.Get(), nullptr);
    if (m_canceller)
        SubmitThreadpoolWork(m_canceller);
    else // no memory
        queueError(nullptr, m_source.Get(), nullptr);
}

std::expected<void, std::string> WindowsDecoder::connect(const MediaSource& source) {
    const std::string what = "can't open '" + source.name + "'";
    ComPtr<IMFSourceResolver> resolver;
    HRESULT hr = mediaFoundation().createSourceResolver(&resolver);
    if (FAILED(hr)) return std::unexpected{because(what, hr)};

    // The bytes decide what it is, not the name.
    constexpr DWORD flags = static_cast<DWORD>(MF_RESOLUTION_MEDIASOURCE) | static_cast<DWORD>(MF_RESOLUTION_READ) |
                            static_cast<DWORD>(MF_RESOLUTION_CONTENT_DOES_NOT_HAVE_TO_MATCH_EXTENSION_OR_MIME_TYPE);
    const bool fromBytes = source.kind == MediaSource::Kind::Memory;
    ComPtr<Opened> opened;
    opened.Attach(new Opened{resolver, fromBytes});
    ComPtr<IUnknown> cancelCookie;
    if (fromBytes) {
        ComPtr<BytesStream> bytes;
        bytes.Attach(new BytesStream{source.bytes, source.keepAlive});
        ComPtr<IMFByteStream> stream;
        hr = mediaFoundation().createByteStream(bytes.Get(), &stream);
        if (SUCCEEDED(hr))
            hr = resolver->BeginCreateObjectFromByteStream(stream.Get(), wide(source.name).c_str(), flags, nullptr,
                                                           &cancelCookie, opened.Get(), nullptr);
    } else {
        const std::wstring url =
            source.kind == MediaSource::Kind::Url
                ? wide(source.name)
                : std::filesystem::path{source.path}.make_preferred().wstring();
        hr = resolver->BeginCreateObjectFromURL(url.c_str(), flags, nullptr, &cancelCookie, opened.Get(), nullptr);
    }
    if (FAILED(hr)) return std::unexpected{because(what, hr)};

    const std::array<HANDLE, 2> events{opened->done(), m_cancelEvent};
    if (WaitForMultipleObjects(static_cast<DWORD>(events.size()), events.data(), FALSE, INFINITE) != WAIT_OBJECT_0) {
        resolver->CancelObjectCreation(cancelCookie.Get());
        return std::unexpected{std::string{"cancelled"}};
    }
    if (FAILED(opened->result())) return std::unexpected{because(what, opened->result())};
    const std::scoped_lock lock{m_sourceMutex};
    if (m_cancelled) return std::unexpected{std::string{"cancelled"}};
    m_source = opened->take();
    return {};
}

std::expected<MediaInfo, std::string> WindowsDecoder::open(const MediaSource& source) {
    HRESULT hr = ensureStarted();
    if (FAILED(hr)) return std::unexpected{because("video isn't supported here: Media Foundation doesn't start", hr)};
    if (auto connected = connect(source); !connected) return std::unexpected{std::move(connected.error())};

    const std::string what = "can't play '" + source.name + "'";
    hr = mediaFoundation().createReader(m_source.Get(), nullptr, &m_reader);
    if (SUCCEEDED(hr)) hr = m_reader->SetStreamSelection(allStreams, FALSE);
    if (FAILED(hr)) return std::unexpected{because(what, hr)};

    MediaInfo info;
    ComPtr<IMFMediaType> native;
    info.hasVideo = SUCCEEDED(m_reader->GetNativeMediaType(videoStream, 0, &native));
    if (info.hasVideo) {
        if (hr = chooseVideo(); FAILED(hr)) return std::unexpected{because(what + ", its pictures", hr)};
        // How far the stored picture is to be turned clockwise, whatever the documentation says of it: checked against
        // what ffmpeg makes of the same file (turned.mp4 of the tests).
        switch (MFGetAttributeUINT32(native.Get(), MF_MT_VIDEO_ROTATION, MFVideoRotationFormat_0)) {
        case MFVideoRotationFormat_90: m_rotation = Rotation::Clockwise90; break;
        case MFVideoRotationFormat_180: m_rotation = Rotation::Clockwise180; break;
        case MFVideoRotationFormat_270: m_rotation = Rotation::Clockwise270; break;
        default: break;
        }
        info.width = m_pictures.width;
        info.height = m_pictures.height;
        info.rotation = m_rotation;
        info.frameInterval = m_pictures.interval;
    }
    native.Reset();
    info.hasAudio = SUCCEEDED(m_reader->GetNativeMediaType(audioStream, 0, &native));
    if (info.hasAudio) {
        if (hr = chooseAudio(); FAILED(hr)) {
            if (!info.hasVideo) return std::unexpected{because(what + ", its sound", hr)};
            log::warn("video: {}", because("'" + source.name + "' plays without its sound", hr));
            m_reader->SetStreamSelection(audioStream, FALSE);
            info.hasAudio = false;
        }
    }
    if (!info.hasVideo && !info.hasAudio) return std::unexpected{what + ": nothing in it to play"};
    m_video = {.over = !info.hasVideo, .dropped = !info.hasVideo};
    m_audio = {.over = !info.hasAudio, .dropped = !info.hasAudio};

    PROPVARIANT duration;
    PropVariantInit(&duration);
    if (SUCCEEDED(m_reader->GetPresentationAttribute(wholeSource, MF_PD_DURATION, &duration)) &&
        duration.vt == VT_UI8)
        info.duration = static_cast<double>(duration.uhVal.QuadPart) / ticksPerSecond;
    PropVariantClear(&duration);
    return info;
}

HRESULT WindowsDecoder::chooseVideo() {
    ComPtr<IMFMediaType> wanted;
    HRESULT hr = mediaFoundation().createMediaType(&wanted);
    if (SUCCEEDED(hr)) hr = wanted->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
    if (SUCCEEDED(hr)) hr = wanted->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_NV12);
    if (SUCCEEDED(hr)) hr = m_reader->SetCurrentMediaType(videoStream, nullptr, wanted.Get());
    if (SUCCEEDED(hr)) hr = m_reader->SetStreamSelection(videoStream, TRUE);
    return SUCCEEDED(hr) ? readPictureType() : hr;
}

HRESULT WindowsDecoder::chooseAudio() {
    constexpr UINT32 bytesPerSample = sizeof(float);
    constexpr auto channels = static_cast<UINT32>(audio::mixChannels);
    constexpr auto rate = static_cast<UINT32>(audio::mixRate);
    ComPtr<IMFMediaType> wanted;
    HRESULT hr = mediaFoundation().createMediaType(&wanted);
    if (FAILED(hr)) return hr;
    const std::array<std::pair<GUID, UINT32>, 5> numbers{{
        {MF_MT_AUDIO_NUM_CHANNELS, channels},
        {MF_MT_AUDIO_SAMPLES_PER_SECOND, rate},
        {MF_MT_AUDIO_BITS_PER_SAMPLE, bytesPerSample * 8},
        {MF_MT_AUDIO_BLOCK_ALIGNMENT, bytesPerSample * channels},
        {MF_MT_AUDIO_AVG_BYTES_PER_SECOND, bytesPerSample * channels * rate},
    }};
    hr = wanted->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
    if (SUCCEEDED(hr)) hr = wanted->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_Float);
    for (const auto& [key, value] : numbers)
        if (SUCCEEDED(hr)) hr = wanted->SetUINT32(key, value);
    if (SUCCEEDED(hr)) hr = m_reader->SetCurrentMediaType(audioStream, nullptr, wanted.Get());
    if (SUCCEEDED(hr)) hr = m_reader->SetStreamSelection(audioStream, TRUE);
    return hr;
}

HRESULT WindowsDecoder::readPictureType() {
    ComPtr<IMFMediaType> type;
    HRESULT hr = m_reader->GetCurrentMediaType(videoStream, &type);
    if (FAILED(hr)) return hr;
    UINT32 width = 0;
    UINT32 height = 0;
    hr = MFGetAttributeSize(type.Get(), MF_MT_FRAME_SIZE, &width, &height);
    if (FAILED(hr)) return hr;
    if (width == 0 || height == 0 || width > 32768 || height > 32768) return MF_E_INVALIDMEDIATYPE;
    PictureType p;
    p.width = static_cast<int>(width);
    p.height = p.codedHeight = static_cast<int>(height);
    p.stride = static_cast<LONG>(MFGetAttributeUINT32(type.Get(), MF_MT_DEFAULT_STRIDE, width));

    // The part that is picture: 1080 rows come in 1088.
    MFVideoArea area{};
    if (SUCCEEDED(type->GetBlob(MF_MT_MINIMUM_DISPLAY_APERTURE, reinterpret_cast<UINT8*>(&area), sizeof(area),
                                nullptr))) {
        const int left = area.OffsetX.value;
        const int top = area.OffsetY.value;
        const int right = left + static_cast<int>(area.Area.cx);
        const int bottom = top + static_cast<int>(area.Area.cy);
        if (left >= 0 && top >= 0 && right > left && bottom > top && right <= p.width && bottom <= p.height) {
            // Whole pairs: U and V are one for two pixels each way.
            p.left = left / 2 * 2;
            p.top = top / 2 * 2;
            p.width = right - left;
            p.height = bottom - top;
        }
    }
    UINT32 rate = 0;
    UINT32 per = 0;
    if (SUCCEEDED(MFGetAttributeRatio(type.Get(), MF_MT_FRAME_RATE, &rate, &per)) && rate > 0 && per > 0)
        p.interval = static_cast<double>(per) / rate;

    const ColorMatrix usual = p.height >= 720 ? ColorMatrix::Bt709 : ColorMatrix::Bt601;
    switch (MFGetAttributeUINT32(type.Get(), MF_MT_YUV_MATRIX, MFVideoTransferMatrix_Unknown)) {
    case MFVideoTransferMatrix_Unknown: p.color.matrix = usual; break;
    case MFVideoTransferMatrix_BT601: p.color.matrix = ColorMatrix::Bt601; break;
    default: p.color.matrix = ColorMatrix::Bt709; break; // BT.2020 is nearer to it
    }
    p.color.fullRange =
        MFGetAttributeUINT32(type.Get(), MF_MT_VIDEO_NOMINAL_RANGE, MFNominalRange_Unknown) == MFNominalRange_0_255;
    m_pictures = p;
    return S_OK;
}

HRESULT WindowsDecoder::readAhead(Stream& stream, DWORD index) {
    while (!stream.waiting && !stream.over) {
        DWORD flags = 0;
        LONGLONG time = 0;
        ComPtr<IMFSample> data;
        const HRESULT hr = m_reader->ReadSample(index, 0, nullptr, &flags, &time, &data);
        if (FAILED(hr)) return hr;
        if (flags & static_cast<DWORD>(MF_SOURCE_READERF_ERROR)) return E_FAIL;
        if (index == videoStream && (flags & static_cast<DWORD>(MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED)))
            if (const HRESULT changed = readPictureType(); FAILED(changed)) return changed;
        if (data) stream.waiting = Sample{.time = static_cast<double>(time) / ticksPerSecond, .data = std::move(data)};
        if (flags & static_cast<DWORD>(MF_SOURCE_READERF_ENDOFSTREAM)) stream.over = true;
        // Neither: a gap in the stream, which the next sample's time tells as well.
    }
    return S_OK;
}

std::expected<MediaItem, std::string> WindowsDecoder::next() {
    if (cancelled()) return std::unexpected{std::string{"cancelled"}};
    HRESULT hr = readAhead(m_video, videoStream);
    if (SUCCEEDED(hr)) hr = readAhead(m_audio, audioStream);
    if (FAILED(hr)) return std::unexpected{because("it broke off", hr)};
    if (!m_video.waiting && !m_audio.waiting) return MediaEnd{};
    const bool video = m_video.waiting && (!m_audio.waiting || m_video.waiting->time < m_audio.waiting->time);
    const Sample sample = *std::exchange((video ? m_video : m_audio).waiting, std::nullopt);
    return video ? picture(sample) : sound(sample);
}

std::expected<MediaItem, std::string> WindowsDecoder::picture(const Sample& sample) {
    ComPtr<IMFMediaBuffer> buffer;
    DWORD count = 0;
    HRESULT hr = sample.data->GetBufferCount(&count);
    if (SUCCEEDED(hr))
        hr = count == 1 ? sample.data->GetBufferByIndex(0, &buffer) : sample.data->ConvertToContiguousBuffer(&buffer);
    if (FAILED(hr)) return std::unexpected{because("a picture of the video can't be read", hr)};
    const PictureType& p = m_pictures;
    auto locked = std::make_shared<LockedPicture>(std::move(buffer), p.stride);
    if (!locked->data()) return std::unexpected{std::string{"a picture of the video can't be read"}};
    const std::ptrdiff_t stride = locked->stride();
    const std::uint8_t* const luma = locked->data();
    const std::uint8_t* const chroma = luma + stride * p.codedHeight;
    return Frame{.time = sample.time,
                 .width = p.width,
                 .height = p.height,
                 .layout = PixelLayout::Nv12,
                 .planes = {{{.data = luma + stride * p.top + p.left, .stride = stride},
                             {.data = chroma + stride * (p.top / 2) + p.left, .stride = stride}}},
                 .color = p.color,
                 .rotation = m_rotation,
                 .keepAlive = std::move(locked)};
}

std::expected<MediaItem, std::string> WindowsDecoder::sound(const Sample& sample) {
    ComPtr<IMFMediaBuffer> buffer;
    HRESULT hr = sample.data->ConvertToContiguousBuffer(&buffer);
    BYTE* data = nullptr;
    DWORD size = 0;
    if (SUCCEEDED(hr)) hr = buffer->Lock(&data, nullptr, &size);
    if (FAILED(hr)) return std::unexpected{because("its sound can't be read", hr)};
    SoundChunk chunk{.time = sample.time};
    chunk.samples.resize(size / sizeof(float));
    std::memcpy(chunk.samples.data(), data, chunk.samples.size() * sizeof(float));
    buffer->Unlock();
    return chunk;
}

bool WindowsDecoder::seek(double seconds) {
    if (cancelled()) return false;
    PROPVARIANT to;
    PropVariantInit(&to);
    to.vt = VT_I8;
    to.hVal.QuadPart = std::llround(seconds * ticksPerSecond);
    if (FAILED(m_reader->SetCurrentPosition(noGuid, to))) return false;
    m_video = {.over = m_video.dropped, .dropped = m_video.dropped};
    m_audio = {.over = m_audio.dropped, .dropped = m_audio.dropped};
    return true;
}

} // namespace

std::expected<std::unique_ptr<Decoder>, std::string> platformDecoder() {
    if (!mediaFoundation().complete())
        return std::unexpected{std::string{"video isn't supported here: this Windows has no Media Foundation (an N "
                                           "edition needs the Media Feature Pack)"}};
    return std::make_unique<WindowsDecoder>();
}

} // namespace imlui::video
