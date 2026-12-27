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
// installs the Media Feature Pack, and an app with videos must start there. d3d11.dll is loaded the same way.
//
// The GPU decodes where it can: the reader gets a Direct3D 11 device (GpuDevice, one for all open videos, apart from
// the renderer's) and has the system's decoders use it. Their pictures are textures of the decoder's, copied to memory
// through a staging texture kept for the next ones (GpuPicture). IMF2DBuffer::Lock2D would do as well, but makes a
// staging texture for each picture: 600 of 1920x1080 took 3.2 s so and 0.45 s this way (RTX 5070 Ti).
//
// Software is the fallback, by itself (leaveGpu()): a new reader without the device on the same media source, sent to
// where the pictures and the sound given so far end. Three things don't show as an error of the reader's:
// - a decoder that takes the device and then decodes in software (VP9 smaller than the GPU takes): its pictures are
//   textures, but no decoder's, and would go to the GPU and back for nothing;
// - a device that is lost: the reader goes on with pictures nobody drew, leaves some out and ends early, so the device
//   is asked after each one (seen on Windows 11 26300);
// - Windows' own driver without a GPU (WARP): told by its adapter's flag.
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
//
// Not all can be cut short: a decoder that is made, or a new reader's first read, which takes the error only late. So
// cancel() is looked for before each such step (goesOn()), and only the one under way is waited for: that read some 10
// to 40 ms, 5 s with every core of the PC taken, nearly all of it waiting for Media Foundation's threads.
module;

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <d3d11_4.h>
#include <dxgi1_2.h>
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
    // For the GPU alone.
    decltype(&::MFCreateAttributes) createAttributes = nullptr;
    decltype(&::MFCreateDXGIDeviceManager) createDeviceManager = nullptr;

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
        find(platform, "MFCreateAttributes", mf.createAttributes);
        find(platform, "MFCreateDXGIDeviceManager", mf.createDeviceManager);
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

std::string narrow(std::wstring_view text) {
    const int size = static_cast<int>(text.size());
    const int length = WideCharToMultiByte(CP_UTF8, 0, text.data(), size, nullptr, 0, nullptr, nullptr);
    std::string out(static_cast<std::size_t>(std::max(0, length)), '\0');
    if (length > 0) WideCharToMultiByte(CP_UTF8, 0, text.data(), size, out.data(), length, nullptr, nullptr);
    return out;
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
    if (SUCCEEDED(reader.GetPresentationAttribute(stream, key, &value)) && value.vt == VT_LPWSTR && value.pwszVal)
        text = narrow(value.pwszVal);
    PropVariantClear(&value);
    return text;
}

template <class Interface>
ComPtr<Interface> as(IUnknown* object, REFIID iid) {
    ComPtr<Interface> out;
    if (object) object->QueryInterface(iid, reinterpret_cast<void**>(out.GetAddressOf()));
    return out;
}

/// The GPU's decoders, through a Direct3D 11 device of the videos' own. Any thread: the device and its context are
/// locked by Direct3D itself, as Media Foundation uses them on threads of its own.
struct GpuDevice {
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    ComPtr<IMFDXGIDeviceManager> manager; ///< what a reader takes it by
    std::string name;

    [[nodiscard]] HRESULT lost() const { return device->GetDeviceRemovedReason(); }
};

HRESULT createGpuDevice(ComPtr<ID3D11Device>& device) {
    static const auto create = [] {
        decltype(&::D3D11CreateDevice) found = nullptr;
        find(LoadLibraryExW(L"d3d11.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32), "D3D11CreateDevice", found);
        return found;
    }();
    if (!create) return HRESULT_FROM_WIN32(ERROR_MOD_NOT_FOUND);
    return create(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, D3D11_CREATE_DEVICE_VIDEO_SUPPORT, nullptr, 0,
                  D3D11_SDK_VERSION, &device, nullptr, nullptr);
}

using MadeGpuDevice = std::expected<std::shared_ptr<GpuDevice>, std::string>;

/// The message says why no video can be decoded with `device`.
MadeGpuDevice videoDevice(ComPtr<ID3D11Device> device) {
    const auto dxgi = as<IDXGIDevice>(device.Get(), IID_IDXGIDevice);
    ComPtr<IDXGIAdapter> adapter;
    if (dxgi) dxgi->GetAdapter(&adapter);
    const auto described = as<IDXGIAdapter1>(adapter.Get(), IID_IDXGIAdapter1);
    DXGI_ADAPTER_DESC1 about{};
    if (!described || FAILED(described->GetDesc1(&about))) return std::unexpected{std::string{"an unknown GPU"}};
    if (about.Flags & static_cast<UINT>(DXGI_ADAPTER_FLAG_SOFTWARE)) return std::unexpected{std::string{"no GPU"}};
    const auto decoders = as<ID3D11VideoDevice>(device.Get(), IID_ID3D11VideoDevice);
    const auto shared = as<ID3D11Multithread>(device.Get(), IID_ID3D11Multithread);
    if (!decoders || !shared || decoders->GetVideoDecoderProfileCount() == 0)
        return std::unexpected{std::string{"the GPU has no video decoder"}};
    shared->SetMultithreadProtected(TRUE);

    auto made = std::make_shared<GpuDevice>();
    UINT token = 0;
    HRESULT hr = mediaFoundation().createDeviceManager(&token, &made->manager);
    if (SUCCEEDED(hr)) hr = made->manager->ResetDevice(device.Get(), token);
    if (FAILED(hr)) return std::unexpected{because("Media Foundation doesn't take the GPU", hr)};
    device->GetImmediateContext(&made->context);
    made->device = std::move(device);
    made->name = narrow(about.Description);
    return made;
}

/// The one of all videos that are open; made for the first (a few tenths of a second), gone with the last.
MadeGpuDevice sharedGpuDevice() {
    static std::mutex mutex;
    static std::weak_ptr<GpuDevice> open;
    const std::scoped_lock lock{mutex};
    if (auto there = open.lock(); there && SUCCEEDED(there->lost())) return there;
    ComPtr<ID3D11Device> device;
    if (const HRESULT hr = createGpuDevice(device); FAILED(hr))
        return std::unexpected{because("no GPU with a video decoder", hr)};
    auto made = videoDevice(std::move(device));
    if (made) open = *made;
    return made;
}

/// Textures the CPU reads the GPU's pictures from: as many as frames are held at once, used again.
struct StagingTextures {
    std::mutex mutex;
    D3D11_TEXTURE2D_DESC like{};
    std::vector<ComPtr<ID3D11Texture2D>> unused;
};

/// A picture of the GPU's copied to memory, mapped for as long as a Frame uses it. Frames are let go on any thread.
class GpuPicture {
public:
    GpuPicture(std::shared_ptr<GpuDevice> gpu, std::shared_ptr<StagingTextures> textures)
        : m_gpu{std::move(gpu)}, m_textures{std::move(textures)} {}
    ~GpuPicture() {
        if (!m_mapped.pData) return;
        m_gpu->context->Unmap(m_texture.Get(), 0);
        const std::scoped_lock lock{m_textures->mutex};
        if (sameKind(m_textures->like, m_kind)) m_textures->unused.push_back(std::move(m_texture));
    }
    GpuPicture(const GpuPicture&) = delete;
    GpuPicture& operator=(const GpuPicture&) = delete;
    GpuPicture(GpuPicture&&) = delete;
    GpuPicture& operator=(GpuPicture&&) = delete;

    /// Once. It waits until the GPU has decoded the picture.
    [[nodiscard]] HRESULT copy(IMFDXGIBuffer& from);

    [[nodiscard]] const std::uint8_t* data() const { return static_cast<const std::uint8_t*>(m_mapped.pData); }
    [[nodiscard]] std::ptrdiff_t stride() const { return static_cast<std::ptrdiff_t>(m_mapped.RowPitch); }
    [[nodiscard]] const D3D11_TEXTURE2D_DESC& kind() const { return m_kind; }

private:
    [[nodiscard]] static bool sameKind(const D3D11_TEXTURE2D_DESC& a, const D3D11_TEXTURE2D_DESC& b) {
        return a.Width == b.Width && a.Height == b.Height && a.Format == b.Format;
    }

    std::shared_ptr<GpuDevice> m_gpu;
    std::shared_ptr<StagingTextures> m_textures;
    ComPtr<ID3D11Texture2D> m_texture;
    D3D11_TEXTURE2D_DESC m_kind{};
    D3D11_MAPPED_SUBRESOURCE m_mapped{};
};

HRESULT GpuPicture::copy(IMFDXGIBuffer& from) {
    ComPtr<ID3D11Texture2D> decoded;
    UINT index = 0; // in an array of the decoder's
    HRESULT hr = from.GetResource(IID_ID3D11Texture2D, reinterpret_cast<void**>(decoded.GetAddressOf()));
    if (SUCCEEDED(hr)) hr = from.GetSubresourceIndex(&index);
    if (FAILED(hr)) return hr;
    decoded->GetDesc(&m_kind);
    if (m_kind.Format != DXGI_FORMAT_NV12 && m_kind.Format != DXGI_FORMAT_P010) return MF_E_INVALIDMEDIATYPE;
    m_kind.ArraySize = m_kind.MipLevels = 1;
    m_kind.BindFlags = m_kind.MiscFlags = 0;
    m_kind.Usage = D3D11_USAGE_STAGING;
    m_kind.CPUAccessFlags = static_cast<UINT>(D3D11_CPU_ACCESS_READ);
    {
        const std::scoped_lock lock{m_textures->mutex};
        if (!sameKind(m_textures->like, m_kind)) {
            m_textures->like = m_kind;
            m_textures->unused.clear();
        }
        if (!m_textures->unused.empty()) {
            m_texture = std::move(m_textures->unused.back());
            m_textures->unused.pop_back();
        }
    }
    if (!m_texture) hr = m_gpu->device->CreateTexture2D(&m_kind, nullptr, &m_texture);
    if (FAILED(hr)) return hr;
    m_gpu->context->CopySubresourceRegion(m_texture.Get(), 0, 0, 0, 0, decoded.Get(), index, nullptr);
    hr = m_gpu->context->Map(m_texture.Get(), 0, D3D11_MAP_READ, 0, &m_mapped);
    return SUCCEEDED(hr) ? m_gpu->lost() : hr;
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
    explicit WindowsDecoder(DecoderOptions options)
        : m_options{std::move(options)}, m_cancelEvent{CreateEventW(nullptr, TRUE, FALSE, nullptr)} {}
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
    bool seekable() const override;
    bool chooseSound(std::size_t track) override;
    double loadedUntil() override;
    void dropPictures() override {
        m_reader->SetStreamSelection(videoStream, FALSE);
        m_video = {.over = true, .dropped = true, .moved = m_video.moved};
        m_gpu.reset();
        m_decoding = Decoding::Unknown;
    }
    Decoding decoding() const override { return m_decoding; }
    void cancel() override;

private:
    static constexpr auto videoStream = static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM);
    static constexpr auto allStreams = static_cast<DWORD>(MF_SOURCE_READER_ALL_STREAMS);
    /// checkGpu(): decoded, but in software.
    static constexpr HRESULT notOnGpu = MF_E_TOPO_CODEC_NOT_FOUND;
    static constexpr auto wholeSource = static_cast<DWORD>(MF_SOURCE_READER_MEDIASOURCE);

    struct Sample {
        double time = 0;
        ComPtr<IMFSample> data;
        double before = 0; ///< seconds at its start to leave out, a sound's: before 0, or given already
    };
    /// One of the two streams: its next sample is read ahead, so the earlier of both can be given first.
    struct Stream {
        std::optional<Sample> waiting{};
        bool over = false;
        bool dropped = false; ///< for good: not there, or not wanted
        double moved = 0;     ///< seconds from Media Foundation's times to the video's
        /// Since the last seek: the last picture's time, or where the sound ends.
        double given = never;
        double after = never; ///< `given` when the GPU was left: what comes again up to there is left out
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
    /// Before each step that may take its time: false after cancel(), and it isn't taken.
    [[nodiscard]] bool goesOn() const {
        if (m_options.step) m_options.step();
        return !cancelled();
    }
    [[nodiscard]] std::expected<void, std::string> connect(const MediaSource& source);
    /// Waits for `task`, which was begun with `hr`; nullopt when cancel() ended that.
    [[nodiscard]] std::optional<HRESULT> wait(HRESULT hr, const Finished& task) const;
    /// `out` from `offset` of a URL's bytes; false also after cancel().
    [[nodiscard]] bool readUrl(IMFByteStream& stream, std::uint64_t offset, std::span<std::uint8_t> out) const;
    /// The reader and its streams, from the source's start; with the GPU when there is m_gpu.
    [[nodiscard]] std::expected<MediaInfo, std::string> prepare();
    [[nodiscard]] HRESULT createReader();
    /// m_gpu, or why there is none.
    void findGpu();
    /// The reader goes with it: prepare() makes the next, in software.
    void dropGpu(std::string why);
    /// Goes on in software after `error`, with what comes after the last item given. The message says why it can't.
    [[nodiscard]] std::expected<void, std::string> leaveGpu(const std::string& error);
    /// What a read of the pictures' stream says of the GPU, `sample` being the one that came, if any.
    [[nodiscard]] HRESULT checkGpu(IMFSample* sample, bool ended);
    /// Whether the GPU made this picture, and not a software decoder that puts its own on the GPU.
    [[nodiscard]] bool madeByGpu(IMFSample& sample) const;
    void foundDecoding(Decoding decoding);
    [[nodiscard]] HRESULT chooseVideo(IMFMediaType& native);
    /// Finds the tracks of sound.
    void listSounds(MediaInfo& info);
    [[nodiscard]] HRESULT chooseAudio(DWORD index);
    [[nodiscard]] HRESULT readPictureType();
    [[nodiscard]] HRESULT readAhead(Stream& stream, DWORD index);
    [[nodiscard]] HRESULT readSamples(Stream& stream, DWORD index);
    /// Puts a sample at its place in the video; false for one that is before its start.
    [[nodiscard]] bool place(const Stream& stream, Sample& sample) const;
    /// Has each stream start when the file's edit lists say, from its first sample on. Before the first next().
    void correctTimes(double duration);
    /// What the edit lists say of the sound that is chosen.
    [[nodiscard]] std::optional<double> soundStart() const;
    /// Whether a stream can start there, or the file is wrong.
    [[nodiscard]] static bool sensibleStart(double start, double duration);
    /// next(), with nothing done about a GPU that fails.
    [[nodiscard]] std::expected<MediaItem, std::string> read();
    [[nodiscard]] std::expected<MediaItem, std::string> picture(const Sample& sample);
    [[nodiscard]] std::expected<MediaItem, std::string> sound(const Sample& sample);

    DecoderOptions m_options;
    std::string m_name; ///< the source's
    HANDLE m_cancelEvent;
    std::mutex m_sourceMutex; ///< m_source for cancel(), and m_cancelled with it
    ComPtr<IMFMediaSource> m_source;
    bool m_cancelled = false;
    PTP_WORK m_canceller = nullptr;

    std::shared_ptr<GpuDevice> m_gpu; ///< nullptr: in software
    std::shared_ptr<StagingTextures> m_staging = std::make_shared<StagingTextures>();
    /// Of a read, until a seek: the reader isn't asked again, it may wait for ever then (seen with a decoder that
    /// failed at its first picture).
    HRESULT m_failure = S_OK;
    std::string m_whySoftware; ///< for the log
    Decoding m_decoding = Decoding::Unknown;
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
    double m_place = 0;            ///< the last seek's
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

bool hasPictures(IMFMediaSource& source) {
    ComPtr<IMFPresentationDescriptor> all;
    DWORD count = 0;
    if (FAILED(source.CreatePresentationDescriptor(&all)) || FAILED(all->GetStreamDescriptorCount(&count))) return true;
    for (DWORD i = 0; i < count; ++i) {
        BOOL selected = FALSE;
        ComPtr<IMFStreamDescriptor> stream;
        ComPtr<IMFMediaTypeHandler> types;
        GUID kind{};
        if (SUCCEEDED(all->GetStreamDescriptorByIndex(i, &selected, &stream)) &&
            SUCCEEDED(stream->GetMediaTypeHandler(&types)) && SUCCEEDED(types->GetMajorType(&kind)) &&
            kind == MFMediaType_Video)
            return true;
    }
    return false;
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
    }
    if (!goesOn()) return cancelled();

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

    m_name = source.name;
    if (hasPictures(*m_source.Get())) findGpu();
    auto info = prepare();
    if (!info && m_gpu && !cancelled()) {
        dropGpu(std::format("the GPU doesn't take it: {}", info.error()));
        info = prepare();
    }
    return info;
}

void WindowsDecoder::findGpu() {
    MadeGpuDevice made = std::unexpected{std::string{"no GPU"}};
    if (!m_options.gpu) {
        made = std::unexpected{std::string{"the GPU wasn't asked for"}};
    } else if (!mediaFoundation().createAttributes || !mediaFoundation().createDeviceManager) {
        made = std::unexpected{std::string{"this Windows has no decoders on the GPU"}};
    } else if (m_options.gpuDevice) {
        ComPtr<ID3D11Device> device;
        device.Attach(static_cast<ID3D11Device*>(m_options.gpuDevice()));
        if (device) made = videoDevice(std::move(device));
    } else {
        made = sharedGpuDevice();
    }
    if (made)
        m_gpu = std::move(*made);
    else
        m_whySoftware = std::move(made.error());
}

void WindowsDecoder::dropGpu(std::string why) {
    m_whySoftware = std::move(why);
    m_failure = S_OK;
    m_decoding = Decoding::Unknown;
    m_video.waiting.reset();
    m_audio.waiting.reset();
    m_reader.Reset(); // before the next one: a source has one reader at a time
    m_gpu.reset();
    m_staging = std::make_shared<StagingTextures>();
}

std::expected<void, std::string> WindowsDecoder::leaveGpu(const std::string& error) {
    const HRESULT lost = m_gpu->lost();
    const auto code = [](HRESULT hr) { return static_cast<unsigned long>(hr); };
    if (FAILED(lost))
        dropGpu(std::format("the GPU was lost (0x{:08X})", code(lost)));
    else if (m_failure == notOnGpu)
        dropGpu("the GPU has no decoder for it");
    else if (m_decoding == Decoding::Unknown)
        dropGpu(std::format("the GPU doesn't take it: {}", error));
    else
        dropGpu(std::format("the GPU's decoder failed: {}", error));

    const double picture = m_video.given;
    const double soundEnd = m_audio.given;
    const double asked = m_place;
    const std::size_t sound = m_sound;
    if (const auto info = prepare(); !info) {
        m_failure = E_FAIL; // for good: there may be no reader
        return std::unexpected{info.error()};
    }
    const bool otherSound = sound != m_sound && chooseSound(sound);
    if (picture == never && soundEnd == never && asked <= 0 && !otherSound) return {};
    double place = std::numeric_limits<double>::infinity();
    if (!m_video.dropped) place = std::min(place, picture == never ? asked : picture);
    if (!m_audio.dropped) place = std::min(place, soundEnd == never ? asked : soundEnd);
    (void)seek(place); // where the source can't: from its start, as `after` says what to leave out
    m_place = asked;
    m_video.given = m_video.after = picture;
    m_audio.given = soundEnd;
    m_audio.after = soundEnd == never ? picture : soundEnd; // in the order of the times
    return {};
}

HRESULT WindowsDecoder::createReader() {
    ComPtr<IMFAttributes> attributes;
    if (m_gpu) {
        HRESULT hr = mediaFoundation().createAttributes(&attributes, 3);
        if (SUCCEEDED(hr)) hr = attributes->SetUnknown(MF_SOURCE_READER_D3D_MANAGER, m_gpu->manager.Get());
        if (SUCCEEDED(hr)) hr = attributes->SetUINT32(MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS, TRUE);
        // For the reader that comes after it when the GPU fails.
        if (SUCCEEDED(hr)) hr = attributes->SetUINT32(MF_SOURCE_READER_DISCONNECT_MEDIASOURCE_ON_SHUTDOWN, TRUE);
        if (FAILED(hr)) return hr;
    }
    return mediaFoundation().createReader(m_source.Get(), attributes.Get(), &m_reader);
}

std::expected<MediaInfo, std::string> WindowsDecoder::prepare() {
    const std::string what = "can't play '" + m_name + "'";
    const auto cancelled = [] { return std::unexpected{std::string{"cancelled"}}; };
    if (!goesOn()) return cancelled();
    HRESULT hr = createReader();
    if (FAILED(hr)) return std::unexpected{because(what, hr)};
    if (!goesOn()) return cancelled(); // the reader before may have taken its event
    MediaInfo info;
    m_sounds.clear();
    m_sound = 0;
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
        info.planes = true;
    }
    info.hasAudio = !m_sounds.empty();
    if (info.hasAudio) {
        if (!goesOn()) return cancelled();
        hr = chooseAudio(m_sounds[info.soundTrack]);
        for (std::size_t i = 0; FAILED(hr) && i < m_sounds.size(); ++i)
            if (SUCCEEDED(chooseAudio(m_sounds[i]))) {
                info.soundTrack = i;
                hr = S_OK;
            }
        m_sound = info.soundTrack;
        if (FAILED(hr)) {
            if (this->cancelled()) return cancelled();
            if (!info.hasVideo) return std::unexpected{because(what + ", its sound", hr)};
            log::warn("video: {}", because("'" + m_name + "' plays without its sound", hr));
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
    if (this->cancelled()) return cancelled(); // the first pictures and sounds weren't read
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
    if (SUCCEEDED(m_failure)) m_failure = readSamples(stream, index);
    return m_failure;
}

HRESULT WindowsDecoder::readSamples(Stream& stream, DWORD index) {
    while (!stream.waiting && !stream.over) {
        if (!goesOn()) return E_ABORT;
        DWORD flags = 0;
        LONGLONG time = 0;
        ComPtr<IMFSample> data;
        const HRESULT hr = m_reader->ReadSample(index, 0, nullptr, &flags, &time, &data);
        if (FAILED(hr)) return hr;
        if (flags & static_cast<DWORD>(MF_SOURCE_READERF_ERROR)) return E_FAIL;
        if (index == videoStream && (flags & static_cast<DWORD>(MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED)))
            if (const HRESULT changed = readPictureType(); FAILED(changed)) return changed;
        const bool ended = (flags & static_cast<DWORD>(MF_SOURCE_READERF_ENDOFSTREAM)) != 0;
        if (index == videoStream && m_gpu) {
            if (const HRESULT gpu = checkGpu(data.Get(), ended); FAILED(gpu)) return gpu;
        } else if (index == videoStream && data) {
            foundDecoding(Decoding::Software);
        }
        if (data) {
            Sample sample{.time = static_cast<double>(time) / ticksPerSecond, .data = std::move(data)};
            m_readUntil = std::max(m_readUntil, sample.time);
            if (place(stream, sample)) stream.waiting = std::move(sample);
        }
        if (ended) stream.over = true;
        // Neither: a gap in the stream, which the next sample's time tells as well.
    }
    return S_OK;
}

HRESULT WindowsDecoder::checkGpu(IMFSample* sample, bool ended) {
    if (const HRESULT lost = m_gpu->lost(); FAILED(lost)) return lost;
    if (m_decoding == Decoding::Gpu || (!sample && !ended)) return S_OK;
    if (!sample || !madeByGpu(*sample)) return notOnGpu; // or the video ended without a picture
    foundDecoding(Decoding::Gpu);
    return S_OK;
}

bool WindowsDecoder::madeByGpu(IMFSample& sample) const {
    ComPtr<IMFMediaBuffer> buffer;
    ComPtr<ID3D11Texture2D> texture;
    if (SUCCEEDED(sample.GetBufferByIndex(0, &buffer)))
        if (const auto dxgi = as<IMFDXGIBuffer>(buffer.Get(), IID_IMFDXGIBuffer))
            dxgi->GetResource(IID_ID3D11Texture2D, reinterpret_cast<void**>(texture.GetAddressOf()));
    if (!texture) return false;
    D3D11_TEXTURE2D_DESC about{};
    texture->GetDesc(&about);
    if (about.BindFlags & static_cast<UINT>(D3D11_BIND_DECODER)) return true;
    // A GPU maker's own decoder may give another kind of texture.
    ComPtr<IMFTransform> transform;
    ComPtr<IMFAttributes> attributes;
    UINT32 length = 0;
    return SUCCEEDED(m_reader->GetServiceForStream(videoStream, noGuid, IID_IMFTransform,
                                                   reinterpret_cast<void**>(transform.GetAddressOf()))) &&
           SUCCEEDED(transform->GetAttributes(&attributes)) && attributes &&
           SUCCEEDED(attributes->GetStringLength(MFT_ENUM_HARDWARE_URL_Attribute, &length));
}

void WindowsDecoder::foundDecoding(Decoding decoding) {
    if (std::exchange(m_decoding, decoding) == decoding) return;
    if (decoding == Decoding::Gpu)
        log::info("video: '{}' is decoded on the GPU ({})", m_name, m_gpu->name);
    else
        log::info("video: '{}' is decoded in software: {}", m_name, m_whySoftware);
}

bool WindowsDecoder::place(const Stream& stream, Sample& sample) const {
    sample.time += stream.moved;
    if (&stream == &m_video && sample.time <= stream.after) return false;
    double from = stream.moved == 0 ? never : 0;
    if (&stream == &m_audio) from = std::max(from, stream.after);
    if (sample.time >= from) return true;
    double length = m_pictures.interval;
    LONGLONG ticks = 0;
    if (&stream == &m_audio && SUCCEEDED(sample.data->GetSampleDuration(&ticks)))
        length = static_cast<double>(ticks) / ticksPerSecond;
    constexpr double rounding = 0.001;
    if (sample.time + length <= from + rounding) return false;
    sample.before = from - std::exchange(sample.time, from);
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
    auto item = read();
    if (item || !m_gpu || cancelled()) return item;
    // Whatever it was: when it wasn't the GPU, software comes to the same.
    if (const auto left = leaveGpu(item.error()); !left) return std::unexpected{left.error()};
    return read();
}

std::expected<MediaItem, std::string> WindowsDecoder::read() {
    if (cancelled()) return std::unexpected{std::string{"cancelled"}};
    HRESULT hr = readAhead(m_video, videoStream);
    if (SUCCEEDED(hr) && !m_audio.over) hr = readAhead(m_audio, m_sounds[m_sound]);
    if (FAILED(hr)) return std::unexpected{because("it broke off", hr)};
    if (!m_video.waiting && !m_audio.waiting) return MediaEnd{};
    const bool video = m_video.waiting && (!m_audio.waiting || m_video.waiting->time < m_audio.waiting->time);
    Stream& stream = video ? m_video : m_audio;
    const Sample sample = *std::exchange(stream.waiting, std::nullopt);
    auto item = video ? picture(sample) : sound(sample);
    if (!item) return item;
    stream.given = sample.time;
    if (const auto* chunk = std::get_if<SoundChunk>(&*item))
        stream.given += static_cast<double>(chunk->samples.size()) / audio::mixChannels / audio::mixRate;
    return item;
}

std::expected<MediaItem, std::string> WindowsDecoder::picture(const Sample& sample) {
    ComPtr<IMFMediaBuffer> buffer;
    DWORD count = 0;
    HRESULT hr = sample.data->GetBufferCount(&count);
    if (SUCCEEDED(hr))
        hr = count == 1 ? sample.data->GetBufferByIndex(0, &buffer) : sample.data->ConvertToContiguousBuffer(&buffer);
    if (FAILED(hr)) return std::unexpected{because("a picture of the video can't be read", hr)};
    const PictureType& p = m_pictures;
    const auto frame = [&](const std::uint8_t* luma, std::ptrdiff_t stride, int rows, std::shared_ptr<void> memory) {
        const std::uint8_t* const chroma = luma + stride * rows;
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
                     .keepAlive = std::move(memory)};
    };
    if (m_gpu) {
        const auto dxgi = as<IMFDXGIBuffer>(buffer.Get(), IID_IMFDXGIBuffer);
        auto copied = std::make_shared<GpuPicture>(m_gpu, m_staging);
        hr = dxgi ? copied->copy(*dxgi.Get()) : E_NOINTERFACE;
        const D3D11_TEXTURE2D_DESC& kind = copied->kind();
        if (SUCCEEDED(hr) &&
            ((kind.Format == DXGI_FORMAT_P010) != p.deep || //
             std::cmp_less(kind.Width, p.left + p.width) || std::cmp_less(kind.Height, p.top + p.height)))
            hr = MF_E_INVALIDMEDIATYPE;
        if (FAILED(hr)) return std::unexpected{because("a picture of the video can't be read", hr)};
        const std::uint8_t* const data = copied->data();
        const std::ptrdiff_t stride = copied->stride();
        return frame(data, stride, static_cast<int>(kind.Height), std::move(copied));
    }
    auto locked = std::make_shared<LockedPicture>(std::move(buffer), p.stride);
    if (!locked->data()) return std::unexpected{std::string{"a picture of the video can't be read"}};
    const std::uint8_t* const data = locked->data();
    const std::ptrdiff_t stride = locked->stride();
    return frame(data, stride, p.codedHeight, std::move(locked));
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

bool WindowsDecoder::seekable() const {
    DWORD can = 0;
    return !m_source || FAILED(m_source->GetCharacteristics(&can)) || (can & MFMEDIASOURCE_CAN_SEEK) != 0;
}

bool WindowsDecoder::seek(double seconds) {
    if (cancelled() || !m_reader) return false;
    if (m_video.dropped && m_audio.dropped)
        return true; // a silent video whose pictures aren't wanted: the reader refuses
    PROPVARIANT to;
    PropVariantInit(&to);
    to.vt = VT_I8;
    // For both streams at or before it.
    const double moved =
        std::max(m_video.dropped ? m_audio.moved : m_video.moved, m_audio.dropped ? m_video.moved : m_audio.moved);
    // Held to what the file holds, by its own times: the reader refuses a place after its end, which the last ones of a
    // video whose pictures start later in the file would be.
    constexpr double beforeEnd = 0.001;
    double place = seconds - moved;
    if (m_duration > 0) place = std::min(place, m_duration - beforeEnd);
    to.hVal.QuadPart = std::llround(std::max(0.0, place) * ticksPerSecond);
    if (!seekable() || FAILED(m_reader->SetCurrentPosition(noGuid, to))) return false;
    for (Stream* stream : {&m_video, &m_audio}) {
        stream->waiting.reset();
        stream->over = stream->dropped;
        stream->given = stream->after = never;
    }
    m_readUntil = never;
    m_place = seconds;
    m_failure = S_OK;
    return true;
}

} // namespace

std::expected<std::unique_ptr<Decoder>, std::string> platformDecoder(DecoderOptions options) {
    if (!mediaFoundation().complete())
        return std::unexpected{std::string{"video isn't supported here: this Windows has no Media Foundation (an N "
                                           "edition needs the Media Feature Pack)"}};
    return std::make_unique<WindowsDecoder>(std::move(options));
}

} // namespace imlui::video
