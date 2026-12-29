// saveToGallery() with a real Picture, the video feature's, which the gallery feature knows nothing of (its own tests
// have a made-up one).
#include <gtest/gtest.h>

import std;

import lua;
import imlui.features.video.picture;
import imlui.features.video.picture_object;
import imlui.features.video.picture_store;
import imlui.test.headless_frame;
import imlui.test.post_waiter;
import imlui.test.scoped_env;
import imlui.test.temp_dir;
import imlui.types.lua_convert;

namespace fs = std::filesystem;
using namespace imlui;

TEST(GalleryPicture, IsSavedInBothFormats) {
    const test::TempDir temp;
    const test::ScopedEnv folder{"IMLUI_GALLERY_DIR", temp.path().string()};
    test::PostWaiter posts;
    test::HeadlessFrame h;
    lua::State* const state = h.state();
    LuaConvert<std::shared_ptr<const video::Picture>>::push(
        state, video::holdPicture({.width = 2, .height = 2, .pixels = std::vector<std::uint8_t>(16, 255)}));
    lua::setglobal(state, "picture");
    ASSERT_EQ(h.run("a = saveToGallery(picture, { name = 'a' }) b = saveToGallery(picture, { name = 'b', format = 'png' })"),
              "");
    ASSERT_TRUE(posts.runUntil([&] { return h.run("assert(a.state ~= 'pending' and b.state ~= 'pending')").empty(); }));
    ASSERT_EQ(h.run("assert(a.state == 'done', a.error) assert(b.state == 'done', b.error)"), "");
    const auto starts = [&](std::string_view name) {
        std::ifstream in{temp.path() / "Pictures" / name, std::ios::binary};
        std::string bytes(4, '\0');
        in.read(bytes.data(), 4);
        return bytes;
    };
    EXPECT_TRUE(starts("a.jpg").starts_with("\xFF\xD8"));
    EXPECT_EQ(starts("b.png"), "\x89PNG");
}
