// Where the user's pictures and videos are, on this platform: how one more gets there. Implemented by
// platform/folders.cpp (a desktop's folders), platform/android.cpp (MediaStore) and platform/web.cpp (a browser's
// downloads); imlui.features.gallery has the work on top. On any thread, a worker's: all of it may wait for a disk.
export module imlui.features.gallery.platform;

import std;

export namespace imlui::gallery {

enum class Kind { Picture, Video };

/// What is to be made.
struct NewItem {
    Kind kind = Kind::Picture;
    std::string name{};  ///< with its ending, which tells what it is
    std::string album{}; ///< the folder in the user's pictures or videos; "": none
    /// When the picture or video was made, for a file's own time (Android keeps its own).
    std::filesystem::file_time_type made = std::filesystem::file_time_type::clock::now();
    /// In place of the user's, on a desktop: a UI test's. Elsewhere there is none, and makeItem() fails with one.
    std::filesystem::path testFolder{};
};

/// What was made: the value of saveToGallery()'s future.
struct GalleryItem {
    std::string path{}; ///< full; content:// on Android; in a browser the download's name
    std::string name{}; ///< the one it got: another than it was to have when that was taken
    std::string album{};
};

/// An item being written, which nobody sees until finish(). Destroyed before: nothing is left of it.
class ItemWriter {
public:
    ItemWriter() = default;
    virtual ~ItemWriter() = default;
    ItemWriter(const ItemWriter&) = delete;
    ItemWriter& operator=(const ItemWriter&) = delete;
    ItemWriter(ItemWriter&&) = delete;
    ItemWriter& operator=(ItemWriter&&) = delete;

    /// "" or why not.
    [[nodiscard]] virtual std::string write(std::string_view bytes) = 0;
    /// The last call: it is on the disk and in the gallery, or why not.
    [[nodiscard]] virtual std::expected<GalleryItem, std::string> finish() = 0;
};

/// Why makeItem() fails with a testFolder where the user's gallery is no folder.
inline constexpr std::string_view noTestFolder = "a test's gallery is a folder, which this platform's isn't";

[[nodiscard]] std::expected<std::unique_ptr<ItemWriter>, std::string> makeItem(const NewItem& item);

/// Makes the item of `file` itself, which is gone from its place then, without copying it. Nothing when it can't be: it
/// has to be copied.
[[nodiscard]] std::optional<GalleryItem> moveIn(const std::filesystem::path& file, const NewItem& item);

/// How often a name is tried again with the next number.
inline constexpr int mostNumbers = 10'000;

/// `name` with a number before its ending: "photo (2).jpg". The first is the name itself.
[[nodiscard]] std::string numberedName(std::string_view name, int number);

} // namespace imlui::gallery

module :private;

namespace imlui::gallery {

std::string numberedName(std::string_view name, int number) {
    if (number <= 1) return std::string{name};
    const std::size_t dot = std::min(name.rfind('.'), name.size());
    return std::format("{} ({}){}", name.substr(0, dot), number, name.substr(dot));
}

} // namespace imlui::gallery
