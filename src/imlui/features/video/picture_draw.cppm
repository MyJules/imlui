// Drawing a moving picture into its element: a video's, a camera's. Placed as an Image's (imlui.image.fill_mode),
// turned upright, through the shader that converts its colors where there is one, and as a mirror shows it if asked.
export module imlui.features.video.picture_draw;

import std;

import imgui;
import imlui.features.video.frame;
import imlui.image.fill_mode;
import imlui.image.shader_picture;

export namespace imlui::video {

/// The picture to draw in this frame, as a FramePresenter (or a browser's own) has it.
struct MovingPicture {
    ImTextureRef texture{}; ///< good for this frame
    Rotation rotation = Rotation::None;
    bool shown = false; ///< false: there is none yet
    /// What `texture` is drawn with, given `constants`; null: it is RGB.
    const ShaderPicture* shader = nullptr;
    ShaderPicture::Constants constants{};
};

struct PicturePlace {
    ImVec2 pos{}; ///< the element's rect, pixels
    ImVec2 size{};
    ImVec2 natural{};   ///< the picture's size, upright
    float scale = 1.0f; ///< pixels per dp: a tile's
    FillMode fillMode = FillMode::Fit;
    float rounding = 0.0f; ///< pixels; not for several tiles
    bool mirrored = false; ///< left and right swapped
    float zoom = 1.0f; ///< above 1: the middle of the picture alone, 1 / zoom of each side, in the size of the whole
};

/// Draws nothing for a picture that isn't shown yet.
void drawMovingPicture(ImDrawList& dl, const MovingPicture& picture, const PicturePlace& place, ImU32 color);

/// The point of the whole picture that is drawn at `point` (pixels, as `place.pos`): shares of its sides, upright and
/// not mirrored. nullopt beside the picture, and where it is cut off.
[[nodiscard]] std::optional<ImVec2> pointInPicture(ImVec2 point, const PicturePlace& place);
/// The point of the picture as it is stored that is seen at `uv` of the upright one, both in shares of the sides.
[[nodiscard]] ImVec2 inStored(ImVec2 uv, Rotation rotation);

} // namespace imlui::video

module :private;

namespace imlui::video {

namespace {

/// Kept from frame to frame, as Image's.
std::vector<ImageQuad> movingQuads;

/// The point of the whole upright picture under `point`, which is in `q`.
ImVec2 inPicture(ImVec2 point, const ImageQuad& q, const PicturePlace& place) {
    // Clamped: the antialiased edge lies half a pixel outside.
    const float x = std::clamp((point.x - q.min.x) / (q.max.x - q.min.x), 0.0f, 1.0f);
    const float y = std::clamp((point.y - q.min.y) / (q.max.y - q.min.y), 0.0f, 1.0f);
    ImVec2 uv{q.uvMin.x + x * (q.uvMax.x - q.uvMin.x), q.uvMin.y + y * (q.uvMax.y - q.uvMin.y)};
    if (place.zoom > 1.0f) uv = {0.5f + (uv.x - 0.5f) / place.zoom, 0.5f + (uv.y - 0.5f) / place.zoom};
    return {place.mirrored ? 1.0f - uv.x : uv.x, uv.y};
}

/// AddImageRounded, for a picture that is turned, mirrored or zoomed.
void drawTurned(ImDrawList& dl, const MovingPicture& picture, const ImageQuad& q, const PicturePlace& place,
                ImU32 color, float radius) {
    dl.PushTexture(picture.texture);
    const int first = dl.VtxBuffer.Size;
    dl.PathRect(q.min, q.max, radius);
    dl.PathFillConvex(color);
    for (int i = first; i < dl.VtxBuffer.Size; ++i) {
        ImDrawVert& v = dl.VtxBuffer[i];
        v.uv = inStored(inPicture(v.pos, q, place), picture.rotation);
    }
    dl.PopTexture();
}

} // namespace

ImVec2 inStored(ImVec2 uv, Rotation rotation) {
    switch (rotation) {
    case Rotation::None: break;
    case Rotation::Clockwise90: return {uv.y, 1.0f - uv.x};
    case Rotation::Clockwise180: return {1.0f - uv.x, 1.0f - uv.y};
    case Rotation::Clockwise270: return {1.0f - uv.y, uv.x};
    }
    return uv;
}

std::optional<ImVec2> pointInPicture(ImVec2 point, const PicturePlace& place) {
    for (const ImageQuad& q : placeImage(place.pos, place.size, place.natural, place.scale, place.fillMode))
        if (point.x >= q.min.x && point.x < q.max.x && point.y >= q.min.y && point.y < q.max.y)
            return inPicture(point, q, place);
    return std::nullopt;
}

void drawMovingPicture(ImDrawList& dl, const MovingPicture& picture, const PicturePlace& place, ImU32 color) {
    if (!picture.shown) return;
    placeImage(place.pos, place.size, place.natural, place.scale, place.fillMode, movingQuads);
    const float radius = movingQuads.size() == 1 ? place.rounding : 0.0f;
    if (picture.shader) picture.shader->begin(dl, picture.constants);
    for (const ImageQuad& q : movingQuads)
        drawTurned(dl, picture, q, place, color, radius);
    if (picture.shader) ShaderPicture::end(dl);
}

} // namespace imlui::video
