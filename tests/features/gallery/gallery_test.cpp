// The gallery feature: saveToGallery() into folders of the test's own (IMLUI_GALLERY_DIR) - names, albums, clashes, a
// file copied and moved, what goes wrong and what is left then -, the gallery of a UI test, and where the user's own
// folders are, which are asked for and never written to.
#include <gtest/gtest.h>

import std;

import imlui.features.gallery;
import imlui.features.gallery.platform;
import imlui.features.gallery.user_folders;
import imlui.image.encode;
import imlui.lua.errors;
import imlui.runtime.background;
import imlui.runtime.main_thread;
import imlui.test.headless_frame;
import imlui.test.post_waiter;
import imlui.test.scoped_env;
import imlui.test.temp_dir;
import imlui.types.future;

using namespace imlui;
using namespace imlui::gallery;
namespace fs = std::filesystem;

namespace {

std::string utf8(const fs::path& path) {
    const std::u8string text = path.generic_u8string();
    return {text.begin(), text.end()};
}

fs::path fromUtf8(std::string_view text) { return {std::u8string{text.begin(), text.end()}}; }

std::string contents(const fs::path& path) {
    std::ifstream in{path, std::ios::binary};
    return {std::istreambuf_iterator<char>{in}, std::istreambuf_iterator<char>{}};
}

/// Every file and folder in `folder`, by its path in it, sorted.
std::vector<std::string> everythingIn(const fs::path& folder) {
    std::vector<std::string> all;
    for (const fs::directory_entry& entry : fs::recursive_directory_iterator{folder})
        all.push_back(utf8(entry.path().lexically_relative(folder)));
    std::ranges::sort(all);
    return all;
}

using Names = std::vector<std::string>;

class GalleryTest : public ::testing::Test {
protected:
    void SetUp() override { clearPosted(); }
    void TearDown() override {
        shutdownBackground();
        clearPosted();
        EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front();
    }

    [[nodiscard]] fs::path gallery() const { return m_temp.path() / "gallery"; }
    /// A file of the app's: its full path.
    [[nodiscard]] std::string file(std::string_view name, std::string_view bytes) const {
        m_temp.write(name, bytes);
        return utf8(m_temp.path() / fromUtf8(name));
    }
    /// Waits until the future settles.
    const Future<GalleryItem>& settled(const Future<GalleryItem>& future) {
        EXPECT_TRUE(m_posts.runUntil([&] { return future.status() != FutureStatus::Pending; }));
        return future;
    }

    test::PostWaiter m_posts;
    test::TempDir m_temp;
    test::ScopedEnv m_folder{"IMLUI_GALLERY_DIR", gallery().string()};
};

} // namespace

TEST_F(GalleryTest, BytesBecomeAFileInTheAlbum) {
    const auto saved = settled(
        saveToGallery({.kind = Kind::Picture, .name = "cat.jpg", .album = "Pets"}, std::string{"\xFF\xD8 cat"}));
    ASSERT_EQ(saved.status(), FutureStatus::Done) << saved.error();
    EXPECT_EQ(saved.value()->name, "cat.jpg");
    EXPECT_EQ(saved.value()->album, "Pets");
    EXPECT_TRUE(fs::equivalent(fromUtf8(saved.value()->path), gallery() / "Pictures/Pets/cat.jpg"));
    EXPECT_EQ(contents(gallery() / "Pictures/Pets/cat.jpg"), "\xFF\xD8 cat");
    EXPECT_EQ(everythingIn(gallery()), (Names{"Pictures", "Pictures/Pets", "Pictures/Pets/cat.jpg"}));
}

TEST_F(GalleryTest, AVideoGoesToTheVideosAndKeepsItsTime) {
    const std::string path = file("clip.mp4", "moving");
    m_temp.touch("clip.mp4", -86'400);
    const auto saved = settled(saveToGallery({.kind = Kind::Video, .name = "clip.mp4"}, SourceFile{fromUtf8(path)}));
    ASSERT_EQ(saved.status(), FutureStatus::Done) << saved.error();
    EXPECT_EQ(saved.value()->album, "");
    const fs::path made = gallery() / "Videos/clip.mp4";
    EXPECT_EQ(contents(made), "moving");
    EXPECT_TRUE(std::chrono::abs(fs::last_write_time(made) - fs::last_write_time(fromUtf8(path))) < std::chrono::seconds{2});
    EXPECT_EQ(contents(fromUtf8(path)), "moving") << "a copy";
}

TEST_F(GalleryTest, ANameThatIsTakenGetsANumber) {
    m_temp.write("gallery/Pictures/a.b.png", "the user's");
    m_temp.write("gallery/Pictures/a.b (2).png/a folder", "");
    // Several at once: each has its own.
    std::vector<Future<GalleryItem>> all;
    for (int i = 0; i < 6; ++i)
        all.push_back(saveToGallery({.kind = Kind::Picture, .name = "a.b.png"}, std::to_string(i)));
    std::set<std::string> names;
    for (std::size_t i = 0; i < all.size(); ++i) {
        settled(all[i]);
        ASSERT_EQ(all[i].status(), FutureStatus::Done) << all[i].error();
        names.insert(all[i].value()->name);
        EXPECT_EQ(contents(fromUtf8(all[i].value()->path)), std::to_string(i));
    }
    EXPECT_EQ(names, (std::set<std::string>{"a.b (3).png", "a.b (4).png", "a.b (5).png", "a.b (6).png", "a.b (7).png",
                                            "a.b (8).png"}));
    EXPECT_EQ(contents(gallery() / "Pictures/a.b.png"), "the user's");
}

TEST_F(GalleryTest, AMovedFileIsGoneFromItsPlace) {
    const std::string path = file("app/clip.mp4", "moving");
    m_temp.write("gallery/Videos/Tests/clip.mp4", "the user's");
    const auto saved = settled(saveToGallery({.kind = Kind::Video, .name = "clip.mp4", .album = "Tests"},
                                             SourceFile{.path = fromUtf8(path), .move = true}));
    ASSERT_EQ(saved.status(), FutureStatus::Done) << saved.error();
    EXPECT_EQ(saved.value()->name, "clip (2).mp4");
    EXPECT_EQ(contents(fromUtf8(saved.value()->path)), "moving");
    EXPECT_EQ(contents(gallery() / "Videos/Tests/clip.mp4"), "the user's");
    EXPECT_FALSE(fs::exists(fromUtf8(path)));
}

TEST_F(GalleryTest, ALongFileIsCopiedPieceByPieceAndTellsHowFar) {
    std::string bytes(std::size_t{5} << 20U, '\0');
    for (std::size_t i = 0; i < bytes.size(); ++i) bytes[i] = static_cast<char>(i * 31 >> 8U);
    bytes += "end";
    const std::string path = file("long.mp4", bytes);
    auto saved = saveToGallery({.kind = Kind::Video, .name = "long.mp4"}, SourceFile{fromUtf8(path)});
    std::vector<double> shares;
    saved.onProgress([&](double share) { shares.push_back(share); });
    settled(saved);
    ASSERT_EQ(saved.status(), FutureStatus::Done) << saved.error();
    EXPECT_TRUE(contents(gallery() / "Videos/long.mp4") == bytes);
    EXPECT_FALSE(shares.empty());
    EXPECT_TRUE(std::ranges::is_sorted(shares));
    for (const double share : shares) EXPECT_TRUE(share > 0 && share <= 1) << share;
}

TEST_F(GalleryTest, ACancelledOneLeavesNothing) {
    const std::string path = file("long.mp4", std::string(std::size_t{64} << 20U, 'x'));
    auto saved = saveToGallery({.kind = Kind::Video, .name = "long.mp4"}, SourceFile{fromUtf8(path), true});
    // Cancelled before a worker looks at it, or a few pieces in; the workers are waited for.
    saved.cancel();
    shutdownBackground(std::chrono::seconds{10});
    EXPECT_EQ(saved.status(), FutureStatus::Cancelled);
    if (fs::exists(gallery())) {
        for (const std::string& left : everythingIn(gallery())) {
            // (One that was renamed before anyone looked is there whole: a move takes no time.)
            if (left.ends_with(".mp4")) EXPECT_EQ(fs::file_size(gallery() / left), std::size_t{64} << 20U);
            EXPECT_FALSE(left.ends_with(".partial")) << left;
        }
    }
}

TEST_F(GalleryTest, CancelledInTheMiddleLeavesNothing) {
    const std::string path = file("long.mp4", std::string(std::size_t{256} << 20U, 'x'));
    auto saved = saveToGallery({.kind = Kind::Video, .name = "long.mp4"}, SourceFile{fromUtf8(path)});
    saved.onProgress([&](double) { saved.cancel(); });
    settled(saved);
    shutdownBackground(std::chrono::seconds{10});
    if (saved.status() == FutureStatus::Done) GTEST_SKIP() << "this disk was done before the first progress came";
    EXPECT_EQ(everythingIn(gallery()), (Names{"Videos"}));
    EXPECT_TRUE(fs::exists(fromUtf8(path)));
}

TEST_F(GalleryTest, WhatGoesWrongIsToldAndLeavesNothing) {
    const auto fails = [&](Source source, std::string_view why) {
        const auto saved = settled(saveToGallery({.kind = Kind::Video, .name = "clip.mp4", .album = "Tests"},
                                                 std::move(source)));
        EXPECT_EQ(saved.status(), FutureStatus::Failed);
        EXPECT_TRUE(saved.error().starts_with("can't save 'clip.mp4' to the gallery: ")) << saved.error();
        EXPECT_TRUE(saved.error().contains(why)) << saved.error();
    };
    fails(SourceFile{.path = m_temp.path() / "vanished.mp4", .move = true}, "there is no such file");
    fails(SourceFile{m_temp.path()}, "there is no such file");
    fails(SourceFile{fromUtf8(file("empty.mp4", ""))}, "the file is empty");
    EXPECT_FALSE(fs::exists(gallery())) << "no folder for nothing";

    // Something else is where the album's folder would be.
    m_temp.write("gallery/Videos/Tests", "a file");
    const std::string path = file("clip.mp4", "moving");
    fails(SourceFile{.path = fromUtf8(path), .move = true}, "can't be made");
    fails(std::string{"moving"}, "can't be made");
    EXPECT_EQ(contents(fromUtf8(path)), "moving") << "not moved, so still there";
    EXPECT_EQ(everythingIn(gallery()), (Names{"Videos", "Videos/Tests"}));
}

#if !defined(_WIN32) // a folder's permissions don't stop its owner on Windows
TEST_F(GalleryTest, AFolderThatTakesNoFileIsNamed) {
    fs::create_directories(gallery() / "Pictures");
    fs::permissions(gallery() / "Pictures", fs::perms::owner_read | fs::perms::owner_exec);
    if (std::ofstream{gallery() / "Pictures/probe"}) GTEST_SKIP() << "root writes everywhere";
    const auto saved = settled(saveToGallery({.kind = Kind::Picture, .name = "cat.jpg"}, std::string{"cat"}));
    fs::permissions(gallery() / "Pictures", fs::perms::owner_all);
    EXPECT_EQ(saved.status(), FutureStatus::Failed);
    EXPECT_TRUE(saved.error().contains("Pictures' takes no new file")) << saved.error();
}
#endif

TEST(GalleryNamesTest, TheEndingTellsWhatItIs) {
    EXPECT_EQ(kindOf("a.JPG"), Kind::Picture);
    EXPECT_EQ(kindOf("/x.y/a.webp"), Kind::Picture);
    EXPECT_EQ(kindOf("a.mp4"), Kind::Video);
    EXPECT_EQ(kindOf("a.WebM"), Kind::Video);
    for (const std::string_view neither : {"", "a", "jpg", "a.jpg.txt", "a."}) EXPECT_EQ(kindOf(neither), std::nullopt);
    EXPECT_EQ(numberedName("a.b.jpg", 1), "a.b.jpg");
    EXPECT_EQ(numberedName("a.b.jpg", 12), "a.b (12).jpg");
}

TEST(GalleryFoldersTest, ReadsWhatXdgSays) {
    constexpr std::string_view home = "/home/ann";
    const auto pictures = [&](std::string_view text) { return xdgUserFolder(text, "XDG_PICTURES_DIR", home); };
    EXPECT_EQ(pictures("# XDG_PICTURES_DIR=\"$HOME/No\"\nXDG_VIDEOS_DIR=\"$HOME/Videos\"\n"
                       "XDG_PICTURES_DIR=\"$HOME/Зображення\"\n"),
              "/home/ann/Зображення");
    EXPECT_EQ(pictures("  XDG_PICTURES_DIR = \"/mnt/big disk/pics\"\r\n"), "/mnt/big disk/pics");
    EXPECT_EQ(pictures("XDG_PICTURES_DIR=\"$HOME/a\\\"b\\$c\\\\d\""), "/home/ann/a\"b$c\\d");
    EXPECT_EQ(pictures("XDG_PICTURES_DIR=\"$HOME\""), home);
    EXPECT_EQ(pictures("XDG_PICTURES_DIR=\"/one\"\nXDG_PICTURES_DIR=\"/two\""), "/two");
    for (const std::string_view bad :
         {"", "XDG_PICTURES_DIR", "XDG_PICTURES_DIR=", "XDG_PICTURES_DIR=$HOME/Pictures", "XDG_PICTURES_DIR=\"Pictures\"",
          "XDG_PICTURES_DIR=\"$HOMES/x\"", "XDG_PICTURES_DIR=\"/open", "XDG_PICTURES_DIRS=\"/x\""})
        EXPECT_EQ(pictures(bad), std::nullopt) << bad;
}

// Asked for, not written to.
TEST(GalleryFoldersTest, TheSystemKnowsTheUsersFolders) {
    const auto pictures = userFolder(Kind::Picture);
    const auto videos = userFolder(Kind::Video);
    ASSERT_TRUE(pictures && videos);
    EXPECT_TRUE(pictures->is_absolute()) << utf8(*pictures);
    EXPECT_TRUE(videos->is_absolute()) << utf8(*videos);
    EXPECT_NE(*pictures, *videos);
    std::cout << "pictures: " << utf8(*pictures) << "\nvideos: " << utf8(*videos) << '\n';
}

#if !defined(_WIN32)
TEST(GalleryFoldersTest, FollowsUserDirsAndFallsBack) {
    const test::TempDir home;
    const test::ScopedEnv homeFolder{"HOME", home.path().string()};
    const test::ScopedEnv config{"XDG_CONFIG_HOME", ""};
    EXPECT_EQ(userFolder(Kind::Picture), home.path() / "Pictures");
    EXPECT_EQ(userFolder(Kind::Video), home.path() / "Videos");
    home.write(".config/user-dirs.dirs", "XDG_PICTURES_DIR=\"$HOME/Bilder\"\nXDG_VIDEOS_DIR=\"$HOME/\"\n");
    EXPECT_EQ(userFolder(Kind::Picture), home.path() / "Bilder");
    home.write("elsewhere/user-dirs.dirs", "XDG_PICTURES_DIR=\"/pics\"\nXDG_VIDEOS_DIR=\"$HOME\"\n");
    const test::ScopedEnv moved{"XDG_CONFIG_HOME", (home.path() / "elsewhere").string()};
    EXPECT_EQ(userFolder(Kind::Picture), fs::path{"/pics"});
    EXPECT_EQ(userFolder(Kind::Video), home.path() / "Videos") << "the home folder itself: none was named";
}
#endif

// ---------------------------------------------------------------------------------------------------- in a script

namespace {

class GalleryScriptTest : public GalleryTest {
protected:
    void SetUp() override {
        GalleryTest::SetUp();
        // A Picture as saveToGallery() knows one, without the video feature: a userdata that encodes.
        run(R"(
            picture = io.tmpfile()
            debug.setmetatable(picture, { __index = { encode = function(_, format)
                local f = ui.future()
                f:resolve(format .. " bytes")
                return f
            end } })
            function raised(...)
                local fine, message = pcall(saveToGallery, ...)
                assert(not fine, "it didn't raise")
                return message
            end
        )");
    }
    void run(std::string_view code) { ASSERT_EQ(m_h.run(code), "") << code; }
    [[nodiscard]] fs::path injectedFolder() const { return m_temp.path() / "injected"; }
    void inject() { run(std::format("native.injectGallery('{}')", utf8(injectedFolder()))); }
    void wait(std::string_view future) {
        run(std::format("waited = {}", future));
        ASSERT_TRUE(m_posts.runUntil([&] { return m_h.run("assert(waited.state ~= 'pending')").empty(); }));
    }

    test::HeadlessFrame m_h{{.builtins = true, .fullDebug = true}};
};

} // namespace

TEST_F(GalleryScriptTest, APictureHasTheAppsAlbumAndTheTimeAsItsName) {
    run("ui.app { app = 'Painter' }");
    wait("saveToGallery(picture)");
    run("assert(waited.state == 'done', waited.error); item = waited.value");
    run("assert(item.name:match('^IMG_%d%d%d%d%d%d%d%d_%d%d%d%d%d%d%.jpg$'), item.name)");
    run("assert(item.album == 'Painter', item.album)");
    run("assert(item.path:sub(-#item.name) == item.name, item.path)");
    const std::vector<std::string> all = everythingIn(gallery());
    ASSERT_EQ(all.size(), 3u);
    EXPECT_EQ(contents(gallery() / fromUtf8(all.back())), "jpeg bytes");
}

TEST_F(GalleryScriptTest, NamesAndAlbums) {
    wait("saveToGallery(picture, { name = 'cat' })"); // no app named: no album
    run("assert(waited.value.album == '' and waited.value.name == 'cat.jpg')");
    wait("saveToGallery(picture, { name = 'cat.JPEG', album = 'Pets' })");
    wait("saveToGallery(picture, { name = 'v1.2', format = 'png', album = false })");
    wait("saveToGallery(picture, { name = 'cat' })");
    run("assert(waited.value.name == 'cat (2).jpg')");
    EXPECT_EQ(everythingIn(gallery()), (Names{"Pictures", "Pictures/Pets", "Pictures/Pets/cat.JPEG",
                                              "Pictures/cat (2).jpg", "Pictures/cat.jpg", "Pictures/v1.2.png"}));
    EXPECT_EQ(contents(gallery() / "Pictures/v1.2.png"), "png bytes");
}

TEST_F(GalleryScriptTest, ARecordingAndAFile) {
    run(std::format("clip, photo = '{}', '{}'", file("clip.mp4", "moving"), file("photo.png", "still")));
    wait("saveToGallery({ path = clip, duration = 2 }, { move = true })");
    run("assert(waited.state == 'done', waited.error)");
    run("assert(waited.value.name:match('^VID_%d+_%d+%.mp4$'), waited.value.name)");
    EXPECT_FALSE(fs::exists(m_temp.path() / "clip.mp4"));
    wait("saveToGallery(photo, { name = 'mine' })");
    run("assert(waited.value.name == 'mine.png')");
    EXPECT_TRUE(fs::exists(gallery() / "Pictures/mine.png"));
    wait("saveToGallery(clip)");
    run("assert(waited.state == 'failed' and waited.error:find('no such file', 1, true), waited.error)");
    run("waited:catch(function() end)");
}

TEST_F(GalleryScriptTest, ABadArgumentRaisesAtTheCaller) {
    const auto raises = [&](std::string_view arguments, std::string_view why) {
        run(std::format("message = raised({})", arguments));
        run(std::format("assert(message:find([==[{}]==], 1, true), message)", why));
    };
    raises("nil", "a Picture, a recording or a file's path expected, got nil");
    raises("{}", "a Picture, a recording or a file's path expected, got table");
    raises("io.stdout", "expected, got userdata");
    raises("'notes.txt'", "'notes.txt' has no picture's or video's ending");
    raises("'clip.mp4'", "a full path expected, got 'clip.mp4'");
    raises("picture, 'cat'", "a table of options expected, got string");
    raises("picture, { title = 'x' }", "unknown field 'title' (name, album, format, move)");
    raises("picture, { name = 5 }", "`name` can't be a number");
    raises("picture, { name = 'a/b' }", "has a '/'");
    raises("picture, { name = 'cat.png' }", "the name 'cat.png' has another ending than its file, '.jpg'");
    raises("picture, { album = 'a/b' }", "`album`: ");
    raises("picture, { album = true }", "`album` must be a name, or false for none");
    raises("picture, { format = 'gif' }", "`format` must be \"jpeg\" or \"png\", got \"gif\"");
    raises("picture, { move = true }", "`move` is for a file");
    raises("'/a.png', { format = 'png' }", "`format` is for a Picture");
    // At the line that called.
    run("local fine, message = pcall(function() saveToGallery(5) end)\nassert(message:find(':1: saveToGallery', 1, true), message)");
    EXPECT_FALSE(fs::exists(gallery()));
}

TEST_F(GalleryScriptTest, AUiTestsGalleryIsAFolderOfItsOwn) {
    inject();
    run(std::format("clip = '{}'; stays = '{}'", file("clip.mp4", "moving"), file("stays.mp4", "copied")));
    wait("saveToGallery(picture, { name = 'cat', album = 'Pets' })");
    wait("saveToGallery(picture, { name = 'cat', album = 'Pets' })");
    wait("saveToGallery(clip, { name = 'clip', move = true })");
    run("moved = waited.value.path");
    wait("saveToGallery(stays, { name = 'stays' })");
    run(R"(
        local saved = native.savedToGallery()
        assert(#saved == 4)
        assert(saved[1].name == "cat.jpg" and saved[1].album == "Pets" and saved[1].size == 10)
        assert(saved[2].name == "cat (2).jpg")
        assert(saved[3].path == moved and saved[3].size == 6)
    )");
    EXPECT_FALSE(fs::exists(gallery()));
    EXPECT_FALSE(fs::exists(m_temp.path() / "clip.mp4")) << "moved, as to the user's";
    EXPECT_EQ(everythingIn(injectedFolder()),
              (Names{"Pictures", "Pictures/Pets", "Pictures/Pets/cat (2).jpg", "Pictures/Pets/cat.jpg", "Videos",
                     "Videos/clip.mp4", "Videos/stays.mp4"}));
    EXPECT_TRUE(fs::exists(m_temp.path() / "stays.mp4"));
    for (const SavedItem& item : injectedItems())
        EXPECT_EQ(fs::file_size(fromUtf8(item.item.path)), item.size) << item.item.path;
    EXPECT_EQ(contents(injectedFolder() / "Videos/clip.mp4"), "moving");
    {
        test::HeadlessFrame next;
        EXPECT_EQ(next.run("assert(#ui.native.savedToGallery() == 0)"), "");
    }
    run("native.injectGallery(false); assert(#native.savedToGallery() == 0)");
}

// What the app shows of it afterwards: an Image finds the file.
TEST_F(GalleryScriptTest, AnImageShowsWhatAUiTestSaved) {
    inject();
    const std::vector<std::byte> png = encodePng(2, 1, std::array<std::uint8_t, 8>{255, 0, 0, 255, 0, 0, 255, 255});
    run(std::format("photo = '{}'",
                    file("photo.png", {reinterpret_cast<const char*>(png.data()), png.size()}))); // NOLINT: bytes
    wait("saveToGallery(photo)");
    run("root = Column { Image { id = 'img', source = waited.value.path } }");
    m_h.renderFrames("root", 3);
    run("assert(img.status == 'ready' and img.implicitWidth == 2, img.status)");
}

// A browser has a recording by then: it was a download.
TEST_F(GalleryScriptTest, InABrowserARecordingIsThere) {
    run("ui.platform = 'web'; f = saveToGallery({ path = 'clip.webm' }, { move = true })");
    run("assert(f.state == 'done' and f.value.path == 'clip.webm' and f.value.name == 'clip.webm')");
    EXPECT_FALSE(fs::exists(gallery()));
}
