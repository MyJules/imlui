// Which of a camera's formats a wish means.
export module imlui.features.camera.formats;

import std;

import imlui.features.camera.backend;

export namespace imlui::camera {

/// What `any` aims at: sharp enough for a preview, and a rate that looks smooth in ordinary light.
inline constexpr Format usualFormat{.width = 1280, .height = 720, .frameRate = 30};

/// The index in `formats` of the one nearest to `wish`; nullopt when there are none.
///  * A size asked for: the nearest size, then the rate nearest to the one asked for (or the usual).
///  * None: first a rate that reaches the one asked for (or looks smooth), then the size nearest to the usual, then the
///    nearest rate. A webcam often has its largest sizes at a few pictures a second only.
[[nodiscard]] std::optional<std::size_t> chooseFormat(std::span<const Format> formats, const Wish& wish);

/// `formats` as a Device lists them: by size, then rate, each once. Rates are rounded to a thousandth (29.97).
[[nodiscard]] std::vector<Format> listed(std::vector<Format> formats);

/// The camera `wanted` names among `devices`: "default" the first, "front" and "back" the first that looks there, else
/// the first of which it isn't known (a desktop's), otherwise the one with that id. Null for none.
[[nodiscard]] const Device* chooseDevice(std::span<const Device> devices, std::string_view wanted);

/// Where the camera `wanted` names is to look: Unknown unless it is "front" or "back".
[[nodiscard]] Facing wantedFacing(std::string_view wanted);

/// The camera `wanted` names while the one with the id `current` is on: that one as long as it is there, though another
/// came before it; but not when it is known by now to look the other way than wanted, and there is one that doesn't.
[[nodiscard]] const Device* keepDevice(std::span<const Device> devices, std::string_view wanted,
                                       std::string_view current);

} // namespace imlui::camera

module :private;

namespace imlui::camera {

namespace {

/// Below it motion looks jerky. A little under 24, for 23.976.
constexpr double smoothRate = 23.9;

/// How far a size is from another, 0 for the same: each side by its ratio, so half and twice are as far.
double sizeDistance(const Format& format, int width, int height) {
    const auto apart = [](int a, int b) { return std::abs(std::log(static_cast<double>(a) / b)); };
    return apart(format.width, width) + apart(format.height, height);
}

} // namespace

std::optional<std::size_t> chooseFormat(std::span<const Format> formats, const Wish& wish) {
    const bool sized = wish.width > 0 && wish.height > 0;
    const int width = sized ? wish.width : usualFormat.width;
    const int height = sized ? wish.height : usualFormat.height;
    const double rate = wish.frameRate > 0 ? wish.frameRate : usualFormat.frameRate;
    const double enough = wish.frameRate > 0 ? wish.frameRate * 0.99 : smoothRate;
    std::optional<std::size_t> best;
    std::tuple<bool, double, double> bestScore;
    for (std::size_t i = 0; i < formats.size(); ++i) {
        const Format& format = formats[i];
        if (format.width <= 0 || format.height <= 0) continue;
        const std::tuple score{!sized && format.frameRate < enough, sizeDistance(format, width, height),
                               std::abs(format.frameRate - rate)};
        if (best && score >= bestScore) continue;
        best = i;
        bestScore = score;
    }
    return best;
}

std::vector<Format> listed(std::vector<Format> formats) {
    for (Format& format : formats)
        format.frameRate = std::round(format.frameRate * 1000) / 1000;
    const auto order = [](const Format& f) { return std::tuple{f.width * f.height, f.width, f.frameRate}; };
    std::ranges::sort(formats, {}, order);
    const auto again = std::ranges::unique(formats);
    formats.erase(again.begin(), again.end());
    return formats;
}

const Device* chooseDevice(std::span<const Device> devices, std::string_view wanted) {
    const auto first = [&](auto&& matches) -> const Device* {
        const auto it = std::ranges::find_if(devices, matches);
        return it == devices.end() ? nullptr : &*it;
    };
    if (wanted == "default") return devices.empty() ? nullptr : &devices.front();
    if (wanted == "front" || wanted == "back") {
        const Facing facing = wantedFacing(wanted);
        const Device* const there = first([&](const Device& d) { return d.facing == facing; });
        return there ? there : first([](const Device& d) { return d.facing == Facing::Unknown; });
    }
    return first([&](const Device& d) { return d.id == wanted; });
}

Facing wantedFacing(std::string_view wanted) {
    if (wanted == "front") return Facing::Front;
    return wanted == "back" ? Facing::Back : Facing::Unknown;
}

const Device* keepDevice(std::span<const Device> devices, std::string_view wanted, std::string_view current) {
    const auto on = std::ranges::find(devices, current, &Device::id);
    const Device* const chosen = chooseDevice(devices, wanted);
    if (on == devices.end()) return chosen;
    const Facing facing = wantedFacing(wanted);
    const bool wrong = facing != Facing::Unknown && on->facing != Facing::Unknown && on->facing != facing;
    return wrong && chosen && chosen->facing == facing ? chosen : &*on;
}

} // namespace imlui::camera
