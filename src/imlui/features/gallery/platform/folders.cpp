// imlui.features.gallery.platform on a desktop: a file in the user's folder for pictures or videos
// (imlui.features.gallery.user_folders), in the album's folder there. Its name is taken first, by an empty file that only
// one can make; the contents are written next to it and then take its place, so a gallery that watches the folder sees
// no half of one, and nothing is written over.
module imlui.features.gallery.platform;

import std;

import imlui.features.gallery.user_folders;
import imlui.platform.atomic_file;

namespace imlui::gallery {

namespace {

namespace fs = std::filesystem;

fs::path pathOf(std::string_view utf8) { return {std::u8string{utf8.begin(), utf8.end()}}; }

std::string galleryUtf8(const fs::path& path) {
    const std::u8string text = path.u8string();
    return {text.begin(), text.end()};
}

/// The folder for `item`, made when it isn't there.
std::expected<fs::path, std::string> folderFor(const NewItem& item) {
    std::optional<fs::path> folder = item.testFolder.empty()
                                         ? userFolder(item.kind)
                                         : item.testFolder / (item.kind == Kind::Picture ? "Pictures" : "Videos");
    if (!folder)
        return std::unexpected{std::format("the system names no folder for {}",
                                           item.kind == Kind::Picture ? "pictures" : "videos")};
    if (!item.album.empty()) *folder /= pathOf(item.album);
    std::error_code ec;
    fs::create_directories(*folder, ec);
    if (!fs::is_directory(*folder, ec))
        return std::unexpected{std::format("there is no folder '{}' and it can't be made", galleryUtf8(*folder))};
    return *folder;
}

/// A name in a folder that is this one's: an empty file, removed again unless keep() is called.
class TakenName {
public:
    TakenName(const fs::path& folder, const NewItem& item) {
        for (int number = 1; number <= mostNumbers; ++number) {
            m_name = numberedName(item.name, number);
            fs::path file = folder / pathOf(m_name);
            if (std::ofstream{file, std::ios::binary | std::ios::noreplace}.is_open()) {
                m_file = std::move(file);
                return;
            }
            std::error_code ec;
            if (!fs::exists(fs::symlink_status(file, ec))) return; // not taken: the folder takes no file
        }
    }
    ~TakenName() {
        std::error_code ec;
        if (!m_file.empty() && !m_kept) fs::remove(m_file, ec);
    }
    TakenName(const TakenName&) = delete;
    TakenName& operator=(const TakenName&) = delete;
    TakenName(TakenName&&) = delete;
    TakenName& operator=(TakenName&&) = delete;

    [[nodiscard]] bool taken() const { return !m_file.empty(); }

    /// Puts `file`, of the same disk, there: "" or why not.
    [[nodiscard]] std::string fill(const fs::path& file) {
        std::error_code ec;
        const bool moved = platform::retryWhileHeld(m_file, [&] {
            fs::rename(file, m_file, ec);
            return !ec;
        });
        m_kept = moved;
        return moved ? std::string{} : ec.message();
    }
    [[nodiscard]] GalleryItem item(std::string album) const {
        return {.path = galleryUtf8(m_file), .name = m_name, .album = std::move(album)};
    }

private:
    std::string m_name;
    fs::path m_file; ///< empty: none was to be had
    bool m_kept = false;
};

std::string noFileIn(const fs::path& folder) {
    return std::format("the folder '{}' takes no new file", galleryUtf8(folder));
}

class FileWriter final : public ItemWriter {
public:
    FileWriter(const fs::path& folder, const NewItem& item)
        : m_name{folder, item}, m_album{item.album}, m_made{item.made} {
        if (!m_name.taken()) return;
        static std::atomic<unsigned> writers = 0;
        // Hidden on Linux; the ending is no picture's.
        m_file = folder / std::format(".imlui-{:08x}{}.partial", std::random_device{}(), ++writers);
        m_out.open(m_file, std::ios::binary | std::ios::noreplace);
    }
    ~FileWriter() override {
        m_out.close();
        std::error_code ec;
        if (!m_file.empty()) fs::remove(m_file, ec); // finished: it isn't there any more
    }
    FileWriter(const FileWriter&) = delete;
    FileWriter& operator=(const FileWriter&) = delete;
    FileWriter(FileWriter&&) = delete;
    FileWriter& operator=(FileWriter&&) = delete;

    [[nodiscard]] bool opened() const { return m_out.is_open(); }

    std::string write(std::string_view bytes) override {
        m_out.write(bytes.data(), std::ssize(bytes));
        return m_out ? std::string{} : std::string{notWritten};
    }
    std::expected<GalleryItem, std::string> finish() override {
        m_out.close();
        if (!m_out) return std::unexpected{std::string{notWritten}};
        std::error_code ec;
        fs::last_write_time(m_file, m_made, ec); // a gallery sorts by it; without, it is now's
        // Before it has the name, and before one that is moved is removed: a power cut leaves one of the two whole.
        if (std::string error = platform::flushToDisk(m_file); !error.empty()) return std::unexpected{std::move(error)};
        if (std::string error = m_name.fill(m_file); !error.empty()) return std::unexpected{std::move(error)};
        return m_name.item(m_album);
    }

private:
    static constexpr std::string_view notWritten = "the disk didn't take it: it may be full";

    TakenName m_name;
    std::string m_album;
    fs::file_time_type m_made;
    fs::path m_file;
    std::ofstream m_out;
};

} // namespace

std::expected<std::unique_ptr<ItemWriter>, std::string> makeItem(const NewItem& item) {
    const auto folder = folderFor(item);
    if (!folder) return std::unexpected{folder.error()};
    auto writer = std::make_unique<FileWriter>(*folder, item);
    if (!writer->opened()) return std::unexpected{noFileIn(*folder)};
    return writer;
}

std::optional<GalleryItem> moveIn(const fs::path& file, const NewItem& item) {
    const auto folder = folderFor(item);
    // Of another drive it would be a copy, without its progress and an end to it.
    if (!folder || folder->root_name() != file.root_name()) return std::nullopt;
    TakenName name{*folder, item};
    if (!name.taken() || !name.fill(file).empty()) return std::nullopt;
    return name.item(item.album);
}

} // namespace imlui::gallery
