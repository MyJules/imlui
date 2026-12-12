// The filedialogs feature: the service (imlui.features.filedialogs.dialogs: a cancel, a failure, one dialog at a time,
// an answer from another thread, after a hot reload or after the app ended) with a backend that plays the system's
// dialogs, the Lua functions (pickFile(), pickFiles(), pickSaveFile(), pickFolder(), readFile(), writeFile()) and the
// UI tests' injected dialogs in the headless harness, and reading and writing a file by its path
// (imlui.features.filedialogs.user_file). No test shows a real dialog: without a window the platform's refuses.
#include <gtest/gtest.h>

import std;

import imlui.features.filedialogs.dialogs;
import imlui.lua.errors;
import imlui.features.filedialogs.platform;
import imlui.features.filedialogs.user_file;
import imlui.runtime.main_thread;
import imlui.types.future;
import imlui.test.file_lock;
import imlui.test.headless_frame;
import imlui.test.temp_dir;

using namespace imlui;
using namespace imlui::file_dialogs;
namespace fs = std::filesystem;

namespace {

std::string utf8(const fs::path& p) {
    const std::u8string s = p.generic_u8string();
    return std::string{s.begin(), s.end()};
}

Request request(Kind kind, std::string title = {}) {
    Request r;
    r.kind = kind;
    r.title = std::move(title);
    return r;
}

/// The system's dialogs: each one shown stays up until done() is called.
struct FakeSystem {
    std::vector<Request> shown;
    std::vector<std::function<void(Result)>> done;
    int abandoned = 0;

    Backend backend() {
        return Backend{.show =
                           [this](const Request& r, std::function<void(Result)> d) {
                               shown.push_back(r);
                               done.push_back(std::move(d));
                           },
                       .abandon = [this] { ++abandoned; }};
    }
};

class FileDialogsTest : public ::testing::Test {
protected:
    void SetUp() override {
        clearPosted();
        reset();
        setBackend(m_system.backend());
    }
    void TearDown() override {
        reset();
        clearPosted();
        EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front();
    }
    void run(std::string_view code) { ASSERT_EQ(m_h.run(code), "") << code; }
    void check(std::string_view condition) {
        EXPECT_EQ(m_h.run(std::format("assert({0}, [[failed: {0}]])", condition)), "") << condition;
    }
    /// The error `code` raises.
    std::string raised(std::string_view code) { return m_h.run(code); }

    FakeSystem m_system;
    test::HeadlessFrame m_h{test::HeadlessFrame::Options{.builtins = true}};
};

} // namespace

TEST_F(FileDialogsTest, AChoiceSettlesWithThePath) {
    auto file = pickPath(request(Kind::OpenFile, "Open"));
    ASSERT_EQ(m_system.shown.size(), 1u);
    EXPECT_EQ(m_system.shown[0].title, "Open");
    EXPECT_TRUE(isOpen());
    EXPECT_EQ(file.status(), FutureStatus::Pending);
    m_system.done[0](std::vector<std::string>{"/a/b.txt"});
    EXPECT_EQ(file.status(), FutureStatus::Pending); // posted, not settled on the system's thread
    runPosted();
    ASSERT_EQ(file.status(), FutureStatus::Done);
    EXPECT_FALSE(isOpen());

    auto files = pickPaths(request(Kind::OpenFiles));
    std::thread{[&] { m_system.done[1](std::vector<std::string>{"/a", "/b"}); }}.join();
    runPosted();
    ASSERT_EQ(files.status(), FutureStatus::Done);
}

TEST_F(FileDialogsTest, ACancelIsAValueAndAFailureAnError) {
    run("f = pickFile()");
    m_system.done[0](std::vector<std::string>{});
    runPosted();
    check("f.state == 'done' and f.value == nil");
    run("f = pickFiles()");
    m_system.done[1](std::vector<std::string>{});
    runPosted();
    check("f.state == 'done' and f.value == nil");
    run("f = pickFolder(); f:catch(function(e) message = e end)");
    m_system.done[2](std::unexpected{std::string{"no portal"}});
    runPosted();
    check("f.state == 'failed' and tostring(f.error):find('no portal', 1, true)");
    m_h.renderFrame("root"); // (the rejection was handled)
}

TEST_F(FileDialogsTest, TheLuaFunctionsPassTheirOptions) {
    run(R"(
        f = pickSaveFile { name = "Übung.txt", folder = "C:/x", title = "Save",
                           filters = { { name = "Text", extensions = { "txt", ".md" } },
                                       { name = "All", extensions = { "*" } } } }
    )");
    ASSERT_EQ(m_system.shown.size(), 1u);
    const Request& r = m_system.shown[0];
    EXPECT_EQ(r.kind, Kind::SaveFile);
    EXPECT_EQ(r.name, "Übung.txt");
    EXPECT_EQ(r.folder, "C:/x");
    EXPECT_EQ(r.title, "Save");
    ASSERT_EQ(r.filters.size(), 2u);
    EXPECT_EQ(r.filters[0].name, "Text");
    EXPECT_EQ(r.filters[0].extensions, (std::vector<std::string>{"txt", "md"}));
    EXPECT_EQ(r.filters[1].extensions, std::vector<std::string>{"*"});
    m_system.done[0](std::vector<std::string>{"/tmp/Übung.txt"});
    runPosted();
    check("f.value == '/tmp/Übung.txt'");

    run("f = pickFiles { filters = {} }");
    m_system.done[1](std::vector<std::string>{"/a", "/b"});
    runPosted();
    check("#f.value == 2 and f.value[2] == '/b'");
    run("f = pickFolder { title = 'Where' }");
    EXPECT_EQ(m_system.shown[2].kind, Kind::OpenFolder);
}

TEST_F(FileDialogsTest, BadOptionsRaiseAtTheCallersLine) {
    const auto expect = [&](std::string_view code, std::string_view message) {
        const std::string error = raised(std::format("\n\n{}", code));
        EXPECT_NE(error.find(message), std::string::npos) << code << ": " << error;
        EXPECT_NE(error.find("test:3:"), std::string::npos) << error;
    };
    expect("pickFile('x')", "pickFile: a table of options expected, got string");
    expect("pickFile { filter = {} }", "pickFile: unknown field 'filter' (filters, folder, title)");
    expect("pickFile { name = 'x' }", "unknown field 'name'");
    expect("pickFile { 'x' }", "unknown field '[a number]'");
    expect("pickFolder { filters = {} }", "pickFolder: unknown field 'filters' (folder, title)");
    expect("pickSaveFile { name = 3 }", "`name` must be a string, got number");
    expect("pickSaveFile { name = 'a/b.txt' }", "without its folder");
    expect("pickFile { filters = { 'png' } }", "`filters` must be a list of");
    expect("pickFile { filters = { { name = 'x', extensions = {} } } }", "`filters` must be a list of");
    expect("pickFile { filters = { { name = 'x', extensions = { '*.png' } } } }", "bad extension '*.png'");
    EXPECT_TRUE(m_system.shown.empty());
}

TEST_F(FileDialogsTest, OneDialogAtATime) {
    run("a = pickFile(); b = pickFolder()");
    EXPECT_EQ(m_system.shown.size(), 1u); // the second counts as cancelled, at once
    check("a.state == 'pending' and b.state == 'done' and b.value == nil");
    // A future the script cancelled leaves its dialog up: it still counts, until the system says it closed.
    run("a:cancel(); b = pickFile()");
    check("a.state == 'cancelled' and b.state == 'done' and b.value == nil");
    m_system.done[0](std::vector<std::string>{"/late"});
    runPosted();
    check("a.state == 'cancelled'");
    run("b = pickFile()");
    EXPECT_EQ(m_system.shown.size(), 2u);
}

TEST_F(FileDialogsTest, AHotReloadDropsTheAnswer) {
    run("f = pickFile(); f:next(function(p) error('not in the new script') end)");
    ASSERT_EQ(m_h.reload("root = Column {}"), "");
    EXPECT_TRUE(isOpen()); // the dialog is still on screen
    run("g = pickFile()");
    check("g.state == 'done' and g.value == nil");
    m_system.done[0](std::vector<std::string>{"/a"});
    runPosted();
    EXPECT_FALSE(isOpen());
    run("g = pickFile()");
    m_system.done[1](std::vector<std::string>{"/b"});
    runPosted();
    check("g.value == '/b'");
}

TEST_F(FileDialogsTest, QuittingWithADialogOpenCancelsItsFuture) {
    run("f = pickFile()");
    shutdown();
    EXPECT_EQ(m_system.abandoned, 1);
    EXPECT_FALSE(isOpen());
    check("f.state == 'cancelled'");
    // An answer posted before the app ended, or sent by a system that doesn't stop, finds nobody.
    run("g = pickFile()");
    m_system.done[0](std::vector<std::string>{"/late"});
    runPosted();
    check("f.state == 'cancelled' and g.state == 'pending'");
}

TEST_F(FileDialogsTest, WithoutAWindowTheSystemsDialogFails) {
    setBackend(std::nullopt);
    run("f = pickFile(); f:catch(function() end)");
    runPosted();
    check("f.state == 'failed' and tostring(f.error):find('no window', 1, true)");
}

TEST_F(FileDialogsTest, InjectedDialogsWaitForTheTestsAnswer) {
    run("native.injectFileDialogs(true)");
    check("native.openFileDialog() == nil and native.answerFileDialog('/x') == false");
    run("f = pickSaveFile { name = 'a.txt', filters = { { name = 'Text', extensions = { 'txt' } } } }");
    EXPECT_TRUE(m_system.shown.empty());
    run("d = native.openFileDialog()");
    check("d.kind == 'save' and d.name == 'a.txt' and d.title == nil and d.filters[1].extensions[1] == 'txt'");
    check("native.answerFileDialog('/x') == true");
    check("f.value == '/x' and native.openFileDialog() == nil");
    run("f = pickFiles(); native.answerFileDialog { '/a', '/b' }");
    check("#f.value == 2");
    run("f = pickFiles(); native.answerFileDialog(nil)");
    check("f.state == 'done' and f.value == nil");
    run("f = pickFile(); f:catch(function() end); native.answerFileDialog(nil, 'broken')");
    check("f.state == 'failed'");
    run("f = pickFile()"); // left open: a new Lua state forgets it
    ASSERT_EQ(m_h.reload("root = Column {}"), "");
    EXPECT_FALSE(isOpen());
    run("f = pickFile()");
    EXPECT_EQ(m_system.shown.size(), 1u);
}

TEST(FileDialogLocationTest, FolderAndName) {
    const test::TempDir dir;
    const std::string folder = utf8(dir.path());
    EXPECT_EQ(platform::fileDialogLocation("", ""), "");
    EXPECT_EQ(platform::fileDialogLocation("", "a.txt"), "a.txt");
    EXPECT_EQ(platform::fileDialogLocation(folder + "/none", "a.txt"), "a.txt");
    EXPECT_EQ(platform::fileDialogLocation("\xff", "a.txt"), "a.txt");
    const auto separator = static_cast<char>(fs::path::preferred_separator);
    std::string preferred = folder;
    std::ranges::replace(preferred, '/', separator);
    EXPECT_EQ(platform::fileDialogLocation(folder, ""), preferred + separator);
    EXPECT_EQ(platform::fileDialogLocation(folder + "/", "a.txt"), preferred + separator + "a.txt");
#if defined(_WIN32)
    EXPECT_EQ(platform::fileDialogLocation("C:/", ""), "C:\\\\"); // SDL cuts at the last one
#endif
}

TEST_F(FileDialogsTest, ReadingAndWritingAUsersFile) {
    const test::TempDir dir;
    const std::string path = utf8(dir.path()) + "/Übung 日本.bin";
    run(std::format("path = [[{}]]", path));
    run("s = 'a\\0b\\r\\n\\255'; ok, err = writeFile(path, s)");
    check("ok == true and err == nil");
    EXPECT_TRUE(fs::exists(dir.path() / fs::path{u8"Übung 日本.bin"}));
    check("readFile(path) == s");
    run("assert(writeFile(path, 'x'))"); // shorter: replaced, not overwritten
    check("readFile(path) == 'x'");
    run("assert(writeFile(path, ''))");
    check("readFile(path) == ''");
    EXPECT_EQ(std::distance(fs::directory_iterator{dir.path()}, fs::directory_iterator{}), 1); // no temporary file

    const fs::path file = dir.path() / fs::path{u8"Übung 日本.bin"};
    fs::permissions(file, fs::perms::owner_write | fs::perms::group_write | fs::perms::others_write,
                    fs::perm_options::remove);
    run("ok, err = writeFile(path, 'y')");
    check("ok == false and err:find(\"can't write\", 1, true) and readFile(path) == ''");
    fs::permissions(file, fs::perms::owner_write, fs::perm_options::add);

    run("bytes, err = readFile(path .. '.none')");
    check("bytes == nil and err:find(\"can't read\", 1, true)");
    run("ok, err = writeFile(path .. '/none/x', 's')");
    check("ok == false and type(err) == 'string'");
    run(std::format("ok, err = writeFile([[{0}]], 's'); bytes, err2 = readFile([[{0}]])", utf8(dir.path())));
    check("ok == false and err:find('a folder', 1, true) and bytes == nil and err2:find('a folder', 1, true)");

    EXPECT_NE(raised("readFile('a.txt')").find("isn't an absolute path"), std::string::npos);
    EXPECT_NE(raised("readFile('app:/main.lua')").find("isn't an absolute path"), std::string::npos);
    EXPECT_NE(raised("readFile(3)").find("a path (a string) expected, got number"), std::string::npos);
    EXPECT_NE(raised("writeFile(path)").find("the contents must be a string"), std::string::npos);
}

// As Storage.WaitsForAFileHeldForAMoment: a file another program holds for a moment is written once it lets go.
TEST(UserFileTest, WaitsForAFileHeldForAMoment) {
    const test::TempDir dir;
    const fs::path file = dir.path() / "doc.txt";
    ASSERT_EQ(platform::writeUserFile(utf8(file), "old"), "");
    std::string error = "not tried";
    for (int i = 0; i < 5 && !error.empty(); ++i) {
        test::FileLock lock{file};
        if (!lock.locked()) GTEST_SKIP() << "the file can't be locked here";
        const std::jthread holder{[&lock] {
            std::this_thread::sleep_for(std::chrono::milliseconds{60});
            lock.release();
        }};
        error = platform::writeUserFile(utf8(file), "new");
#if !defined(_WIN32)
        if (!error.empty()) GTEST_SKIP() << "without permissions it isn't held, but not writable";
#endif
    }
    EXPECT_EQ(error, "");
    EXPECT_EQ(platform::readUserFile(utf8(file)).value_or("(unreadable)"), "new");
}

#if !defined(_WIN32)
// The temporary file a private file is replaced through holds its new contents: it is never open to more users than the
// file is, and the file keeps its mode. A new file gets the usual one (what the umask leaves of 0666).
TEST(UserFileTest, AReplacedFileIsNeverOpenToOthers) {
    const test::TempDir dir;
    const fs::path file = dir.path() / "secret.txt";
    const auto mode = [](const fs::path& p) { return fs::status(p).permissions(); };
    ASSERT_EQ(platform::writeUserFile(utf8(file), "old"), "");
    std::ofstream{dir.path() / "usual"} << "";
    EXPECT_EQ(mode(file), mode(dir.path() / "usual"));

    for (const fs::perms kept : {fs::perms{0600}, fs::perms{0640}, fs::perms{0666}}) {
        fs::permissions(file, kept);
        std::atomic<bool> written = false;
        fs::perms seen = fs::perms::none;
        std::jthread watcher{[&] {
            while (!written)
                for (const fs::directory_entry& entry : fs::directory_iterator{dir.path()}) {
                    if (entry.path().extension() != ".tmp") continue;
                    std::error_code ec;                           // it goes while it is looked at
                    if (entry.file_size(ec) == 0 || ec) continue; // empty: the check that the folder takes files
                    if (const fs::file_status status = fs::status(entry.path(), ec); !ec && fs::exists(status))
                        seen |= status.permissions();
                }
        }};
        const std::string contents(std::size_t{64} << 20, 'x');
        EXPECT_EQ(platform::writeUserFile(utf8(file), contents), "");
        written = true;
        watcher.join();
        EXPECT_EQ(seen & ~kept, fs::perms::none) << std::format("{:o}", static_cast<unsigned>(seen));
        EXPECT_EQ(mode(file), kept);
        EXPECT_EQ(fs::file_size(file), contents.size());
    }
}
#endif
