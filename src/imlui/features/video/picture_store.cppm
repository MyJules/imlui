// The pictures taken (imlui.features.video.picture) that are still held, and the mount that serves them to an `Image` as
// `picture:/<number>.png`. A name is good while its picture is held; what an image cache decoded from it stays there as
// any image does.
export module imlui.features.video.picture_store;

import std;

import imlui.diag.cache_registry;
import imlui.features.video.picture;
import imlui.log;
import imlui.resources.mount;

export namespace imlui::video {

/// Gives `picture` its number, and its name for as long as the result (or a copy) lives. Any thread.
[[nodiscard]] std::shared_ptr<const Picture> holdPicture(Picture picture);
/// The resource name of the held one with this number.
[[nodiscard]] std::string pictureName(std::uint64_t number);
/// The pixels of every held one, bytes.
[[nodiscard]] std::size_t heldPictureBytes();

/// Where a program that links the feature mounts pictureMount().
inline constexpr std::string_view pictureFolder = "picture:/";
/// The held pictures as files.
[[nodiscard]] std::shared_ptr<Mount> pictureMount();

} // namespace imlui::video

module :private;

namespace imlui::video {

namespace {

struct HeldPictures {
    std::mutex mutex;
    std::map<std::string, std::weak_ptr<const Picture>, std::less<>> byFile;
    std::uint64_t count = 0;
    std::size_t bytes = 0;
};

/// Shared with every picture, whose last holder may be a thread that outlives the program's statics.
const std::shared_ptr<HeldPictures>& heldPictures() {
    static const auto held = std::make_shared<HeldPictures>();
    return held;
}

std::string pictureFile(std::uint64_t number) { return std::format("{}.png", number); }

const bool heldPicturesRegistered =
    diag::registerCache("video.pictures", diag::Bound::ownedByScript(), [](const diag::CacheContext&) {
        HeldPictures& held = *heldPictures();
        const std::scoped_lock lock{held.mutex};
        return diag::CacheSize{.entries = held.byFile.size(), .bytes = held.bytes};
    });

class PictureMount final : public Mount {
public:
    [[nodiscard]] std::optional<ResourceData> read(std::string_view path) const override {
        const auto picture = find(path);
        if (!picture) { // the Image that asked says only that there is none
            log::warn("{}{}: its Picture was released, or let go: keep it until an Image has shown it", pictureFolder,
                      path);
            return std::nullopt;
        }
        auto png = std::make_shared<const std::vector<std::byte>>(plainPng(*picture));
        const std::span<const std::byte> bytes = *png;
        return ResourceData{bytes, std::move(png)};
    }
    [[nodiscard]] bool exists(std::string_view path) const override { return path.empty() || find(path); }
    [[nodiscard]] std::vector<std::string> list(std::string_view path) const override {
        HeldPictures& held = *heldPictures();
        const std::scoped_lock lock{held.mutex};
        return path.empty() ? std::vector<std::string>{std::from_range, held.byFile | std::views::keys}
                            : std::vector<std::string>{};
    }
    [[nodiscard]] std::optional<ResourceTime> modified(std::string_view) const override { return std::nullopt; }
    [[nodiscard]] bool mayChange() const override { return false; } // a name never has another picture
    [[nodiscard]] std::string origin() const override { return "pictures taken"; }

private:
    static std::shared_ptr<const Picture> find(std::string_view path) {
        HeldPictures& held = *heldPictures();
        const std::scoped_lock lock{held.mutex};
        const auto it = held.byFile.find(path);
        return it == held.byFile.end() ? nullptr : it->second.lock();
    }
};

} // namespace

std::shared_ptr<const Picture> holdPicture(Picture picture) {
    const std::shared_ptr<HeldPictures>& held = heldPictures();
    const std::size_t bytes = picture.pixels.size();
    const std::scoped_lock lock{held->mutex};
    picture.number = ++held->count;
    const std::shared_ptr<const Picture> made{new Picture{std::move(picture)}, [held, bytes](const Picture* gone) {
                                                  {
                                                      const std::scoped_lock leaving{held->mutex};
                                                      held->byFile.erase(pictureFile(gone->number));
                                                      held->bytes -= bytes;
                                                  }
                                                  delete gone;
                                              }};
    held->byFile.emplace(pictureFile(made->number), made);
    held->bytes += bytes;
    return made;
}

std::string pictureName(std::uint64_t number) { return std::string{pictureFolder} + pictureFile(number); }

std::size_t heldPictureBytes() {
    HeldPictures& held = *heldPictures();
    const std::scoped_lock lock{held.mutex};
    return held.bytes;
}

std::shared_ptr<Mount> pictureMount() { return std::make_shared<PictureMount>(); }

} // namespace imlui::video
