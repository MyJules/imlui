// saveToGallery() with a real Picture, the video feature's, which the gallery feature knows nothing of (its own tests
// have a made-up one).
#include <gtest/gtest.h>

import std;

import lua;
import imlui.features.video.picture;
import imlui.features.video.picture_object;
import imlui.features.video.picture_store;
import imlui.runtime.background;
import imlui.runtime.main_thread;
import imlui.test.exif;
import imlui.test.headless_frame;
import imlui.test.post_waiter;
import imlui.test.scoped_env;
import imlui.test.temp_dir;
import imlui.types.lua_convert;

namespace fs = std::filesystem;
using namespace imlui;

// And a photo's file says when it was taken, not when it was saved.
TEST(GalleryPicture, IsSavedInBothFormats) {
    const test::TempDir temp;
    const test::ScopedEnv folder{"IMLUI_GALLERY_DIR", temp.path().string()};
    test::PostWaiter posts;
    test::HeadlessFrame h;
    const std::chrono::sys_days taken = std::chrono::year{2025} / 7 / 14;
    lua::State* const state = h.state();
    LuaConvert<std::shared_ptr<const video::Picture>>::push(
        state, video::holdPicture(
                   {.width = 2, .height = 2, .pixels = std::vector<std::uint8_t>(16, 255), .takenAt = taken}));
    lua::setglobal(state, "picture");
    // Released while it is saved, which then still is; not after.
    ASSERT_EQ(h.run("a = saveToGallery(picture, { name = 'a' }) b = saveToGallery(picture, { name = 'b', format = 'png' }) "
                    "picture:release() c = saveToGallery(picture, { name = 'c' }) c:catch(function() end)"),
              "");
    ASSERT_TRUE(posts.runUntil([&] {
        return h.run("assert(a.state ~= 'pending' and b.state ~= 'pending' and c.state ~= 'pending')").empty();
    }));
    ASSERT_EQ(h.run("assert(c.state == 'failed' and c.error:find('Picture:encode: the picture was released', 1, true), c.error)"),
              "");
    EXPECT_EQ(std::ranges::distance(fs::directory_iterator{temp.path() / "Pictures"}), 2);
    ASSERT_EQ(h.run("assert(a.state == 'done', a.error) assert(b.state == 'done', b.error)"), "");
    // What a worker posts once it is done, its promise's end, is no leak.
    shutdownBackground();
    clearPosted();
    const auto file = [&](std::string_view name) {
        std::ifstream in{temp.path() / "Pictures" / name, std::ios::binary};
        return std::string{std::istreambuf_iterator<char>{in}, {}};
    };
    const std::string jpeg = file("a.jpg"), png = file("b.png");
    EXPECT_TRUE(jpeg.starts_with("\xFF\xD8"));
    EXPECT_TRUE(png.starts_with("\x89PNG"));
    EXPECT_EQ(test::takenTime(test::readExif(jpeg).value()), taken);
    EXPECT_EQ(test::takenTime(test::readExif(png).value()), taken);
}
