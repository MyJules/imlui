// DecoderMaker: which decoder takes a player's video apart, by what the app chose (DecoderChoice), what the environment
// says, and the tests, which bring their own. The platform's (imlui.features.video.platform) otherwise, with the audio
// feature's behind it for a sound it can't open (imlui.features.video.sound_decoder).
export module imlui.features.video.decoder_maker;

import std;

import imlui.features.video.decoder;
import imlui.features.video.platform;
import imlui.features.video.sound_decoder;

export namespace imlui::video {

/// `gpu`: DecoderOptions::gpu.
using DecoderFactory = std::function<std::unique_ptr<Decoder>(bool gpu)>;
/// Tests: what makes the decoders of the players from now on, on any thread, in platformDecoder()'s place; empty: that
/// one.
void setDecoderFactory(DecoderFactory factory);

/// What makes the decoders of one player: the factory and the environment as they were when it was opened.
class DecoderMaker {
public:
    /// `pictures`: Playback::Options::pictures. Main thread.
    explicit DecoderMaker(bool pictures);

    /// A decoder of that choice, not opened. Any thread.
    [[nodiscard]] std::unique_ptr<Decoder> make(DecoderChoice choice) const;
    /// Whether the choice makes a difference: there are pictures, and the environment doesn't say otherwise.
    [[nodiscard]] bool mayUseGpu() const { return m_mayUseGpu; }

private:
    bool m_mayUseGpu;
    DecoderFactory m_factory; ///< setDecoderFactory()'s
};

} // namespace imlui::video

module :private;

namespace imlui::video {

namespace {

DecoderFactory& decoderFactory() {
    static DecoderFactory factory;
    return factory;
}

/// IMLUI_VIDEO_DECODING=software: every video as with DecoderChoice::Software, to tell whether a problem is the GPU's.
bool softwareByEnvironment() {
    // MSVC's CRT deprecates getenv in favor of _dupenv_s; nothing changes the environment.
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
    const char* const asked = std::getenv("IMLUI_VIDEO_DECODING");
#pragma clang diagnostic pop
    return asked && std::string_view{asked} == "software";
}

} // namespace

void setDecoderFactory(DecoderFactory factory) { decoderFactory() = std::move(factory); }

DecoderMaker::DecoderMaker(bool pictures)
    : m_mayUseGpu{pictures && !softwareByEnvironment()}, m_factory{decoderFactory()} {}

std::unique_ptr<Decoder> DecoderMaker::make(DecoderChoice choice) const {
    const bool gpu = m_mayUseGpu && choice == DecoderChoice::Auto;
    return withOwnSound(m_factory ? m_factory(gpu) : platformDecoder({.gpu = gpu}));
}

} // namespace imlui::video
