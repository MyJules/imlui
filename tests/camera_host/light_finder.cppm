// How an app's own C++ looks at a Camera's pictures: the example of docs/extending.md ("Reading a camera's pictures in your
// own C++"), which the camera host shows a real camera to and web.camera a browser's. What it finds is simple on
// purpose: how bright the picture is, and where it is brightest. A decoder of QR codes would sit in its look().
export module imlui.test.light_finder;

import std;
import imlui;
import imlui.features.camera.frame_listener;

export namespace imlui::test {

/// A place in the picture as it is shown: 0, 0 is its top left corner, 1, 1 its bottom right one.
struct Spot {
    double x = 0.5;
    double y = 0.5;
};

} // namespace imlui::test

template <>
struct imlui::LuaFields<imlui::test::Spot> {
    using T = imlui::test::Spot;
    static constexpr std::string_view name = "Spot";
    static constexpr std::tuple fields{field("x", &T::x), field("y", &T::y)};
};

export namespace imlui::test {

class LightFinder final : public ScriptObject {
public:
    static void declare(TypeBuilder<LightFinder>& type);

    [[nodiscard]] const camera::FrameListener& listener() const { return m_listener; }
    [[nodiscard]] double brightness() const { return m_brightness.get(); }
    [[nodiscard]] Spot spot() const { return m_spot.get(); }
    [[nodiscard]] const std::string& picture() const { return m_picture.get(); }

private:
    /// On the listener's thread.
    void look(const camera::CameraFrame& frame);

    Live<double> m_brightness{*this, "brightness"};
    Live<Spot> m_spot{*this, "spot"};
    Live<std::string> m_picture{*this, "picture"};
    // The last member, so that it goes first: its functions use the others.
    camera::FrameListener m_listener{
        {.perSecond = 8,
         .longestSide = 640,
         .frame = [this](const camera::CameraFrame& frame) { look(frame); },
         .started = [this](int width, int height) { m_picture.set(std::format("{} x {}", width, height)); },
         .stopped = [this] { m_picture.set(""); }}};
};

} // namespace imlui::test

module :private;

namespace imlui::test {

void LightFinder::declare(TypeBuilder<LightFinder>& type) {
    type.property("listener", &LightFinder::listener)
        .doc("For a `Camera`'s `frameListener`.")
        .property("brightness", &LightFinder::brightness)
        .doc("Of the whole picture, 0 to 1.")
        .property("spot", &LightFinder::spot)
        .doc("Where it is brightest.")
        .property("picture", &LightFinder::picture)
        .doc("The size of the pictures looked at, `\"640 x 360\"`; `\"\"` while there are none.");
}

void LightFinder::look(const camera::CameraFrame& frame) {
    constexpr int across = 16;
    constexpr int down = 9;
    std::array<std::int64_t, across * down> sums{};
    const auto width = static_cast<std::size_t>(frame.width);
    for (int y = 0; y < frame.height; ++y) {
        const auto row = frame.grey.subspan(static_cast<std::size_t>(y) * width, width);
        const int first = y * down / frame.height * across;
        for (int x = 0; x < frame.width; ++x)
            sums[static_cast<std::size_t>(first + x * across / frame.width)] += row[static_cast<std::size_t>(x)];
    }
    const auto sum = static_cast<double>(std::ranges::fold_left(sums, std::int64_t{0}, std::plus{}));
    m_brightness.set(sum / (255.0 * static_cast<double>(frame.grey.size())));
    const auto brightest = static_cast<int>(std::ranges::max_element(sums) - sums.begin());
    const double x = (brightest % across + 0.5) / across;
    m_spot.set({.x = frame.shownMirrored ? 1 - x : x, .y = (brightest / across + 0.5) / down});
}

} // namespace imlui::test
