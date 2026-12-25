// Tests for the image cache's atlas (imlui.image.image_cache): which images go into it (smaller than 128 x 128, once
// 16 small images are loaded), packing, texture coordinates and gutters, slots used again after the two-frame rule,
// pages released when empty, the CPU pixels freed after upload, the budget, `imageAtlas = false`, and the Image element
// drawing a part of a page in every fill mode, and pages compacted once images went (moved images draw the same).
#include <gtest/gtest.h>

import std;

import imgui;
import imlui.image.image_cache;
import imlui.lua.errors;
import imlui.resources.mount;
import imlui.runtime.frame_request;
import imlui.runtime.main_thread;
import imlui.test.headless_frame;
import imlui.testing.headless_frame;
import imlui.testing.rasterizer;

using namespace imlui;

namespace {

/// One RGBA pixel.
using AtlasRgba = std::array<std::uint8_t, 4>;

/// An uncompressed `width` x `height` RGBA PNG (stored deflate blocks; stb_image checks neither CRCs nor the Adler
/// sum) whose pixel (x, y) is `color(x, y)`.
std::string atlasPng(int width, int height, const std::function<AtlasRgba(int, int)>& color) {
    std::string png = "\x89PNG\r\n\x1a\n";
    const auto be32 = [](std::string& out, std::uint32_t v) {
        for (int shift = 24; shift >= 0; shift -= 8)
            out += static_cast<char>((v >> shift) & 0xFF);
    };
    const auto chunk = [&](std::string_view type, const std::string& data) {
        be32(png, static_cast<std::uint32_t>(data.size()));
        png += type;
        png += data;
        be32(png, 0);
    };
    std::string ihdr;
    be32(ihdr, static_cast<std::uint32_t>(width));
    be32(ihdr, static_cast<std::uint32_t>(height));
    ihdr += std::string{"\x08\x06\x00\x00\x00", 5};
    chunk("IHDR", ihdr);
    std::string raw;
    for (int y = 0; y < height; ++y) {
        raw += '\0';
        for (int x = 0; x < width; ++x)
            for (const std::uint8_t c : color(x, y))
                raw += static_cast<char>(c);
    }
    std::string z = "\x78\x01";
    for (std::size_t at = 0; at < raw.size(); at += 65535) {
        const std::size_t n = std::min<std::size_t>(65535, raw.size() - at);
        z += static_cast<char>(at + n == raw.size() ? 1 : 0);
        z += static_cast<char>(n & 0xFF);
        z += static_cast<char>(n >> 8);
        z += static_cast<char>(~n & 0xFF);
        z += static_cast<char>((~n >> 8) & 0xFF);
        z.append(raw, at, n);
    }
    be32(z, 0);
    chunk("IDAT", z);
    chunk("IEND", "");
    return png;
}

/// A `width` x `height` PNG of one color.
std::string atlasFlatPng(int width, int height, AtlasRgba color = {200, 100, 50, 255}) {
    return atlasPng(width, height, [color](int, int) { return color; });
}

/// A mount of PNGs made in the test, by path.
class AtlasPngMount final : public Mount {
public:
    void add(std::string path, std::string png) { m_files[std::move(path)] = std::move(png); }
    [[nodiscard]] std::optional<ResourceData> read(std::string_view path) const override {
        const auto it = m_files.find(path);
        if (it == m_files.end()) return std::nullopt;
        return ResourceData{std::as_bytes(std::span{it->second.data(), it->second.size()})};
    }
    [[nodiscard]] bool exists(std::string_view path) const override { return m_files.contains(path); }
    [[nodiscard]] std::vector<std::string> list(std::string_view) const override { return {}; }
    [[nodiscard]] std::optional<ResourceTime> modified(std::string_view) const override { return std::nullopt; }
    [[nodiscard]] std::string origin() const override { return "atlas pngs"; }
    [[nodiscard]] bool mayChange() const override { return false; }

private:
    std::map<std::string, std::string, std::less<>> m_files;
};

/// `count` flat `side` x `side` PNGs named `<prefix><i>.png`.
void addAtlasIcons(AtlasPngMount& mount, std::string_view prefix, int count, int side = 48) {
    for (int i = 0; i < count; ++i)
        mount.add(std::format("{}{}.png", prefix, i),
                  atlasFlatPng(side, side, {static_cast<std::uint8_t>(i * 7), 128, 64, 255}));
}

/// Gets `<prefix><i>.png` for i in [0, count): the images that make the atlas start.
void getAtlasIcons(ImageCache& cache, std::string_view prefix, int count) {
    for (int i = 0; i < count; ++i)
        cache.get(std::format("app:/{}{}.png", prefix, i));
}

/// The pixel (x, y) of an atlas page's CPU buffer.
AtlasRgba atlasPagePixel(const ImTextureData& page, int x, int y) {
    const unsigned char* p =
        page.Pixels +
        (static_cast<std::size_t>(y) * static_cast<std::size_t>(page.Width) + static_cast<std::size_t>(x)) * 4;
    return {p[0], p[1], p[2], p[3]};
}

/// The page pixel of an image's texture coordinate corner: (x, y) of its top-left pixel.
std::pair<int, int> atlasOrigin(const ImageCache::Image& image) {
    return {static_cast<int>(std::lround(image.uvMin().x * ImageCache::atlasPageSize)),
            static_cast<int>(std::lround(image.uvMin().y * ImageCache::atlasPageSize))};
}

} // namespace

// Small images (both sides under 128) go into the atlas once 16 of them are loaded; the 15 before keep their own
// textures. A larger image never does.
TEST(ImageAtlas, StartsAtTheThresholdForImagesUnder128Pixels) {
    auto mount = std::make_shared<AtlasPngMount>();
    addAtlasIcons(*mount, "icon", 20);
    mount->add("wide.png", atlasFlatPng(128, 16));
    mount->add("tall.png", atlasFlatPng(16, 128));
    mount->add("most.png", atlasFlatPng(127, 127));
    test::HeadlessFrame h;
    h.resources().mount("app:/", mount);
    ImageCache& cache = h.images();
    EXPECT_TRUE(cache.atlas()) << "on by default";
    EXPECT_EQ(ImageCache::atlasThreshold, 16u);
    EXPECT_EQ(ImageCache::atlasMaxSide, 128);

    for (int i = 0; i < 15; ++i) {
        const auto& image = cache.get(std::format("app:/icon{}.png", i));
        ASSERT_TRUE(image.ready()) << image.error();
        EXPECT_FALSE(image.inAtlas()) << i;
        EXPECT_EQ(image.uvMin().x, 0.0f);
        EXPECT_EQ(image.uvMax().y, 1.0f);
    }
    EXPECT_EQ(cache.atlasPageCount(), 0u);
    EXPECT_EQ(cache.textureCount(), 15u);

    const auto& sixteenth = cache.get("app:/icon15.png");
    ASSERT_TRUE(sixteenth.ready());
    EXPECT_TRUE(sixteenth.inAtlas());
    EXPECT_EQ(sixteenth.width(), 48);
    EXPECT_EQ(cache.atlasPageCount(), 1u);
    ImTextureData* page = sixteenth.texture()._TexData;
    ASSERT_NE(page, nullptr);
    EXPECT_EQ(page->Width, ImageCache::atlasPageSize);
    EXPECT_EQ(page->Height, ImageCache::atlasPageSize);
    EXPECT_EQ(page->Status, ImTextureStatus_WantCreate);

    EXPECT_FALSE(cache.get("app:/wide.png").inAtlas()) << "128 wide";
    EXPECT_FALSE(cache.get("app:/tall.png").inAtlas()) << "128 high";
    EXPECT_TRUE(cache.get("app:/most.png").inAtlas()) << "127 x 127";
    EXPECT_EQ(cache.get("app:/icon16.png").texture()._TexData, page) << "the same page";
    EXPECT_EQ(cache.atlasImageCount(), 3u);
    EXPECT_EQ(cache.textureCount(), 15u + 2u + 1u) << "15 own, 2 large, 1 page";
}

// Below the threshold the atlas doesn't start; once started it stays while a page holds an image, though fewer small
// images are loaded than the threshold.
TEST(ImageAtlas, StaysOnWhileAPageHoldsAnImage) {
    auto mount = std::make_shared<AtlasPngMount>();
    addAtlasIcons(*mount, "icon", 20);
    test::HeadlessFrame h;
    h.resources().mount("app:/", mount);
    ImageCache& cache = h.images();
    cache.setIdleSeconds(0);
    getAtlasIcons(cache, "icon", 17); // the 16th and 17th in a page
    ASSERT_EQ(cache.atlasImageCount(), 2u);

    // The 15 with their own textures go: 2 small images are left, both in the page.
    h.renderFrames("nothing", 2);
    cache.get("app:/icon15.png");
    cache.get("app:/icon16.png");
    cache.trim();
    ASSERT_EQ(cache.names().size(), 2u);
    EXPECT_TRUE(cache.get("app:/icon17.png").inAtlas()) << "the page is there: no threshold to reach again";

    // Every image in the page goes: the page with them, and the atlas waits for the threshold again.
    h.renderFrames("nothing", 2);
    cache.trim();
    EXPECT_EQ(cache.atlasPageCount(), 0u);
    EXPECT_FALSE(cache.get("app:/icon18.png").inAtlas());
    clearFrameRequests();
}

// Images are packed in shelves without overlapping, each with its texture coordinates over its own pixels, and a
// page that is full makes another.
TEST(ImageAtlas, PacksImagesWithTheirTextureCoordinates) {
    auto mount = std::make_shared<AtlasPngMount>();
    addAtlasIcons(*mount, "icon", 16);
    addAtlasIcons(*mount, "small", 120, 48);
    mount->add("odd.png", atlasFlatPng(30, 20));
    test::HeadlessFrame h;
    h.resources().mount("app:/", mount);
    ImageCache& cache = h.images();
    getAtlasIcons(cache, "icon", 16);

    constexpr float page = ImageCache::atlasPageSize;
    const auto& odd = cache.get("app:/odd.png");
    ASSERT_TRUE(odd.inAtlas());
    EXPECT_NEAR(odd.uvMax().x - odd.uvMin().x, 30.0f / page, 1e-6f);
    EXPECT_NEAR(odd.uvMax().y - odd.uvMin().y, 20.0f / page, 1e-6f);

    struct Placed {
        ImTextureData* page;
        float x0, y0, x1, y1;
    };
    std::vector<Placed> placed;
    for (int i = 0; i < 120; ++i) {
        const auto& image = cache.get(std::format("app:/small{}.png", i));
        ASSERT_TRUE(image.inAtlas()) << i;
        const ImVec2 a = image.uvMin();
        const ImVec2 b = image.uvMax();
        EXPECT_NEAR(b.x - a.x, 48.0f / page, 1e-6f);
        EXPECT_NEAR(b.y - a.y, 48.0f / page, 1e-6f);
        // The gutter: never at the page's edge.
        EXPECT_GE(a.x * page, 1.0f - 1e-3f);
        EXPECT_GE(a.y * page, 1.0f - 1e-3f);
        EXPECT_LE(b.x * page, page - 1.0f + 1e-3f);
        EXPECT_LE(b.y * page, page - 1.0f + 1e-3f);
        placed.push_back({image.texture()._TexData, a.x * page, a.y * page, b.x * page, b.y * page});
    }
    // With their gutters (1 pixel each side), slots don't touch: images are 2 pixels apart at the least.
    for (std::size_t i = 0; i < placed.size(); ++i)
        for (std::size_t j = i + 1; j < placed.size(); ++j) {
            const Placed& p = placed[i];
            const Placed& q = placed[j];
            if (p.page != q.page) continue;
            const bool apart = p.x1 + 2.0f <= q.x0 + 1e-3f || q.x1 + 2.0f <= p.x0 + 1e-3f ||
                               p.y1 + 2.0f <= q.y0 + 1e-3f || q.y1 + 2.0f <= p.y0 + 1e-3f;
            EXPECT_TRUE(apart) << i << " and " << j;
        }
    // 50 x 50 slots, 10 a row: the first page has 9 rows of them (the 32 x 22 slot took a row of its own), 90 images;
    // the 16th icon, `odd` and 120 more need a second page.
    EXPECT_EQ(cache.atlasPageCount(), 2u);
    EXPECT_EQ(cache.atlasImageCount(), 122u);
    EXPECT_EQ(cache.textureCount(), 15u + 2u);
}

// Each image's gutter repeats its edge pixels (corners too), so linear filtering never reads a neighbour.
TEST(ImageAtlas, GutterRepeatsTheEdgePixels) {
    auto mount = std::make_shared<AtlasPngMount>();
    addAtlasIcons(*mount, "icon", 16);
    const auto pattern = [](int x, int y) {
        return AtlasRgba{static_cast<std::uint8_t>(x * 20), static_cast<std::uint8_t>(y * 30), 77, 255};
    };
    mount->add("pattern.png", atlasPng(5, 4, pattern));
    test::HeadlessFrame h;
    h.resources().mount("app:/", mount);
    ImageCache& cache = h.images();
    getAtlasIcons(cache, "icon", 16);
    const auto& image = cache.get("app:/pattern.png");
    ASSERT_TRUE(image.inAtlas());
    const ImTextureData& page = *image.texture()._TexData;
    ASSERT_NE(page.Pixels, nullptr) << "not uploaded yet";
    const auto [ox, oy] = atlasOrigin(image);

    for (int y = -1; y <= 4; ++y)
        for (int x = -1; x <= 5; ++x) {
            const AtlasRgba expected = pattern(std::clamp(x, 0, 4), std::clamp(y, 0, 3));
            EXPECT_EQ(atlasPagePixel(page, ox + x, oy + y), expected) << x << ", " << y;
        }
    // Beyond the gutter: the next slot's or an empty part, not this image.
    EXPECT_NE(atlasPagePixel(page, ox + 6, oy), pattern(4, 0));
}

// A slot freed by an image that went is given to another image only two frames later: draw lists of the frame it went
// in and the one before may still sample it.
TEST(ImageAtlas, ReusesAFreedSlotTwoFramesLater) {
    auto mount = std::make_shared<AtlasPngMount>();
    addAtlasIcons(*mount, "icon", 16);
    for (const char* name : {"a.png", "b.png", "c.png", "d.png", "e.png"})
        mount->add(name, atlasFlatPng(48, 48));
    test::HeadlessFrame h{{.textureBackend = true}};
    h.resources().mount("app:/", mount);
    ImageCache& cache = h.images();
    cache.setIdleSeconds(0);
    const auto keep = [&] {
        getAtlasIcons(cache, "icon", 16);
        cache.get("app:/b.png");
    };
    keep();
    const ImVec2 slotA = cache.get("app:/a.png").uvMin();
    ASSERT_TRUE(cache.get("app:/a.png").inAtlas());
    h.renderFrames("nothing", 2);

    keep(); // `a` was drawn two frames ago: trim() takes it
    cache.trim();
    ASSERT_FALSE(cache.contains("app:/a.png"));
    ASSERT_EQ(cache.atlasPageCount(), 1u) << "`b` keeps the page";

    const auto& c = cache.get("app:/c.png");
    ASSERT_TRUE(c.inAtlas());
    EXPECT_NE(c.uvMin().x, slotA.x) << "freed in this frame";
    h.renderFrame("nothing");
    keep();
    const auto& d = cache.get("app:/d.png");
    EXPECT_TRUE(d.inAtlas());
    EXPECT_FALSE(d.uvMin().x == slotA.x && d.uvMin().y == slotA.y) << "freed in the previous frame";
    h.renderFrame("nothing");
    keep();
    const auto& e = cache.get("app:/e.png");
    EXPECT_EQ(e.uvMin().x, slotA.x) << "two frames later";
    EXPECT_EQ(e.uvMin().y, slotA.y);
    clearFrameRequests();
}

// A page keeps no CPU copy of its pixels: it has a buffer while an upload waits (the whole page when it is created, an
// update of the new image's slot after that), freed once the backend is done. A page that no longer holds an image is
// released through the backend, as an image's texture is.
TEST(ImageAtlas, FreesPagePixelsAfterUploadAndReleasesEmptyPages) {
    auto mount = std::make_shared<AtlasPngMount>();
    addAtlasIcons(*mount, "icon", 18);
    test::HeadlessFrame h{{.textureBackend = true}};
    h.resources().mount("app:/", mount);
    ImageCache& cache = h.images();
    cache.setIdleSeconds(0);
    getAtlasIcons(cache, "icon", 16);
    ImTextureData* page = cache.get("app:/icon15.png").texture()._TexData;
    ASSERT_NE(page, nullptr);
    EXPECT_NE(page->Pixels, nullptr);

    h.renderFrame("nothing"); // the backend creates it; collect() frees the buffer
    EXPECT_EQ(page->Status, ImTextureStatus_OK);
    EXPECT_NE(page->TexID, imgui::invalidTextureId);
    EXPECT_EQ(page->Pixels, nullptr);

    const auto& next = cache.get("app:/icon16.png");
    ASSERT_EQ(next.texture()._TexData, page);
    EXPECT_NE(page->Pixels, nullptr) << "a buffer for the update";
    EXPECT_EQ(page->Status, ImTextureStatus_WantUpdates);
    ASSERT_EQ(page->Updates.Size, 1);
    const auto [ox, oy] = atlasOrigin(next);
    EXPECT_EQ(page->Updates[0].x, ox - 1) << "the slot with its gutter";
    EXPECT_EQ(page->Updates[0].y, oy - 1);
    EXPECT_EQ(page->Updates[0].w, 50);
    EXPECT_EQ(page->Updates[0].h, 50);
    h.renderFrame("nothing");
    EXPECT_EQ(page->Status, ImTextureStatus_OK);
    EXPECT_EQ(page->Pixels, nullptr);

    // Every image goes: the page is released, and destroyed by the backend after a frame.
    h.renderFrames("nothing", 2);
    cache.trim();
    EXPECT_EQ(cache.atlasPageCount(), 0u);
    EXPECT_TRUE(page->WantDestroyNextFrame);
    EXPECT_EQ(cache.textureCount(), 15u + 1u) << "released (15 own and the page), waiting for the backend";
    h.renderFrames("nothing", 3);
    EXPECT_EQ(cache.textureCount(), 0u);
    clearFrameRequests();
}

// The budget counts an image's pixels in a page as it counts them in a texture of its own, and evicts it alike.
TEST(ImageAtlas, BudgetCountsImagesInPages) {
    auto mount = std::make_shared<AtlasPngMount>();
    addAtlasIcons(*mount, "icon", 20, 32); // 32 x 32 x 4 = 4096 bytes each
    test::HeadlessFrame h;
    h.resources().mount("app:/", mount);
    ImageCache& cache = h.images();
    cache.setIdleSeconds(0);
    getAtlasIcons(cache, "icon", 20);
    EXPECT_EQ(cache.atlasImageCount(), 5u);
    EXPECT_EQ(cache.bytes(), 20u * 4096u);

    cache.setBudget(10 * 4096);
    h.renderFrames("nothing", 2);
    EXPECT_EQ(cache.bytes(), 10u * 4096u);
    EXPECT_EQ(cache.names().size(), 10u);
    // Drawn in the same frame, they go in name order: icon0, icon1, icon10 to icon17. icon18 and icon19 keep the page.
    EXPECT_EQ(cache.atlasImageCount(), 2u);
    EXPECT_EQ(cache.atlasPageCount(), 1u);
    cache.setBudget(2 * 4096);
    h.renderFrame("nothing");
    EXPECT_EQ(cache.bytes(), 2u * 4096u);
    EXPECT_EQ(cache.atlasPageCount(), 0u) << "icon18 and icon19 go first (by name, before icon2), the page with them";

    cache.setBudget(0);
    cache.clear();
    EXPECT_EQ(cache.bytes(), 0u);
    EXPECT_EQ(cache.atlasPageCount(), 0u);
    clearFrameRequests();
}

// setAtlas(false): small images keep textures of their own however many there are; those already in a page stay.
TEST(ImageAtlas, OffKeepsTexturesOfTheirOwn) {
    auto mount = std::make_shared<AtlasPngMount>();
    addAtlasIcons(*mount, "icon", 40);
    test::HeadlessFrame h;
    h.resources().mount("app:/", mount);
    ImageCache& cache = h.images();
    cache.setAtlas(false);
    getAtlasIcons(cache, "icon", 30);
    EXPECT_EQ(cache.atlasPageCount(), 0u);
    EXPECT_EQ(cache.textureCount(), 30u);

    cache.setAtlas(true);
    EXPECT_TRUE(cache.get("app:/icon30.png").inAtlas()) << "30 small images loaded";
    cache.setAtlas(false);
    EXPECT_FALSE(cache.get("app:/icon31.png").inAtlas());
    EXPECT_TRUE(cache.get("app:/icon30.png").inAtlas()) << "stays where it is";
    EXPECT_EQ(cache.atlasPageCount(), 1u);
}

// ApplicationWindow's `imageAtlas` sets the cache's switch while the prop exists.
TEST(ImageAtlas, ApplicationWindowSetsTheAtlas) {
    auto mount = std::make_shared<AtlasPngMount>();
    addAtlasIcons(*mount, "icon", 20);
    test::HeadlessFrame h{{.builtins = true}};
    h.resources().mount("app:/", mount);
    std::string images;
    for (int i = 0; i < 20; ++i)
        images += std::format("Image {{ source = \"icon{}.png\" }}, ", i);
    ASSERT_EQ(h.run("root = ApplicationWindow { Column { " + images + "} }"), "");
    h.renderFrames("root", 2);
    EXPECT_TRUE(h.images().atlas()) << "without the prop";
    EXPECT_EQ(h.images().atlasImageCount(), 5u);

    h.images().clear();
    ASSERT_EQ(h.run("s = state { atlas = false }\n"
                    "root = ApplicationWindow { imageAtlas = bind(s, \"atlas\"), Column { " +
                    images + "} }"),
              "");
    h.renderFrames("root", 2);
    EXPECT_FALSE(h.images().atlas());
    EXPECT_EQ(h.images().atlasPageCount(), 0u);
    EXPECT_EQ(h.images().textureCount(), 20u);
    ASSERT_EQ(h.run("s.atlas = true"), "");
    h.renderFrames("root", 2);
    EXPECT_TRUE(h.images().atlas());
    EXPECT_TRUE(luaui::errors().empty());
    clearFrameRequests();
}

// 330 icons of 48 and 64 pixels (an app launcher's): 15 textures of their own and 5 pages, instead of 330 textures.
TEST(ImageAtlas, ManyIconsTakeAFewTextures) {
    auto mount = std::make_shared<AtlasPngMount>();
    addAtlasIcons(*mount, "a", 165, 48);
    addAtlasIcons(*mount, "b", 165, 64);
    test::HeadlessFrame h;
    h.resources().mount("app:/", mount);
    ImageCache& cache = h.images();
    for (int i = 0; i < 165; ++i) {
        cache.get(std::format("app:/a{}.png", i));
        cache.get(std::format("app:/b{}.png", i));
    }
    EXPECT_EQ(cache.atlasImageCount(), 330u - 15u);
    // 48 px: 100 a page; 64 px (66 x 66 slots): 49 a page; the 48 px ones also fill the 66 px shelves' ends.
    EXPECT_EQ(cache.atlasPageCount(), 5u);
    EXPECT_EQ(cache.textureCount(), 15u + 5u) << "20 textures instead of 330";
}

namespace {

/// The range of texture coordinates the vertices drawn with `texture` take, over a frame's draw data.
struct AtlasUvRange {
    ImVec2 min{std::numeric_limits<float>::max(), std::numeric_limits<float>::max()};
    ImVec2 max{std::numeric_limits<float>::lowest(), std::numeric_limits<float>::lowest()};
    int vertices = 0;
};

AtlasUvRange atlasUvRange(const ImDrawData& data, const ImTextureData* texture) {
    AtlasUvRange r;
    for (const ImDrawList* list : data.CmdLists)
        for (const ImDrawCmd& cmd : list->CmdBuffer) {
            if (cmd.UserCallback || cmd.TexRef._TexData != texture) continue;
            for (unsigned i = 0; i < cmd.ElemCount; ++i) {
                const ImDrawVert& v = list->VtxBuffer[static_cast<int>(
                    list->IdxBuffer[static_cast<int>(cmd.IdxOffset + i)] + cmd.VtxOffset)];
                r.min = {std::min(r.min.x, v.uv.x), std::min(r.min.y, v.uv.y)};
                r.max = {std::max(r.max.x, v.uv.x), std::max(r.max.y, v.uv.y)};
                ++r.vertices;
            }
        }
    return r;
}

/// The Image element on an atlas page: 16 icons preloaded, then `pic.png` (32 x 16) drawn.
class ImageAtlasElement : public ::testing::Test {
protected:
    ImageAtlasElement() {
        auto mount = std::make_shared<AtlasPngMount>();
        addAtlasIcons(*mount, "icon", 16);
        mount->add("pic.png", atlasPng(32, 16, [](int x, int y) {
                       return AtlasRgba{static_cast<std::uint8_t>(x * 8), static_cast<std::uint8_t>(y * 16), 90, 255};
                   }));
        m_h.resources().mount("app:/", mount);
        getAtlasIcons(m_h.images(), "icon", 16);
    }

    /// The texture coordinates `Image { source = "pic.png", <props> }` draws with, after a frame.
    AtlasUvRange draw(std::string_view props) {
        EXPECT_EQ(m_h.run(std::format(R"(root = Column {{ Image {{ source = "pic.png", {} }} }})", props)), "");
        m_h.renderFrame("root");
        m_h.renderFrame("root");
        return m_range;
    }
    /// `uv` over the image, in the page.
    [[nodiscard]] ImVec2 inPage(ImVec2 uv) const {
        const ImVec2 a = m_pic->uvMin();
        const ImVec2 b = m_pic->uvMax();
        return {a.x + uv.x * (b.x - a.x), a.y + uv.y * (b.y - a.y)};
    }
    void expectRange(const AtlasUvRange& r, ImVec2 uvMin, ImVec2 uvMax, std::string_view what) const {
        ASSERT_GT(r.vertices, 0) << what;
        const ImVec2 a = inPage(uvMin);
        const ImVec2 b = inPage(uvMax);
        EXPECT_NEAR(r.min.x, a.x, 1e-5f) << what;
        EXPECT_NEAR(r.min.y, a.y, 1e-5f) << what;
        EXPECT_NEAR(r.max.x, b.x, 1e-5f) << what;
        EXPECT_NEAR(r.max.y, b.y, 1e-5f) << what;
    }

    AtlasUvRange m_range;
    imlui::testing::HeadlessFrame m_h{imlui::testing::HeadlessFrame::Options{
        .builtins = true, .afterRender = [this] {
            m_pic = &m_h.images().get("app:/pic.png");
            m_range = atlasUvRange(*ImGui::GetDrawData(), m_pic->texture()._TexData);
        }}};
    const ImageCache::Image* m_pic = nullptr;
};

} // namespace

TEST_F(ImageAtlasElement, DrawsItsPartOfThePageInEveryFillMode) {
    // Stretch: the whole image, nothing of the page around it.
    expectRange(draw(R"(width = 64, height = 64)"), {0, 0}, {1, 1}, "stretch");
    ASSERT_TRUE(m_pic->inAtlas());
    EXPECT_GT(m_pic->uvMin().x + m_pic->uvMin().y, 0.0f) << "not the page's corner";
    EXPECT_NE(m_pic->uvMax().x, 1.0f);
    // Fit: the whole image, letterboxed.
    expectRange(draw(R"(width = 64, height = 64, fillMode = "fit")"), {0, 0}, {1, 1}, "fit");
    // Crop: a 2:1 image into a square shows its middle half across.
    expectRange(draw(R"(width = 64, height = 64, fillMode = "crop")"), {0.25f, 0}, {0.75f, 1}, "crop");
    // Tile: whole tiles reach the image's far edge, the cut off last ones stay inside.
    const AtlasUvRange tile = draw(R"(width = 100, height = 40, fillMode = "tile")");
    expectRange(tile, {0, 0}, {1, 1}, "tile");
    EXPECT_GT(tile.vertices, 6) << "several quads";
    // Rounded: the rounded rect's texture coordinates map linearly into the image's part and stay inside it.
    expectRange(draw(R"(width = 64, height = 32, rounding = 8)"), {0, 0}, {1, 1}, "rounded");
    expectRange(draw(R"(width = 64, height = 64, rounding = 32, fillMode = "crop")"), {0.25f, 0}, {0.75f, 1},
                "rounded crop");
    EXPECT_TRUE(luaui::errors().empty());
}

// What an image in a page draws is what it draws with a texture of its own: the rasterizer samples bilinearly and
// clamps to the edge, as a GPU does, and the gutter gives the page's part the same edges (the neighbours, other colors,
// don't bleed in), scaled up and down.
TEST(ImageAtlas, DrawsAsATextureOfItsOwnDoes) {
    const auto pattern = [](int x, int y) {
        return AtlasRgba{static_cast<std::uint8_t>(x * 25), static_cast<std::uint8_t>(255 - y * 25), 40, 255};
    };
    const auto render = [&](bool atlas, std::string_view size) {
        auto mount = std::make_shared<AtlasPngMount>();
        addAtlasIcons(*mount, "icon", 16, 10); // neighbours in the page
        mount->add("pic.png", atlasPng(10, 10, pattern));
        imlui::testing::RasterImage shot;
        imlui::testing::HeadlessFrame* frame = nullptr;
        imlui::testing::HeadlessFrame h{imlui::testing::HeadlessFrame::Options{
            .builtins = true, .textureBackend = true, .keepTextures = true, .afterRender = [&] {
                shot = imlui::testing::rasterize(*ImGui::GetDrawData(), frame->textures());
            }}};
        frame = &h;
        h.resources().mount("app:/", mount);
        h.images().setAtlas(atlas);
        getAtlasIcons(h.images(), "icon", 16);
        EXPECT_EQ(h.run(std::format(R"(root = Column {{ Image {{ id = "pic", source = "pic.png", {} }} }})", size)),
                  "");
        h.renderFrames("root", 3);
        EXPECT_EQ(h.images().get("app:/pic.png").inAtlas(), atlas);
        clearFrameRequests();
        return shot;
    };
    for (const std::string_view size :
         {"width = 37, height = 23", "width = 6, height = 7", "width = 10, height = 10"}) {
        const imlui::testing::RasterImage own = render(false, size);
        const imlui::testing::RasterImage paged = render(true, size);
        ASSERT_EQ(own.rgba.size(), paged.rgba.size());
        // The image is there (its blue is 40; magenta would be a texture the rasterizer didn't find).
        int drawn = 0;
        for (std::size_t i = 0; i + 3 < paged.rgba.size(); i += 4) {
            if (paged.rgba[i + 2] == 40) ++drawn;
            EXPECT_FALSE(paged.rgba[i] == 255 && paged.rgba[i + 1] == 0 && paged.rgba[i + 2] == 255) << size;
        }
        EXPECT_GE(drawn, 6 * 7) << size;
        int worst = 0;
        for (std::size_t i = 0; i < own.rgba.size(); ++i)
            worst = std::max(worst, std::abs(int{own.rgba[i]} - int{paged.rgba[i]}));
        EXPECT_LE(worst, 2) << size;
    }
}

namespace {

/// After the atlas's quiet period, renders frames of nothing until the cache holds `pages` atlas pages, at most `most`
/// frames; how many it took.
int compactTo(test::HeadlessFrame& h, std::size_t pages, int most = 40) {
    h.advanceTime(ImageCache::atlasQuietSeconds);
    int frames = 0;
    while (frames < most && h.images().atlasPageCount() != pages) {
        h.renderFrame("nothing");
        ++frames;
    }
    return frames;
}

} // namespace

// The worst case: images went from every page but one each. Once the atlas has been quiet, the pages' last images are
// moved into one page (each decoded again from its file), the others go, and nothing moves after that.
TEST(ImageAtlas, CompactsPagesLeftWithAnImageEach) {
    auto mount = std::make_shared<AtlasPngMount>();
    addAtlasIcons(*mount, "own", 15, 64);
    addAtlasIcons(*mount, "icon", 300, 64); // 66 x 66 slots, 49 a page: 7 pages
    test::HeadlessFrame h{{.textureBackend = true}};
    h.resources().mount("app:/", mount);
    ImageCache& cache = h.images();
    cache.setIdleSeconds(0);
    getAtlasIcons(cache, "own", 15);
    std::set<const ImTextureData*> pages;
    std::vector<std::string> kept;
    for (int i = 0; i < 300; ++i) {
        const auto& image = cache.get(std::format("app:/icon{}.png", i));
        ASSERT_TRUE(image.inAtlas());
        if (pages.insert(image.texture()._TexData).second) kept.push_back(image.name());
    }
    ASSERT_EQ(cache.atlasPageCount(), 7u);
    const std::size_t decodes = cache.decodeCount();
    h.renderFrames("nothing", 2);
    for (const std::string& name : kept)
        cache.get(name);
    cache.trim();
    ASSERT_EQ(cache.atlasImageCount(), 7u);
    EXPECT_EQ(cache.atlasPageCount(), 7u) << "each keeps its page until it is compacted";
    h.renderFrames("nothing", 30);
    EXPECT_EQ(cache.atlasMoveCount(), 0u) << "half a second: not quiet for long enough";

    EXPECT_LE(compactTo(h, 1), 12) << "a page's images a frame";
    EXPECT_EQ(cache.atlasPageCount(), 1u);
    EXPECT_EQ(cache.atlasMoveCount(), 6u) << "the images of the 6 pages that went, once each";
    const ImTextureData* page = cache.get(kept.front()).texture()._TexData;
    for (const std::string& name : kept) {
        const auto& image = cache.get(name);
        ASSERT_TRUE(image.inAtlas()) << name;
        EXPECT_EQ(image.texture()._TexData, page) << name;
        EXPECT_EQ(image.width(), 64);
    }
    EXPECT_EQ(cache.decodeCount(), decodes) << "a move isn't a get()'s decode";
    EXPECT_EQ(cache.bytes(), 7u * 64u * 64u * 4u);

    // Steady: nothing moves, and the released pages are destroyed by the backend and gone.
    h.renderFrames("nothing", 20);
    EXPECT_EQ(cache.atlasMoveCount(), 6u);
    EXPECT_EQ(cache.textureCount(), 1u) << "the one page";
    EXPECT_EQ(page->Status, ImTextureStatus_OK);
    EXPECT_EQ(page->Pixels, nullptr) << "its buffer freed after the moves' uploads";
    clearFrameRequests();
}

// Nothing moves when it wouldn't release a page: two pages whose images went from each don't fit in one.
TEST(ImageAtlas, MovesNothingWhenNoPageWouldGo) {
    auto mount = std::make_shared<AtlasPngMount>();
    addAtlasIcons(*mount, "own", 15);
    addAtlasIcons(*mount, "icon", 200); // 48 px: 100 a page
    test::HeadlessFrame h;
    h.resources().mount("app:/", mount);
    ImageCache& cache = h.images();
    cache.setIdleSeconds(0);
    getAtlasIcons(cache, "own", 15);
    getAtlasIcons(cache, "icon", 200);
    ASSERT_EQ(cache.atlasPageCount(), 2u);
    h.renderFrames("nothing", 2);
    std::map<std::string, std::pair<const ImTextureData*, ImVec2>> where;
    for (int i = 0; i < 200; ++i) {
        if (i % 10 == 0) continue; // 20 go: 10 from each page
        const auto& image = cache.get(std::format("app:/icon{}.png", i));
        where[image.name()] = {image.texture()._TexData, image.uvMin()};
    }
    cache.trim();
    ASSERT_EQ(cache.atlasImageCount(), 180u);
    h.advanceTime(ImageCache::atlasQuietSeconds);
    h.renderFrames("nothing", 10);
    EXPECT_EQ(cache.atlasMoveCount(), 0u);
    EXPECT_EQ(cache.atlasPageCount(), 2u);
    for (const auto& [name, at] : where) {
        const auto& image = cache.get(name);
        EXPECT_EQ(image.texture()._TexData, at.first) << name;
        EXPECT_EQ(image.uvMin().x, at.second.x) << name;
        EXPECT_EQ(image.uvMin().y, at.second.y) << name;
    }
    clearFrameRequests();
}

// An image whose file changed since it was decoded isn't moved (it would show the new file before refresh() said so):
// its page stays, and is no longer looked at.
TEST(ImageAtlas, KeepsThePageOfAnImageWhoseFileChanged) {
    auto mount = std::make_shared<AtlasPngMount>();
    addAtlasIcons(*mount, "own", 15);
    addAtlasIcons(*mount, "icon", 150);
    test::HeadlessFrame h;
    h.resources().mount("app:/", mount);
    ImageCache& cache = h.images();
    cache.setIdleSeconds(0);
    getAtlasIcons(cache, "own", 15);
    getAtlasIcons(cache, "icon", 150);
    ASSERT_EQ(cache.atlasPageCount(), 2u);
    h.renderFrames("nothing", 2);
    const auto& last = cache.get("app:/icon149.png"); // in the second page, with 49 others that go
    const ImTextureData* second = last.texture()._TexData;
    for (int i = 0; i < 50; ++i)
        cache.get(std::format("app:/icon{}.png", i)); // 50 of the first page's 100 stay
    mount->add("icon149.png", atlasFlatPng(40, 40));
    cache.trim();
    h.advanceTime(ImageCache::atlasQuietSeconds);
    h.renderFrames("nothing", 10);
    EXPECT_EQ(cache.atlasMoveCount(), 0u);
    EXPECT_EQ(cache.atlasPageCount(), 2u);
    EXPECT_EQ(cache.get("app:/icon149.png").texture()._TexData, second);
    EXPECT_EQ(cache.get("app:/icon149.png").width(), 48) << "the pixels it had";
    clearFrameRequests();
}

// An image moved to another page draws what it drew before the move: the rasterized frames are the same, scaled up.
TEST(ImageAtlas, AMovedImageDrawsTheSame) {
    const auto pattern = [](int x, int y) {
        return AtlasRgba{static_cast<std::uint8_t>(x * 8), static_cast<std::uint8_t>(255 - y * 8), 40, 255};
    };
    auto mount = std::make_shared<AtlasPngMount>();
    addAtlasIcons(*mount, "icon", 16);
    addAtlasIcons(*mount, "filler", 99); // with icon15, the first page's 100 slots
    mount->add("pic.png", atlasPng(30, 30, pattern)); // too large for the room the first page has left
    imlui::testing::RasterImage shot;
    imlui::testing::HeadlessFrame* frame = nullptr;
    imlui::testing::HeadlessFrame h{imlui::testing::HeadlessFrame::Options{
        .builtins = true, .textureBackend = true, .keepTextures = true,
        .afterRender = [&] { shot = imlui::testing::rasterize(*ImGui::GetDrawData(), frame->textures()); }}};
    frame = &h;
    h.resources().mount("app:/", mount);
    ImageCache& cache = h.images();
    cache.setIdleSeconds(0);
    getAtlasIcons(cache, "icon", 16);
    getAtlasIcons(cache, "filler", 99);
    ASSERT_EQ(cache.atlasPageCount(), 1u);
    ASSERT_EQ(h.run(R"(root = Column { Image { source = "pic.png", width = 47, height = 23 } })"), "");
    h.renderFrames("root", 3);
    const ImTextureData* before = cache.get("app:/pic.png").texture()._TexData;
    ASSERT_EQ(cache.atlasPageCount(), 2u) << "pic.png in a page of its own";
    const imlui::testing::RasterImage paged = shot;

    // Half the fillers go: pic.png fits in the first page, so it moves there and its page goes.
    for (int i = 0; i < 50; ++i)
        cache.get(std::format("app:/filler{}.png", i));
    cache.get("app:/icon15.png");
    cache.trim();
    h.renderFrames("root", 6);
    EXPECT_EQ(cache.atlasMoveCount(), 0u) << "not before the atlas was quiet";
    h.advanceTime(ImageCache::atlasQuietSeconds);
    h.renderFrames("root", 6);
    EXPECT_EQ(cache.atlasMoveCount(), 1u);
    EXPECT_EQ(cache.atlasPageCount(), 1u);
    EXPECT_NE(cache.get("app:/pic.png").texture()._TexData, before);
    ASSERT_EQ(shot.rgba.size(), paged.rgba.size());
    int drawn = 0;
    int worst = 0;
    for (std::size_t i = 0; i < shot.rgba.size(); ++i) {
        worst = std::max(worst, std::abs(int{shot.rgba[i]} - int{paged.rgba[i]}));
        if (i % 4 == 2 && shot.rgba[i] == 40) ++drawn;
    }
    EXPECT_GE(drawn, 10 * 10) << "the image is there";
    EXPECT_EQ(worst, 0);
    clearFrameRequests();
}

namespace {

/// 7 pages of 64 px icons (`icon<i>`), each left with one image: the names of those, the 15 images of their own gone.
std::vector<std::string> atlasPagesOfOne(test::HeadlessFrame& h, AtlasPngMount& mount) {
    addAtlasIcons(mount, "own", 15, 64);
    addAtlasIcons(mount, "icon", 300, 64);
    ImageCache& cache = h.images();
    cache.setIdleSeconds(0);
    getAtlasIcons(cache, "own", 15);
    std::set<const ImTextureData*> pages;
    std::vector<std::string> kept;
    for (int i = 0; i < 300; ++i) {
        const auto& image = cache.get(std::format("app:/icon{}.png", i));
        if (pages.insert(image.texture()._TexData).second) kept.push_back(image.name());
    }
    h.renderFrames("nothing", 2);
    for (const std::string& name : kept)
        cache.get(name);
    cache.trim();
    return kept;
}

} // namespace

// While images keep going into pages and leaving them (a list scrolling, its rows' icons decoded as they come and
// trimmed as they go), nothing moves, however long it lasts; once it stops, the pages are compacted after the quiet
// period.
TEST(ImageAtlas, CompactsOnlyOnceTheAtlasIsQuiet) {
    auto mount = std::make_shared<AtlasPngMount>();
    addAtlasIcons(*mount, "row", 400, 64);
    test::HeadlessFrame h;
    h.resources().mount("app:/", mount);
    ImageCache& cache = h.images();
    const std::vector<std::string> kept = atlasPagesOfOne(h, *mount);
    ASSERT_EQ(cache.atlasPageCount(), 7u);
    int first = 0;
    const auto drawn = [&] {
        for (const std::string& name : kept)
            cache.get(name);
        for (int i = first; i < first + 12; ++i)
            cache.get(std::format("app:/row{}.png", i));
    };
    for (; first < 360; first += 2) { // 3 s of frames, rows coming and going in each
        drawn();
        h.renderFrame("nothing");
        drawn();
        cache.trim();
        ASSERT_EQ(cache.atlasMoveCount(), 0u) << "row " << first;
    }
    first -= 2;
    const std::size_t images = cache.atlasImageCount();
    h.advanceTime(ImageCache::atlasQuietSeconds);
    for (int i = 0; i < 20; ++i) {
        drawn();
        h.renderFrame("nothing");
    }
    EXPECT_GT(cache.atlasMoveCount(), 0u);
    EXPECT_EQ(cache.atlasPageCount(), 1u) << images << " images: one page";
    clearFrameRequests();
}

// An app that renders no frames: the images that went leave one frame request, for when the quiet period ends.
TEST(ImageAtlas, AsksForOneFrameAtTheQuietPeriodsEnd) {
    auto mount = std::make_shared<AtlasPngMount>();
    test::HeadlessFrame h;
    h.resources().mount("app:/", mount);
    clearFrameRequests();
    atlasPagesOfOne(h, *mount);
    ImageCache& cache = h.images();
    EXPECT_NEAR(secondsUntilFrame(), ImageCache::atlasQuietSeconds, 1e-6);
    cache.sweepIdle();
    cache.trim();
    EXPECT_NEAR(secondsUntilFrame(), ImageCache::atlasQuietSeconds, 1e-6) << "the same request";
    EXPECT_LE(compactTo(h, 1), 12);
    EXPECT_EQ(cache.atlasMoveCount(), 6u);
    clearFrameRequests();
}

// An image that goes into a page while pages are being compacted holds it off until the atlas is quiet again: the move
// made stays made, every image is in a page that is there, and the compaction ends once quiet.
TEST(ImageAtlas, AnArrivingImagePausesCompaction) {
    auto mount = std::make_shared<AtlasPngMount>();
    mount->add("late.png", atlasFlatPng(64, 64));
    test::HeadlessFrame h;
    h.resources().mount("app:/", mount);
    ImageCache& cache = h.images();
    const std::vector<std::string> kept = atlasPagesOfOne(h, *mount);
    h.advanceTime(ImageCache::atlasQuietSeconds);
    h.renderFrames("nothing", 2); // the second frame after they went: their slots can be used
    ASSERT_EQ(cache.atlasMoveCount(), 1u) << "a page's one image a frame";
    ASSERT_EQ(cache.atlasPageCount(), 6u);

    ASSERT_TRUE(cache.get("app:/late.png").inAtlas());
    h.renderFrames("nothing", 30);
    EXPECT_EQ(cache.atlasMoveCount(), 1u) << "paused";
    EXPECT_EQ(cache.atlasPageCount(), 6u);
    std::set<const ImTextureData*> pages;
    for (const std::string& name : kept) {
        const auto& image = cache.get(name);
        ASSERT_TRUE(image.inAtlas()) << name;
        pages.insert(image.texture()._TexData);
    }
    EXPECT_EQ(pages.size(), cache.atlasPageCount()) << "each page holds one of them, and they are in pages there are";
    EXPECT_EQ(cache.atlasImageCount(), kept.size() + 1u);

    EXPECT_LE(compactTo(h, 1), 12);
    for (const std::string& name : kept)
        EXPECT_EQ(cache.get(name).texture()._TexData, cache.get("app:/late.png").texture()._TexData) << name;
    clearFrameRequests();
}

// With setAsync(true) (the engine's), a move's decode runs on the background pool: the collect() that finds the page
// starts the decodes, and the one after they came back moves the images. Nothing is decoded on the main thread.
TEST(ImageAtlas, MovesWithDecodesOnTheBackgroundPool) {
    auto mount = std::make_shared<AtlasPngMount>();
    test::HeadlessFrame h;
    h.resources().mount("app:/", mount);
    ImageCache& cache = h.images();
    const std::vector<std::string> kept = atlasPagesOfOne(h, *mount);
    cache.setAsync(true);
    h.advanceTime(ImageCache::atlasQuietSeconds);
    h.renderFrames("nothing", 2);
    EXPECT_EQ(cache.atlasMoveCount(), 0u) << "decoding";
    EXPECT_EQ(cache.pendingCount(), 1u) << "the sparsest page's one image";
    for (int i = 0; i < 40 && cache.atlasPageCount() > 1; ++i) {
        ASSERT_TRUE(cache.waitForPending());
        h.renderFrame("nothing");
    }
    EXPECT_EQ(cache.atlasPageCount(), 1u);
    EXPECT_EQ(cache.atlasMoveCount(), 6u);
    for (const std::string& name : kept) {
        const auto& image = cache.get(name);
        EXPECT_TRUE(image.ready() && image.inAtlas()) << name;
        EXPECT_FALSE(image.loading()) << name;
    }
    clearPosted(); // the decodes' frame requests, posted to the main thread
    clearFrameRequests();
}

// An image that goes while its move's decode runs: the decode's result is dropped with it, and the rest is compacted.
TEST(ImageAtlas, AnImageThatGoesWhileItsMoveDecodes) {
    auto mount = std::make_shared<AtlasPngMount>();
    test::HeadlessFrame h;
    h.resources().mount("app:/", mount);
    ImageCache& cache = h.images();
    std::vector<std::string> kept = atlasPagesOfOne(h, *mount);
    cache.setAsync(true);
    h.advanceTime(ImageCache::atlasQuietSeconds);
    h.renderFrames("nothing", 2);
    ASSERT_EQ(cache.pendingCount(), 1u);
    const std::string victim = kept.back(); // the latest page is the sparsest of equals
    kept.pop_back();
    h.renderFrames("nothing", 2);
    for (const std::string& name : kept)
        cache.get(name);
    cache.trim();
    ASSERT_FALSE(cache.contains(victim));
    h.advanceTime(ImageCache::atlasQuietSeconds);
    for (int i = 0; i < 40 && cache.atlasPageCount() > 1; ++i) {
        ASSERT_TRUE(cache.waitForPending()); // frames come faster than a busy machine's decodes
        h.renderFrame("nothing");
    }
    EXPECT_EQ(cache.atlasPageCount(), 1u);
    EXPECT_EQ(cache.atlasImageCount(), kept.size());
    clearPosted(); // the decodes' frame requests, posted to the main thread
    clearFrameRequests();
}
