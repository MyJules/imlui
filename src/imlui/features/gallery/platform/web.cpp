// imlui.features.gallery.platform in a browser, which has no gallery: a download, under the item's name. The browser
// asks, numbers a name that is taken, and puts it where the user has it put them; it tells the page nothing of that.
module;

#include <stddef.h> // size_t, before `import std`
extern "C" void imlui_web_gallery_save(const char* name, const void* data, size_t size); // web/gallery.lib.js

module imlui.features.gallery.platform;

import std;

namespace imlui::gallery {

namespace {

class Download final : public ItemWriter {
public:
    explicit Download(std::string name) : m_name{std::move(name)} {}

    std::string write(std::string_view bytes) override {
        m_bytes += bytes; // whole: a page's files are in memory too
        return {};
    }
    std::expected<GalleryItem, std::string> finish() override {
        imlui_web_gallery_save(m_name.c_str(), m_bytes.data(), m_bytes.size());
        return GalleryItem{.path = m_name, .name = m_name};
    }

private:
    std::string m_name;
    std::string m_bytes;
};

} // namespace

std::expected<std::unique_ptr<ItemWriter>, std::string> makeItem(const NewItem& item) {
    if (!item.testFolder.empty()) return std::unexpected{std::string{noTestFolder}};
    return std::make_unique<Download>(item.name);
}

std::optional<GalleryItem> moveIn(const std::filesystem::path& /*file*/, const NewItem& /*item*/) { return std::nullopt; }

} // namespace imlui::gallery
