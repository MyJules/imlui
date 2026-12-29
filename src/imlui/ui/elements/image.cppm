// Image: a PNG or JPEG picture, a resource or a file of the user's, as a typed element.
export module imlui.ui.elements.image;

import std;

import imgui;
import lua;
import imlui.color;
import imlui.widgets;
import imlui.lua.errors;
import imlui.lua.node;
import imlui.resources.name;
import imlui.runtime.frame_request;
import imlui.skin;
import imlui.image.decode;
import imlui.image.fill_mode;
import imlui.image.image_cache;
import imlui.platform.file_address;
import imlui.text.text;
import imlui.theme.typography;
import imlui.types.element;
import imlui.types.frame;
import imlui.types.lua_convert;
import imlui.types.type_builder;
import imlui.ui.enum_names;

export namespace imlui {

/// A PNG or JPEG image from the app's resources, or a file of the user's, decoded once per name and drawn as a texture.
///
/// Props:   source = "" (positional; a resource name, relative ones resolved against the folder of the script
///          that created the Image, or a file's address: imlui.platform.file_address), fillMode = "stretch" ("fit",
///          "crop", "tile"), rounding = 0 (dp), tint = unset (multiplies the pixels), smooth = true (false:
///          nearest-neighbor sampling), alt = "" (the line of text a terminal shows in place of the image)
/// Read-only: status ("loading", "ready", "error", or "none" without a source), implicitWidth, implicitHeight
///          (the image's size in pixels, drawn as dp)
/// Raw:     width, height (dp; unset: the natural size times the DPI scale; one set: the other keeps the aspect
///          ratio), __base (the creating script, set by the Lua constructor)
/// Methods: reload() (reads the file again)
/// Signals: onStatusChanged(self, status), onImplicitWidthChanged, onImplicitHeightChanged
///
/// A missing or undecodable file is reported once and drawn as a placeholder (a broken-image icon).
class Image final : public Element {
public:
    /// Where the image is: its read-only `status`.
    enum class Status { Loading, Ready, Error, None };

    static void declare(TypeBuilder<Image>& type);

    void render(Frame& frame) override;
    /// Its `width` / `height` (a fill width of `maxWidth`), the image's own size (as dp) or the aspect ratio for
    /// what is unset, the placeholder's for a broken image. None for a fill height.
    [[nodiscard]] std::optional<ImVec2> intrinsicSize(const Frame& frame, float maxWidth) override;

    [[nodiscard]] const std::string& source() const;
    void setSource(std::string source);
    [[nodiscard]] FillMode fillMode() const;
    void setFillMode(FillMode fillMode);
    [[nodiscard]] float rounding() const; ///< dp: the corner radius
    void setRounding(float rounding);
    [[nodiscard]] const std::optional<Color>& tint() const;
    void setTint(std::optional<Color> tint);
    [[nodiscard]] bool smooth() const;
    void setSmooth(bool smooth);
    [[nodiscard]] const std::string& alt() const;
    void setAlt(std::string alt);
    /// Has the image cache read the file again; until that is done the picture (or the placeholder) stays.
    void reload();

    [[nodiscard]] Status status() const;
    [[nodiscard]] double implicitWidth() const;
    [[nodiscard]] double implicitHeight() const;

    /// The element's size in pixels at the last render.
    [[nodiscard]] ImVec2 lastSize() const;
    /// The full resource name drawn at the last render ("" when the source was empty or invalid).
    [[nodiscard]] const std::string& resolvedSource() const;

private:
    /// The source looked up: the image (null without a source or when it can't be drawn), why it can't be drawn
    /// (null when it can), and its natural size (image pixels; the placeholder's for a broken image). The strings
    /// are the element's own (the cached resolution and messages), valid until the next lookup.
    struct Lookup {
        const ImageCache::Image* image = nullptr;
        const std::string* error = nullptr;
        const std::string* resolved = nullptr; ///< the full resource name
        ImVec2 natural{0.0f, 0.0f};
    };
    /// Looks the source up: resolved (cached, see m_resolvedFrom), then in the image cache, every time (an image may
    /// be evicted between frames, or still be decoding). `width`, `height`: the size asked for, in pixels (0: unset).
    [[nodiscard]] Lookup lookup(const Frame& frame, float width, float height);
    /// The source resolved against `__base`: the full name, nullopt for an invalid source.
    [[nodiscard]] const std::optional<std::string>& resolvedName(const Frame& frame);
    /// "Image: <error>" for a broken image, made again only when its error changed.
    [[nodiscard]] const std::string& brokenMessage(const std::string& error);

    /// In a terminal: `alt`, or nothing.
    void renderAlt(const Frame& frame);
    /// Sets the read-only properties and tells Lua about the ones that changed.
    void publish(Status status, double implicitWidth, double implicitHeight);
    /// Reports `message` to the error overlay the first time this element meets it.
    void reportOnce(const std::string& message);

    std::string m_source;
    FillMode m_fillMode = FillMode::Stretch;
    float m_rounding = 0.0f;
    std::optional<Color> m_tint;
    bool m_smooth = true;
    std::string m_alt;
    Status m_status = Status::Loading;
    double m_implicitWidth = 0.0;
    double m_implicitHeight = 0.0;
    ImVec2 m_lastSize{0.0f, 0.0f};
    std::string m_resolved;
    std::set<std::string> m_reported;

    /// The resolution of `source` against the creating script's folder (`__base`), kept while neither changes:
    /// resolving allocates, and an Image looks its source up on every frame (twice when a layout asks its size).
    bool m_resolvedValid = false;
    std::string m_resolvedFrom;        ///< the source it was resolved from
    std::string m_resolvedBase;        ///< the base it was resolved against
    std::optional<std::string> m_name; ///< the full resource name; nullopt for an invalid source
    std::string m_invalidMessage;      ///< the error for an invalid source
    bool m_newSource = false;          ///< resolved since the last lookup: a user's file may have changed meanwhile
    bool m_reload = false;             ///< reload() was called
    std::string m_brokenFrom;          ///< the image error m_brokenMessage was made from
    std::string m_brokenMessage;
};

} // namespace imlui

template <>
struct imlui::EnumNames<imlui::Image::Status> {
    static constexpr std::string_view name = "ImageStatus";
    static constexpr std::string_view doc = "Where an Image is: loading, ready, error or none (no source).";
    static constexpr std::pair<imlui::Image::Status, std::string_view> values[] = {
        {imlui::Image::Status::Loading, "loading"},
        {imlui::Image::Status::Ready, "ready"},
        {imlui::Image::Status::Error, "error"},
        {imlui::Image::Status::None, "none"},
    };
};

module :private;

namespace imlui {

namespace {

/// The size of the placeholder drawn for a broken image without a set size, in dp.
constexpr float placeholderSize = 48.0f;
constexpr TextStyle altStyle = TextStyle::BodyMedium;
/// The base a source is resolved against when the element has no `__base` (made outside a script).
constexpr std::string_view defaultBase = "app:/";

const std::string noImageCache = "Image: no image cache (the host didn't set one)";

/// The quads an Image draws (placeImage), kept from frame to frame so drawing allocates nothing. Main thread only, like
/// all rendering; drawing them calls no Lua and renders no other element, so one buffer serves every Image.
std::vector<ImageQuad> drawQuads;

} // namespace

void Image::declare(TypeBuilder<Image>& type) {
    type.doc(
            "A PNG or JPEG image from the app's resources, or a file of the user's, decoded once per name and drawn as "
            "a texture. A missing or undecodable file is reported once and drawn as a broken-image placeholder.\n"
            "`Image { \"img/logo.png\" }` sets `source`. Natural size: the image's pixels as dp (times the DPI "
            "scale); with only `width` or `height` set, the other follows the aspect ratio.")
        .property("source", &Image::source, &Image::setSource)
        .doc("A resource name: `\"app:/img/logo.png\"`, or relative to the folder of the script that created the "
             "`Image`; or a file of the user's: its full path (`\"C:/photos/a.jpg\"`), or on Android a `content://` "
             "address, as `pickFile` and `saveToGallery` give them. A file is kept in memory at about the size it is "
             "shown at. The positional value. `\"\"`: nothing is drawn and no space is taken.")
        .property("fillMode", &Image::fillMode, &Image::setFillMode)
        .doc("How the image fills its size when the aspect ratios differ: `\"stretch\"` (default), `\"fit\"` (inside, "
             "centered), `\"crop\"` (covers it, centered and cut off) or `\"tile\"` (repeated at its natural size).")
        .property("rounding", &Image::rounding, &Image::setRounding)
        .doc("The corner radius (dp); not applied to `\"tile\"`. Half the size with `\"crop\"`: a circle.")
        .property("tint", &Image::tint, &Image::setTint)
        .doc("Multiplies the pixels (`\"primary\"`, `\"#FFFFFF80\"`); its alpha multiplies the opacity (the common "
             "`opacity`).")
        .property("smooth", &Image::smooth, &Image::setSmooth)
        .doc("`false` samples the nearest pixel (pixel art, scaled-up icons) instead of filtering.")
        .property("alt", &Image::alt, &Image::setAlt)
        .doc("The line of text a terminal shows in place of the image, which it can't draw; without it the image takes "
             "no space there. Not shown in a window.")
        .property("status", &Image::status)
        .doc("Read-only: `\"loading\"` (before the first render), `\"ready\"`, `\"error\"` (missing or undecodable "
             "file) or `\"none\"` (no source).")
        .property("implicitWidth", &Image::implicitWidth)
        .doc("Read-only: the image's width in pixels; 0 until it's ready.")
        .property("implicitHeight", &Image::implicitHeight)
        .doc("Read-only: the image's height in pixels; 0 until it's ready.")
        .method("reload", &Image::reload)
        .doc("Reads the file again, after it was replaced under the same name; what is shown stays until then. Setting "
             "`source` to another file, or a new `Image`, needs none: a user's file that changed since is read again.")
        .defaultProperty("source");
}

const std::optional<std::string>& Image::resolvedName(const Frame& frame) {
    // `__base` compared in place: nothing is allocated while the source and the base stay the same. A base that
    // isn't a string or nil (the default) is converted like Node::string() does, and not kept.
    const luaui::Node& node = frame.node();
    lua::State* state = node.state();
    const lua::Type t = node.push("__base");
    const bool keep = t == lua::Type::String || t == lua::Type::Nil;
    const std::string_view base = t == lua::Type::String ? lua::tostring(state, -1) : defaultBase;
    const bool same = keep && m_resolvedValid && m_resolvedFrom == m_source && m_resolvedBase == base;
    if (!same && keep) m_resolvedBase.assign(base);
    lua::pop(state);
    if (same) return m_name;
    if (!keep) m_resolvedBase = node.string("__base", defaultBase);
    m_resolvedValid = keep;
    m_resolvedFrom = m_source;
    m_newSource = true;
    m_name = platform::isFileAddress(m_source) ? m_source : resolveName(m_resolvedBase, m_source);
    if (!m_name) m_invalidMessage = "Image: invalid source '" + m_source + "'";
    return m_name;
}

const std::string& Image::brokenMessage(const std::string& error) {
    if (m_brokenMessage.empty() || m_brokenFrom != error) {
        m_brokenFrom = error;
        m_brokenMessage = "Image: " + error;
    }
    return m_brokenMessage;
}

Image::Lookup Image::lookup(const Frame& frame, float width, float height) {
    Lookup l;
    if (m_source.empty()) {
        m_resolvedValid = false; // set again, the same source is a new one
    } else {
        const std::optional<std::string>& name = resolvedName(frame);
        if (!name)
            l.error = &m_invalidMessage;
        else if (ImageCache* images = frame.images(); !images)
            l.error = &noImageCache;
        else {
            l.resolved = &*name;
            if (std::exchange(m_reload, false)) images->reload(*name);
            ShownSize shown = shownSize({width, height}, m_fillMode);
            if (frame.characters()) shown = {.width = 1.0f, .height = 1.0f}; // a terminal only asks for its size
            l.image = &images->get(*name, shown, std::exchange(m_newSource, false));
            // Still decoding in the background (ImageCache::setAsync): no error, no size yet; the finished decode
            // requests the frame that shows it.
            if (!l.image->ready() && !l.image->loading()) l.error = &brokenMessage(l.image->error());
        }
    }
    if (l.image && l.image->ready())
        l.natural = {static_cast<float>(l.image->width()), static_cast<float>(l.image->height())};
    else if (l.error)
        l.natural = {placeholderSize, placeholderSize};
    return l;
}

std::optional<ImVec2> Image::intrinsicSize(const Frame& frame, float maxWidth) {
    if (frame.characters()) {
        if (m_alt.empty()) return ImVec2{0.0f, 0.0f};
        const float width = frame.widthIn(maxWidth);
        return width > 0.0f ? text::textInSize(m_alt, altStyle, width) : text::textSize(m_alt, altStyle);
    }
    const float height = frame.size("height");
    if (height < 0) return std::nullopt; // fills a height known only where it renders
    // render()'s size: decoding the image now is what render() would do on this frame anyway.
    const float width = frame.widthIn(maxWidth);
    return imageSize(lookup(frame, width, height).natural, frame.dp(1.0f), width, height);
}

void Image::render(Frame& frame) {
    // Resolve the source and look the image up.
    const float width = frame.resolvedWidth(0.0f);
    const float height = frame.resolvedHeight(0.0f);
    const Lookup found = lookup(frame, width, height);
    const ImageCache::Image* image = found.image;
    const bool broken = found.error != nullptr;
    if (!found.resolved)
        m_resolved.clear();
    else if (m_resolved != *found.resolved)
        m_resolved = *found.resolved;
    if (broken) reportOnce(*found.error);

    const bool ready = image && image->ready();
    const ImVec2 natural = found.natural;
    const bool loading = image && image->loading();
    const Status status = ready     ? Status::Ready
                          : broken  ? Status::Error
                          : loading ? Status::Loading
                                    : Status::None;
    publish(status, ready ? image->width() : 0, ready ? image->height() : 0);
    if (frame.characters()) return renderAlt(frame);

    // Lay out: one item of the computed size.
    // Unset (0) stays 0: imageSize() then derives the size from the image.
    const ImVec2 size = imageSize(natural, frame.dp(1.0f), width, height);
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    ImGui::Dummy(size);
    m_lastSize = size;
    if (size.x <= 0.0f || size.y <= 0.0f) return;

    ImDrawList* dl = frame.drawList();
    const float radius = frame.dp(m_rounding);
    if (!ready) {
        if (!broken) return;
        skin().brokenImage(pos, {pos.x + size.x, pos.y + size.y}, radius);
        return;
    }

    Color color = m_tint.value_or(Color{1.0f, 1.0f, 1.0f, 1.0f});
    color.a *= ImGui::GetStyle().Alpha; // Alpha: disabled (`opacity`, a common prop, fades the vertices after)
    const ImU32 col = color.u32();
    const ImTextureRef texture = image->texture();
    std::vector<ImageQuad>& quads = drawQuads;
    placeImage(pos, size, natural, frame.dp(1.0f), m_fillMode, quads);

    // Nearest-neighbor sampling through the backend's standard draw callbacks (absent without a backend).
    const ImGuiPlatformIO& io = ImGui::GetPlatformIO();
    const bool nearest = !m_smooth && io.DrawCallback_SetSamplerNearest && io.DrawCallback_SetSamplerLinear;
    if (nearest) dl->AddCallback(io.DrawCallback_SetSamplerNearest, nullptr);
    // The quads' texture coordinates are over the image; in an atlas page it is a part of the texture. (Rounded:
    // AddImageRounded maps them linearly over the rect and clamps them to the range given, so they stay inside it.)
    const ImVec2 uv0 = image->uvMin();
    const ImVec2 uvSize{image->uvMax().x - uv0.x, image->uvMax().y - uv0.y};
    const auto inTexture = [&](ImVec2 uv) { return ImVec2{uv0.x + uv.x * uvSize.x, uv0.y + uv.y * uvSize.y}; };
    for (const ImageQuad& q : quads) {
        if (radius > 0.0f && quads.size() == 1)
            dl->AddImageRounded(texture, q.min, q.max, inTexture(q.uvMin), inTexture(q.uvMax), col, radius);
        else
            dl->AddImage(texture, q.min, q.max, inTexture(q.uvMin), inTexture(q.uvMax), col);
    }
    if (nearest) dl->AddCallback(io.DrawCallback_SetSamplerLinear, nullptr);
}

void Image::renderAlt(const Frame& frame) {
    const float width = frame.resolvedWidth(0.0f);
    const Color color = frame.scheme().onSurfaceVariant;
    if (m_alt.empty())
        ImGui::Dummy({0.0f, 0.0f});
    else if (width > 0.0f)
        text::textIn(m_alt, altStyle, color, width, 0.0f);
    else
        text::text(m_alt, altStyle, color);
    m_lastSize = ImGui::GetItemRectSize();
}

void Image::publish(Status status, double implicitWidth, double implicitHeight) {
    const bool statusChanged = status != m_status;
    const bool widthChanged = implicitWidth != m_implicitWidth;
    const bool heightChanged = implicitHeight != m_implicitHeight;
    m_status = status;
    m_implicitWidth = implicitWidth;
    m_implicitHeight = implicitHeight;
    if (widthChanged) notify("implicitWidth");
    if (heightChanged) notify("implicitHeight");
    if (statusChanged) notify("status"); // last: a handler sees the new size
}

void Image::reportOnce(const std::string& message) {
    // A lookup on the frames after the first: no copy of the message is made.
    if (m_reported.contains(message)) return;
    m_reported.insert(message);
    luaui::reportError(message);
}

const std::string& Image::source() const { return m_source; }
void Image::setSource(std::string source) { m_source = std::move(source); }
FillMode Image::fillMode() const { return m_fillMode; }
void Image::setFillMode(FillMode fillMode) { m_fillMode = fillMode; }
float Image::rounding() const { return m_rounding; }
void Image::setRounding(float rounding) { m_rounding = rounding; }
const std::optional<Color>& Image::tint() const { return m_tint; }
void Image::setTint(std::optional<Color> tint) { m_tint = tint; }
bool Image::smooth() const { return m_smooth; }
void Image::setSmooth(bool smooth) { m_smooth = smooth; }
const std::string& Image::alt() const { return m_alt; }
void Image::setAlt(std::string alt) { m_alt = std::move(alt); }
void Image::reload() {
    m_reload = true;
    requestFrame();
}

Image::Status Image::status() const { return m_status; }
double Image::implicitWidth() const { return m_implicitWidth; }
double Image::implicitHeight() const { return m_implicitHeight; }

ImVec2 Image::lastSize() const { return m_lastSize; }
const std::string& Image::resolvedSource() const { return m_resolved; }

} // namespace imlui
