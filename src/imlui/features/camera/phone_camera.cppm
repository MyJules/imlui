// What a phone's camera says of itself, in the feature's terms: how far its pictures are turned, which formats and
// rates it has, what the user reads as its name, and where the samples of a picture are. Nothing of Android's here, so
// what other phones say is tested on any machine.
export module imlui.features.camera.phone_camera;

import std;

import imlui.features.camera.backend;
import imlui.features.video.frame;

export namespace imlui::camera {

// ---- the turn

/// How far to turn a camera's picture to see it upright on the screen as it is held.
/// `sensor`: how far a picture is to be turned clockwise with the phone held its usual way, degrees (Android's
/// SENSOR_ORIENTATION). `display`: how far the screen's content is turned from there, degrees (Android's
/// Display.getRotation(): 90 with the phone turned to the left). A camera at the front looks the other way, so there
/// the phone's turn counts the other way round.
[[nodiscard]] video::Rotation pictureTurn(int sensor, int display, Facing facing);

// ---- formats and rates

/// A size the camera gives, and the shortest time from a picture to the next at that size.
struct PhoneSize {
    int width = 0;
    int height = 0;
    double shortest = 0; ///< seconds; 0: not said
};
/// The rates between which the camera chooses by the light, pictures a second.
struct RateRange {
    int least = 0;
    int most = 0;

    bool operator==(const RateRange&) const = default;
};

/// Each size with each rate that it is fast enough for, or with its own fastest where that is below all of them.
[[nodiscard]] std::vector<Format> phoneFormats(std::span<const PhoneSize> sizes, std::span<const RateRange> ranges);
/// The range to ask for to get `rate`; nullopt when there are none. Of several that reach it, the one that may take
/// about twice as long for a picture in the dark: longer makes motion jerky, shorter the picture dark.
[[nodiscard]] std::optional<RateRange> rangeFor(std::span<const RateRange> ranges, double rate);

// ---- names

/// "Front camera", "Back camera", "Camera"; from the second of a kind on with its number. Android has no names.
void nameByFacing(std::span<Device> devices);

// ---- pictures

/// A plane of a picture: `step` bytes from a sample to the next in a row, `stride` from a row to the next.
struct SampledPlane {
    std::span<const std::uint8_t> bytes{};
    int step = 1;
    int stride = 0;
};
/// A 4:2:0 picture whose planes lie anyhow (Android's YUV_420_888).
struct SampledPicture {
    int width = 0;
    int height = 0;
    SampledPlane y{};
    SampledPlane u{};
    SampledPlane v{};
};
/// The size, layout and planes of its frame, the rest as it is made. They point into the picture where a frame has such
/// a layout (Nv12, I420); else, as for NV21, U and V are sorted into `sorted`, which must live as long as the frame is
/// used. The message when a plane is shorter than the size takes.
[[nodiscard]] std::expected<video::Frame, std::string> frameOf(const SampledPicture& picture,
                                                               std::vector<std::uint8_t>& sorted);

} // namespace imlui::camera

module :private;

namespace imlui::camera {

namespace {

/// A rate counts as reached a little below it: 30 a second is said as 33.334 ms too.
constexpr double nearly = 0.99;

} // namespace

video::Rotation pictureTurn(int sensor, int display, Facing facing) {
    const int turned = facing == Facing::Front ? sensor + display : sensor - display;
    switch ((turned % 360 + 360) % 360 / 90) {
    case 1: return video::Rotation::Clockwise90;
    case 2: return video::Rotation::Clockwise180;
    case 3: return video::Rotation::Clockwise270;
    default: return video::Rotation::None;
    }
}

std::vector<Format> phoneFormats(std::span<const PhoneSize> sizes, std::span<const RateRange> ranges) {
    std::vector<Format> formats;
    for (const PhoneSize& size : sizes) {
        const double fastest = size.shortest > 0 ? 1 / size.shortest : 0;
        bool reached = false;
        for (const RateRange& range : ranges) {
            if (range.most <= 0 || (fastest > 0 && fastest < range.most * nearly)) continue;
            formats.push_back({.width = size.width, .height = size.height, .frameRate = double(range.most)});
            reached = true;
        }
        if (!reached) formats.push_back({.width = size.width, .height = size.height, .frameRate = fastest});
    }
    return formats;
}

std::optional<RateRange> rangeFor(std::span<const RateRange> ranges, double rate) {
    std::optional<RateRange> best;
    std::tuple<bool, double, double> bestScore;
    for (const RateRange& range : ranges) {
        const std::tuple score{range.most < rate * nearly, std::abs(range.most - rate),
                               std::abs(range.least - range.most / 2.0)};
        if (best && score >= bestScore) continue;
        best = range;
        bestScore = score;
    }
    return best;
}

void nameByFacing(std::span<Device> devices) {
    std::array<int, 3> seen{};
    for (Device& device : devices) {
        constexpr std::array<std::string_view, 3> names{"Camera", "Front camera", "Back camera"}; // as Facing
        const auto kind = static_cast<std::size_t>(device.facing);
        const int number = ++seen[kind];
        device.name = number == 1 ? std::string{names[kind]} : std::format("{} {}", names[kind], number);
    }
}

std::expected<video::Frame, std::string> frameOf(const SampledPicture& picture, std::vector<std::uint8_t>& sorted) {
    if (picture.width <= 0 || picture.height <= 0) return std::unexpected{std::string{"no size"}};
    const auto width = static_cast<std::size_t>(picture.width);
    const auto height = static_cast<std::size_t>(picture.height);
    const std::size_t pairs = (width + 1) / 2;
    const std::size_t pairRows = (height + 1) / 2;
    // The last row may end with its last sample.
    const auto holds = [](const SampledPlane& plane, std::size_t columns, std::size_t rows) {
        if (plane.step <= 0 || plane.stride <= 0) return false;
        const auto step = static_cast<std::size_t>(plane.step);
        const auto stride = static_cast<std::size_t>(plane.stride);
        const std::size_t row = (columns - 1) * step + 1;
        return stride >= row && plane.bytes.size() >= (rows - 1) * stride + row;
    };
    const auto& [y, u, v] = std::tie(picture.y, picture.u, picture.v);
    if (y.step != 1) return std::unexpected{std::string{"a brightness that isn't in one piece"}};
    if (!holds(y, width, height) || !holds(u, pairs, pairRows) || !holds(v, pairs, pairRows))
        return std::unexpected{std::string{"a picture cut short"}};

    video::Frame frame{.width = picture.width, .height = picture.height};
    frame.planes[0] = {.data = y.bytes.data(), .stride = y.stride};
    if (u.step == 1 && v.step == 1) {
        frame.layout = video::PixelLayout::I420;
        frame.planes[1] = {.data = u.bytes.data(), .stride = u.stride};
        frame.planes[2] = {.data = v.bytes.data(), .stride = v.stride};
        return frame;
    }
    frame.layout = video::PixelLayout::Nv12;
    if (u.step == 2 && v.step == 2 && u.stride == v.stride && v.bytes.data() == u.bytes.data() + 1) {
        frame.planes[1] = {.data = u.bytes.data(), .stride = u.stride};
        return frame;
    }
    sorted.resize(pairs * 2 * pairRows);
    for (std::size_t row = 0; row < pairRows; ++row) {
        const std::uint8_t* const fromU = u.bytes.data() + row * static_cast<std::size_t>(u.stride);
        const std::uint8_t* const fromV = v.bytes.data() + row * static_cast<std::size_t>(v.stride);
        std::uint8_t* const to = sorted.data() + row * pairs * 2;
        for (std::size_t x = 0; x < pairs; ++x) {
            to[x * 2] = fromU[x * static_cast<std::size_t>(u.step)];
            to[x * 2 + 1] = fromV[x * static_cast<std::size_t>(v.step)];
        }
    }
    frame.planes[1] = {.data = sorted.data(), .stride = static_cast<std::ptrdiff_t>(pairs * 2)};
    return frame;
}

} // namespace imlui::camera
