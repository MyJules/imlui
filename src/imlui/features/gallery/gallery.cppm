// The gallery: a picture or a video put where the user's others are (imlui.features.gallery.platform), on a worker
// thread, piece by piece, so a long video is never in memory whole. Main thread.
export module imlui.features.gallery;

import std;

import lua;
import imlui.features.gallery.platform;
import imlui.runtime.background;
import imlui.types.future;
import imlui.types.lua_convert;
import imlui.types.lua_types;

export namespace imlui::gallery {

/// A finished file, by its full path.
struct SourceFile {
    std::filesystem::path path{};
    bool move = false; ///< it is gone from its place once it is in the gallery
};

/// What an item is made of: a file, or its bytes.
using Source = std::variant<SourceFile, std::string>;

/// The future fails with what went wrong, and nothing is left in the gallery then, nor when it is cancelled. Its
/// progress is the share that is copied.
[[nodiscard]] Future<GalleryItem> saveToGallery(NewItem item, Source source);

/// What a file's name says it is, by its ending in any case; nullopt: neither.
[[nodiscard]] std::optional<Kind> kindOf(std::string_view name);

/// On: nothing goes to the user's gallery, what is saved is only noted (UI tests). Off: and what was noted is forgotten.
void setInjected(bool on);
struct SavedItem {
    GalleryItem item{};
    std::uint64_t size = 0; ///< bytes
};
/// What was noted, the first one first.
[[nodiscard]] std::vector<SavedItem> injectedItems();

} // namespace imlui::gallery

export namespace imlui {

/// Here, where its futures are made: they push it. (By hand, as clang 22.1.7 crashes on the module that
/// imports a LuaFields of it.)
template <>
struct LuaConvert<gallery::GalleryItem> {
    static constexpr std::string_view name = "GalleryItem";
    /// The class is in the feature's editor definitions (resources/definitions/features/gallery.lua).
    static std::string luaType(LuaTypes&) { return "GalleryItem"; }
    static void push(lua::State* state, const gallery::GalleryItem& item);
};

} // namespace imlui

module :private;

namespace imlui::gallery {

namespace {

namespace fs = std::filesystem;

/// At a time: enough that the calls cost nothing, and soon over when it is cancelled.
constexpr std::size_t pieceBytes = std::size_t{1} << 20;

/// The gallery of a UI test.
struct Injected {
    std::mutex mutex;
    std::vector<SavedItem> items{};
};
std::shared_ptr<Injected>& injected() {
    static std::shared_ptr<Injected> current; // the main thread's; a save keeps the one it began with
    return current;
}

class InjectedWriter final : public ItemWriter {
public:
    InjectedWriter(std::shared_ptr<Injected> gallery, NewItem item)
        : m_gallery{std::move(gallery)}, m_item{std::move(item)} {}

    std::string write(std::string_view bytes) override {
        m_size += bytes.size();
        return {};
    }
    std::expected<GalleryItem, std::string> finish() override {
        const std::scoped_lock lock{m_gallery->mutex};
        const auto pathOf = [&](const std::string& name) {
            return std::format("/gallery/{}/{}{}{}", m_item.kind == Kind::Picture ? "Pictures" : "Videos", m_item.album,
                               m_item.album.empty() ? "" : "/", name);
        };
        std::string name = m_item.name;
        for (int number = 2; std::ranges::contains(m_gallery->items, pathOf(name),
                                                   [](const SavedItem& saved) { return saved.item.path; });
             ++number)
            name = numberedName(m_item.name, number);
        GalleryItem item{.path = pathOf(name), .name = name, .album = m_item.album};
        m_gallery->items.push_back({.item = item, .size = m_size});
        return item;
    }

private:
    std::shared_ptr<Injected> m_gallery;
    NewItem m_item;
    std::uint64_t m_size = 0;
};

using Outcome = std::expected<GalleryItem, std::string>;

/// Copies `file` through `writer`; nothing when it was cancelled.
std::optional<Outcome> copyFile(std::ifstream& in, std::uint64_t size, ItemWriter& writer,
                                const std::function<bool()>& cancelled, const std::function<void(double)>& progress) {
    std::string piece(static_cast<std::size_t>(std::min<std::uint64_t>(size, pieceBytes)), '\0');
    for (std::uint64_t done = 0; done < size;) {
        if (cancelled()) return std::nullopt;
        in.read(piece.data(), std::ssize(piece));
        const auto got = static_cast<std::size_t>(in.gcount());
        if (got == 0) return std::unexpected{std::string{"it can't be read to its end"}};
        if (std::string error = writer.write({piece.data(), got}); !error.empty())
            return std::unexpected{std::move(error)};
        done += got;
        progress(std::min(1.0, static_cast<double>(done) / static_cast<double>(size)));
    }
    if (cancelled()) return std::nullopt;
    return writer.finish();
}

/// On a worker thread. Nothing when it was cancelled.
std::optional<Outcome> save(NewItem& item, const Source& source, const std::shared_ptr<Injected>& noted,
                            const std::function<bool()>& cancelled, const std::function<void(double)>& progress) {
    const auto begin = [&]() -> std::expected<std::unique_ptr<ItemWriter>, std::string> {
        if (noted) return std::make_unique<InjectedWriter>(noted, item);
        return makeItem(item);
    };
    if (const auto* const bytes = std::get_if<std::string>(&source)) {
        auto writer = begin();
        if (!writer) return std::unexpected{std::move(writer.error())};
        if (std::string error = (*writer)->write(*bytes); !error.empty()) return std::unexpected{std::move(error)};
        if (cancelled()) return std::nullopt;
        return (*writer)->finish();
    }

    const SourceFile& file = std::get<SourceFile>(source);
    std::error_code ec;
    if (!fs::is_regular_file(file.path, ec)) return std::unexpected{std::string{"there is no such file"}};
    const std::uint64_t size = fs::file_size(file.path, ec);
    if (ec) return std::unexpected{ec.message()};
    if (size == 0) return std::unexpected{std::string{"the file is empty"}};
    if (const auto made = fs::last_write_time(file.path, ec); !ec) item.made = made;
    if (file.move && !noted && !fs::is_symlink(file.path, ec)) // a link is only its name
        if (std::optional<GalleryItem> moved = moveIn(file.path, item)) return std::move(*moved);
    std::ifstream in{file.path, std::ios::binary};
    if (!in) return std::unexpected{std::string{"the file can't be read"}};
    auto writer = begin();
    if (!writer) return std::unexpected{std::move(writer.error())};
    std::optional<Outcome> outcome = copyFile(in, size, **writer, cancelled, progress);
    in.close();
    // One that can't be removed stays where the app has it: the user has theirs.
    if (file.move && !noted && outcome && *outcome) fs::remove(file.path, ec);
    return outcome;
}

} // namespace

Future<GalleryItem> saveToGallery(NewItem item, Source source) {
    auto [promise, future] = makePromise<GalleryItem>();
    runInBackground([promise, item = std::move(item), source = std::move(source),
                     noted = injected()](std::stop_token stop) mutable {
        const std::string name = item.name;
        const auto failed = [&](std::string_view why) {
            promise.reject(std::format("can't save '{}' to the gallery: {}", name, why));
        };
        try {
            const std::stop_token unwanted = promise.stopToken();
            const std::optional<Outcome> outcome = save(
                item, source, noted, [&] { return stop.stop_requested() || unwanted.stop_requested(); },
                [&](double share) { promise.progress(share); });
            if (outcome && *outcome)
                promise.resolve(**outcome);
            else if (outcome)
                failed(outcome->error());
        } catch (const std::exception& e) { // out of memory
            failed(e.what());
        }
    });
    return future;
}

std::optional<Kind> kindOf(std::string_view name) {
    constexpr std::array<std::string_view, 9> pictures{"jpg", "jpeg", "png", "gif", "webp", "bmp", "heic", "heif", "avif"};
    constexpr std::array<std::string_view, 6> videos{"mp4", "m4v", "mov", "webm", "mkv", "3gp"};
    const std::size_t dot = name.rfind('.');
    if (dot == std::string_view::npos) return std::nullopt;
    std::string ending{name.substr(dot + 1)};
    for (char& c : ending)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    if (std::ranges::contains(pictures, ending)) return Kind::Picture;
    if (std::ranges::contains(videos, ending)) return Kind::Video;
    return std::nullopt;
}

void setInjected(bool on) { injected() = on ? std::make_shared<Injected>() : nullptr; }

std::vector<SavedItem> injectedItems() {
    if (!injected()) return {};
    const std::scoped_lock lock{injected()->mutex};
    return injected()->items;
}

} // namespace imlui::gallery

void imlui::LuaConvert<imlui::gallery::GalleryItem>::push(lua::State* state, const gallery::GalleryItem& item) {
    lua::createtable(state, 0, 4); // and what savedToGallery() adds
    const auto set = [&](const char* key, const std::string& value) {
        lua::pushstring(state, value);
        lua::setfield(state, -2, key);
    };
    set("path", item.path);
    set("name", item.name);
    set("album", item.album);
}
