// Storage (imlui.storage) and ui.storage: a write / read / remove round trip in an override folder, bytes kept as they
// are, atomic replacement (no temporary file left, the old contents kept when the replace fails), name validation
// (absolute paths, `..`, separators, drive letters, Windows' reserved names), a missing app, the OS's own folder
// (SDL_GetPrefPath), ApplicationWindow { org, app }, the Lua errors at the caller's line, and IMLUI_STORAGE_DIR.
// ui.app: storage from the entry script's first line and in a required module, a mismatch with ApplicationWindow,
// and a second ui.app with other names.
#include <gtest/gtest.h>

import std;

import imlui.app.config;
import imlui.lua.errors;
import imlui.resources.directory_mount;
import imlui.storage;
import imlui.test.file_lock;
import imlui.test.headless_frame;
import imlui.test.scoped_env;
import imlui.test.temp_dir;

using namespace imlui;
namespace fs = std::filesystem;

namespace {

/// The names of the entries of `dir`, sorted.
std::vector<std::string> entries(const fs::path& dir) {
    std::vector<std::string> out;
    for (const auto& e : fs::directory_iterator(dir))
        out.push_back(e.path().filename().string());
    std::ranges::sort(out);
    return out;
}

Storage storageIn(const fs::path& dir) {
    Storage s{dir};
    EXPECT_EQ(s.setApp("", "StorageTest"), "");
    return s;
}

} // namespace

TEST(Storage, WriteReadRemoveRoundTrip) {
    test::TempDir dir;
    Storage s = storageIn(dir.path() / "sub" / "folder"); // created when missing
    EXPECT_FALSE(s.exists("settings.lua"));
    std::string error = "unchanged";
    EXPECT_EQ(s.read("settings.lua", &error), std::nullopt);
    EXPECT_EQ(error, "") << "a missing file is no error";
    EXPECT_EQ(s.write("settings.lua", "return { dark = true }"), "");
    EXPECT_TRUE(s.exists("settings.lua"));
    EXPECT_EQ(s.read("settings.lua"), "return { dark = true }");
    EXPECT_EQ(s.write("settings.lua", "x"), ""); // replaced, not appended
    EXPECT_EQ(s.read("settings.lua"), "x");
    EXPECT_EQ(s.write("b.json", ""), "");
    EXPECT_EQ(s.read("b.json"), "");
    EXPECT_EQ(s.list(), (std::vector<std::string>{"b.json", "settings.lua"}));
    EXPECT_EQ(s.remove("settings.lua"), "");
    EXPECT_FALSE(s.exists("settings.lua"));
    EXPECT_EQ(s.remove("settings.lua"), "") << "removing what isn't there is fine";
    EXPECT_EQ(s.list(), (std::vector<std::string>{"b.json"}));
    EXPECT_EQ(s.folder(), dir.path() / "sub" / "folder");
}

TEST(Storage, BytesGoInAndOutUnchanged) {
    test::TempDir dir;
    Storage s = storageIn(dir.path());
    std::string bytes;
    for (int i = 0; i < 256; ++i)
        bytes.push_back(static_cast<char>(i));
    bytes += "\r\n\n\r";
    bytes += std::string(100000, '\0');
    EXPECT_EQ(s.write("blob.bin", bytes), "");
    EXPECT_EQ(s.read("blob.bin"), bytes);
    EXPECT_EQ(fs::file_size(dir.path() / "blob.bin"), bytes.size()); // no newline translation
    EXPECT_EQ(s.write("naïve ünïcode.txt", "ok"), "");
    EXPECT_EQ(s.read("naïve ünïcode.txt"), "ok");
}

TEST(Storage, WritesReplaceAtomicallyAndLeaveNoTemporaryFile) {
    test::TempDir dir;
    Storage s = storageIn(dir.path());
    for (int i = 0; i < 20; ++i)
        ASSERT_EQ(s.write("state.lua", std::string(static_cast<std::size_t>(1000 * i), 'a')), "");
    EXPECT_EQ(entries(dir.path()), (std::vector<std::string>{"state.lua"}));

    // A folder where the file would go: the write fails, says why, and leaves nothing behind.
    fs::create_directory(dir.path() / "taken");
    EXPECT_NE(s.write("taken", "x"), "");
    EXPECT_TRUE(fs::is_directory(dir.path() / "taken"));
    EXPECT_EQ(entries(dir.path()), (std::vector<std::string>{"state.lua", "taken"}));
    EXPECT_NE(s.remove("taken"), "");
    std::string error;
    EXPECT_EQ(s.read("taken", &error), std::nullopt);
    EXPECT_NE(error, "");
    EXPECT_FALSE(s.exists("taken"));
}

TEST(Storage, DeletesTheTemporaryFilesACrashLeft) {
    test::TempDir dir;
    const std::string temp{Storage::tempSuffix};
    const auto make = [&](const std::string& name, std::chrono::minutes age) {
        std::ofstream{dir.path() / name} << "x";
        fs::last_write_time(dir.path() / name, fs::file_time_type::clock::now() - age);
    };
    const auto old = std::chrono::minutes{Storage::abandonedAfter} + std::chrono::minutes{1};
    make("a.lua.0123456789abcdef" + temp, old);
    make("b.lua.0123456789abcdef" + temp, std::chrono::minutes{0}); // another instance is writing it
    make("a.lua", old);
    make("c.tmp", old); // another program's
    fs::create_directory(dir.path() / ("folder" + temp));
    Storage s = storageIn(dir.path());
    EXPECT_EQ(s.read("a.lua"), "x");
    EXPECT_EQ(entries(dir.path()),
              (std::vector<std::string>{"a.lua", "b.lua.0123456789abcdef" + temp, "c.tmp", "folder" + temp}));
}

TEST(Storage, AFailedReplaceKeepsTheOldContents) {
    test::TempDir dir;
    Storage s = storageIn(dir.path());
    ASSERT_EQ(s.write("doc.txt", "old"), "");
    std::string error;
    {
        // On Windows a handle that shares nothing keeps the file from being replaced. Elsewhere a rename replaces
        // it whatever its permissions: nothing to test there.
        test::FileLock lock{dir.path() / "doc.txt"};
        if (!lock.locked()) GTEST_SKIP() << "the file can't be locked here";
        error = s.write("doc.txt", "new");
    }
    if (error.empty()) GTEST_SKIP() << "the OS replaced the locked file (rename ignores permissions)";
    EXPECT_EQ(s.read("doc.txt"), "old");
    EXPECT_EQ(entries(dir.path()), (std::vector<std::string>{"doc.txt"})) << "the temporary file is removed";
}

// A virus scanner, or another instance of the app reading the file, holds it for a moment: the write waits for it.
TEST(Storage, WaitsForAFileHeldForAMoment) {
    test::TempDir dir;
    Storage s = storageIn(dir.path());
    ASSERT_EQ(s.write("doc.txt", "old"), "");
    std::string error = "not tried";
    // Again when it fails: on a busy machine the thread may let go of the file later than it means to.
    for (int i = 0; i < 5 && !error.empty(); ++i) {
        test::FileLock lock{dir.path() / "doc.txt"};
        if (!lock.locked()) GTEST_SKIP() << "the file can't be locked here";
        const std::jthread holder{[&lock] {
            std::this_thread::sleep_for(std::chrono::milliseconds{60});
            lock.release();
        }};
        error = s.write("doc.txt", "new");
    }
    EXPECT_EQ(error, "");
    EXPECT_EQ(s.read("doc.txt"), "new");
    EXPECT_EQ(entries(dir.path()), (std::vector<std::string>{"doc.txt"}));
}

TEST(Storage, NamesArePlainFileNames) {
    const std::string tooLong(Storage::maxNameBytes + 1, 'x');
    for (const std::string_view bad : {std::string_view{""},
                                       std::string_view{"."},
                                       std::string_view{".."},
                                       std::string_view{"../x"},
                                       std::string_view{"a/b"},
                                       std::string_view{"a\\b"},
                                       std::string_view{"/etc/passwd"},
                                       std::string_view{"\\\\server\\share"},
                                       std::string_view{"C:x"},
                                       std::string_view{"C:\\x"},
                                       std::string_view{"C:/x"},
                                       std::string_view{"file.txt:stream"},
                                       std::string_view{"con"},
                                       std::string_view{"NUL.txt"},
                                       std::string_view{"com1"},
                                       std::string_view{"Lpt9.log"},
                                       std::string_view{"a*b"},
                                       std::string_view{"what?"},
                                       std::string_view{"<x>"},
                                       std::string_view{"a|b"},
                                       std::string_view{"\"q\""},
                                       std::string_view{"x."},
                                       std::string_view{" x"},
                                       std::string_view{"x "},
                                       std::string_view{"a\nb"},
                                       std::string_view{"a\0b", 3},
                                       std::string_view{"\x7f"},
                                       std::string_view{"\xff\xfe"},
                                       std::string_view{"\xc0\xaf"},
                                       std::string_view{"\xed\xa0\x80"},
                                       std::string_view{"x.imlui-tmp"},
                                       std::string_view{tooLong}})
        EXPECT_NE(Storage::nameProblem(bad), "") << "accepted: " << bad;
    for (const std::string_view good : {"settings.lua", ".hidden", "layout v2.json", "naïve.txt", "日本語", "x.tmp",
                                        "console", "com10", "con-x", "a.b.c", "..x", "x..y"})
        EXPECT_EQ(Storage::nameProblem(good), "") << good;
    EXPECT_EQ(Storage::nameProblem(std::string(Storage::maxNameBytes, 'x')), "");

    // The functions refuse them too, before touching the disk.
    test::TempDir dir;
    Storage s = storageIn(dir.path());
    EXPECT_THROW((void)s.write("../escape", "x"), std::invalid_argument);
    EXPECT_THROW((void)s.read("C:\\Windows\\win.ini"), std::invalid_argument);
    EXPECT_THROW((void)s.exists("/etc/passwd"), std::invalid_argument);
    EXPECT_THROW((void)s.remove("a/b"), std::invalid_argument);
    EXPECT_FALSE(fs::exists(dir.path().parent_path() / "escape"));
}

TEST(Storage, ListShowsOnlyValidNames) {
    test::TempDir dir;
    Storage s = storageIn(dir.path());
    ASSERT_EQ(s.write("b", "1"), "");
    ASSERT_EQ(s.write("a", "2"), "");
    dir.write("left.lua.0123456789abcdef.imlui-tmp", "a crash's leftover");
    dir.write("folder/inside.txt", "not listed");
    EXPECT_EQ(s.list(), (std::vector<std::string>{"a", "b"}));
}

TEST(Storage, WithoutAnAppNothingWorks) {
    test::TempDir dir;
    Storage s{dir.path()};
    EXPECT_FALSE(s.hasApp());
    EXPECT_NE(s.problem("x").find("ui.app { app = \"MyApp\" }"), std::string::npos) << s.problem("x");
    EXPECT_NE(s.appProblem(), "");
    EXPECT_THROW((void)s.read("x"), std::invalid_argument);
    EXPECT_THROW((void)s.write("x", "y"), std::invalid_argument);
    EXPECT_THROW((void)s.list(), std::invalid_argument);
    EXPECT_THROW((void)s.folder(), std::invalid_argument);
    EXPECT_TRUE(entries(dir.path()).empty());
}

TEST(Storage, AppAndOrgArePlainFolderNames) {
    Storage s;
    EXPECT_NE(s.setApp("", ""), "");
    EXPECT_NE(s.setApp("", "a/b"), "");
    EXPECT_NE(s.setApp("", ".."), "");
    EXPECT_NE(s.setApp("..", "app"), "");
    EXPECT_NE(s.setApp("C:", "app"), "");
    EXPECT_FALSE(s.hasApp()) << "a refused name changes nothing";
    EXPECT_EQ(s.setApp("My Company", "My App"), "");
    EXPECT_EQ(s.org(), "My Company");
    EXPECT_EQ(s.app(), "My App");
}

TEST(Storage, TheOsFolderIsPerAppAndCreated) {
    // The real per-user folder (SDL_GetPrefPath): `%APPDATA%\org\app` here. Removed again afterwards.
    const std::string org = "imlui-test-org";
    const std::string app = std::format("storage-{}", std::chrono::steady_clock::now().time_since_epoch().count());
    Storage s;
    ASSERT_EQ(s.setApp(org, app), "");
    std::string error;
    const std::optional<fs::path> folder = s.folder(&error);
    ASSERT_TRUE(folder) << error;
    EXPECT_TRUE(fs::is_directory(*folder));
    EXPECT_EQ(folder->filename(), fs::path{app});
    EXPECT_EQ(folder->parent_path().filename(), fs::path{org});
    EXPECT_EQ(s.write("x.txt", "y"), "");
    EXPECT_EQ(s.read("x.txt"), "y");
    std::error_code ec;
    fs::remove_all(*folder, ec);
    fs::remove(folder->parent_path(), ec); // only when empty: another run's folder stays
}

TEST(Storage, DefaultConfigReadsTheOverrideFromTheEnvironment) {
    test::TempDir dir;
    std::string exe = (dir.path() / "app.exe").string();
    char* argv[] = {exe.data()};
    {
        const test::ScopedEnv env{"IMLUI_STORAGE_DIR", ""};
        EXPECT_TRUE(defaultConfigWith(1, argv, {}, {}).storageDir.empty());
    }
    {
        const test::ScopedEnv env{"IMLUI_STORAGE_DIR", "ci-storage"};
        EXPECT_EQ(defaultConfigWith(1, argv, {}, {}).storageDir, fs::path{"ci-storage"});
    }
}

// ---------------------------------------------------------------------------------------------------------------
// ui.storage

namespace {

class LuaStorageTest : public ::testing::Test {
protected:
    std::string run(std::string_view code) { return m_h.run(code); }

    test::TempDir m_dir;
    test::HeadlessFrame m_h{test::HeadlessFrame::Options{.builtins = true, .storageDir = m_dir.path()}};
};

} // namespace

TEST_F(LuaStorageTest, RoundTripThroughUiStorage) {
    ASSERT_EQ(run(R"(root = ApplicationWindow { org = "Org", app = "LuaStorageTest" })"), "");
    ASSERT_EQ(run(R"(
        assert(ui.storage.read("prefs.lua") == nil)
        assert(not ui.storage.exists("prefs.lua"))
        local bytes = "a\0b\255\r\n"
        assert(ui.storage.write("prefs.lua", bytes) == true)
        assert(ui.storage.exists("prefs.lua"))
        assert(ui.storage.read("prefs.lua") == bytes)
        assert(ui.storage.write("other.txt", "x"))
        local names = ui.storage.list()
        assert(#names == 2 and names[1] == "other.txt" and names[2] == "prefs.lua", table.concat(names, ","))
        assert(type(ui.storage.folder()) == "string")
        assert(ui.storage.remove("prefs.lua") == true)
        assert(ui.storage.read("prefs.lua") == nil)
        assert(storage == nil or storage == ui.storage) -- the free name, in a UI script
    )"),
              "");
    EXPECT_TRUE(fs::exists(m_dir.path() / "other.txt"));
    EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front();
}

TEST_F(LuaStorageTest, WithoutAnAppItRaisesAtTheCaller) {
    const std::string error = run("local x = 1\nui.storage.read('prefs.lua')");
    EXPECT_NE(error.find("test:2: ui.storage.read: the app has no storage folder yet"), std::string::npos) << error;
    EXPECT_NE(error.find("ui.app { app = \"MyApp\" }"), std::string::npos) << error;
    EXPECT_NE(run("ui.storage.list()").find("ui.storage.list: the app has no storage folder"), std::string::npos);
    // An ApplicationWindow without `app` names none.
    ASSERT_EQ(run("root = ApplicationWindow {}"), "");
    EXPECT_NE(run("ui.storage.write('x', 'y')"), "");
    EXPECT_TRUE(entries(m_dir.path()).empty());
}

TEST_F(LuaStorageTest, ABadNameRaisesAtTheCaller) {
    ASSERT_EQ(run(R"(root = ApplicationWindow { app = "LuaStorageTest" })"), "");
    for (const std::string_view name : {"'../x'", "'a/b'", "'C:\\\\x'", "'/abs'", "'..'", "'con'", "42", "nil"}) {
        const std::string error = run(std::format("ui.storage.write({}, 'x')", name));
        EXPECT_NE(error.find("test:1: ui.storage.write: "), std::string::npos) << name << ": " << error;
    }
    EXPECT_NE(run("ui.storage.write('ok.txt', 42)").find("the contents must be a string, got number"),
              std::string::npos);
    EXPECT_NE(run("ui.storage.read('a\\\\b')").find("without folders"), std::string::npos);
    EXPECT_TRUE(entries(m_dir.path()).empty());
}

TEST_F(LuaStorageTest, ApplicationWindowChecksOrgAndApp) {
    EXPECT_NE(run("ApplicationWindow { app = 'a/b' }").find("ApplicationWindow: the app name \"a/b\" has a '/'"),
              std::string::npos);
    EXPECT_NE(run("ApplicationWindow { org = 'Org' }").find("`org` needs `app`"), std::string::npos);
    EXPECT_NE(run("ApplicationWindow { app = 42 }").find("`app` must be a string"), std::string::npos);
    EXPECT_NE(run("ApplicationWindow { app = 'x', org = '..' }").find("the org name"), std::string::npos);
    EXPECT_NE(run("ui.storage.read('x')"), "") << "a refused app names none";
}

TEST_F(LuaStorageTest, UiAppNamesTheAppFromTheScriptsFirstLine) {
    // An entry script that names the app first, then requires a module that uses storage at its top level.
    test::TempDir app;
    app.write("main.lua", R"(
        ui.app { org = "Org", app = "LuaStorageTest" }
        assert(ui.storage.write("top.txt", "from main"))
        local settings = require "settings"
        return ApplicationWindow { org = "Org", app = "LuaStorageTest", Text { text = settings.value } })");
    app.write("settings.lua", R"(
        assert(ui.storage.write("module.txt", "from the module"))
        return { value = ui.storage.read("top.txt") })");
    m_h.resources().mount("app:/", std::make_shared<DirectoryMount>(app.path()));
    ASSERT_EQ(run(R"(root = ui.__load("app:/main.lua"))"), "");
    ASSERT_EQ(run(R"(assert(root[1].text == "from main", root[1].text))"), "");
    EXPECT_EQ(entries(m_dir.path()), (std::vector<std::string>{"module.txt", "top.txt"}));
    EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front();
}

TEST_F(LuaStorageTest, ApplicationWindowMustAgreeWithUiApp) {
    ASSERT_EQ(run(R"(ui.app { org = "Org", app = "A" })"), "");
    ASSERT_EQ(run(R"(ApplicationWindow { org = "Org", app = "A" })"), "") << "the same names agree";
    ASSERT_EQ(run(R"(ApplicationWindow {})"), "") << "a window that names none agrees";
    const std::string error = run(R"(ApplicationWindow { app = "B" })");
    EXPECT_NE(error.find("test:1: ApplicationWindow { app = \"B\" } doesn't match the app already named "
                         "{ org = \"Org\", app = \"A\" } (by ui.app)"),
              std::string::npos)
        << error;
    EXPECT_NE(run(R"(ApplicationWindow { app = "A" })").find("doesn't match"), std::string::npos) << "org differs";
    // Storage stays the first app's.
    ASSERT_EQ(run(R"(assert(ui.storage.write("x", "y")))"), "");
    EXPECT_TRUE(fs::exists(m_dir.path() / "x"));
}

TEST_F(LuaStorageTest, UiAppTwiceMustGiveTheSameNames) {
    ASSERT_EQ(run(R"(ui.app { app = "A" })"), "");
    ASSERT_EQ(run(R"(ui.app { app = "A" })"), "") << "the same again is fine";
    ASSERT_EQ(run(R"(ui.app { org = "", app = "A" })"), "") << "an empty org is none";
    EXPECT_NE(run(R"(ui.app { app = "B" })")
                  .find("ui.app { app = \"B\" } doesn't match the app already named "
                        "{ app = \"A\" } (by ui.app)"),
              std::string::npos);
    EXPECT_NE(run(R"(ui.app { org = "O", app = "A" })").find("doesn't match"), std::string::npos);
    EXPECT_NE(run(R"(ApplicationWindow { app = "C" })").find("(by ui.app)"), std::string::npos);
    EXPECT_NE(run("ui.app 'A'").find("ui.app: expected a table"), std::string::npos);
    EXPECT_NE(run("ui.app { org = 'O' }").find("ui.app: `org` needs `app`"), std::string::npos);
}

TEST_F(LuaStorageTest, AWindowFirstThenUiAppMustAgreeToo) {
    ASSERT_EQ(run(R"(ApplicationWindow { app = "A" })"), "");
    EXPECT_NE(run(R"(ui.app { app = "B" })").find("(by ApplicationWindow)"), std::string::npos);
    ASSERT_EQ(run(R"(ui.app { app = "A" })"), "");
}
