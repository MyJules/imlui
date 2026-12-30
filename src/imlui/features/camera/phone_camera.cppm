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

// ---- brightness

/// How much brighter or darker a camera can be told to make its pictures: a count of steps of `step` EV each.
struct ExposureSteps {
    int least = 0;
    int most = 0;
    double step = 0;

    bool operator==(const ExposureSteps&) const = default;
};
/// Its Abilities' minExposure and maxExposure, 0 and 0 where it says nothing that can be used.
void describeExposure(const ExposureSteps& steps, Abilities& abilities);
/// The count nearest to `ev`.
[[nodiscard]] int stepsOf(const ExposureSteps& steps, double ev);

// ---- zoom and focus, on the sensor

/// Of its pixels; `right` and `bottom` are the first beyond it.
struct SensorArea {
    int left = 0;
    int top = 0;
    int right = 0;
    int bottom = 0;

    bool operator==(const SensorArea&) const = default;
};
/// The middle of `whole`, 1 / zoom of each side.
[[nodiscard]] SensorArea zoomedArea(const SensorArea& whole, double zoom);
/// Where to focus for a point of a picture of `width` x `height`, not turned. `seen`: the area the camera makes its
/// pictures of, of which one with other proportions shows the middle.
[[nodiscard]] SensorArea focusArea(const SensorArea& seen, int width, int height, PicturePoint point);

// ---- photos

/// The size of the photos to have the camera take for a stream of `width` x `height`: of what the stream shows (a photo
/// of other proportions shows more at two sides) the most pixels, up to mostStillPixels. nullopt: none has more than
/// the stream.
[[nodiscard]] std::optional<PhoneSize> stillSize(std::span<const PhoneSize> sizes, int width, int height);
/// A picture of it takes 100 MB, twice that while it is made. A sensor with more has smaller ones too.
inline constexpr double mostStillPixels = 25e6;
/// A turn in degrees, clockwise.
[[nodiscard]] int degreesOf(video::Rotation turn);

// ---- its light

/// What the camera says of its exposure (Android's AE_STATE).
enum class Metering {
    Unknown,   ///< nothing: an old device
    Searching, ///< it changes still
    Settled,
    TooDark,  ///< settled, and too dark without a light
    Flashing, ///< it works out its flash
};
/// Whether a picture is lit well by the camera's light. The pictures right after it went on still say "settled", of
/// before.
class LightWatch {
public:
    /// A picture taken at `time` (seconds), whether the light was on for it.
    void picture(bool light, Metering metering, double time);
    [[nodiscard]] Exposure exposure() const { return m_exposure; }

private:
    Exposure m_exposure;
    std::optional<double> m_litSince;
};

/// Whether the flash for a photo is worked out: the camera is asked to (Android's precapture), flashes shortly, and
/// what it says turns to Flashing and then to something else.
class FlashWatch {
public:
    /// The picture of `time` (seconds) is the one it was asked with.
    void begin(double time);
    /// Each picture after that, and that one.
    void picture(Metering metering, double time);
    /// The photo can be taken.
    [[nodiscard]] bool ready() const { return m_ready; }

private:
    std::optional<double> m_since;
    bool m_flashed = false;
    bool m_ready = false;
};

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

/// The side of what is focused on, of the picture's shorter one: about a fingertip's.
constexpr double focusSize = 0.15;
/// How long the light is on (seconds) before the camera's word for the exposure counts, and before it is taken for
/// settled whatever is said.
constexpr double lightNoticed = 0.4;
constexpr double lightSettles = 1.5;
/// How long (seconds) after a camera was asked to work out its flash one that says nothing of it, but is settled, has
/// done so; and any other.
constexpr double flashNoticed = 0.5;
constexpr double flashSettles = 3.0;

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

void describeExposure(const ExposureSteps& steps, Abilities& abilities) {
    const bool usable = steps.step > 0 && steps.least <= 0 && steps.most >= 0;
    abilities.minExposure = usable ? steps.least * steps.step : 0.0;
    abilities.maxExposure = usable ? steps.most * steps.step : 0.0;
}

int stepsOf(const ExposureSteps& steps, double ev) {
    if (!(steps.step > 0) || steps.least > steps.most) return 0;
    return static_cast<int>(std::lround(std::clamp(ev / steps.step, double(steps.least), double(steps.most))));
}

SensorArea zoomedArea(const SensorArea& whole, double zoom) {
    const int width = whole.right - whole.left;
    const int height = whole.bottom - whole.top;
    const int seenWidth = static_cast<int>(width / std::max(zoom, 1.0));
    const int seenHeight = static_cast<int>(height / std::max(zoom, 1.0));
    const int left = whole.left + (width - seenWidth) / 2;
    const int top = whole.top + (height - seenHeight) / 2;
    return {.left = left, .top = top, .right = left + seenWidth, .bottom = top + seenHeight};
}

SensorArea focusArea(const SensorArea& seen, int width, int height, PicturePoint point) {
    const double across = seen.right - seen.left;
    const double down = seen.bottom - seen.top;
    if (width <= 0 || height <= 0 || across <= 0 || down <= 0) return seen;
    // Sensor pixels for one of the picture: it is as large as fits.
    const double scale = std::min(across / width, down / height);
    const double shownWidth = width * scale;
    const double shownHeight = height * scale;
    const double half = std::min(shownWidth, shownHeight) * focusSize / 2;
    const double left = seen.left + (across - shownWidth) / 2;
    const double top = seen.top + (down - shownHeight) / 2;
    // Whole, also at the picture's edge.
    const double x = std::clamp(left + double{point.x} * shownWidth, left + half, left + shownWidth - half);
    const double y = std::clamp(top + double{point.y} * shownHeight, top + half, top + shownHeight - half);
    return {.left = static_cast<int>(x - half),
            .top = static_cast<int>(y - half),
            .right = static_cast<int>(x + half),
            .bottom = static_cast<int>(y + half)};
}

void LightWatch::picture(bool light, Metering metering, double time) {
    if (!light) {
        m_litSince.reset();
        m_exposure = {.dark = metering == Metering::TooDark};
        return;
    }
    if (!m_litSince) m_litSince = time;
    const double on = time - *m_litSince;
    const bool settled = metering == Metering::Settled || metering == Metering::TooDark;
    if ((settled && on >= lightNoticed) || on >= lightSettles) m_exposure.lit = true;
}

std::optional<PhoneSize> stillSize(std::span<const PhoneSize> sizes, int width, int height) {
    if (width <= 0 || height <= 0) return std::nullopt;
    std::optional<PhoneSize> best;
    double most = double{1} * width * height;
    for (const PhoneSize& size : sizes) {
        if (double{1} * size.width * size.height > mostStillPixels) continue;
        const double shown = std::min<double>(size.width, double(size.height) * width / height) *
                             std::min<double>(size.height, double(size.width) * height / width);
        if (shown <= most) continue;
        most = shown;
        best = size;
    }
    return best;
}

int degreesOf(video::Rotation turn) { return static_cast<int>(std::to_underlying(turn)) * 90; }

void FlashWatch::begin(double time) {
    *this = {};
    m_since = time;
}

void FlashWatch::picture(Metering metering, double time) {
    if (!m_since || m_ready) return;
    const double after = time - *m_since;
    if (metering == Metering::Flashing)
        m_flashed = true;
    else if (m_flashed)
        m_ready = metering != Metering::Searching;
    else if (metering != Metering::Searching)
        m_ready = after >= flashNoticed;
    if (after >= flashSettles) m_ready = true;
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
