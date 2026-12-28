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
};

/// Draws nothing for a picture that isn't shown yet.
void drawMovingPicture(ImDrawList& dl, const MovingPicture& picture, const PicturePlace& place, ImU32 color);

} // namespace imlui::video

module :private;

namespace imlui::video {

namespace {

/// Kept from frame to frame, as Image's.
std::vector<ImageQuad> movingQuads;

/// The point of the stored picture seen at `uv` of the upright one.
ImVec2 inStored(ImVec2 uv, Rotation rotation) {
    switch (rotation) {
    case Rotation::None: break;
    case Rotation::Clockwise90: return {uv.y, 1.0f - uv.x};
    case Rotation::Clockwise180: return {1.0f - uv.x, 1.0f - uv.y};
    case Rotation::Clockwise270: return {1.0f - uv.y, uv.x};
    }
    return uv;
}

/// AddImageRounded, for a picture that is turned or mirrored.
void drawTurned(ImDrawList& dl, ImTextureRef texture, const ImageQuad& q, Rotation rotation, bool mirrored, ImU32 color,
                float radius) {
    dl.PushTexture(texture);
    const int first = dl.VtxBuffer.Size;
    dl.PathRect(q.min, q.max, radius);
    dl.PathFillConvex(color);
    const ImVec2 size{q.max.x - q.min.x, q.max.y - q.min.y};
    for (int i = first; i < dl.VtxBuffer.Size; ++i) {
        ImDrawVert& v = dl.VtxBuffer[i];
        // Clamped: the antialiased edge lies half a pixel outside.
        const float x = std::clamp((v.pos.x - q.min.x) / size.x, 0.0f, 1.0f);
        const float y = std::clamp((v.pos.y - q.min.y) / size.y, 0.0f, 1.0f);
        const ImVec2 uv{q.uvMin.x + x * (q.uvMax.x - q.uvMin.x), q.uvMin.y + y * (q.uvMax.y - q.uvMin.y)};
        v.uv = inStored({mirrored ? 1.0f - uv.x : uv.x, uv.y}, rotation);
    }
    dl.PopTexture();
}

} // namespace

void drawMovingPicture(ImDrawList& dl, const MovingPicture& picture, const PicturePlace& place, ImU32 color) {
    if (!picture.shown) return;
    placeImage(place.pos, place.size, place.natural, place.scale, place.fillMode, movingQuads);
    const float radius = movingQuads.size() == 1 ? place.rounding : 0.0f;
    if (picture.shader) picture.shader->begin(dl, picture.constants);
    for (const ImageQuad& q : movingQuads)
        drawTurned(dl, picture.texture, q, picture.rotation, place.mirrored, color, radius);
    if (picture.shader) ShaderPicture::end(dl);
}

} // namespace imlui::video
