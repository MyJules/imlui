// A picture put into the input buffer of an Android codec that encodes it: NV12 into whichever layout the codec says it
// has (imlui.features.video.codec_picture, which reads the same layouts where a codec decodes). Nothing of Android's
// here, so what other phones ask for is tested on any machine.
export module imlui.features.recording.codec_input;

import std;

import imlui.features.video.codec_picture;
import imlui.features.video.frame;

export namespace imlui::recording {

/// The bytes a buffer has with the whole picture in it, padding between and after its planes' rows included.
[[nodiscard]] std::size_t codecInputSize(const video::CodecPicture& picture);

/// Writes `frame`, NV12 of 8 bits and an even size, where `picture` has its samples in `buffer`; the padding is left as
/// it is. False when it isn't the picture's size, or the buffer is too short.
[[nodiscard]] bool fillCodecInput(const video::Frame& frame, const video::CodecPicture& picture,
                                  std::span<std::uint8_t> buffer);

} // namespace imlui::recording

module :private;

namespace imlui::recording {

std::size_t codecInputSize(const video::CodecPicture& picture) {
    std::size_t size = 0;
    for (std::size_t i = 0; i < picture.planes.size(); ++i) {
        const auto rows = static_cast<std::size_t>(i == 0 ? picture.height : picture.height / 2);
        // Interleaved, V's rows begin a byte into U's and end with them.
        const std::size_t begins = picture.planes[i].offset - picture.planes[i].offset % picture.planes[i].step;
        size = std::max(size, begins + rows * picture.planes[i].stride);
    }
    return size;
}

bool fillCodecInput(const video::Frame& frame, const video::CodecPicture& picture, std::span<std::uint8_t> buffer) {
    if (frame.layout != video::PixelLayout::Nv12 || frame.bits != 8 || picture.bits != 8 || frame.width <= 0 ||
        frame.height <= 0 || frame.width != picture.width || frame.height != picture.height || frame.width % 2 != 0 ||
        frame.height % 2 != 0)
        return false;
    const auto width = static_cast<std::size_t>(frame.width);
    const auto height = static_cast<std::size_t>(frame.height);
    const auto fits = [&](const video::CodecPlane& plane, std::size_t columns, std::size_t rows) {
        return plane.offset + (rows - 1) * plane.stride + (columns - 1) * plane.step + 1 <= buffer.size();
    };
    const auto& [y, u, v] = picture.planes;
    if (!fits(y, width, height) || !fits(u, width / 2, height / 2) || !fits(v, width / 2, height / 2)) return false;

    // `every`: how far it is from one of the plane's samples to the next in the frame.
    const auto put = [&](const std::uint8_t* from, std::ptrdiff_t stride, std::size_t every,
                         const video::CodecPlane& to, std::size_t columns, std::size_t rows) {
        for (std::size_t row = 0; row < rows; ++row, from += stride) {
            std::uint8_t* const out = buffer.data() + to.offset + row * to.stride;
            if (every == 1 && to.step == 1)
                std::memcpy(out, from, columns);
            else
                for (std::size_t x = 0; x < columns; ++x)
                    out[x * to.step] = from[x * every];
        }
    };
    put(frame.planes[0].data, frame.planes[0].stride, 1, y, width, height);
    const video::Plane& chroma = frame.planes[1];
    if (u.step == 2 && v.step == 2 && v.offset == u.offset + 1 && v.stride == u.stride) {
        put(chroma.data, chroma.stride, 1, {.offset = u.offset, .step = 1, .stride = u.stride}, width, height / 2);
    } else {
        put(chroma.data, chroma.stride, 2, u, width / 2, height / 2);
        put(chroma.data + 1, chroma.stride, 2, v, width / 2, height / 2);
    }
    return true;
}

} // namespace imlui::recording
