// imlui.features.video.platform on Windows: Media Foundation's source reader, used synchronously on the player's decode
// thread. It finds the file's parser and the system's decoders, gives pictures as NV12, or P010 when they have 10 bits,
// and converts any sound to the mixer's format.
//
// It leaves out an MP4's edit lists: both streams start at the times their samples are stored with, a video with
// B-frames up to two pictures after its sound. imlui.features.video.mp4_edits reads when each is due, and where the
// first sample comes out at another time, the whole stream is moved (correctTimes()). A URL's bytes are asked for apart
// from its media source for that, as one connection, which also tells how much of them has come (loadedUntil()).
//
// It lists an MP4's sound tracks from the last to the first, a Matroska file's as they are, and selects one whatever
// the file's default is: an MP4's is read with its edit lists, of another file the first plays. Another track's samples
// come only after a seek.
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
import imlui.features.video.mp4_edits;
import imlui.log;

namespace imlui::video {

namespace {

using Microsoft::WRL::ComPtr;

/// Media Foundation's times are in 100 ns.
constexpr double ticksPerSecond = 1e7;
constexpr GUID noGuid{};
constexpr double never = -std::numeric_limits<double>::infinity();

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

/// A text Media Foundation has of a stream, "" when it has none.
std::string streamText(IMFSourceReader& reader, DWORD stream, const GUID& key) {
    std::string text;
    PROPVARIANT value;
    PropVariantInit(&value);
    if (SUCCEEDED(reader.GetPresentationAttribute(stream, key, &value)) && value.vt == VT_LPWSTR && value.pwszVal) {
        const std::wstring_view found{value.pwszVal};
        const int size = static_cast<int>(found.size());
        const int length = WideCharToMultiByte(CP_UTF8, 0, found.data(), size, nullptr, 0, nullptr, nullptr);
        text.resize(static_cast<std::size_t>(std::max(0, length)));
        if (length > 0) WideCharToMultiByte(CP_UTF8, 0, found.data(), size, text.data(), length, nullptr, nullptr);
    }
    PropVariantClear(&value);
    return text;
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

/// The end of something asynchronous. MF may call it after everyone stopped waiting.
class Finished : public Counted<IMFAsyncCallback> {
public:
    Finished() : m_done{CreateEventW(nullptr, TRUE, FALSE, nullptr)} {}
    ~Finished() override {
        if (m_done) CloseHandle(m_done);
    }
    Finished(const Finished&) = delete;
    Finished& operator=(const Finished&) = delete;
    Finished(Finished&&) = delete;
    Finished& operator=(Finished&&) = delete;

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
        m_result = finish(result);
        SetEvent(m_done);
        return S_OK;
    }

    [[nodiscard]] HANDLE done() const { return m_done; }
    /// After done().
    [[nodiscard]] HRESULT result() const { return m_result; }

protected:
    virtual HRESULT finish(IMFAsyncResult* result) = 0;

private:
    HANDLE m_done;
    HRESULT m_result = E_PENDING;
};

/// The end of an open: of a media source, which is shut down when nobody takes it, or of a URL's bytes.
class Opened final : public Finished {
public:
    Opened(ComPtr<IMFSourceResolver> resolver, bool fromBytes)
        : m_resolver{std::move(resolver)}, m_fromBytes{fromBytes} {}
    ~Opened() override {
        if (const auto source = take<IMFMediaSource>(IID_IMFMediaSource)) source->Shutdown();
    }
    Opened(const Opened&) = delete;
    Opened& operator=(const Opened&) = delete;
    Opened(Opened&&) = delete;
    Opened& operator=(Opened&&) = delete;

    /// What was opened, as `Interface`: after done(), nullptr when it is something else, or taken.
    template <class Interface>
    [[nodiscard]] ComPtr<Interface> take(REFIID iid) {
        ComPtr<Interface> taken;
        if (m_object && SUCCEEDED(m_object->QueryInterface(iid, reinterpret_cast<void**>(taken.GetAddressOf()))))
            m_object.Reset();
        return taken;
    }

protected:
    HRESULT finish(IMFAsyncResult* result) override {
        MF_OBJECT_TYPE type = MF_OBJECT_INVALID;
        return m_fromBytes ? m_resolver->EndCreateObjectFromByteStream(result, &type, &m_object)
                           : m_resolver->EndCreateObjectFromURL(result, &type, &m_object);
    }

private:
    ComPtr<IMFSourceResolver> m_resolver;
    bool m_fromBytes;
    ComPtr<IUnknown> m_object;
};

/// The end of a read from a URL, with the bytes: nobody may be waiting for them any more.
class ReadBytes final : public Finished {
public:
    ReadBytes(ComPtr<IMFByteStream> stream, std::size_t size) : m_stream{std::move(stream)}, m_bytes(size) {}

    [[nodiscard]] HRESULT begin() {
        return m_stream->BeginRead(m_bytes.data(), static_cast<ULONG>(m_bytes.size()), this, nullptr);
    }
    /// After done().
    [[nodiscard]] std::span<const std::uint8_t> bytes() const { return std::span{m_bytes}.first(m_count); }

protected:
    HRESULT finish(IMFAsyncResult* result) override {
        ULONG count = 0;
        const HRESULT hr = m_stream->EndRead(result, &count);
        m_count = std::min<std::size_t>(count, m_bytes.size());
        return hr;
    }

private:
    ComPtr<IMFByteStream> m_stream;
    std::vector<std::uint8_t> m_bytes;
    std::size_t m_count = 0;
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
    bool chooseSound(std::size_t track) override;
    double loadedUntil() override;
    void dropPictures() override {
        m_reader->SetStreamSelection(videoStream, FALSE);
        m_video = {.over = true, .dropped = true, .moved = m_video.moved};
    }
    void cancel() override;

private:
    static constexpr auto videoStream = static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM);
    static constexpr auto allStreams = static_cast<DWORD>(MF_SOURCE_READER_ALL_STREAMS);
    static constexpr auto wholeSource = static_cast<DWORD>(MF_SOURCE_READER_MEDIASOURCE);

    struct Sample {
        double time = 0;
        ComPtr<IMFSample> data;
        double before = 0; ///< seconds of it that are before 0: a sound's, left out
    };
    /// One of the two streams: its next sample is read ahead, so the earlier of both can be given first.
    struct Stream {
        std::optional<Sample> waiting{};
        bool over = false;
        bool dropped = false; ///< for good: not there, or not wanted
        double moved = 0;     ///< seconds from Media Foundation's times to the video's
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
        bool deep = false; ///< P010
        double interval = MediaInfo{}.frameInterval;
    };

    [[nodiscard]] bool cancelled() const { return WaitForSingleObject(m_cancelEvent, 0) == WAIT_OBJECT_0; }
    [[nodiscard]] std::expected<void, std::string> connect(const MediaSource& source);
    /// Waits for `task`, which was begun with `hr`; nullopt when cancel() ended that.
    [[nodiscard]] std::optional<HRESULT> wait(HRESULT hr, const Finished& task) const;
    /// `out` from `offset` of a URL's bytes; false also after cancel().
    [[nodiscard]] bool readUrl(IMFByteStream& stream, std::uint64_t offset, std::span<std::uint8_t> out) const;
    [[nodiscard]] HRESULT chooseVideo(IMFMediaType& native);
    /// Finds the tracks of sound.
    void listSounds(MediaInfo& info);
    [[nodiscard]] HRESULT chooseAudio(DWORD index);
    [[nodiscard]] HRESULT readPictureType();
    [[nodiscard]] HRESULT readAhead(Stream& stream, DWORD index);
    /// Puts a sample at its place in the video; false for one that is before its start.
    [[nodiscard]] bool place(const Stream& stream, Sample& sample) const;
    /// Has each stream start when the file's edit lists say, from its first sample on. Before the first next().
    void correctTimes(double duration);
    /// What the edit lists say of the sound that is chosen.
    [[nodiscard]] std::optional<double> soundStart() const;
    /// Whether a stream can start there, or the file is wrong.
    [[nodiscard]] static bool sensibleStart(double start, double duration);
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
    Mp4Starts m_starts;
    std::vector<DWORD> m_sounds; ///< the reader's numbers of MediaInfo::soundTracks
    std::size_t m_sound = 0;     ///< the one of them that is chosen
    double m_firstSound = 0;     ///< Media Foundation's time of the sound's first sample, as far as it was looked at
    double m_duration = 0;
    ComPtr<IMFByteStream> m_bytes; ///< a URL's
    double m_readUntil = never;    ///< the last sample's time, since the last seek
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

std::optional<HRESULT> WindowsDecoder::wait(HRESULT hr, const Finished& task) const {
    if (FAILED(hr)) return hr;
    const std::array<HANDLE, 2> events{task.done(), m_cancelEvent};
    if (WaitForMultipleObjects(static_cast<DWORD>(events.size()), events.data(), FALSE, INFINITE) != WAIT_OBJECT_0)
        return std::nullopt;
    return task.result();
}

bool WindowsDecoder::readUrl(IMFByteStream& stream, std::uint64_t offset, std::span<std::uint8_t> out) const {
    if (FAILED(stream.SetCurrentPosition(offset))) return false;
    while (!out.empty()) {
        ComPtr<ReadBytes> read;
        read.Attach(new ReadBytes{&stream, out.size()});
        const auto done = wait(read->begin(), *read.Get());
        if (!done || FAILED(*done) || read->bytes().empty()) return false;
        std::ranges::copy(read->bytes(), out.begin());
        out = out.subspan(read->bytes().size());
    }
    return true;
}

/// When a file's or a resource's streams are due.
Mp4Starts startsOf(const MediaSource& source) {
    if (source.kind == MediaSource::Kind::Memory)
        return mp4Starts(source.bytes.size(), [&](std::uint64_t offset, std::span<std::uint8_t> out) {
            if (offset > source.bytes.size() || out.size() > source.bytes.size() - offset) return false;
            std::memcpy(out.data(), source.bytes.data() + offset, out.size());
            return true;
        });
    std::error_code ec;
    const std::uintmax_t size = std::filesystem::file_size(source.path, ec);
    std::ifstream file{source.path, std::ios::binary};
    if (ec || !file) return {}; // the open says why
    return mp4Starts(size, [&](std::uint64_t offset, std::span<std::uint8_t> out) {
        file.seekg(static_cast<std::streamoff>(offset));
        file.read(reinterpret_cast<char*>(out.data()), std::ssize(out));
        return file.good();
    });
}

std::expected<void, std::string> WindowsDecoder::connect(const MediaSource& source) {
    const std::string what = "can't open '" + source.name + "'";
    const auto cancelled = [] { return std::unexpected{std::string{"cancelled"}}; };
    ComPtr<IMFSourceResolver> resolver;
    HRESULT hr = mediaFoundation().createSourceResolver(&resolver);
    if (FAILED(hr)) return std::unexpected{because(what, hr)};

    // The bytes decide what it is, not the name.
    constexpr DWORD anyName = static_cast<DWORD>(MF_RESOLUTION_READ) |
                              static_cast<DWORD>(MF_RESOLUTION_CONTENT_DOES_NOT_HAVE_TO_MATCH_EXTENSION_OR_MIME_TYPE);
    constexpr DWORD asSource = anyName | static_cast<DWORD>(MF_RESOLUTION_MEDIASOURCE);
    constexpr DWORD asBytes = anyName | static_cast<DWORD>(MF_RESOLUTION_BYTESTREAM);
    const std::wstring name = source.kind == MediaSource::Kind::File
                                  ? std::filesystem::path{source.path}.make_preferred().wstring()
                                  : wide(source.name);
    ComPtr<IUnknown> cancelCookie;
    // What was opened; nullptr with an error in `hr`, or after cancel().
    const auto finish = [&](const ComPtr<Opened>& opened) {
        const auto done = wait(hr, *opened.Get());
        if (!done) resolver->CancelObjectCreation(cancelCookie.Get());
        cancelCookie.Reset();
        hr = done.value_or(E_ABORT);
        return done.has_value();
    };
    const auto begin = [&](DWORD flags) {
        ComPtr<Opened> opened;
        opened.Attach(new Opened{resolver, false});
        hr = resolver->BeginCreateObjectFromURL(name.c_str(), flags, nullptr, &cancelCookie, opened.Get(), nullptr);
        return opened;
    };

    ComPtr<IMFByteStream> stream;
    if (source.kind == MediaSource::Kind::Memory) {
        ComPtr<BytesStream> bytes;
        bytes.Attach(new BytesStream{source.bytes, source.keepAlive});
        if (hr = mediaFoundation().createByteStream(bytes.Get(), &stream); FAILED(hr))
            return std::unexpected{because(what, hr)};
        m_starts = startsOf(source);
    } else if (source.kind == MediaSource::Kind::File) {
        m_starts = startsOf(source);
    } else {
        const ComPtr<Opened> opened = begin(asBytes);
        if (!finish(opened)) return cancelled();
        if (SUCCEEDED(hr)) stream = opened->take<IMFByteStream>(IID_IMFByteStream);
        // An address whose bytes nobody gives alone (a stream of another protocol) is opened whole, below.
        if (FAILED(hr) && hr != MF_E_UNSUPPORTED_SCHEME && hr != MF_E_UNSUPPORTED_BYTESTREAM_TYPE && hr != E_NOTIMPL)
            return std::unexpected{because(what, hr)};
        QWORD size = 0;
        if (stream && SUCCEEDED(stream->GetLength(&size)) && size > 0) {
            const auto read = [&](std::uint64_t offset, std::span<std::uint8_t> out) {
                return readUrl(*stream.Get(), offset, out);
            };
            m_starts = mp4Starts(size, read, Mp4Index::BeforeMedia);
            if (FAILED(stream->SetCurrentPosition(0))) stream.Reset();
            m_bytes = stream;
        }
        if (this->cancelled()) return cancelled();
    }

    ComPtr<Opened> opened;
    if (stream) {
        opened.Attach(new Opened{resolver, true});
        hr = resolver->BeginCreateObjectFromByteStream(stream.Get(), name.c_str(), asSource, nullptr, &cancelCookie,
                                                       opened.Get(), nullptr);
    } else {
        opened = begin(asSource);
    }
    if (!finish(opened)) return cancelled();
    ComPtr<IMFMediaSource> media;
    if (SUCCEEDED(hr)) media = opened->take<IMFMediaSource>(IID_IMFMediaSource);
    if (!media) return std::unexpected{because(what, FAILED(hr) ? hr : E_NOINTERFACE)};
    const std::scoped_lock lock{m_sourceMutex};
    m_source = std::move(media);
    if (m_cancelled) return cancelled();
    return {};
}

std::expected<MediaInfo, std::string> WindowsDecoder::open(const MediaSource& source) {
    HRESULT hr = ensureStarted();
    if (FAILED(hr)) return std::unexpected{because("video isn't supported here: Media Foundation doesn't start", hr)};
    if (auto connected = connect(source); !connected) return std::unexpected{std::move(connected.error())};

    const std::string what = "can't play '" + source.name + "'";
    hr = mediaFoundation().createReader(m_source.Get(), nullptr, &m_reader);
    if (FAILED(hr)) return std::unexpected{because(what, hr)};
    MediaInfo info;
    listSounds(info);
    if (hr = m_reader->SetStreamSelection(allStreams, FALSE); FAILED(hr)) return std::unexpected{because(what, hr)};

    ComPtr<IMFMediaType> native;
    info.hasVideo = SUCCEEDED(m_reader->GetNativeMediaType(videoStream, 0, &native));
    if (info.hasVideo) {
        if (hr = chooseVideo(*native.Get()); FAILED(hr)) return std::unexpected{because(what + ", its pictures", hr)};
        // How far the stored picture is to be turned clockwise, whatever the documentation says of it: checked against
        // what ffmpeg makes of the same file (turned.mp4 of the tests).
        switch (MFGetAttributeUINT32(native.Get(), MF_MT_VIDEO_ROTATION, MFVideoRotationFormat_0)) {
        case MFVideoRotationFormat_90: m_rotation = Rotation::Clockwise90; break;
        case MFVideoRotationFormat_180: m_rotation = Rotation::Clockwise180; break;
        case MFVideoRotationFormat_270: m_rotation = Rotation::Clockwise270; break;
        default: break;
        }
        UINT32 across = 0;
        UINT32 down = 0;
        (void)MFGetAttributeRatio(native.Get(), MF_MT_PIXEL_ASPECT_RATIO, &across, &down);
        std::tie(info.width, info.height) = displaySize(m_pictures.width, m_pictures.height, across, down);
        info.rotation = m_rotation;
        info.frameInterval = m_pictures.interval;
    }
    info.hasAudio = !m_sounds.empty();
    if (info.hasAudio) {
        hr = chooseAudio(m_sounds[info.soundTrack]);
        for (std::size_t i = 0; FAILED(hr) && i < m_sounds.size(); ++i)
            if (SUCCEEDED(chooseAudio(m_sounds[i]))) {
                info.soundTrack = i;
                hr = S_OK;
            }
        m_sound = info.soundTrack;
        if (FAILED(hr)) {
            if (!info.hasVideo) return std::unexpected{because(what + ", its sound", hr)};
            log::warn("video: {}", because("'" + source.name + "' plays without its sound", hr));
            info.hasAudio = false;
            info.soundTracks.clear();
            m_sounds.clear();
        }
    }
    if (!info.hasVideo && !info.hasAudio) return std::unexpected{what + ": nothing in it to play"};
    m_video = {.over = !info.hasVideo, .dropped = !info.hasVideo};
    m_audio = {.over = !info.hasAudio, .dropped = !info.hasAudio};

    PROPVARIANT duration;
    PropVariantInit(&duration);
    if (SUCCEEDED(m_reader->GetPresentationAttribute(wholeSource, MF_PD_DURATION, &duration)) && duration.vt == VT_UI8)
        info.duration = static_cast<double>(duration.uhVal.QuadPart) / ticksPerSecond;
    PropVariantClear(&duration);
    m_duration = info.duration;
    correctTimes(info.duration);
    return info;
}

void WindowsDecoder::listSounds(MediaInfo& info) {
    BOOL selected = FALSE;
    for (DWORD i = 0; SUCCEEDED(m_reader->GetStreamSelection(i, &selected)); ++i) {
        ComPtr<IMFMediaType> native;
        GUID kind{};
        if (FAILED(m_reader->GetNativeMediaType(i, 0, &native)) || FAILED(native->GetMajorType(&kind)) ||
            kind != MFMediaType_Audio)
            continue;
        m_sounds.push_back(i);
        info.soundTracks.push_back(
            {.language = streamText(*m_reader.Get(), i, MF_SD_LANGUAGE),
             .label = streamText(*m_reader.Get(), i, MF_SD_STREAM_NAME),
             .channels = static_cast<int>(MFGetAttributeUINT32(native.Get(), MF_MT_AUDIO_NUM_CHANNELS, 0))});
    }
    const std::string type = streamText(*m_reader.Get(), wholeSource, MF_PD_MIME_TYPE);
    if (type == "video/mp4" || type == "video/quicktime" || type == "audio/mp4") {
        std::ranges::reverse(m_sounds);
        std::ranges::reverse(info.soundTracks);
    }
    if (m_starts.sounds.size() == m_sounds.size()) info.soundTrack = m_starts.defaultSound.value_or(0);
}

/// The layouts to ask a decoder for, the first it takes; none for pictures it takes and then fails at. The reader
/// converts neither of the two.
std::vector<GUID> pictureLayouts(IMFMediaType& stored) {
    GUID codec{};
    if (FAILED(stored.GetGUID(MF_MT_SUBTYPE, &codec))) return {};
    const UINT32 profile = MFGetAttributeUINT32(&stored, MF_MT_VIDEO_PROFILE, 0);
    bool deep = false;
    if (codec == MFVideoFormat_H264) { // 10 bits, 4:2:2, 4:4:4
        constexpr std::array<UINT32, 4> notTaken{110, 122, 144, 244};
        if (std::ranges::contains(notTaken, profile)) return {};
    } else if (codec == MFVideoFormat_AV1) {
        deep = true; // asked for NV12 it makes 8 bits of 10; for 8 it goes over to NV12 by itself
    } else if (codec == MFVideoFormat_HEVC) {
        constexpr UINT32 main10 = 2;
        deep = profile == main10;
    }
    // VP9's goes over to P010 by itself, and never answers when it was asked for that with 8 bits.
    if (deep) return {MFVideoFormat_P010, MFVideoFormat_NV12};
    return {MFVideoFormat_NV12, MFVideoFormat_P010};
}

HRESULT WindowsDecoder::chooseVideo(IMFMediaType& native) {
    ComPtr<IMFMediaType> wanted;
    HRESULT hr = mediaFoundation().createMediaType(&wanted);
    if (SUCCEEDED(hr)) hr = wanted->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
    if (FAILED(hr)) return hr;
    hr = MF_E_TOPO_CODEC_NOT_FOUND;
    for (const GUID& layout : pictureLayouts(native)) {
        hr = wanted->SetGUID(MF_MT_SUBTYPE, layout);
        if (SUCCEEDED(hr)) hr = m_reader->SetCurrentMediaType(videoStream, nullptr, wanted.Get());
        if (SUCCEEDED(hr)) break;
    }
    if (SUCCEEDED(hr)) hr = m_reader->SetStreamSelection(videoStream, TRUE);
    return SUCCEEDED(hr) ? readPictureType() : hr;
}

HRESULT WindowsDecoder::chooseAudio(DWORD index) {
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
    if (SUCCEEDED(hr)) hr = m_reader->SetCurrentMediaType(index, nullptr, wanted.Get());
    if (SUCCEEDED(hr)) hr = m_reader->SetStreamSelection(index, TRUE);
    return hr;
}

bool WindowsDecoder::chooseSound(std::size_t track) {
    if (track >= m_sounds.size() || FAILED(chooseAudio(m_sounds[track]))) return false;
    if (track == m_sound) return true;
    m_reader->SetStreamSelection(m_sounds[m_sound], FALSE);
    m_sound = track;
    m_audio = {};
    // The first samples of a file's sounds have the same time, unlike their places in the video.
    if (const auto start = soundStart(); start && sensibleStart(*start, m_duration))
        m_audio.moved = *start - m_firstSound;
    return true;
}

double WindowsDecoder::loadedUntil() {
    constexpr double all = std::numeric_limits<double>::infinity();
    if (!m_bytes || (m_video.over && m_audio.over)) return all;
    // What has come of the bytes from where they are read on, as a part of the whole.
    QWORD size = 0;
    QWORD at = 0;
    ComPtr<IMFByteStreamCacheControl2> cache;
    if (m_readUntil == never || m_duration <= 0 || FAILED(m_bytes->GetLength(&size)) || size == 0 ||
        FAILED(m_bytes->GetCurrentPosition(&at)) ||
        FAILED(m_bytes->QueryInterface(IID_IMFByteStreamCacheControl2, reinterpret_cast<void**>(cache.GetAddressOf()))))
        return m_readUntil;
    if (at >= size) return all;
    DWORD count = 0;
    MF_BYTE_STREAM_CACHE_RANGE* ranges = nullptr;
    if (FAILED(cache->GetByteRanges(&count, &ranges))) return m_readUntil;
    QWORD end = at;
    for (const MF_BYTE_STREAM_CACHE_RANGE& range : std::span{ranges, count})
        if (range.qwStartOffset <= at && range.qwEndOffset > at) end = range.qwEndOffset;
    CoTaskMemFree(ranges);
    if (end >= size) return all;
    return m_readUntil + static_cast<double>(end - at) / static_cast<double>(size) * m_duration;
}

ColorSpec colorOf(IMFMediaType& type, int height) {
    const auto number = [&](const GUID& key) { return MFGetAttributeUINT32(&type, key, 0); };
    ColorSpec color;
    switch (number(MF_MT_YUV_MATRIX)) {
    case MFVideoTransferMatrix_Unknown:
        if (number(MF_MT_VIDEO_PRIMARIES) == MFVideoPrimaries_BT2020) // VP9 says no more
            color.matrix = ColorMatrix::Bt2020;
        else
            color.matrix = height >= 720 ? ColorMatrix::Bt709 : ColorMatrix::Bt601;
        break;
    case MFVideoTransferMatrix_BT601: color.matrix = ColorMatrix::Bt601; break;
    case MFVideoTransferMatrix_BT2020_10:
    case MFVideoTransferMatrix_BT2020_12: color.matrix = ColorMatrix::Bt2020; break;
    default: color.matrix = ColorMatrix::Bt709; break;
    }
    switch (number(MF_MT_TRANSFER_FUNCTION)) {
    case MFVideoTransFunc_2084: color.transfer = Transfer::Pq; break;
    case MFVideoTransFunc_HLG: color.transfer = Transfer::Hlg; break;
    default: break;
    }
    color.fullRange = number(MF_MT_VIDEO_NOMINAL_RANGE) == MFNominalRange_0_255;
    color.peak = hdrPeak(number(MF_MT_MAX_LUMINANCE_LEVEL), number(MF_MT_MAX_MASTERING_LUMINANCE));
    return color;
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
    GUID layout{};
    if (hr = type->GetGUID(MF_MT_SUBTYPE, &layout); FAILED(hr)) return hr;
    p.deep = layout == MFVideoFormat_P010;
    p.stride = static_cast<LONG>(MFGetAttributeUINT32(type.Get(), MF_MT_DEFAULT_STRIDE, p.deep ? width * 2 : width));

    // The part that is picture: 1080 rows come in 1088.
    MFVideoArea area{};
    if (SUCCEEDED(
            type->GetBlob(MF_MT_MINIMUM_DISPLAY_APERTURE, reinterpret_cast<UINT8*>(&area), sizeof(area), nullptr))) {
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

    p.color = colorOf(*type.Get(), p.height);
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
        if (data) {
            Sample sample{.time = static_cast<double>(time) / ticksPerSecond, .data = std::move(data)};
            m_readUntil = std::max(m_readUntil, sample.time);
            if (place(stream, sample)) stream.waiting = std::move(sample);
        }
        if (flags & static_cast<DWORD>(MF_SOURCE_READERF_ENDOFSTREAM)) stream.over = true;
        // Neither: a gap in the stream, which the next sample's time tells as well.
    }
    return S_OK;
}

bool WindowsDecoder::place(const Stream& stream, Sample& sample) const {
    sample.time += stream.moved;
    if (sample.time >= 0 || stream.moved == 0) return true;
    double length = m_pictures.interval;
    LONGLONG ticks = 0;
    if (&stream == &m_audio && SUCCEEDED(sample.data->GetSampleDuration(&ticks)))
        length = static_cast<double>(ticks) / ticksPerSecond;
    constexpr double rounding = 0.001;
    if (sample.time + length <= rounding) return false;
    sample.before = -std::exchange(sample.time, 0);
    return true;
}

std::optional<double> WindowsDecoder::soundStart() const {
    // The file's list has one that Media Foundation left out: which, nobody says.
    return m_starts.sounds.size() == m_sounds.size() && m_sound < m_sounds.size() ? m_starts.sounds[m_sound]
                                                                                  : std::nullopt;
}

bool WindowsDecoder::sensibleStart(double start, double duration) {
    constexpr double longestBefore = 60; // a cut's: back to its key frame
    return start <= duration && start >= -longestBefore;
}

void WindowsDecoder::correctTimes(double duration) {
    const std::array<std::tuple<Stream*, DWORD, std::optional<double>>, 2> streams{
        {{&m_video, videoStream, m_starts.video},
         {&m_audio, m_sounds.empty() ? DWORD{0} : m_sounds[m_sound], soundStart()}}};
    for (const auto& [stream, index, start] : streams) {
        if (!start || stream->dropped || !sensibleStart(*start, duration)) continue;
        if (FAILED(readAhead(*stream, index)) || !stream->waiting) continue; // next() says why
        if (stream == &m_audio) m_firstSound = stream->waiting->time;
        const double moved = *start - stream->waiting->time;
        constexpr double exact = 0.0005;
        if (std::abs(moved) < exact) continue;
        stream->moved = moved;
        if (!place(*stream, *stream->waiting)) stream->waiting.reset();
    }
}

std::expected<MediaItem, std::string> WindowsDecoder::next() {
    if (cancelled()) return std::unexpected{std::string{"cancelled"}};
    HRESULT hr = readAhead(m_video, videoStream);
    if (SUCCEEDED(hr) && !m_audio.over) hr = readAhead(m_audio, m_sounds[m_sound]);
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
    const std::ptrdiff_t left = p.deep ? p.left * 2 : p.left;
    return Frame{.time = sample.time,
                 .width = p.width,
                 .height = p.height,
                 .layout = PixelLayout::Nv12,
                 .bits = p.deep ? 16 : 8, // the high 10 of them
                 .planes = {{{.data = luma + stride * p.top + left, .stride = stride},
                             {.data = chroma + stride * (p.top / 2) + left, .stride = stride}}},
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
    constexpr auto channels = static_cast<std::size_t>(audio::mixChannels);
    const std::size_t count = size / sizeof(float);
    const std::size_t before =
        std::min(count, static_cast<std::size_t>(std::lround(sample.before * audio::mixRate)) * channels);
    chunk.samples.resize(count - before);
    std::memcpy(chunk.samples.data(), data + before * sizeof(float), chunk.samples.size() * sizeof(float));
    buffer->Unlock();
    return chunk;
}

bool WindowsDecoder::seek(double seconds) {
    if (cancelled()) return false;
    if (m_video.dropped && m_audio.dropped)
        return true; // a silent video whose pictures aren't wanted: the reader refuses
    PROPVARIANT to;
    PropVariantInit(&to);
    to.vt = VT_I8;
    // For both streams at or before it.
    const double moved =
        std::max(m_video.dropped ? m_audio.moved : m_video.moved, m_audio.dropped ? m_video.moved : m_audio.moved);
    to.hVal.QuadPart = std::llround(std::max(0.0, seconds - moved) * ticksPerSecond);
    if (FAILED(m_reader->SetCurrentPosition(noGuid, to))) return false;
    for (Stream* stream : {&m_video, &m_audio}) {
        stream->waiting.reset();
        stream->over = stream->dropped;
    }
    m_readUntil = never;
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
