// imlui.features.recording.platform_encoder on Windows: Media Foundation's sink writer, which has the system's H.264
// and AAC encoders and its MP4 file. It takes pictures as NV12 from memory; sound as 16 bits.
//
// The GPU's encoder where the system has one (MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS: Media Foundation chooses among
// those of the drivers), Windows' own in software where it has none or none that takes the size.
//
// The writer keeps its own queue, and holds a call up when its encoder is behind: that is what the recorder goes by
// (imlui.features.recording.recorder). It also holds one up when a stream is far ahead of the other, which the recorder
// doesn't let happen.
//
// After an encoder's error the writer refuses everything, its Finalize() too, but its file isn't touched by that: the
// media sink behind it is asked to finish by itself, and has what was encoded until then (rescue()).
module;

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <codecapi.h>
#include <mfapi.h>
#include <mferror.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <wrl/client.h> // Microsoft::WRL::ComPtr only

module imlui.features.recording.platform_encoder;

import std;

import imlui.features.audio.mix_format;
import imlui.features.recording.encoder;
import imlui.features.video.frame;
import imlui.features.video.windows_media;
import imlui.log;

namespace imlui::recording {

namespace {

using Microsoft::WRL::ComPtr;

/// Media Foundation's times are in 100 ns.
constexpr double encoderTicks = 1e7;
/// A key frame this often (seconds): what a seek in the file goes to.
constexpr double keyFrameEvery = 2;
constexpr UINT32 bitsOfSample = 16;
/// A file that isn't closed after this long is given up.
constexpr std::chrono::seconds closedAfter{8};
/// CODECAPI_AVEncMPVDefaultBPictureCount, which its header has only as a __uuidof.
constexpr GUID betweenPictures{0x8d390aac, 0xdc5c, 0x4200, {0xb5, 0x7f, 0x81, 0x4d, 0x04, 0xba, 0xba, 0xb2}};

struct WriterFunctions {
    decltype(&::MFCreateAttributes) createAttributes = nullptr;
    decltype(&::MFCreateMediaType) createMediaType = nullptr;
    decltype(&::MFCreateSample) createSample = nullptr;
    decltype(&::MFCreateMemoryBuffer) createBuffer = nullptr;
    decltype(&::MFCreateSinkWriterFromURL) createWriter = nullptr;

    [[nodiscard]] bool complete() const {
        return createAttributes && createMediaType && createSample && createBuffer && createWriter;
    }
};

const WriterFunctions& writerFunctions() {
    static const WriterFunctions found = [] {
        WriterFunctions f;
        video::findMediaFunction("MFCreateAttributes", f.createAttributes);
        video::findMediaFunction("MFCreateMediaType", f.createMediaType);
        video::findMediaFunction("MFCreateSample", f.createSample);
        video::findMediaFunction("MFCreateMemoryBuffer", f.createBuffer);
        video::findMediaFunction("MFCreateSinkWriterFromURL", f.createWriter);
        return f;
    }();
    return found;
}

std::unexpected<std::string> cannot(std::string_view what, HRESULT hr) {
    switch (hr) {
    case MF_E_TOPO_CODEC_NOT_FOUND: return std::unexpected{std::format("{}: Windows has no encoder for it", what)};
    case MF_E_INVALIDMEDIATYPE: return std::unexpected{std::format("{}: no encoder takes its size", what)};
    case MF_E_SINK_NO_SAMPLES_PROCESSED: return std::unexpected{std::format("{}: nothing is in it yet", what)};
    default: break;
    }
    if (hr == HRESULT_FROM_WIN32(ERROR_DISK_FULL) || hr == HRESULT_FROM_WIN32(ERROR_HANDLE_DISK_FULL) ||
        hr == STG_E_MEDIUMFULL)
        return std::unexpected{std::format("{}: the disk is full", what)};
    if (hr == HRESULT_FROM_WIN32(ERROR_PATH_NOT_FOUND)) return std::unexpected{std::format("{}: no such folder", what)};
    if (hr == E_ACCESSDENIED) return std::unexpected{std::format("{}: it isn't allowed there", what)};
    return std::unexpected{std::format("{} (0x{:08X})", what, static_cast<unsigned long>(hr))};
}

/// Sets a list of attributes and keeps the first failure.
class Attributes {
public:
    explicit Attributes(IMFAttributes* to) : m_to{to} {}
    Attributes& number(const GUID& key, UINT32 value) { return keep(m_to->SetUINT32(key, value)); }
    Attributes& pair(const GUID& key, UINT32 high, UINT32 low) {
        return keep(m_to->SetUINT64(key, UINT64{high} << 32U | low));
    }
    Attributes& guid(const GUID& key, const GUID& value) { return keep(m_to->SetGUID(key, value)); }
    [[nodiscard]] HRESULT result() const { return m_result; }

private:
    Attributes& keep(HRESULT hr) {
        if (SUCCEEDED(m_result)) m_result = hr;
        return *this;
    }
    IMFAttributes* m_to;
    HRESULT m_result = S_OK;
};

UINT32 rotationOf(video::Rotation rotation) {
    switch (rotation) {
    case video::Rotation::None: break;
    case video::Rotation::Clockwise90: return MFVideoRotationFormat_90;
    case video::Rotation::Clockwise180: return MFVideoRotationFormat_180;
    case video::Rotation::Clockwise270: return MFVideoRotationFormat_270;
    }
    return MFVideoRotationFormat_0;
}

/// Hears that a file is closed, on a thread of Media Foundation's.
class FileClosed final : public IMFAsyncCallback {
public:
    STDMETHODIMP QueryInterface(REFIID id, void** out) override {
        if (!out) return E_POINTER;
        *out = id == IID_IUnknown || id == IID_IMFAsyncCallback ? this : nullptr;
        if (!*out) return E_NOINTERFACE;
        AddRef();
        return S_OK;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return ++m_references; }
    STDMETHODIMP_(ULONG) Release() override {
        const ULONG left = --m_references;
        if (left == 0) delete this;
        return left;
    }
    STDMETHODIMP GetParameters(DWORD*, DWORD*) override { return E_NOTIMPL; }
    STDMETHODIMP Invoke(IMFAsyncResult* result) override {
        m_result = result;
        m_closed.release();
        return S_OK;
    }
    /// Null: it isn't after `most`.
    [[nodiscard]] IMFAsyncResult* wait(std::chrono::seconds most) {
        return m_closed.try_acquire_for(most) ? m_result.Get() : nullptr;
    }

private:
    ~FileClosed() = default;
    std::atomic<ULONG> m_references = 1;
    std::binary_semaphore m_closed{0};
    ComPtr<IMFAsyncResult> m_result;
};

class WindowsEncoder final : public Encoder {
public:
    explicit WindowsEncoder(PlatformEncoderOptions options) : m_options{options} {}

    std::expected<void, std::string> open(const EncoderPlan& plan) override;
    std::expected<void, std::string> picture(const video::Frame& picture) override;
    std::expected<void, std::string> sound(std::span<const std::int16_t> samples) override;
    std::expected<void, std::string> finish(double duration) override;
    std::expected<void, std::string> rescue() override;
    [[nodiscard]] bool onGpu() const override { return m_onGpu; }

private:
    [[nodiscard]] HRESULT openWith(bool gpu);
    [[nodiscard]] HRESULT addVideo();
    [[nodiscard]] HRESULT addSound();
    /// What makes the pictures; null: it isn't said.
    [[nodiscard]] ComPtr<IMFTransform> pictureEncoder();
    /// Its name, for the log; sets m_onGpu.
    [[nodiscard]] std::string encoderName();
    /// A sample with `bytes` that `fill` writes.
    template <class Fill>
    [[nodiscard]] HRESULT write(DWORD stream, std::size_t bytes, double time, double duration, Fill fill);
    [[nodiscard]] HRESULT writePicture(double until);

    PlatformEncoderOptions m_options;
    EncoderPlan m_plan;
    ComPtr<IMFSinkWriter> m_writer;
    ComPtr<IMFFinalizableMediaSink> m_file; ///< the writer's, for rescue()
    DWORD m_video = 0;
    DWORD m_sound = 0;
    std::int64_t m_soundFrames = 0;
    /// The last picture, whose duration the next one tells.
    std::vector<std::uint8_t> m_picture;
    double m_pictureTime = 0;
    int m_pictures = 0;
    bool m_onGpu = false;
};

HRESULT WindowsEncoder::addVideo() {
    const auto width = static_cast<UINT32>(m_plan.width);
    const auto height = static_cast<UINT32>(m_plan.height);
    constexpr UINT32 rateScale = 1000;
    const auto rate = static_cast<UINT32>(std::lround(m_plan.frameRate * rateScale));
    const bool bt709 = m_plan.color.matrix == video::ColorMatrix::Bt709;
    const auto describe = [&](IMFMediaType& type, const GUID& format) {
        return Attributes{&type}
            .guid(MF_MT_MAJOR_TYPE, MFMediaType_Video)
            .guid(MF_MT_SUBTYPE, format)
            .number(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive)
            .pair(MF_MT_FRAME_SIZE, width, height)
            .pair(MF_MT_FRAME_RATE, rate, rateScale)
            .pair(MF_MT_PIXEL_ASPECT_RATIO, 1, 1)
            .number(MF_MT_YUV_MATRIX, bt709 ? MFVideoTransferMatrix_BT709 : MFVideoTransferMatrix_BT601)
            .number(MF_MT_VIDEO_NOMINAL_RANGE, MFNominalRange_16_235)
            .result();
    };
    ComPtr<IMFMediaType> file;
    HRESULT hr = writerFunctions().createMediaType(&file);
    if (SUCCEEDED(hr)) hr = describe(*file.Get(), MFVideoFormat_H264);
    if (SUCCEEDED(hr))
        hr = Attributes{file.Get()}
                 .number(MF_MT_AVG_BITRATE, static_cast<UINT32>(m_plan.videoBits))
                 .number(MF_MT_MPEG2_PROFILE, eAVEncH264VProfile_Main)
                 .number(MF_MT_MAX_KEYFRAME_SPACING,
                         static_cast<UINT32>(std::max(1L, std::lround(m_plan.frameRate * keyFrameEvery))))
                 .number(MF_MT_VIDEO_ROTATION, rotationOf(m_plan.rotation))
                 .result();
    if (SUCCEEDED(hr)) hr = m_writer->AddStream(file.Get(), &m_video);
    ComPtr<IMFMediaType> given;
    if (SUCCEEDED(hr)) hr = writerFunctions().createMediaType(&given);
    if (SUCCEEDED(hr)) hr = describe(*given.Get(), MFVideoFormat_NV12);
    if (SUCCEEDED(hr)) hr = Attributes{given.Get()}.number(MF_MT_DEFAULT_STRIDE, width).result();
    // No B pictures: with them Windows' own encoder has the whole picture start a frame after the sound, and the file
    // doesn't say so.
    ComPtr<IMFAttributes> encoder;
    if (SUCCEEDED(hr)) hr = writerFunctions().createAttributes(&encoder, 1);
    if (SUCCEEDED(hr)) hr = Attributes{encoder.Get()}.number(betweenPictures, 0).result();
    return SUCCEEDED(hr) ? m_writer->SetInputMediaType(m_video, given.Get(), encoder.Get()) : hr;
}

HRESULT WindowsEncoder::addSound() {
    const auto channels = static_cast<UINT32>(m_plan.channels);
    constexpr auto rate = static_cast<UINT32>(audio::mixRate);
    constexpr UINT32 bitsOfByte = 8;
    const auto describe = [&](IMFMediaType& type, const GUID& format) {
        return Attributes{&type}
            .guid(MF_MT_MAJOR_TYPE, MFMediaType_Audio)
            .guid(MF_MT_SUBTYPE, format)
            .number(MF_MT_AUDIO_BITS_PER_SAMPLE, bitsOfSample)
            .number(MF_MT_AUDIO_SAMPLES_PER_SECOND, rate)
            .number(MF_MT_AUDIO_NUM_CHANNELS, channels)
            .result();
    };
    ComPtr<IMFMediaType> file;
    HRESULT hr = writerFunctions().createMediaType(&file);
    if (SUCCEEDED(hr)) hr = describe(*file.Get(), MFAudioFormat_AAC);
    if (SUCCEEDED(hr))
        hr = Attributes{file.Get()}
                 .number(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, static_cast<UINT32>(m_plan.soundBits) / bitsOfByte)
                 .result();
    if (SUCCEEDED(hr)) hr = m_writer->AddStream(file.Get(), &m_sound);
    ComPtr<IMFMediaType> given;
    const UINT32 block = channels * bitsOfSample / bitsOfByte;
    if (SUCCEEDED(hr)) hr = writerFunctions().createMediaType(&given);
    if (SUCCEEDED(hr)) hr = describe(*given.Get(), MFAudioFormat_PCM);
    if (SUCCEEDED(hr))
        hr = Attributes{given.Get()}
                 .number(MF_MT_AUDIO_BLOCK_ALIGNMENT, block)
                 .number(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, block * rate)
                 .result();
    return SUCCEEDED(hr) ? m_writer->SetInputMediaType(m_sound, given.Get(), nullptr) : hr;
}

HRESULT WindowsEncoder::openWith(bool gpu) {
    m_file.Reset();
    m_writer.Reset();
    ComPtr<IMFAttributes> how;
    HRESULT hr = writerFunctions().createAttributes(&how, 2);
    if (SUCCEEDED(hr))
        hr = Attributes{how.Get()}
                 .guid(MF_TRANSCODE_CONTAINERTYPE, MFTranscodeContainerType_MPEG4) // the name doesn't say it
                 .number(MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS, gpu ? 1 : 0)
                 .result();
    const std::wstring path = std::filesystem::path{m_plan.path}.make_preferred().wstring();
    if (SUCCEEDED(hr)) hr = writerFunctions().createWriter(path.c_str(), nullptr, how.Get(), &m_writer);
    if (SUCCEEDED(hr)) hr = addVideo();
    if (SUCCEEDED(hr) && m_plan.channels > 0) hr = addSound();
    if (SUCCEEDED(hr)) hr = m_writer->BeginWriting();
    return hr;
}

ComPtr<IMFTransform> WindowsEncoder::pictureEncoder() {
    ComPtr<IMFSinkWriterEx> writer;
    if (FAILED(m_writer->QueryInterface(IID_IMFSinkWriterEx, reinterpret_cast<void**>(writer.GetAddressOf()))))
        return nullptr;
    for (DWORD i = 0;; ++i) {
        GUID category{};
        ComPtr<IMFTransform> transform;
        if (FAILED(writer->GetTransformForStream(m_video, i, &category, &transform))) return nullptr;
        if (category == MFT_CATEGORY_VIDEO_ENCODER) return transform;
    }
}

std::string WindowsEncoder::encoderName() {
    const ComPtr<IMFTransform> encoder = pictureEncoder();
    if (!encoder) return "an encoder";
    ComPtr<IMFAttributes> about;
    UINT32 length = 0;
    m_onGpu = SUCCEEDED(encoder->GetAttributes(&about)) && about &&
              SUCCEEDED(about->GetStringLength(MFT_ENUM_HARDWARE_URL_Attribute, &length));
    if (!m_onGpu) return "software";
    std::array<WCHAR, 128> name{}; // the driver's, in ASCII
    if (FAILED(about->GetString(MFT_FRIENDLY_NAME_Attribute, name.data(), name.size(), nullptr))) return "the GPU";
    std::string said = "the GPU (";
    for (const WCHAR c : name)
        if (c != 0) said += c < 128 ? static_cast<char>(c) : '?';
    return said + ")";
}

std::expected<void, std::string> WindowsEncoder::open(const EncoderPlan& plan) {
    m_plan = plan;
    if (const HRESULT hr = video::startMediaFoundation(); FAILED(hr))
        return cannot("Media Foundation doesn't start", hr);
    HRESULT hr = openWith(m_options.gpu);
    if (FAILED(hr) && m_options.gpu) {
        const HRESULT gpu = hr;
        hr = openWith(false);
        if (SUCCEEDED(hr))
            log::info("recording: the GPU doesn't encode a recording of {} x {} (0x{:08X})", plan.width, plan.height,
                      static_cast<unsigned long>(gpu));
    }
    if (FAILED(hr)) return cannot("the file can't be written", hr);
    // Asked for now: a writer that failed gives nothing more. Without it (it isn't an error) there is no rescue().
    (void)m_writer->GetServiceForStream(static_cast<DWORD>(MF_SINK_WRITER_MEDIASINK), GUID_NULL,
                                        IID_IMFFinalizableMediaSink, reinterpret_cast<void**>(m_file.GetAddressOf()));
    m_picture.resize(static_cast<std::size_t>(plan.width) * static_cast<std::size_t>(plan.height) * 3 / 2);
    log::info("recording: {} x {}, {} kbit/s, encoded by {}", plan.width, plan.height, plan.videoBits / 1000,
              encoderName());
    return {};
}

template <class Fill>
HRESULT WindowsEncoder::write(DWORD stream, std::size_t bytes, double time, double duration, Fill fill) {
    ComPtr<IMFMediaBuffer> buffer;
    ComPtr<IMFSample> sample;
    BYTE* data = nullptr;
    HRESULT hr = writerFunctions().createBuffer(static_cast<DWORD>(bytes), &buffer);
    if (SUCCEEDED(hr)) hr = buffer->Lock(&data, nullptr, nullptr);
    if (FAILED(hr)) return hr;
    fill(data);
    buffer->Unlock();
    hr = buffer->SetCurrentLength(static_cast<DWORD>(bytes));
    if (SUCCEEDED(hr)) hr = writerFunctions().createSample(&sample);
    if (SUCCEEDED(hr)) hr = sample->AddBuffer(buffer.Get());
    if (SUCCEEDED(hr)) hr = sample->SetSampleTime(std::llround(time * encoderTicks));
    if (SUCCEEDED(hr)) hr = sample->SetSampleDuration(std::llround(duration * encoderTicks));
    return SUCCEEDED(hr) ? m_writer->WriteSample(stream, sample.Get()) : hr;
}

HRESULT WindowsEncoder::writePicture(double until) {
    return write(m_video, m_picture.size(), m_pictureTime, until - m_pictureTime,
                 [this](BYTE* to) { std::memcpy(to, m_picture.data(), m_picture.size()); });
}

std::expected<void, std::string> WindowsEncoder::picture(const video::Frame& picture) {
    if (++m_pictures == m_options.breaksAt)
        if (const ComPtr<IMFTransform> encoder = pictureEncoder()) (void)encoder->SetInputType(0, nullptr, 0);
    if (picture.time > m_pictureTime)
        if (const HRESULT hr = writePicture(picture.time); FAILED(hr)) return cannot("a picture can't be written", hr);
    const auto width = static_cast<std::size_t>(m_plan.width);
    std::uint8_t* to = m_picture.data();
    for (const auto& [plane, rows] :
         {std::pair{picture.planes[0], m_plan.height}, std::pair{picture.planes[1], m_plan.height / 2}})
        for (int row = 0; row < rows; ++row, to += width)
            std::memcpy(to, plane.data + plane.stride * row, width);
    m_pictureTime = picture.time;
    return {};
}

std::expected<void, std::string> WindowsEncoder::sound(std::span<const std::int16_t> samples) {
    const auto frames = static_cast<std::int64_t>(samples.size()) / m_plan.channels;
    const HRESULT hr = write(m_sound, samples.size_bytes(), static_cast<double>(m_soundFrames) / audio::mixRate,
                             static_cast<double>(frames) / audio::mixRate,
                             [&](BYTE* to) { std::memcpy(to, samples.data(), samples.size_bytes()); });
    m_soundFrames += frames;
    if (FAILED(hr)) return cannot("the sound can't be written", hr);
    return {};
}

std::expected<void, std::string> WindowsEncoder::finish(double duration) {
    HRESULT hr = writePicture(duration);
    if (SUCCEEDED(hr)) hr = m_writer->Finalize();
    if (FAILED(hr)) return cannot("the file can't be finished", hr);
    return {};
}

std::expected<void, std::string> WindowsEncoder::rescue() {
    constexpr std::string_view what = "the file can't be finished";
    if (!m_file) return cannot(what, E_NOINTERFACE);
    ComPtr<FileClosed> closed;
    closed.Attach(new FileClosed);
    if (const HRESULT hr = m_file->BeginFinalize(closed.Get(), nullptr); FAILED(hr)) return cannot(what, hr);
    IMFAsyncResult* const result = closed->wait(closedAfter);
    if (!result) return cannot(what, HRESULT_FROM_WIN32(ERROR_TIMEOUT));
    if (const HRESULT hr = m_file->EndFinalize(result); FAILED(hr)) return cannot(what, hr);
    return {};
}

} // namespace

std::expected<std::unique_ptr<Encoder>, std::string> platformEncoder(PlatformEncoderOptions options) {
    if (!writerFunctions().complete())
        return std::unexpected{std::string{"recording isn't supported here: this Windows has no Media Foundation (an N "
                                           "edition needs the Media Feature Pack)"}};
    return std::make_unique<WindowsEncoder>(options);
}

} // namespace imlui::recording
