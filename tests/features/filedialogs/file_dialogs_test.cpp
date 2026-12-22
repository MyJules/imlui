// The filedialogs feature: the service (imlui.features.filedialogs.dialogs: a cancel, a failure, one dialog at a time,
// an answer from another thread, after a hot reload or after the app ended) with a backend that plays the system's
// dialogs, the Lua functions (pickFile(), pickFiles(), pickSaveFile(), pickFolder(), readFile(), writeFile()) and the
// UI tests' injected dialogs in the headless harness, the picker's side (a dialog that Lua shows, and what it shows of
// the disk: imlui.features.filedialogs.backends.tui.folders), and reading and writing a file by its path
// (imlui.features.filedialogs.user_file), and the threads the picker asks the disk on, where a call may never return
// (imlui.features.filedialogs.backends.tui.disk_calls). No test shows a real dialog: without a window the platform's
// refuses.
#include <gtest/gtest.h>

import std;

import imlui.features.filedialogs.dialogs;
import imlui.features.linked;
import imlui.lua.errors;
import imlui.features.filedialogs.backends.gui;
import imlui.features.filedialogs.backends.tui;
import imlui.features.filedialogs.backends.tui.disk_calls;
import imlui.features.filedialogs.backends.tui.folders;
import imlui.features.filedialogs.user_file;
import imlui.runtime.background;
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
        EXPECT_EQ(m_h.run(std::format("assert({0}, [==[failed: {0}]==])", condition)), "") << condition;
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
    useBackendParts("gui");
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

// Without the system's dialogs (the app's backend gave none: a terminal), in a program with tui, the dialog is the
// picker's, which Lua shows.
TEST_F(FileDialogsTest, WithoutTheSystemsDialogsThePickerShowsIt) {
    setBackend(std::nullopt);
    check("native.shownFileDialog() == nil and native.closeFileDialog(1, '/x') == false");
    check("native.shownFileDialogNumber() == nil");
    run("f = pickSaveFile { name = 'a.txt', title = 'Save', filters = { { name = 'Text', extensions = { 'txt' } } } }");
    run("d = native.shownFileDialog()");
    check("d.kind == 'save' and d.name == 'a.txt' and d.title == 'Save' and d.folder == nil");
    check("d.filters[1].extensions[1] == 'txt' and math.type(d.number) == 'integer'");
    check("native.shownFileDialogNumber() == d.number"); // what the picker's tick asks
    check("native.openFileDialog() == nil and native.answerFileDialog('/x') == false"); // not the UI tests'
    run("g = pickFile()");                                                              // one at a time here too
    check("g.state == 'done' and g.value == nil and native.shownFileDialog().number == d.number");
    check("native.closeFileDialog(d.number + 1, '/x') == false");
    check("native.closeFileDialog(d.number, '/x/b.txt') == true");
    check("f.value == '/x/b.txt' and native.shownFileDialog() == nil and native.shownFileDialogNumber() == nil");
    check("native.closeFileDialog(d.number, '/x/c.txt') == false and f.value == '/x/b.txt'");

    run("f = pickFiles(); e = native.shownFileDialog()");
    check("e.kind == 'files' and e.number ~= d.number and #e.filters == 0");
    run("native.closeFileDialog(e.number, { '/a', '/b' })");
    check("#f.value == 2 and f.value[2] == '/b'");
    run("f = pickFolder(); native.closeFileDialog(native.shownFileDialog().number, nil)");
    check("f.state == 'done' and f.value == nil");
    EXPECT_NE(raised("native.closeFileDialog(1, 2)").find("a path, a list of paths or nil expected"),
              std::string::npos);

    // Injected dialogs (UI tests) are never the picker's.
    run("native.injectFileDialogs(true); f = pickFile()");
    check("native.shownFileDialog() == nil and native.openFileDialog().kind == 'file'");
    EXPECT_TRUE(m_system.shown.empty());
}

// Nothing of the picker stays on the screen, so a dialog nobody waits for any more is gone, unlike a system's.
TEST_F(FileDialogsTest, ThePickerClosesWithItsFuture) {
    setBackend(std::nullopt);
    run("f = pickFile(); n = native.shownFileDialog().number; f:cancel()");
    check("native.shownFileDialog() == nil and native.closeFileDialog(n, '/x') == false");
    run("f = pickFile()"); // not "another one is open"
    check("f.state == 'pending' and native.shownFileDialog().number > n");

    ASSERT_EQ(m_h.reload("root = Column {}"), "");
    EXPECT_FALSE(isOpen());
    check("native.shownFileDialog() == nil");

    run("f = pickFile()");
    shutdown();
    EXPECT_FALSE(isOpen());
    check("f.state == 'cancelled' and native.shownFileDialog() == nil");

    run("f = pickFile()");
    useBackendParts("gui"); // the app's window opens: the system's from now on
    check("f.state == 'cancelled' and native.shownFileDialog() == nil");
    useBackendParts({});
    run("f = pickFile()");
    check("f.state == 'pending' and native.shownFileDialog() ~= nil");
}

namespace {

/// `name` in the folder `dir`, as the picker's functions spell it.
std::string nativePath(const fs::path& dir, std::u8string_view name = {}) {
    fs::path p = name.empty() ? dir : dir / fs::path{name};
    const std::u8string s = p.make_preferred().u8string();
    return std::string{s.begin(), s.end()};
}

std::vector<std::string> namesOf(const filedialogs::FolderListing& listing) {
    return listing.entries | std::views::transform(&filedialogs::FolderEntry::name) |
           std::ranges::to<std::vector<std::string>>();
}

const filedialogs::FolderEntry* entryOf(const filedialogs::FolderListing& listing, std::string_view name) {
    const auto it = std::ranges::find(listing.entries, name, &filedialogs::FolderEntry::name);
    return it == listing.entries.end() ? nullptr : &*it;
}

std::expected<filedialogs::FolderListing, std::string> list(const fs::path& folder) {
    return filedialogs::listFolder(nativePath(folder), std::stop_token{});
}

constexpr std::string_view pathSeparator = fs::path::preferred_separator == '/' ? "/" : "\\";

} // namespace

TEST(FolderListingTest, FoldersFirstThenByNameWithoutCaseAndDigitsByValue) {
    const test::TempDir dir;
    for (const std::string_view file : {"a10.txt", "A2.txt", "b.txt", "a02.txt", "B 1.txt"})
        dir.write(file, "12345");
    dir.write("z/x", "");
    dir.write("Y/x", "");
    const auto listing = list(dir.path());
    ASSERT_TRUE(listing) << listing.error();
    EXPECT_EQ(namesOf(*listing),
              (std::vector<std::string>{"Y", "z", "A2.txt", "a02.txt", "a10.txt", "B 1.txt", "b.txt"}));
    EXPECT_EQ(listing->path, nativePath(dir.path()));
    EXPECT_EQ(listing->parent, nativePath(dir.path().parent_path()));
    EXPECT_TRUE(listing->entries[0].folder);
    EXPECT_FALSE(listing->entries[0].size);
    EXPECT_FALSE(listing->entries[2].folder);
    EXPECT_EQ(listing->entries[2].size, 5u);

    using filedialogs::compareNames;
    EXPECT_TRUE(compareNames("a2", "a10") < 0);
    EXPECT_TRUE(compareNames("a10", "A2") > 0);
    EXPECT_TRUE(compareNames("a", "a1") < 0);
    EXPECT_TRUE(compareNames("a007b", "a7c") < 0);
    EXPECT_TRUE(compareNames("99999999999999999999999998", "99999999999999999999999999") < 0); // no number holds it
    EXPECT_TRUE(compareNames("Ябко", "авто") > 0);
    EXPECT_TRUE(compareNames("a", "A") != 0); // two names, never equal
}

TEST(FolderListingTest, OddNames) {
    const test::TempDir dir;
    const std::string longName = std::string(150, 'n') + ".txt";
    const auto write = [&](const fs::path& name) { std::ofstream{dir.path() / name} << "x"; };
    write(u8"日本 – Übung.txt");
    write(u8" leading space");
    write(u8".hidden");
    write(longName);
    const auto listing = list(dir.path());
    ASSERT_TRUE(listing) << listing.error();
    EXPECT_EQ(namesOf(*listing), (std::vector<std::string>{" leading space", ".hidden", longName, "日本 – Übung.txt"}));
#if defined(_WIN32)
    EXPECT_FALSE(listing->entries[1].hidden); // a dot means nothing there
#else
    EXPECT_TRUE(listing->entries[1].hidden);
    EXPECT_FALSE(listing->entries[0].hidden);
    // A name that isn't UTF-8 (macOS's file system takes none).
    if (std::ofstream{dir.path() / "bad\xff.txt"} << "x") EXPECT_EQ(list(dir.path())->entries.size(), 4u);
#endif
    // A name from the list resolves to itself, whatever it looks like.
    const auto at = filedialogs::resolvePath(nativePath(dir.path()), " leading space");
    ASSERT_TRUE(at) << at.error();
    EXPECT_EQ(at->path, nativePath(dir.path(), u8" leading space"));
    EXPECT_EQ(at->kind, filedialogs::ResolvedPath::Kind::File);
}

TEST(FolderListingTest, DeepFolders) {
    const test::TempDir dir;
    // Past Windows' MAX_PATH, made from inside: the working directory isn't touched, so by its long form.
    fs::path deep = dir.path();
    for (int i = 0; i < 4; ++i)
        deep /= std::string(90, static_cast<char>('a' + i));
#if defined(_WIN32)
    const fs::path made{LR"(\\?\)" + fs::path{deep}.make_preferred().native()};
#else
    const fs::path made = deep;
#endif
    ASSERT_TRUE(fs::create_directories(made));
    std::ofstream{made / "x.txt"} << "xyz";
    const auto listing = list(deep);
    EXPECT_TRUE(listing) << listing.error();
    if (listing) {
        EXPECT_EQ(namesOf(*listing), std::vector<std::string>{"x.txt"});
        EXPECT_EQ(listing->path, nativePath(deep));
    }
    const auto at = filedialogs::resolvePath(nativePath(deep), "x.txt");
    EXPECT_TRUE(at && at->kind == filedialogs::ResolvedPath::Kind::File);
#if defined(_WIN32)
    fs::remove_all(fs::path{LR"(\\?\)" + fs::path{dir.path() / std::string(90, 'a')}.make_preferred().native()});
#endif
}

TEST(FolderListingTest, ALinkIsWhatItLeadsTo) {
    const test::TempDir dir;
    dir.write("real/a.txt", "x");
    if (!dir.linkFolder("link", "real")) GTEST_SKIP() << "no links can be made here";
    ASSERT_TRUE(dir.linkFolder("gone", "real2"));
    auto listing = list(dir.path());
    ASSERT_TRUE(listing) << listing.error();
    ASSERT_EQ(listing->entries.size(), 3u);
    EXPECT_TRUE(entryOf(*listing, "link")->folder);
    EXPECT_FALSE(entryOf(*listing, "gone")->folder); // a broken one
    EXPECT_FALSE(entryOf(*listing, "gone")->size);
    listing = list(dir.path() / "link");
    ASSERT_TRUE(listing) << listing.error();
    EXPECT_EQ(namesOf(*listing), std::vector<std::string>{"a.txt"});
    EXPECT_EQ(listing->parent, nativePath(dir.path())); // the way back is the way there
}

#if !defined(_WIN32)
// A listing looks at no folder in it (the folder's own list says what each is): a mount whose server is gone, in the
// folder listed, would hold the listing. It looks at a link, which may lead anywhere, after it asked: a link it may not
// look at is listed as a file, and the listing is the folder's own again after each.
TEST(FolderListingTest, AListingLooksAtNoFolderInItAndAsksBeforeALink) {
    const test::TempDir dir;
    dir.write("sub/a.txt", "x");
    dir.write("file.txt", "12345");
    if (!dir.linkFolder("link", "sub")) GTEST_SKIP() << "no links can be made here";
    const std::string folder = nativePath(dir.path());
    std::vector<std::string> asked;
    const std::stop_source stop;
    auto listing = filedialogs::listFolder(folder, stop.get_token(), [&](std::string_view path) {
        asked.emplace_back(path);
        return true;
    });
    ASSERT_TRUE(listing) << listing.error();
    EXPECT_EQ(asked, (std::vector<std::string>{folder + "/link", folder}));
    EXPECT_TRUE(entryOf(*listing, "sub")->folder);
    EXPECT_TRUE(entryOf(*listing, "link")->folder);
    EXPECT_EQ(entryOf(*listing, "file.txt")->size, 5u);

    listing = filedialogs::listFolder(folder, stop.get_token(), [](std::string_view) { return false; });
    ASSERT_TRUE(listing) << listing.error();
    ASSERT_EQ(listing->entries.size(), 3u);
    EXPECT_TRUE(entryOf(*listing, "sub")->folder);
    EXPECT_FALSE(entryOf(*listing, "link")->folder); // not looked at
    EXPECT_EQ(entryOf(*listing, "file.txt")->size, 5u);
}
#endif

TEST(FolderListingTest, WhyAFolderCantBeRead) {
    const test::TempDir dir;
    dir.write("file.txt", "x");
    EXPECT_EQ(list(dir.path() / "none").error(), "There is no such folder");
    EXPECT_EQ(list(dir.path() / "file.txt").error(), "This is not a folder");
    EXPECT_FALSE(filedialogs::listFolder("relative", std::stop_token{}));
    EXPECT_FALSE(filedialogs::listFolder("", std::stop_token{}));
    EXPECT_FALSE(filedialogs::listFolder("\xff", std::stop_token{}));
    std::stop_source stopped;
    stopped.request_stop();
    EXPECT_FALSE(filedialogs::listFolder(nativePath(dir.path()), stopped.get_token()));
#if defined(_WIN32)
    // No user may list it, an administrator neither.
    if (const fs::path closed{"C:/System Volume Information"}; fs::exists(closed)) {
        const auto listing = list(closed);
        if (!listing) EXPECT_EQ(listing.error(), "You have no access to this folder");
    }
#else
    const fs::path closed = dir.path() / "closed";
    fs::create_directory(closed);
    fs::permissions(closed, fs::perms::none);
    const auto listing = list(closed);
    if (!listing) EXPECT_EQ(listing.error(), "You have no access to this folder"); // root reads it
    fs::permissions(closed, fs::perms::owner_all);
#endif
}

TEST(FolderListingTest, ThousandsOfEntries) {
    const test::TempDir dir;
    for (int i = 0; i < 3000; ++i)
        std::ofstream{dir.path() / std::format("file {}.txt", i)};
    const auto listing = list(dir.path());
    ASSERT_TRUE(listing) << listing.error();
    ASSERT_EQ(listing->entries.size(), 3000u);
    EXPECT_EQ(listing->entries[0].name, "file 0.txt");
    EXPECT_EQ(listing->entries[9].name, "file 9.txt");
    EXPECT_EQ(listing->entries[2999].name, "file 2999.txt");
}

TEST(FolderListingTest, PlacesAndRoots) {
    const std::vector<filedialogs::FolderPlace> places = filedialogs::folderPlaces();
    ASSERT_FALSE(places.empty());
    for (const filedialogs::FolderPlace& place : places)
        EXPECT_TRUE(fs::path{place.path}.is_absolute() && !place.name.empty()) << place.path;
    const std::string root = nativePath(fs::temp_directory_path().root_path());
    EXPECT_TRUE(std::ranges::contains(places, root, &filedialogs::FolderPlace::path)) << root;
    const auto listing = filedialogs::listFolder(root, std::stop_token{});
    ASSERT_TRUE(listing) << listing.error();
    EXPECT_EQ(listing->path, root);
    EXPECT_FALSE(listing->parent);
    const auto up = filedialogs::resolvePath(root, "..");
    ASSERT_TRUE(up) << up.error();
    EXPECT_EQ(up->path, root);
}

TEST(FolderListingTest, WhereThePickerOpens) {
    const test::TempDir dir;
    dir.write("file.txt", "x");
    dir.write("last/x", "");
    const std::string folder = nativePath(dir.path());
    const std::string last = nativePath(dir.path(), u8"last");
    EXPECT_EQ(filedialogs::startFolder(folder, last), folder);
    EXPECT_EQ(filedialogs::startFolder(utf8(dir.path()) + "/", last), folder); // either separator, one at the end
    EXPECT_EQ(filedialogs::startFolder("", last), last);
    EXPECT_EQ(filedialogs::startFolder(folder + "/none", last), last);
    EXPECT_EQ(filedialogs::startFolder(folder + "/file.txt", last), last);
    EXPECT_EQ(filedialogs::startFolder("\xff", last), last);
    EXPECT_EQ(filedialogs::startFolder("", ""), nativePath(fs::current_path()));
    EXPECT_EQ(filedialogs::startFolder("", last + "/none"), nativePath(fs::current_path()));
    EXPECT_EQ(filedialogs::startFolder(".", last), nativePath(fs::current_path()));
}

// "Up" in the picker: from the path's text, so no drive is asked (none of these needs to be there), and the places above
// a root or a network share.
TEST(FolderListingTest, TheFolderAroundAPathFromItsTextAlone) {
    const auto parent = [](std::string_view path) { return filedialogs::parentFolder(path).value_or("(none)"); };
    EXPECT_EQ(parent("relative"), "(none)");
    EXPECT_EQ(parent(""), "(none)");
    EXPECT_EQ(parent("\xff"), "(none)");
#if defined(_WIN32)
    EXPECT_EQ(parent(R"(C:\a\b)"), R"(C:\a)");
    EXPECT_EQ(parent(R"(C:\a\b\)"), R"(C:\a)");
    EXPECT_EQ(parent("C:/a/b"), R"(C:\a)");
    EXPECT_EQ(parent(R"(C:\a\.\b\..\c)"), R"(C:\a)");
    EXPECT_EQ(parent(R"(C:\a)"), R"(C:\)");
    EXPECT_EQ(parent(R"(C:\)"), "(none)");
    EXPECT_EQ(parent(R"(C:\a\..)"), "(none)");
    EXPECT_EQ(parent("C:"), "(none)"); // not a path of its own: the folder a command line last had on C:
    EXPECT_EQ(parent(R"(Q:\no\such\drive)"), R"(Q:\no\such)");
    EXPECT_EQ(parent(R"(\\server\share\a\b)"), R"(\\server\share\a)");
    EXPECT_EQ(parent(R"(\\server\share\a)"), R"(\\server\share)");
    EXPECT_EQ(parent("//server/share/a"), R"(\\server\share)");
    EXPECT_EQ(parent(R"(\\server\share)"), "(none)"); // as resolvePath(share, ".."): a share has nothing above it
    EXPECT_EQ(parent(R"(\\server\share\)"), "(none)");
#else
    EXPECT_EQ(parent("/a/b"), "/a");
    EXPECT_EQ(parent("/a/b/"), "/a");
    EXPECT_EQ(parent("/a/./b/../c"), "/a");
    EXPECT_EQ(parent("/a"), "/");
    EXPECT_EQ(parent("/"), "(none)");
    EXPECT_EQ(parent("/a/.."), "(none)");
    EXPECT_EQ(parent("/mnt/gone/deep"), "/mnt/gone");
    EXPECT_EQ(parent("a\\b"), "(none)");
#endif
    // The same as a listing's way up, for a folder that is there.
    const test::TempDir dir;
    dir.write("sub/x", "");
    const auto listing = list(dir.path() / "sub");
    ASSERT_TRUE(listing) << listing.error();
    EXPECT_EQ(filedialogs::parentFolder(listing->path), listing->parent);
}

TEST(FolderListingTest, WhatATypedPathMeans) {
    using Kind = filedialogs::ResolvedPath::Kind;
    const test::TempDir dir;
    dir.write("file.txt", "x");
    dir.write("sub/deep/x", "");
    const std::string folder = nativePath(dir.path());
    const auto means = [&](std::string_view typed, std::u8string_view name, Kind kind) {
        const auto at = filedialogs::resolvePath(folder, typed);
        ASSERT_TRUE(at) << typed << ": " << at.error();
        EXPECT_EQ(at->path, nativePath(dir.path(), name)) << typed;
        EXPECT_EQ(at->kind, kind) << typed;
    };
    means("file.txt", u8"file.txt", Kind::File);
    means("  file.txt\n", u8"file.txt", Kind::File);
    means("\"file.txt\"", u8"file.txt", Kind::File);
    means("'sub'", u8"sub", Kind::Folder);
    means("sub/", u8"sub", Kind::Folder);
    means("sub//deep/../../file.txt", u8"file.txt", Kind::File);
    means("./sub", u8"sub", Kind::Folder);
    means(".", u8"", Kind::Folder);
    means("new Übung.txt", u8"new Übung.txt", Kind::Nothing);
    means("none/x.txt", fs::path{u8"none/x.txt"}.make_preferred().u8string(), Kind::Nothing);
    means(folder, u8"", Kind::Folder);
    means(utf8(dir.path()) + "/sub", u8"sub", Kind::Folder);
    means("\"" + folder + std::string{pathSeparator} + "file.txt\" ", u8"file.txt", Kind::File);
    const auto up = filedialogs::resolvePath(folder, "..");
    ASSERT_TRUE(up) << up.error();
    EXPECT_EQ(up->path, nativePath(dir.path().parent_path()));

    const auto home = filedialogs::resolvePath(folder, "~");
    ASSERT_TRUE(home) << home.error();
    EXPECT_EQ(home->path, filedialogs::folderPlaces().front().path);
    EXPECT_EQ(home->kind, Kind::Folder);
    const auto inHome = filedialogs::resolvePath(folder, "~/no such file");
    ASSERT_TRUE(inHome) << inHome.error();
    EXPECT_EQ(inHome->path, home->path + std::string{pathSeparator} + "no such file");
    means("~tilde", u8"~tilde", Kind::Nothing);
    dir.write("~/x", ""); // a folder of that name: a name from the list is the thing itself
    means("~", u8"~", Kind::Folder);

    for (const std::string_view bad : {std::string_view{""}, std::string_view{"  "}, std::string_view{"\"\""},
                                       std::string_view{"\xff"}, std::string_view{"a\0b", 3}}) {
        const auto at = filedialogs::resolvePath(folder, bad);
        EXPECT_TRUE(!at && !at.error().empty()) << bad;
    }
    EXPECT_EQ(filedialogs::resolvePath(folder, std::string(300, 'x')).error(), "The name is too long");
    EXPECT_FALSE(filedialogs::resolvePath("relative", "x"));
#if defined(_WIN32)
    means("sub\\deep", u8"sub\\deep", Kind::Folder);
    means(R"(\\?\)" + folder, u8"", Kind::Folder);
    EXPECT_EQ(filedialogs::resolvePath(folder, "c:").value().path, "c:\\");
    EXPECT_EQ(filedialogs::resolvePath(folder, "c:x").value().path, "c:\\x");
    EXPECT_EQ(filedialogs::resolvePath("C:\\x", "\\y").value().path, "C:\\y");
    EXPECT_EQ(filedialogs::resolvePath(folder, R"(c:\\x\\y)").value().path, R"(c:\x\y)"); // from source code
    EXPECT_EQ(filedialogs::resolvePath(R"(\\localhost\share)", "..").value().path, R"(\\localhost\share)");
    EXPECT_EQ(filedialogs::resolvePath(folder, "a?b").error(), "A name can't have ? in it");
    EXPECT_FALSE(filedialogs::resolvePath(folder, "ab:c"));
    EXPECT_FALSE(filedialogs::resolvePath(folder, "a\nb"));
    EXPECT_FALSE(filedialogs::resolvePath(folder, "\\\\.\\NUL"));
#else
    means("a\\b", u8"a\\b", Kind::Nothing); // a character like any other
    EXPECT_EQ(filedialogs::resolvePath(folder, "/").value().path, "/");
#endif
}

TEST_F(FileDialogsTest, ThePickersLuaFunctions) {
    const test::TempDir dir;
    dir.write("sub/x", "");
    dir.write("a.txt", "12345");
    setBackend(std::nullopt);
    run(std::format("folder = [[{}]]", nativePath(dir.path())));
    const auto settle = [&](std::string_view future) {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{20};
        const std::string settled = std::format("assert({}.state ~= 'pending')", future);
        while (!m_h.run(settled).empty() && std::chrono::steady_clock::now() < deadline) {
            std::this_thread::sleep_for(std::chrono::milliseconds{1});
            runPosted();
        }
    };
    run("f = native.listFolder(folder)");
    check("f.state == 'pending'"); // never read on this thread
    settle("f");
    check("f.state == 'done' and f.value.path == folder and type(f.value.parent) == 'string'");
    check("#f.value.entries == 2");
    run("a, b = f.value.entries[1], f.value.entries[2]");
    check("a.name == 'sub' and a.folder == true and a.hidden == false and a.size == nil");
    check("b.name == 'a.txt' and b.folder == false and math.type(b.size) == 'integer' and b.size == 5");
    run("f = native.listFolder(folder .. '/none'); f:catch(function() end)");
    settle("f");
    check("f.state == 'failed' and tostring(f.error):find('There is no such folder', 1, true)");
    run("f = native.listFolder(folder); f:cancel()");
    check("f.state == 'cancelled'");

    // What a typed path means, and where the picker opens: looked at in the background too (a drive may be gone).
    run("f = native.resolvePath(folder, 'a.txt')");
    check("f.state == 'pending'");
    settle("f");
    check("f.state == 'done' and f.value.path:find('a.txt', 1, true) and f.value.kind == 'file'");
    run("f = native.resolvePath(folder, 'sub')");
    settle("f");
    check("f.value.kind == 'folder'");
    run("f = native.resolvePath(folder, 'new')");
    settle("f");
    check("f.state == 'done' and f.value.path ~= nil and f.value.kind == nil");
    run("f = native.resolvePath(folder, ''); f:catch(function() end)");
    settle("f");
    check("f.state == 'failed' and #tostring(f.error) > 0");
    run("f = native.resolvePath(folder, 'a.txt'); f:cancel()");
    check("f.state == 'cancelled'");
    check("native.folderPlaces()[1].path ~= nil and native.folderPlaces()[1].name ~= nil");

    // The folder around a path, from its text: at once.
    run(std::format("sub, subX = [[{}]], [[{}]]", nativePath(dir.path(), u8"sub"), nativePath(dir.path(), u8"sub/x")));
    check("native.parentFolder(subX) == sub and native.parentFolder(sub) == folder");
    check("native.parentFolder('relative') == nil");

    // It opens where the last pick was: a file's folder, or the folder picked.
    run("f = native.startFolder(folder)");
    check("f.state == 'pending'");
    settle("f");
    check("f.value == folder");
    run("pickFile(); native.closeFileDialog(native.shownFileDialog().number, subX)");
    run("f = native.startFolder()");
    settle("f");
    check("f.value == sub");
    run("f = native.resolvePath(nil, 'x')"); // without a folder: in the one it opens in
    settle("f");
    check("f.value.path == subX and f.value.kind == 'file'");
    run("pickFile(); native.closeFileDialog(native.shownFileDialog().number, nil)");
    run("f = native.startFolder()");
    settle("f");
    check("f.value == sub");
    run("pickFolder(); native.closeFileDialog(native.shownFileDialog().number, folder)");
    run("f = native.startFolder()");
    settle("f");
    check("f.value == folder");
    run("f = native.startFolder(); f:cancel()");
    check("f.state == 'cancelled'");
}

namespace {

using namespace std::chrono_literals;
using filedialogs::DiskCalls;

/// Holds the disk calls that wait on it, as a drive that never answers, until it opens. Shared with the calls: one
/// left in a stuck call may wake after its test.
class DiskGate {
public:
    void wait() {
        std::unique_lock lock{m_mutex};
        ++m_waiting;
        m_changed.notify_all();
        m_changed.wait(lock, [&] { return m_open; });
    }
    void open() {
        {
            const std::scoped_lock lock{m_mutex};
            m_open = true;
        }
        m_changed.notify_all();
    }
    /// Whether `count` calls came to it, within a few seconds.
    [[nodiscard]] bool reached(std::size_t count) {
        std::unique_lock lock{m_mutex};
        return m_changed.wait_for(lock, 10s, [&] { return m_waiting >= count; });
    }
    /// The calls that came to it so far.
    [[nodiscard]] std::size_t waiting() {
        const std::scoped_lock lock{m_mutex};
        return m_waiting;
    }

private:
    std::mutex m_mutex;
    std::condition_variable m_changed;
    std::size_t m_waiting = 0;
    bool m_open = false;
};

/// Opens the gate when the test ends, however it ends: no thread stays held.
struct GateOpener {
    std::shared_ptr<DiskGate> gate;
    ~GateOpener() { gate->open(); }
};

/// What became of a disk call: "" while it runs, "done", or why it failed. The first answer counts, as a future's.
class DiskAnswer {
public:
    void set(std::string text) {
        {
            const std::scoped_lock lock{m_mutex};
            if (m_text.empty()) m_text = std::move(text);
        }
        m_settled.notify_all();
    }
    [[nodiscard]] std::string now() {
        const std::scoped_lock lock{m_mutex};
        return m_text;
    }
    /// The answer, once there is one (within a few seconds).
    [[nodiscard]] std::string waited() {
        std::unique_lock lock{m_mutex};
        m_settled.wait_for(lock, 10s, [&] { return !m_text.empty(); });
        return m_text;
    }

private:
    std::mutex m_mutex;
    std::condition_variable m_settled;
    std::string m_text;
};

/// A call about `path` that waits for `gate` (none: it doesn't) and answers "done".
std::shared_ptr<DiskAnswer> diskCall(DiskCalls& calls, std::string_view path, std::shared_ptr<DiskGate> gate = {}) {
    auto answer = std::make_shared<DiskAnswer>();
    calls.run(
        path,
        [answer, gate](const std::stop_token&, const filedialogs::MayAsk&) {
            if (gate) gate->wait();
            answer->set("done");
        },
        [answer](std::string message) { answer->set(std::move(message)); });
    return answer;
}

/// A path on drive `drive`: on Windows its letter; elsewhere, where the root a stuck call holds up is its path, a
/// folder of its own (`rest` "a/b" is under "a").
std::string onDrive(char drive, std::string_view rest = "a") {
#if defined(_WIN32)
    return std::format("{}:\\{}", drive, rest);
#else
    return std::format("/imlui-drive-{}/{}", drive, rest);
#endif
}

/// Whether `condition` comes true within a few seconds.
bool eventually(const std::function<bool()>& condition) {
    const auto deadline = std::chrono::steady_clock::now() + 10s;
    while (!condition()) {
        if (std::chrono::steady_clock::now() > deadline) return false;
        std::this_thread::sleep_for(1ms);
    }
    return true;
}

const std::string driveNotAnswering{filedialogs::driveNotAnswering};

} // namespace

TEST(PickerDiskCallsTest, TheRootACallHoldsUp) {
    const auto root = [](std::string_view path) { return DiskCalls::rootOf(path); };
    EXPECT_EQ(root(""), "");
    EXPECT_EQ(root("relative/x"), "");
#if defined(_WIN32)
    EXPECT_EQ(root(R"(C:\a\b)"), "C:");
    EXPECT_EQ(root("c:/a"), "C:");
    EXPECT_EQ(root("c:"), "C:");
    EXPECT_EQ(root(R"(\\Server\Share\a\b)"), R"(\\server\share)");
    EXPECT_EQ(root("//server/share"), R"(\\server\share)");
    EXPECT_EQ(root(R"(\\?\UNC\server\share\a)"), R"(\\server\share)");
    EXPECT_EQ(root(R"(\\?\D:\a)"), "D:");
#else
    // The mount a path is on, so that a dead one fails as a whole; on the root file system, the path itself.
    const std::vector<std::string> mounts{"/", "/mnt/nfs", "/mnt/nfs/inner", "/media/a b", "relative"};
    const auto among = [&](std::string_view path) { return DiskCalls::rootAmong(path, mounts); };
    EXPECT_EQ(among("/mnt/nfs/a/"), "/mnt/nfs");
    EXPECT_EQ(among("/mnt//nfs/./a/b"), "/mnt/nfs");
    EXPECT_EQ(among("/mnt/nfs"), "/mnt/nfs");
    EXPECT_EQ(among("/mnt/nfs/inner/x"), "/mnt/nfs/inner");
    EXPECT_EQ(among("/mnt/nfsx/a"), "/mnt/nfsx/a"); // a name that begins like a mount's
    EXPECT_EQ(among("/media/a b/c"), "/media/a b");
    EXPECT_EQ(among("/home/u/x/"), "/home/u/x");
    EXPECT_EQ(among("/mnt"), "/mnt");
    EXPECT_EQ(among("/"), "/");
    EXPECT_EQ(among("relative/x"), "");
    EXPECT_EQ(DiskCalls::rootAmong("/a/b/", {}), "/a/b");
    EXPECT_EQ(root("/imlui-no-such-mount/a/"), "/imlui-no-such-mount/a"); // with the system's mounts
#endif
}

// A call that hasn't come back may only be slow: until its timeout it holds its worker and nothing else.
TEST(PickerDiskCallsTest, ACallThatHangsHoldsUpNoOtherDrive) {
    DiskCalls calls{DiskCalls::Options{.threads = 2, .timeout = 60s, .stuckLimit = 4}};
    const auto gate = std::make_shared<DiskGate>();
    const GateOpener opener{gate};
    const auto hanging = diskCall(calls, onDrive('Q'), gate);
    ASSERT_TRUE(gate->reached(1));
    EXPECT_EQ(diskCall(calls, onDrive('R'))->waited(), "done");
    EXPECT_EQ(diskCall(calls, onDrive('Q', "a/b"))->waited(), "done"); // its drive too: it isn't stuck yet
    EXPECT_EQ(hanging->now(), "");
    EXPECT_EQ(calls.stuckCount(), 0u);
    gate->open();
    EXPECT_EQ(hanging->waited(), "done");
}

TEST(PickerDiskCallsTest, AStuckCallFailsAndItsDriveFailsAtOnceUntilItReturns) {
    DiskCalls calls{DiskCalls::Options{.threads = 2, .timeout = 100ms, .stuckLimit = 4}};
    const auto gate = std::make_shared<DiskGate>();
    const GateOpener opener{gate};
    const auto stuck = diskCall(calls, onDrive('Q'), gate);
    EXPECT_EQ(stuck->waited(), driveNotAnswering); // after the timeout, from the watchdog
    EXPECT_EQ(calls.stuckCount(), 1u);

    // Under its drive a call fails at once, here, and takes no thread.
    EXPECT_EQ(diskCall(calls, onDrive('Q', "a/b"), gate)->now(), driveNotAnswering);
    EXPECT_EQ(gate->waiting(), 1u);
    // Other drives answer, on the workers left and the one that took the stuck one's place.
    EXPECT_EQ(diskCall(calls, onDrive('R'))->waited(), "done");
    EXPECT_EQ(diskCall(calls, onDrive('R'))->waited(), "done");
    // A call that looks at several paths (where the picker opens) is told which it mustn't ask.
    const auto asked = std::make_shared<DiskAnswer>();
    calls.run(
        {},
        [asked](const std::stop_token&, const filedialogs::MayAsk& mayAsk) {
            const bool stuckOne = mayAsk(onDrive('Q', "a/c"));
            const bool other = mayAsk(onDrive('R'));
            asked->set(std::format("{} {}", stuckOne, other));
        },
        [asked](std::string message) { asked->set(std::move(message)); });
    EXPECT_EQ(asked->waited(), "false true");

    // Once it comes back its drive is free again; what it answered late counts for nothing.
    gate->open();
    EXPECT_TRUE(eventually([&] { return calls.stuckCount() == 0; }));
    EXPECT_EQ(diskCall(calls, onDrive('Q', "a/b"))->waited(), "done");
    EXPECT_EQ(stuck->now(), driveNotAnswering);
}

TEST(PickerDiskCallsTest, PastTheLimitOfStuckCallsEveryCallFailsAtOnce) {
    DiskCalls calls{DiskCalls::Options{.threads = 2, .timeout = 50ms, .stuckLimit = 3}};
    const auto gate = std::make_shared<DiskGate>();
    const GateOpener opener{gate};
    for (const char drive : {'Q', 'R', 'S'})
        EXPECT_EQ(diskCall(calls, onDrive(drive), gate)->waited(), driveNotAnswering) << drive;
    EXPECT_EQ(calls.stuckCount(), 3u);
    // A drive that would answer too: no thread is started for it.
    EXPECT_EQ(diskCall(calls, onDrive('T'), gate)->now(), std::string{filedialogs::tooManyNotAnswering});
    EXPECT_EQ(gate->waiting(), 3u);
    gate->open();
    EXPECT_TRUE(eventually([&] { return calls.stuckCount() == 0; }));
    EXPECT_EQ(diskCall(calls, onDrive('T'))->waited(), "done");
}

// As shutdownBackground(): a call that doesn't end in time is left to end when it can, with the state it uses.
TEST(PickerDiskCallsTest, AShutdownWaitsForAHangingCallNoLongerThanItSays) {
    auto calls = std::make_unique<DiskCalls>(DiskCalls::Options{.threads = 2, .timeout = 60s, .stuckLimit = 4});
    const auto gate = std::make_shared<DiskGate>();
    const GateOpener opener{gate};
    const auto hanging = diskCall(*calls, onDrive('Q'), gate);
    ASSERT_TRUE(gate->reached(1));
    const auto began = std::chrono::steady_clock::now();
    calls->shutdown(began + 200ms);
    const auto took = std::chrono::steady_clock::now() - began;
    EXPECT_GE(took, 150ms);
    EXPECT_LT(took, backgroundShutdownWait);
    EXPECT_EQ(diskCall(*calls, onDrive('R'))->waited(), "done"); // calls after it start new threads
    calls.reset();                                               // those end at once: the hanging one isn't theirs
    gate->open();
    EXPECT_EQ(hanging->waited(), "done");
}

namespace {

/// Puts the picker's disk calls back as they were when the test ends: the gate open, no hook, the usual options.
struct PickerDiskReset {
    std::shared_ptr<DiskGate> gate;
    ~PickerDiskReset() {
        gate->open();
        filedialogs::backends::tui::setDiskCallHook({});
        filedialogs::backends::tui::pickerDiskCalls().restart({});
    }
};

} // namespace

// The picker's calls on drives that never answer take none of the background runner's workers, which the whole app
// shares: as many as it has, each on a drive of its own, and a runAsync still runs.
TEST_F(FileDialogsTest, ThePickersDiskCallsTakeNoneOfTheRunnersWorkers) {
    using filedialogs::backends::tui::pickerDiskCalls;
    setBackend(std::nullopt);
    const std::size_t count = backgroundThreadLimit() + 1;
    pickerDiskCalls().restart({.threads = 2, .timeout = 100ms, .stuckLimit = count + 1});
    auto gate = std::make_shared<DiskGate>();
    const PickerDiskReset restore{gate};
    filedialogs::backends::tui::setDiskCallHook([gate](std::string_view) { gate->wait(); });
    // Paths that fail at once once the gate opens: not UTF-8, so no drive is asked.
#if defined(_WIN32)
    const auto luaPath = [](char drive) { return std::format(R"("{}:\\\255")", drive); };
    const auto luaPathUnder = [](char drive) { return std::format(R"("{}:\\x\\\255")", drive); };
#else
    const auto luaPath = [](char drive) { return std::format(R"("/imlui-drive-{}/\255")", drive); };
    const auto luaPathUnder = [](char drive) { return std::format(R"("/imlui-drive-{}/\255/x")", drive); };
#endif
    run("f = {}");
    for (std::size_t i = 0; i < count; ++i)
        run(std::format("f[{0}] = native.listFolder({1}); f[{0}]:catch(function() end)", i + 1,
                        luaPath(static_cast<char>('A' + i))));
    ASSERT_TRUE(gate->reached(2)); // the picker's two workers are held

    const auto ran = std::make_shared<std::atomic<bool>>(false);
    runInBackground([ran](std::stop_token) { *ran = true; });
    EXPECT_TRUE(eventually([&] { return ran->load(); }));

    // Each fails after its timeout, two at a time, and a worker each is left in them.
    const auto settled = [&](std::string_view futures) {
        const std::string all = std::format("for _, x in ipairs({}) do assert(x.state ~= 'pending') end", futures);
        return eventually([&] {
            runPosted();
            return m_h.run(all).empty();
        });
    };
    EXPECT_TRUE(settled("f"));
    for (std::size_t i = 0; i < count; ++i)
        check(std::format("f[{}].state == 'failed' and tostring(f[{}].error):find([[{}]], 1, true)", i + 1, i + 1,
                          driveNotAnswering));
    EXPECT_EQ(pickerDiskCalls().stuckCount(), count);
    EXPECT_EQ(gate->waiting(), count);
    // Under a drive that isn't answering, a call fails at once.
    run(std::format("g = native.listFolder({}); g:catch(function() end)", luaPathUnder('A')));
    EXPECT_TRUE(settled("{ g }"));
    check(std::format("tostring(g.error):find([[{}]], 1, true)", driveNotAnswering));
    EXPECT_EQ(gate->waiting(), count);

    // Once they come back, their drives are asked again.
    gate->open();
    EXPECT_TRUE(eventually([&] { return pickerDiskCalls().stuckCount() == 0; }));
    run(std::format("g = native.listFolder({}); g:catch(function() end)", luaPathUnder('A')));
    EXPECT_TRUE(settled("{ g }"));
    check("g.state == 'failed' and tostring(g.error):find('There is no such folder', 1, true)");

    // The runner's shutdown ends the picker's threads too, waiting for a call no longer than for its own.
    pickerDiskCalls().restart({.threads = 2, .timeout = 60s, .stuckLimit = 4});
    auto held = std::make_shared<DiskGate>();
    const GateOpener opener{held};
    filedialogs::backends::tui::setDiskCallHook([held](std::string_view) { held->wait(); });
    run(std::format("h = native.listFolder({}); h:catch(function() end)", luaPath('B')));
    ASSERT_TRUE(held->reached(1));
    const auto began = std::chrono::steady_clock::now();
    shutdownBackground(200ms);
    const auto took = std::chrono::steady_clock::now() - began;
    EXPECT_GE(took, 150ms);
    EXPECT_LT(took, backgroundShutdownWait);
    held->open(); // it then fails, to nobody's harm: what it uses is its own
    EXPECT_TRUE(settled("{ h }"));
}

TEST(FileDialogLocationTest, FolderAndName) {
    const test::TempDir dir;
    const std::string folder = utf8(dir.path());
    EXPECT_EQ(filedialogs::backends::gui::fileDialogLocation("", ""), "");
    EXPECT_EQ(filedialogs::backends::gui::fileDialogLocation("", "a.txt"), "a.txt");
    EXPECT_EQ(filedialogs::backends::gui::fileDialogLocation(folder + "/none", "a.txt"), "a.txt");
    EXPECT_EQ(filedialogs::backends::gui::fileDialogLocation("\xff", "a.txt"), "a.txt");
    const auto separator = static_cast<char>(fs::path::preferred_separator);
    std::string preferred = folder;
    std::ranges::replace(preferred, '/', separator);
    EXPECT_EQ(filedialogs::backends::gui::fileDialogLocation(folder, ""), preferred + separator);
    EXPECT_EQ(filedialogs::backends::gui::fileDialogLocation(folder + "/", "a.txt"), preferred + separator + "a.txt");
#if defined(_WIN32)
    EXPECT_EQ(filedialogs::backends::gui::fileDialogLocation("C:/", ""), "C:\\\\"); // SDL cuts at the last one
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
