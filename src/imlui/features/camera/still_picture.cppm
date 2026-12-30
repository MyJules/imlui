// A photo a camera took itself (a Still: a JPEG in the size of its sensor, larger than its stream) as a Picture that
// shows what the stream showed: its middle in the stream's proportions, mirrored and zoomed as that was. Of the file
// only the pixels are kept, so nothing the phone wrote into it (its maker, a place) gets into one imlui saves. On the
// pool: it takes a moment, and for that moment twice the memory of the picture (4 bytes a pixel).
export module imlui.features.camera.still_picture;

import std;

import imlui.features.camera.backend;
import imlui.features.video.picture;
import imlui.image.decode;

export namespace imlui::camera {

/// How the stream was shown when the photo was asked for.
struct StillShape {
    int width = 0; ///< the stream's proportions, upright; 0: the photo's own
    int height = 0;
    bool mirrored = false;
    double zoom = 1; ///< what the camera doesn't zoom by itself (video::ShownPicture::zoom)
};

/// Throws std::runtime_error for a damaged file, or one too large to decode.
[[nodiscard]] video::Picture stillPicture(const Still& still, const StillShape& shape);

} // namespace imlui::camera

module :private;

namespace imlui::camera {

video::Picture stillPicture(const Still& still, const StillShape& shape) {
    DecodedImage whole = decodeImage(still.file);
    if (!whole.ok()) throw std::runtime_error{"the camera's photo can't be read: " + whole.error};
    int width = whole.width;
    int height = whole.height;
    if (shape.width > 0 && shape.height > 0) {
        // The phone may have been turned between the stream's picture and the photo.
        const bool turned = (shape.width > shape.height) != (width > height);
        const double wide = turned ? shape.height : shape.width;
        const double high = turned ? shape.width : shape.height;
        width = std::clamp(static_cast<int>(std::lround(whole.height * wide / high)), 1, whole.width);
        height = std::clamp(static_cast<int>(std::lround(whole.width * high / wide)), 1, whole.height);
    }
    video::ShownPicture shown{.width = width,
                              .height = height,
                              .shownWidth = width,
                              .shownHeight = height,
                              .mirrored = shape.mirrored,
                              .zoom = shape.zoom,
                              .takenAt = still.takenAt};
    const std::size_t row = static_cast<std::size_t>(width) * 4;
    const std::size_t wholeRow = static_cast<std::size_t>(whole.width) * 4;
    const std::size_t first = static_cast<std::size_t>((whole.height - height) / 2) * wholeRow +
                              static_cast<std::size_t>((whole.width - width) / 2) * 4;
    shown.pixels.reserve(row * static_cast<std::size_t>(height));
    for (std::size_t y = 0; y < static_cast<std::size_t>(height); ++y)
        shown.pixels.append_range(whole.rgba.subspan(first + y * wholeRow, row));
    whole = {}; // before it is mirrored, which takes as much again
    return video::makePicture(std::move(shown));
}

} // namespace imlui::camera
