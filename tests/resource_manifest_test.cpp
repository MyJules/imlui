// Tests for resource manifests (imlui.tools.resource_manifest, read by imlui_rc and imlui_pack): glob patterns,
// groups, include/exclude, the compression override, errors (a missing prefix, a missing file, a path leaving the
// base folder, the sandbox), the dependency file and file listing, merging groups into one .pak, and end to end: the
// modules imlui_add_resources generates match their manifest, embedded (the library's in release builds, a forced
// EMBED ON copy of the smoke app's) and not embedded (the library's in dev builds, a forced EMBED OFF copy).
#include <gtest/gtest.h>

import std;
import imlui.resources;
import imlui.resources.directory_mount;
import imlui.resources.mount;
import imlui.resources.packed_mount;
import imlui.resources.package;
import imlui.resources.pak_mount;
import imlui.embedded.imlui;
import imlui.embedded.smoke_embedded;
import imlui.icons.fluent.linked;
import imlui.icons.material.linked;
import imlui.skin.fluent.linked;
import imlui.skin.material.linked;
#ifdef IMLUI_TEST_DEV_PATHS
import imlui.embedded.smoke_sources;
#endif
import imlui.tools.depfile;
import imlui.tools.encoding_cache;
import imlui.tools.rc;
import imlui.resources.glob;
import imlui.tools.pack;
import imlui.tools.resource_encoding;
import imlui.tools.resource_manifest;
import imlui.tools.source_files;
import imlui.test.temp_dir;

using namespace imlui;

namespace {

namespace fs = std::filesystem;

/// Writes `source` as `<dir>/<name>` and parses it; the error, if any, in `error`.
std::optional<tools::ResourceManifest> manifest(const test::TempDir& dir, std::string_view source, std::string& error,
                                                std::string_view name = "resources.lua") {
    dir.write(name, source);
    return tools::loadManifest(dir.path() / name, error);
}

/// The paths of a group's files.
std::vector<std::string> paths(const tools::ResourceGroup& group) {
    std::vector<std::string> out;
    for (const auto& f : group.files)
        out.push_back(f.path);
    return out;
}

/// The error a manifest fails with ("" when it parses).
std::string failure(const test::TempDir& dir, std::string_view source) {
    std::string error;
    return manifest(dir, source, error) ? std::string{} : error;
}

std::string repeated(std::string_view seed, int times) {
    std::string out;
    for (int i = 0; i < times; ++i)
        out += seed;
    return out;
}

} // namespace

// ------------------------------------------------------------------ glob patterns

TEST(Glob, MatchesStarQuestionMarkAndDoubleStar) {
    EXPECT_TRUE(globMatch("*.lua", "main.lua"));
    EXPECT_FALSE(globMatch("*.lua", "ui/Card.lua")); // `*` stays in one folder
    EXPECT_FALSE(globMatch("*.lua", "main.luac"));
    EXPECT_TRUE(globMatch("ma?n.lua", "main.lua"));
    EXPECT_FALSE(globMatch("a?b", "a/b"));
    EXPECT_TRUE(globMatch("**", "a/b/c.txt"));
    EXPECT_TRUE(globMatch("**/*.lua", "main.lua")); // `**/` matches no folder too
    EXPECT_TRUE(globMatch("**/*.lua", "ui/cards/Card.lua"));
    EXPECT_FALSE(globMatch("**/*.lua", "ui/logo.png"));
    EXPECT_TRUE(globMatch("ui/**", "ui/a/b.png"));
    EXPECT_FALSE(globMatch("ui/**", "uix/b.png"));
    EXPECT_TRUE(globMatch("a/**/b.txt", "a/b.txt"));
    EXPECT_TRUE(globMatch("a/**/b.txt", "a/x/y/b.txt"));
    EXPECT_TRUE(globMatch("main.lua", "main.lua"));
    EXPECT_FALSE(globMatch("main.lua", "x/main.lua"));
}

// Corners of the wildcards: `*` and `?` never cross a `/`, `**` does anywhere in a segment, only a whole `**/` segment
// may match no folder, and runs of `*` after `**` are one `**`.
TEST(Glob, WildcardCorners) {
    EXPECT_TRUE(globMatch("a**b", "a/x/b"));
    EXPECT_TRUE(globMatch("a**b", "ab"));
    EXPECT_FALSE(globMatch("a**/b", "a/b/c")); // not a whole segment: `**` matches "", the `/` must be there
    EXPECT_TRUE(globMatch("a**/b", "a/b"));
    EXPECT_FALSE(globMatch("x**/b", "b"));
    EXPECT_TRUE(globMatch("***/b", "x/b"));
    EXPECT_FALSE(globMatch("***/b", "b")); // `***` isn't the segment `**`
    EXPECT_TRUE(globMatch("**/**/b", "b"));
    EXPECT_TRUE(globMatch("*/", "a/"));
    EXPECT_FALSE(globMatch("*", "a/"));
    EXPECT_TRUE(globMatch("*", ""));
    EXPECT_FALSE(globMatch("?", ""));
    EXPECT_TRUE(globMatch("", ""));
    EXPECT_FALSE(globMatch("", "a"));
    EXPECT_TRUE(globMatch("a/*/c/**", "a/b/c/d/e"));
    EXPECT_FALSE(globMatch("a/*/c/**", "a/b/x/c/d"));
}

// Matching takes time proportional to pattern x path: backtracking over the wildcards was exponential in their number
// (seconds for `*a*a*a*a*a*a*a*b` on 40 characters, far longer for these).
TEST(Glob, PathologicalPatternsMatchQuickly) {
    const std::string path(2000, 'a');
    const auto start = std::chrono::steady_clock::now();
    EXPECT_FALSE(globMatch("**a**a**a**a**a**a**a**a**a**a**b", path));
    EXPECT_FALSE(globMatch("*a*a*a*a*a*a*a*a*a*a*a*a*a*a*a*a*b", path));
    EXPECT_FALSE(globMatch("**/**/**/**/**/**/**/**/**/**/b", std::string(200, '/') + "x"));
    EXPECT_TRUE(globMatch("**a**a**a**a**a**a**a**a**a**a**a", path));
    EXPECT_LT(std::chrono::steady_clock::now() - start, std::chrono::seconds{5});
}

TEST(Glob, RootsAndProblems) {
    EXPECT_EQ(globRoot("ui/icons/*.png"), "ui/icons");
    EXPECT_EQ(globRoot("ui/main.lua"), "ui");
    EXPECT_EQ(globRoot("*.lua"), "");
    EXPECT_EQ(globRoot("**/x/*.lua"), "");
    EXPECT_EQ(globProblem("ui/**/*.lua"), "");
    for (const char* bad : {"", "/abs/*.lua", "../*.lua", "a/../b", "a//b", "./a", "a\\b", "c:/x"})
        EXPECT_NE(globProblem(bad), "") << bad;
}

// ------------------------------------------------------------------ groups and selection

TEST(ResourceManifest, OneGroupWithFilesAndPatterns) {
    test::TempDir dir;
    dir.write("app/main.lua", "-- main");
    dir.write("app/ui/Card.lua", "-- card");
    dir.write("app/ui/deep/Badge.lua", "-- badge");
    dir.write("app/logo.png", "png");
    dir.write("app/notes.md", "# notes");
    dir.write("app/data/config.json", "{}");
    std::string error;
    const auto m = manifest(dir, R"(return {
        prefix = "app",
        base = "app",
        files = { "notes.md" },
        include = { "**/*.lua", "*.png" },
        exclude = "ui/deep/**",
    })",
                            error);
    ASSERT_TRUE(m) << error;
    ASSERT_EQ(m->groups.size(), 1U);
    const auto& g = m->groups[0];
    EXPECT_EQ(g.mountPoint, "app:/");
    EXPECT_TRUE(fs::equivalent(g.base, dir.path() / "app"));
    EXPECT_EQ(paths(g), (std::vector<std::string>{"logo.png", "main.lua", "notes.md", "ui/Card.lua"}));
    for (const auto& f : g.files) {
        EXPECT_TRUE(fs::equivalent(f.file, dir.path() / "app" / f.path)) << f.path;
        EXPECT_FALSE(f.compress) << f.path;
    }
    // The selection as written, for the dev folder mount (ResourceSelection), which then serves the same files.
    EXPECT_EQ(g.listed, (std::vector<std::string>{"notes.md"}));
    EXPECT_EQ(g.include, (std::vector<std::string>{"**/*.lua", "*.png"}));
    EXPECT_EQ(g.exclude, (std::vector<std::string>{"ui/deep/**"}));
    const ResourceSelection selection{.files = g.listed, .include = g.include, .exclude = g.exclude, .unmatched = {}};
    std::vector<std::string> served;
    for (const auto& entry : fs::recursive_directory_iterator(g.base))
        if (entry.is_regular_file()) {
            const auto relative = entry.path().lexically_relative(g.base).generic_u8string();
            std::string path{relative.begin(), relative.end()};
            if (selection.contains(path)) served.push_back(std::move(path));
        }
    std::ranges::sort(served);
    EXPECT_EQ(served, paths(g));
}

TEST(ResourceManifest, ListOfGroupsWithMountFolders) {
    test::TempDir dir;
    dir.write("lua/imlui.lua", "-- lib");
    dir.write("fonts/a.ttf", "font");
    dir.write("fonts/LICENSE.txt", "license");
    std::string error;
    const auto m = manifest(dir, R"(return {
        { prefix = "imlui", base = "lua", include = "**" },
        { prefix = "imlui", mount = "/fonts/", base = "fonts", files = { "a.ttf" } },
    })",
                            error);
    ASSERT_TRUE(m) << error;
    ASSERT_EQ(m->groups.size(), 2U);
    EXPECT_EQ(m->groups[0].mountPoint, "imlui:/");
    EXPECT_EQ(paths(m->groups[0]), (std::vector<std::string>{"imlui.lua"}));
    EXPECT_EQ(m->groups[1].mountPoint, "imlui:/fonts/");
    EXPECT_EQ(paths(m->groups[1]), (std::vector<std::string>{"a.ttf"}));
    EXPECT_TRUE(fs::equivalent(m->groups[1].base, dir.path() / "fonts"));
}

TEST(ResourceManifest, NeverMatchesItselfUnlessListed) {
    test::TempDir dir;
    dir.write("main.lua", "-- main");
    std::string error;
    auto m = manifest(dir, R"(return { prefix = "app", include = "**" })", error);
    ASSERT_TRUE(m) << error;
    EXPECT_EQ(paths(m->groups[0]), (std::vector<std::string>{"main.lua"}));

    m = manifest(dir, R"(return { prefix = "app", files = { "resources.lua" }, include = "**" })", error);
    ASSERT_TRUE(m) << error;
    EXPECT_EQ(paths(m->groups[0]), (std::vector<std::string>{"main.lua", "resources.lua"}));
}

TEST(ResourceManifest, NewFilesMatchingAPatternAreFound) {
    test::TempDir dir;
    dir.write("ui/a.lua", "-- a");
    std::string error;
    const std::string source = R"(return { prefix = "app", include = "ui/**/*.lua" })";
    auto before = manifest(dir, source, error);
    ASSERT_TRUE(before) << error;
    dir.write("ui/nested/b.lua", "-- b");
    auto after = manifest(dir, source, error);
    ASSERT_TRUE(after) << error;
    EXPECT_EQ(paths(after->groups[0]), (std::vector<std::string>{"ui/a.lua", "ui/nested/b.lua"}));
    // The listing (compared on every build) changes with the set of files.
    EXPECT_NE(tools::manifestListing(*before), tools::manifestListing(*after));
    EXPECT_NE(tools::manifestListing(*after).find("app:/ui/nested/b.lua "), std::string::npos);
}

TEST(ResourceManifest, CompressOverridesTheSizeRule) {
    test::TempDir dir;
    const std::string text = repeated("compress me please ", 50);
    dir.write("big.txt", text);
    dir.write("tiny.txt", "tiny");
    dir.write("photo.png", repeated("png", 100));
    std::string error;
    const auto m = manifest(dir, R"(return {
        prefix = "app",
        include = "*.*",
        compress = { ["big.txt"] = false, ["tiny.txt"] = true, ["photo.png"] = true },
    })",
                            error);
    ASSERT_TRUE(m) << error;
    std::map<std::string, std::optional<bool>> compress;
    for (const auto& f : m->groups[0].files)
        compress[f.path] = f.compress;
    EXPECT_EQ(compress["big.txt"], false);
    EXPECT_EQ(compress["tiny.txt"], true);
    EXPECT_EQ(compress["photo.png"], true);

    const auto bytes = [](std::string_view s) { return std::as_bytes(std::span{s.data(), s.size()}); };
    EXPECT_TRUE(tools::encodeResource("big.txt", bytes(text)).compressed); // the size rule alone
    EXPECT_FALSE(tools::encodeResource("big.txt", bytes(text), false).compressed);
    EXPECT_TRUE(tools::encodeResource("tiny.txt", bytes("tiny"), true).compressed);
    EXPECT_TRUE(tools::encodeResource("photo.png", bytes(repeated("png", 100)), true).compressed);
    EXPECT_FALSE(tools::encodeResource("empty.txt", bytes(""), true).compressed); // nothing to compress
}

// ------------------------------------------------------------------ errors

TEST(ResourceManifest, MissingPrefix) {
    test::TempDir dir;
    dir.write("main.lua", "");
    EXPECT_NE(failure(dir, R"(return { files = { "main.lua" } })").find("'prefix' is required"), std::string::npos);
    EXPECT_NE(failure(dir, R"(return { { prefix = "app", files = "main.lua" }, { files = "main.lua" } })")
                  .find("group 2: 'prefix' is required"),
              std::string::npos);
    EXPECT_NE(failure(dir, R"(return { prefix = "App", files = "main.lua" })").find("prefix 'App'"), std::string::npos);
}

TEST(ResourceManifest, FileNotFound) {
    test::TempDir dir;
    const std::string error = failure(dir, R"(return { prefix = "app", files = { "missing.lua" } })");
    EXPECT_NE(error.find("file 'missing.lua' not found"), std::string::npos) << error;
    EXPECT_NE(failure(dir, R"(return { prefix = "app", base = "nowhere", include = "**" })").find("base folder"),
              std::string::npos);
}

// Resource names are case-sensitive, so a listed file must be spelled as on disk: on a file system that ignores case
// (Windows, macOS) `Main.lua` would find main.lua and embed it as `Main.lua`, which the dev folder mount (strict about
// case) wouldn't serve, and a pattern would add `main.lua` a second time.
TEST(ResourceManifest, ListedFilesMustBeSpelledAsOnDisk) {
    test::TempDir dir;
    dir.write("ui/main.lua", "-- main");
    const std::string error =
        failure(dir, R"(return { prefix = "app", files = { "UI/Main.lua" }, include = "**/*.lua" })");
    EXPECT_NE(error, "");
    if (fs::exists(dir.path() / "UI" / "MAIN.LUA")) // case-insensitive: found, but spelled differently
        EXPECT_NE(error.find("is spelled 'ui/main.lua' on disk"), std::string::npos) << error;
    EXPECT_EQ(failure(dir, R"(return { prefix = "app", files = { "ui/main.lua" }, include = "**/*.lua" })"), "");
}

// Win32 finds a file by names that aren't its own: with a trailing `.` or space, or by its 8.3 short name. Such a name
// would be embedded (`app:/main.lua.`) where the dev folder mount finds nothing, so it's an error, not a file. Where
// the file system doesn't alias them (Linux), they aren't found at all.
TEST(ResourceManifest, ListedFilesMustNameAnEntryOnDisk) {
    test::TempDir dir;
    dir.write("main.lua", "-- main");
    dir.write("longscriptname.lua", "-- long");
    dir.write("ui/cards/main.lua", "-- card");
    for (const char* alias : {"main.lua.", "main.lua ", "LONGSC~1.LUA", "ui./cards/main.lua", "ui/cards /main.lua"}) {
        const std::string error =
            failure(dir, std::string{R"(return { prefix = "app", files = { ")"} + alias + R"(" } })");
        // Win32 finds it by a name that isn't its own; elsewhere there's no such file.
        EXPECT_TRUE(error.find("isn't the name of an entry on disk") != std::string::npos ||
                    error.find("not found") != std::string::npos)
            << "'" << alias << "': " << error;
        if (fs::exists(dir.path() / tools::pathFromUtf8(alias)))
            EXPECT_NE(error.find("isn't the name of an entry on disk"), std::string::npos) << error;
    }
    const std::string error = failure(dir, R"(return { prefix = "app", include = "ui./**" })");
    if (fs::exists(dir.path() / "ui.")) EXPECT_NE(error.find("isn't the name of an entry on disk"), std::string::npos);
    EXPECT_EQ(failure(dir, R"(return { prefix = "app", files = { "main.lua", "longscriptname.lua" } })"), "");
}

// The literal folder an `include` pattern starts with is checked the same way: on a file system that ignores case,
// `UI/**` scans ui/ and named its files `UI/...`, which no mount finds.
TEST(ResourceManifest, IncludeFoldersMustBeSpelledAsOnDisk) {
    test::TempDir dir;
    dir.write("ui/cards/main.lua", "-- main");
    for (const char* pattern : {"UI/**", "ui/Cards/*.lua"}) {
        const std::string error =
            failure(dir, std::string{R"(return { prefix = "app", include = ")"} + pattern + R"(" })");
        if (fs::exists(dir.path() / "UI" / "CARDS")) { // case-insensitive: found, but spelled differently
            EXPECT_NE(error.find("is spelled '"), std::string::npos) << pattern << ": " << error;
            EXPECT_NE(error.find("on disk"), std::string::npos) << error;
        } else {
            EXPECT_EQ(error.find("UI/"), std::string::npos) << error; // nothing found under the wrong name
        }
    }
    std::string error;
    const auto m = manifest(dir, R"(return { prefix = "app", include = { "ui/cards/*.lua", "**/*.lua" } })", error);
    ASSERT_TRUE(m) << error;
    EXPECT_EQ(paths(m->groups[0]), (std::vector<std::string>{"ui/cards/main.lua"}));
}

TEST(ResourceManifest, PathsCantLeaveTheBaseFolder) {
    test::TempDir dir;
    dir.write("secret.txt", "secret");
    dir.write("app/main.lua", "");
    const std::string error = failure(dir, R"(return { prefix = "app", base = "app", files = { "../secret.txt" } })");
    EXPECT_NE(error.find("outside the base folder"), std::string::npos) << error;
    EXPECT_NE(failure(dir, R"(return { prefix = "app", base = "app", include = "../*" })").find("pattern '../*'"),
              std::string::npos);
    EXPECT_NE(failure(dir, R"(return { prefix = "app", base = "app", files = { "/abs.txt" } })"), "");
    EXPECT_NE(failure(dir, R"(return { prefix = "app", mount = "../up", files = "app/main.lua" })").find("mount"),
              std::string::npos);
}

// Only a first path element `..` leaves the folder: names that merely start with two dots are ordinary files.
TEST(ResourceManifest, NamesStartingWithTwoDotsStayInside) {
    test::TempDir dir;
    dir.write("app/..foo.png", "png");
    dir.write("app/..config/x.lua", "-- x");
    std::string error;
    const auto m = manifest(
        dir, R"(return { prefix = "app", base = "app", files = { "..foo.png" }, include = "**/*.lua" })", error);
    ASSERT_TRUE(m) << error;
    EXPECT_EQ(paths(m->groups[0]), (std::vector<std::string>{"..config/x.lua", "..foo.png"}));

    const auto collected = tools::collectFiles(dir.path() / "app", {}, error);
    ASSERT_TRUE(collected) << error;
    ASSERT_EQ(collected->size(), 2U);
    EXPECT_EQ((*collected)[0].path, "..config/x.lua");
    EXPECT_EQ((*collected)[1].path, "..foo.png");
    EXPECT_FALSE(tools::collectFiles(dir.path() / "app", {dir.path() / "resources.lua"}, error));
}

// imlui_pack's by-hand mode packs every file under a folder: an entry that can't be queried (a link to nothing: to a
// folder, which a junction makes without a privilege, and to a file where symbolic links can be made) isn't a file and
// doesn't end the walk early (which would make an incomplete archive), and a folder that doesn't exist fails.
TEST(SourceFiles, CollectsPastEntriesThatCantBeQueried) {
    test::TempDir dir;
    dir.write("app/a.txt", "a");
    dir.write("app/z/z.txt", "z");
    if (!dir.linkFolder("app/b_dangling", "app/missing")) GTEST_SKIP() << "can't create a link to a folder here";
    std::error_code ec;
    fs::create_symlink(dir.path() / "app" / "missing.txt", dir.path() / "app" / "c_dangling", ec); // if allowed
    std::string error;
    const auto collected = tools::collectFiles(dir.path() / "app", {}, error);
    ASSERT_TRUE(collected) << error;
    std::vector<std::string> names;
    for (const auto& f : *collected)
        names.push_back(f.path);
    EXPECT_EQ(names, (std::vector<std::string>{"a.txt", "z/z.txt"}));
    EXPECT_FALSE(tools::collectFiles(dir.path() / "nowhere", {}, error));
}

// A manifest's `include` scan goes past an entry that can't be queried (two links to each other; a link to nothing
// just isn't there): it isn't a file, and it used to end the walk with the iterator's error, failing the build with
// "can't list".
TEST(ResourceManifest, ScansPastEntriesThatCantBeQueried) {
    test::TempDir dir;
    dir.write("app/a.lua", "");
    dir.write("app/z/z.lua", "");
    if (!dir.linkFolder("app/b_dangling", "app/missing") || !dir.linkFolder("app/c_loop1", "app/c_loop2") ||
        !dir.linkFolder("app/c_loop2", "app/c_loop1"))
        GTEST_SKIP() << "can't create a link to a folder here";
    std::error_code ec;
    fs::create_symlink(dir.path() / "app" / "missing.lua", dir.path() / "app" / "d_dangling.lua", ec);
    std::string error;
    const auto m = manifest(dir, R"(return { prefix = "app", base = "app", include = "**" })", error);
    ASSERT_TRUE(m) << error;
    EXPECT_EQ(paths(m->groups[0]), (std::vector<std::string>{"a.lua", "z/z.lua"}));
}

// A scanned file whose name has no UTF-8 form (on Windows, an unpaired surrogate) has no resource name: the scan
// fails with a reason naming its folder (converting the name threw, which ended imlui_rc with abort()).
TEST(ResourceManifest, ScannedNamesWithoutUtf8FormFail) {
#ifdef _WIN32
    test::TempDir dir;
    dir.write("app/a.lua", "");
    const std::wstring unpaired = std::wstring{L"b"} + static_cast<wchar_t>(0xD800) + L".lua";
    { std::ofstream{dir.path() / "app" / unpaired, std::ios::binary} << "x"; }
    ASSERT_TRUE(fs::exists(dir.path() / "app" / unpaired));
    std::string error = failure(dir, R"(return { prefix = "app", base = "app", include = "**" })");
    EXPECT_NE(error.find("has no UTF-8 form"), std::string::npos) << error;
    EXPECT_FALSE(tools::collectFiles(dir.path() / "app", {}, error));
    EXPECT_NE(error.find("has no UTF-8 form"), std::string::npos) << error;
#else
    GTEST_SKIP() << "file names are bytes here: every name converts";
#endif
}

// A file reached through a link keeps the name it has where it is, as in a manifest's scan (it used to be named after
// the link's target); the target must still lie under the base folder.
TEST(SourceFiles, LinkedFilesKeepTheirOwnName) {
    test::TempDir dir;
    dir.write("app/real/a.txt", "a");
    dir.write("outside/x.txt", "x");
    if (!dir.linkFolder("app/linked", "app/real") || !dir.linkFolder("app/out", "outside"))
        GTEST_SKIP() << "can't create a link to a folder here";
    std::string error;
    auto collected = tools::collectFiles(dir.path() / "app", {"linked/a.txt"}, error);
    ASSERT_TRUE(collected) << error;
    ASSERT_EQ(collected->size(), 1U);
    EXPECT_EQ((*collected)[0].path, "linked/a.txt");
    collected = tools::collectFiles(dir.path() / "app", {dir.path() / "app" / "linked" / "a.txt"}, error);
    ASSERT_TRUE(collected) << error;
    EXPECT_EQ((*collected)[0].path, "linked/a.txt");
    EXPECT_FALSE(tools::collectFiles(dir.path() / "app", {"out/x.txt"}, error));
    EXPECT_NE(error.find("isn't under the base folder"), std::string::npos) << error;
}

// A linked file found by the scan keeps its own name too. Needs a symbolic link to a file: on Windows, Developer Mode
// or the privilege to create symbolic links (skipped otherwise).
TEST(SourceFiles, ScannedLinkedFilesKeepTheirOwnName) {
    test::TempDir dir;
    dir.write("app/real/a.txt", "a");
    std::error_code ec;
    fs::create_symlink(dir.path() / "app" / "real" / "a.txt", dir.path() / "app" / "b.txt", ec);
    if (ec) GTEST_SKIP() << "can't create a symbolic link here: " << ec.message();
    std::string error;
    const auto collected = tools::collectFiles(dir.path() / "app", {}, error);
    ASSERT_TRUE(collected) << error;
    std::vector<std::string> names;
    for (const auto& f : *collected)
        names.push_back(f.path);
    EXPECT_EQ(names, (std::vector<std::string>{"b.txt", "real/a.txt"}));
}

// A dev build's folder mount (DirectoryMount with the group's ResourceSelection) serves exactly what the build embeds,
// links to folders included: the `include` scan doesn't enter a link below the folder it starts in, so neither does
// the mount for a file only a pattern selects (it used to serve and list those); a scan that starts in a link (or
// below one) enters it, and a listed file is embedded and served through links.
TEST(ResourceManifest, TheDevFolderMountServesWhatTheGroupEmbedsThroughLinks) {
    test::TempDir dir;
    dir.write("app/main.lua", "");
    dir.write("app/ui/Card.lua", "");
    dir.write("app/real/r.lua", "");
    dir.write("app/real/sub/s.lua", "");
    if (!dir.linkFolder("app/linked", "app/real") || !dir.linkFolder("app/ui/more", "app/real") ||
        !dir.linkFolder("app/lib", "app/real"))
        GTEST_SKIP() << "can't create a link to a folder here";
    std::string error;
    const auto m = manifest(dir, R"(return {
        { prefix = "app", base = "app", include = { "**/*.lua" }, files = { "linked/r.lua" } },
        { prefix = "lib", base = "app", include = { "lib/**" } },
        { prefix = "ui", base = "app", include = { "ui/**/*.lua" } },
    })",
                            error);
    ASSERT_TRUE(m) << error;
    const std::vector<std::vector<std::string>> expected = {
        {"linked/r.lua", "main.lua", "real/r.lua", "real/sub/s.lua", "ui/Card.lua"},
        {"lib/r.lua", "lib/sub/s.lua"},
        {"ui/Card.lua"},
    };
    ASSERT_EQ(m->groups.size(), expected.size());
    for (std::size_t i = 0; i < m->groups.size(); ++i) {
        const tools::ResourceGroup& group = m->groups[i];
        SCOPED_TRACE(group.mountPoint);
        const std::vector<std::string> embedded = paths(group);
        EXPECT_EQ(embedded, expected[i]);
        const DirectoryMount mount{
            group.base, ResourceSelection{.files = group.listed, .include = group.include, .exclude = group.exclude}};
        EXPECT_EQ(mount.listFiles(""), embedded);
        for (const std::string& path : embedded) {
            EXPECT_TRUE(mount.read(path)) << path;
            EXPECT_TRUE(mount.exists(path)) << path;
            EXPECT_TRUE(mount.modified(path)) << path;
        }
        for (const std::string path : {"linked/sub/s.lua", "ui/more/r.lua", "lib/r.lua", "linked/r.lua"}) {
            if (std::ranges::find(embedded, path) != embedded.end()) continue;
            EXPECT_FALSE(mount.read(path)) << path;
            EXPECT_FALSE(mount.exists(path)) << path;
            EXPECT_FALSE(mount.modified(path)) << path;
        }
    }
    const DirectoryMount app{m->groups[0].base,
                             ResourceSelection{.files = m->groups[0].listed, .include = m->groups[0].include}};
    EXPECT_EQ(app.list(""), (std::vector<std::string>{"linked/", "main.lua", "real/", "ui/"}));
    EXPECT_EQ(app.list("linked"), (std::vector<std::string>{"r.lua"}));
    EXPECT_EQ(app.list("ui"), (std::vector<std::string>{"Card.lua"}));
    EXPECT_FALSE(app.exists("lib"));
    EXPECT_FALSE(app.exists("ui/more"));
}

// The tools replace their outputs through a temporary file, so an interrupted write never leaves a partial one.
TEST(SourceFiles, ReplaceFileWritesWholeFilesOnly) {
    test::TempDir dir;
    const fs::path file = dir.path() / "out.bin";
    const auto bytes = [](std::string_view s) { return std::as_bytes(std::span{s.data(), s.size()}); };
    ASSERT_TRUE(tools::replaceFile(file, bytes("first")));
    ASSERT_TRUE(tools::replaceFile(file, bytes("second, longer")));
    EXPECT_EQ(tools::readFile(file)->size(), std::string_view{"second, longer"}.size());
    std::string error;
    EXPECT_FALSE(tools::replaceFile(dir.path() / "no" / "such" / "folder.bin", bytes("x"), &error));
    EXPECT_NE(error, "");

    // Several writers at once (two builds of one output): each through its own temporary file, so every write is
    // whole and the file ends up as one of them.
    {
        std::vector<std::jthread> writers;
        std::atomic<int> failed{0};
        for (int i = 0; i < 8; ++i)
            writers.emplace_back([&, i] {
                const std::string text(std::size_t{1000} + static_cast<std::size_t>(i), static_cast<char>('a' + i));
                for (int n = 0; n < 20; ++n)
                    if (!tools::replaceFile(file, bytes(text))) ++failed;
            });
        writers.clear(); // joins them
        EXPECT_EQ(failed, 0);
    }
    const auto written = tools::readFile(file);
    ASSERT_TRUE(written);
    ASSERT_GE(written->size(), 1000u);
    const auto letter = static_cast<char>(std::to_integer<int>(written->front()));
    EXPECT_EQ(written->size(), std::size_t{1000} + static_cast<std::size_t>(letter - 'a'));
    EXPECT_TRUE(std::ranges::all_of(*written, [&](std::byte b) { return std::to_integer<int>(b) == letter; }));

    // A reader that holds the file open (on Windows without sharing delete access, as compilers and scanners do)
    // makes the rename fail until it lets go: the rename is retried meanwhile.
    {
        std::ifstream reader{file, std::ios::binary};
        ASSERT_TRUE(reader);
        std::jthread closer{[&] {
            std::this_thread::sleep_for(std::chrono::milliseconds{200});
            reader.close();
        }};
        EXPECT_TRUE(tools::replaceFile(file, bytes("third"), &error)) << error;
    }
    EXPECT_EQ(tools::readFile(file)->size(), 5u);

    // No temporary file is left behind.
    std::vector<std::string> left;
    for (const auto& entry : fs::directory_iterator(dir.path()))
        left.push_back(tools::utf8(entry.path().filename()));
    EXPECT_EQ(left, (std::vector<std::string>{"out.bin"}));
}

// A file an `include` pattern matches is checked like a `files` entry: one reached through a link to a folder outside
// the base folder is rejected (a scan that starts in the link enters it). A junction where a symbolic link to a folder
// needs a privilege, so this runs everywhere.
TEST(ResourceManifest, IncludedLinksCantLeaveTheBaseFolder) {
    test::TempDir dir;
    dir.write("outside/secret.txt", "secret");
    dir.write("app/main.lua", "");
    ASSERT_TRUE(dir.linkFolder("app/out", "outside"));
    std::string error = failure(dir, R"(return { prefix = "app", base = "app", include = "out/*" })");
    EXPECT_NE(error.find("'out/secret.txt' is outside the base folder"), std::string::npos) << error;
    // A scan that starts above the link doesn't enter it: nothing outside is selected.
    const auto m = manifest(dir, R"(return { prefix = "app", base = "app", include = { "*.lua", "out/**" } })", error);
    ASSERT_TRUE(m) << error;
    EXPECT_EQ(paths(m->groups[0]), (std::vector<std::string>{"main.lua"}));
    EXPECT_EQ(failure(dir, R"(return { prefix = "app", base = "app", include = "*.lua" })"), "");
}

// The same for a symbolic link to a file. On Windows it needs Developer Mode or the privilege to create symbolic links
// (skipped otherwise).
TEST(ResourceManifest, IncludedFileLinksCantLeaveTheBaseFolder) {
    test::TempDir dir;
    dir.write("secret.txt", "secret");
    dir.write("app/main.lua", "");
    std::error_code ec;
    fs::create_symlink(dir.path() / "secret.txt", dir.path() / "app" / "secret.txt", ec);
    if (ec) GTEST_SKIP() << "can't create a symbolic link here: " << ec.message();
    const std::string error = failure(dir, R"(return { prefix = "app", base = "app", include = "*" })");
    EXPECT_NE(error.find("'secret.txt' is outside the base folder"), std::string::npos) << error;
    EXPECT_EQ(failure(dir, R"(return { prefix = "app", base = "app", include = "*.lua" })"), "");
}

TEST(ResourceManifest, RunsInASandbox) {
    test::TempDir dir;
    dir.write("main.lua", "");
    for (const char* code :
         {"require('x')", "io.open('x')", "os.exit(1)", "load('return 1')()", "dofile('x')", "loadfile('x')",
          "string.rep('x', 2)", "collectgarbage()", "xpcall(print, print)", "setmetatable({}, {})"}) {
        const std::string error = failure(dir, std::string{code} + "\nreturn { prefix = 'app', files = 'main.lua' }");
        // A runtime error, reported at the manifest's file:line.
        EXPECT_NE(error.find("resources.lua:1:"), std::string::npos) << code << ": " << error;
    }
    // The base library is there: a manifest can compute its lists.
    std::string error;
    const auto m = manifest(dir, R"(
        local files = {}
        for _, name in ipairs({ "main" }) do files[#files + 1] = name .. ".lua" end
        return { prefix = "app", files = files })",
                            error);
    EXPECT_TRUE(m) << error;
    // Bytecode is refused.
    EXPECT_NE(failure(dir, "\x1bLua"), "");
}

TEST(ResourceManifest, RunawayManifestsFail) {
    test::TempDir dir;
    // An endless loop hits the instruction limit instead of hanging the build.
    EXPECT_NE(failure(dir, "while true do end").find("runs too long"), std::string::npos);
    // The limit is sticky: catching its error with pcall doesn't buy another 10 million instructions.
    dir.write("main.lua", "");
    for (const char* code :
         {"for i = 1, 3 do pcall(function() while true do end end) end return { prefix = 'app', files = 'main.lua' }",
          "while true do pcall(function() while true do end end) end"})
        EXPECT_NE(failure(dir, code).find("runs too long"), std::string::npos) << code;
    // Lua runs an xpcall message handler and a __gc finalizer without hooks, so neither is there to loop endlessly
    // past the limit.
    for (const char* code : {"xpcall(function() while true do end end, function() while true do end end)",
                             "setmetatable({}, { __gc = function() while true do end end })"})
        EXPECT_NE(failure(dir, code).find("attempt to call a nil value"), std::string::npos) << code;
    // A runaway string or table hits the memory limit.
    EXPECT_NE(failure(dir, "local s = 'x'\nfor i = 1, 40 do s = s .. s end").find("not enough memory"),
              std::string::npos);
    // Strings that aren't UTF-8 are reported, not thrown on as paths (found by the `manifest` fuzz target).
    for (const char* group : {"files = 'a\xff.lua'", "base = '\xc0\xaf'", "include = '\xed\xa0\x80/**'",
                              "files = 'x', compress = { ['\xf4\x90\x80\x80'] = true }", "mount = '\xe2\x82'"})
        EXPECT_NE(failure(dir, std::string{"return { prefix = 'app', "} + group + " }").find("isn't valid UTF-8"),
                  std::string::npos)
            << group;
    // Both halves of parseManifest, as the fuzz target calls them.
    std::string error;
    const auto groups = imlui::tools::evaluateManifest("return { prefix = 'app', base = 'nowhere', files = 'x' }",
                                                       dir.path() / "resources.lua", error);
    ASSERT_TRUE(groups) << error;
    ASSERT_EQ(groups->size(), 1u);
    EXPECT_EQ((*groups)[0].base, "nowhere");
    EXPECT_FALSE(imlui::tools::resolveManifest(*groups, dir.path() / "resources.lua", error));
    EXPECT_NE(error.find("base folder 'nowhere' doesn't exist"), std::string::npos) << error;
}

TEST(ResourceManifest, BadShapesAreReported) {
    test::TempDir dir;
    dir.write("main.lua", "");
    const auto expectError = [&](std::string_view source, std::string_view expected) {
        const std::string error = failure(dir, source);
        EXPECT_NE(error.find(expected), std::string::npos) << source << " -> " << error;
    };
    expectError("return 42", "must return a group table");
    expectError("return {", "resources.lua:1:"); // syntax error
    expectError(R"(return { prefix = "app", file = "main.lua" })", "unknown field 'file'");
    expectError(R"(return { prefix = "app", files = { 1 } })", "'files' must be a string or a list of strings");
    expectError(R"(return { prefix = "app", mount = 3, files = "main.lua" })", "'mount' must be a string");
    expectError(R"(return { prefix = "app", files = "main.lua", compress = { ["main.lua"] = 1 } })",
                "'compress' must map file paths");
    expectError(R"(return { prefix = "app", files = "main.lua", compress = { ["other.lua"] = false } })",
                "compress: 'other.lua' isn't one of the group's files");
    expectError(R"(return { prefix = "app" })", "selects no files");
    expectError(R"(return { { prefix = "app", files = "main.lua" }, prefix = "app" })", "a list of groups");
    expectError(R"(return { "main.lua" })", "group 1: must be a table");
}

// ------------------------------------------------------------------ dependency file

TEST(ResourceManifest, DependenciesListTheManifestFilesAndScannedFolders) {
    test::TempDir dir;
    dir.write("app/main.lua", "");
    dir.write("app/ui/Card.lua", "");
    dir.write("app/explicit.txt", "");
    std::string error;
    const auto m =
        manifest(dir, R"(return { prefix = "app", base = "app", files = "explicit.txt", include = "ui/**" })", error);
    ASSERT_TRUE(m) << error;
    const auto deps = tools::manifestDependencies(*m);
    const auto has = [&](const fs::path& p) {
        return std::ranges::any_of(deps, [&](const fs::path& d) { return fs::equivalent(d, p); });
    };
    EXPECT_TRUE(has(dir.path() / "resources.lua"));
    EXPECT_TRUE(has(dir.path() / "app" / "explicit.txt"));
    EXPECT_TRUE(has(dir.path() / "app" / "ui" / "Card.lua"));
    EXPECT_TRUE(has(dir.path() / "app" / "ui"));        // scanned: a new file there changes the selection
    EXPECT_FALSE(has(dir.path() / "app" / "main.lua")); // not selected
    EXPECT_FALSE(has(dir.path() / "app"));              // only ui/ is scanned
    EXPECT_EQ(deps.size(), 4U);
}

TEST(Depfile, WritesOneRuleWithEscapedPaths) {
    const std::vector<fs::path> deps{fs::path{"C:/src/a b.lua"}, fs::path{"C:/src/c#$.txt"}};
    EXPECT_EQ(tools::depfileText(fs::path{"C:/build/out.cppm"}, deps),
              "C:/build/out.cppm: \\\n  C:/src/a\\ b.lua \\\n  C:/src/c\\#$$.txt\n");
}

// ------------------------------------------------------------------ the encoding cache

// The cache gives exactly what encodeResource() gives, from an entry when it holds an intact one for the same input
// (content, compression override and rule), and encodes again past a stale, truncated or corrupt entry.
TEST(EncodingCache, GivesWhatEncodingGivesAndSurvivesBadEntries) {
    test::TempDir dir;
    const fs::path folder = dir.path() / "cache";
    const std::string script = repeated("local x = require('something') -- a comment\n", 200);
    const std::string small = "tiny";
    const auto bytes = [](const std::string& s) { return std::as_bytes(std::span{s.data(), s.size()}); };
    const auto same = [](const tools::EncodedResource& a, const tools::EncodedResource& b) {
        return a.compressed == b.compressed && a.size == b.size && std::ranges::equal(a.stored, b.stored);
    };
    const auto fresh = tools::encodeResource("main.lua", bytes(script));
    ASSERT_TRUE(fresh.compressed);

    {
        tools::EncodingCache cache{folder};
        EXPECT_TRUE(same(cache.encode("main.lua", bytes(script), std::nullopt), fresh));
        EXPECT_TRUE(same(cache.encode("main.lua", bytes(script), std::nullopt), fresh));
        EXPECT_TRUE(same(cache.encode("tiny.txt", bytes(small), std::nullopt),
                         tools::encodeResource("tiny.txt", bytes(small))));
        EXPECT_TRUE(same(cache.encode("tiny.txt", bytes(small), std::nullopt),
                         tools::encodeResource("tiny.txt", bytes(small))));
        EXPECT_EQ(cache.hits(), 2u);
        EXPECT_EQ(cache.misses(), 2u);
        // What decides the encoding is part of the key: the override, and whether the extension is compressible.
        EXPECT_FALSE(cache.encode("main.lua", bytes(script), false).compressed);
        EXPECT_FALSE(cache.encode("main.png", bytes(script), std::nullopt).compressed);
        EXPECT_EQ(cache.misses(), 4u);
    }

    std::vector<fs::path> entries;
    for (const auto& e : fs::directory_iterator(folder))
        entries.push_back(e.path());
    ASSERT_EQ(entries.size(), 4u);
    // Every entry damaged: a byte flipped in the middle, or cut short. Each is encoded again (and rewritten).
    for (std::size_t i = 0; i < entries.size(); ++i) {
        auto content = *tools::readFile(entries[i]);
        if (i % 2 == 0)
            content[content.size() / 2] ^= std::byte{0x20};
        else
            content.resize(content.size() - 3);
        ASSERT_TRUE(tools::replaceFile(entries[i], content));
    }
    {
        tools::EncodingCache cache{folder};
        EXPECT_TRUE(same(cache.encode("main.lua", bytes(script), std::nullopt), fresh));
        EXPECT_TRUE(same(cache.encode("tiny.txt", bytes(small), std::nullopt),
                         tools::encodeResource("tiny.txt", bytes(small))));
        EXPECT_EQ(cache.misses(), 2u);
        EXPECT_TRUE(same(cache.encode("main.lua", bytes(script), std::nullopt), fresh)) << "rewritten";
        EXPECT_EQ(cache.hits(), 1u);
        // A changed file is another entry; prune() keeps only those this run used.
        const std::string changed = script + "-- one more line\n";
        EXPECT_TRUE(same(cache.encode("main.lua", bytes(changed), std::nullopt),
                         tools::encodeResource("main.lua", bytes(changed))));
        dir.write("cache/0123456789abcdef.enc.tmp-1-2", "left by an interrupted run");
        cache.prune();
    }
    std::size_t left = 0;
    for ([[maybe_unused]] const auto& e : fs::directory_iterator(folder))
        ++left;
    EXPECT_EQ(left, 3u) << "main.lua twice and tiny.txt";
}

// imlui_rc keeps each file's encoded form between runs: a rerun writes the same blob, from the cache, and recognizes
// the unchanged blob by its stamp. Without the cache (deleted), the blob is the same too.
TEST(EncodingCache, ResourceCompilerRerunsGiveTheSameBlob) {
    test::TempDir dir;
    dir.write("src/main.lua", repeated("return Column { Text { text = 'hello' } }\n", 100));
    dir.write("src/data.json", repeated("{\"a\": 1}\n", 100));
    dir.write("src/resources.lua", R"(return { prefix = "app", include = { "*.lua", "*.json" } })");
    const std::string manifestPath = tools::utf8(dir.path() / "src" / "resources.lua");
    const std::string out = tools::utf8(dir.path() / "out");
    const fs::path blob = dir.path() / "out" / "res.bin";
    ASSERT_EQ(tools::runRc({manifestPath, "res", out}), 0);
    const auto first = tools::readFile(blob);
    ASSERT_TRUE(first);
    EXPECT_TRUE(fs::exists(dir.path() / "out" / "res.bin.stamp"));
    std::size_t entries = 0;
    for ([[maybe_unused]] const auto& e : fs::directory_iterator(dir.path() / "out" / "res.cache"))
        ++entries;
    EXPECT_EQ(entries, 2u);

    const auto time = fs::last_write_time(blob);
    ASSERT_EQ(tools::runRc({manifestPath, "res", out}), 0);
    EXPECT_EQ(fs::last_write_time(blob), time) << "unchanged: not rewritten";
    EXPECT_EQ(*tools::readFile(blob), *first);

    fs::remove_all(dir.path() / "out" / "res.cache");
    fs::remove(dir.path() / "out" / "res.bin.stamp");
    ASSERT_EQ(tools::runRc({manifestPath, "res", out}), 0);
    EXPECT_EQ(fs::last_write_time(blob), time) << "the same bytes, compared without the stamp";
    EXPECT_EQ(*tools::readFile(blob), *first);

    // A blob edited behind the tool's back (same size, its time changed) is compared and rewritten.
    auto edited = *first;
    edited.front() ^= std::byte{1};
    ASSERT_TRUE(tools::replaceFile(blob, edited));
    ASSERT_EQ(tools::runRc({manifestPath, "res", out}), 0);
    EXPECT_EQ(*tools::readFile(blob), *first);
}

// The generated module names its manifest relative to the output folder, so two checkouts generate the same module
// (only --dev-paths and --source-dirs write absolute folders).
TEST(ResourceCompiler, TheModuleNamesItsManifestRelativeToTheOutput) {
    test::TempDir dir;
    dir.write("src/main.lua", "return 1");
    dir.write("src/resources.lua", R"(return { prefix = "app", include = { "*.lua" } })");
    const std::string manifestPath = tools::utf8(dir.path() / "src" / "resources.lua");
    const std::string out = tools::utf8(dir.path() / "build" / "out");
    for (const char* mode : {"", "--source-dirs"}) {
        std::vector<std::string> args{manifestPath, "res", out};
        if (*mode) args.insert(args.begin(), mode);
        ASSERT_EQ(tools::runRc(args), 0) << mode;
        const auto module = tools::readFile(dir.path() / "build" / "out" / "res.cppm");
        ASSERT_TRUE(module);
        const std::string text{reinterpret_cast<const char*>(module->data()), module->size()};
        const std::string firstLine = text.substr(0, text.find('\n'));
        EXPECT_NE(firstLine.find(" from ../../src/resources.lua. Do not edit."), std::string::npos) << firstLine;
        if (!*mode) EXPECT_EQ(text.find(tools::utf8(dir.path())), std::string::npos) << "an absolute path";
    }
}

// --packed (IMLUI_PACK_RESOURCES=ON): the module has the mount points only, no files and no folders (so no absolute
// path), and its mount() opens <name>.pak next to the executable (on Android among the APK's assets).
TEST(ResourceCompiler, PackedModuleHasTheMountPointsAndNamesItsArchive) {
    test::TempDir dir;
    dir.write("src/main.lua", "return 1");
    dir.write("src/resources.lua", R"(return { prefix = "app", include = { "*.lua" } })");
    const std::string manifestPath = tools::utf8(dir.path() / "src" / "resources.lua");
    const std::string out = tools::utf8(dir.path() / "build" / "out");
    ASSERT_EQ(tools::runRc({"--packed", manifestPath, "res", out}), 0);
    EXPECT_FALSE(fs::exists(dir.path() / "build" / "out" / "res.bin")) << "nothing embedded";
    const auto module = tools::readFile(dir.path() / "build" / "out" / "res.cppm");
    ASSERT_TRUE(module);
    const std::string text{reinterpret_cast<const char*>(module->data()), module->size()};
    EXPECT_NE(text.find("export module imlui.embedded.res;"), std::string::npos);
    EXPECT_NE(text.find(R"({"app:/", nullptr, "", std::nullopt, "res.pak"},)"), std::string::npos) << text;
    EXPECT_NE(text.find(R"("res.pak")"), std::string::npos) << text;
    EXPECT_NE(text.find(R"(PakMount::openAppAsset("res.pak")"), std::string::npos) << "Android: from the assets";
    EXPECT_EQ(text.find(tools::utf8(dir.path())), std::string::npos) << "an absolute path";
}

// ------------------------------------------------------------------ .pak archives of several groups

TEST(ResourceManifest, GroupsMergeIntoOneArchiveUnderTheirCommonFolder) {
    test::TempDir dir;
    dir.write("lua/imlui.lua", "-- lib");
    dir.write("fonts/a.ttf", "font");
    std::string error;
    auto m = manifest(dir, R"(return {
        { prefix = "imlui", mount = "fonts", base = "fonts", include = "**" },
        { prefix = "imlui", mount = "fonts/extra", base = "lua", include = "**" },
    })",
                      error);
    ASSERT_TRUE(m) << error;
    auto merged = tools::mergeGroups(*m, error);
    ASSERT_TRUE(merged) << error;
    EXPECT_EQ(merged->first, "imlui:/fonts/");
    std::vector<std::string> names;
    for (const auto& f : merged->second)
        names.push_back(f.path);
    EXPECT_EQ(names, (std::vector<std::string>{"a.ttf", "extra/imlui.lua"}));

    m = manifest(dir, R"(return {
        { prefix = "imlui", base = "lua", include = "**" },
        { prefix = "imlui", mount = "fonts", base = "fonts", include = "**" },
    })",
                 error);
    ASSERT_TRUE(m) << error;
    merged = tools::mergeGroups(*m, error);
    ASSERT_TRUE(merged) << error;
    EXPECT_EQ(merged->first, "imlui:/");
    const auto pak = tools::packFiles(merged->first, merged->second, error);
    ASSERT_TRUE(pak) << error;
    const auto mount = PakMount::fromBytes(*pak, "merged");
    ASSERT_TRUE(mount);
    EXPECT_EQ(mount->mountPoint(), "imlui:/");
    EXPECT_TRUE(mount->exists("fonts/a.ttf"));
    EXPECT_TRUE(mount->exists("imlui.lua"));
}

TEST(ResourceManifest, ArchivesNeedOnePrefixAndDistinctFiles) {
    test::TempDir dir;
    dir.write("a/x.txt", "a");
    dir.write("b/x.txt", "b");
    std::string error;
    auto m = manifest(dir, R"(return {
        { prefix = "app", base = "a", include = "**" },
        { prefix = "imlui", base = "b", include = "**" },
    })",
                      error);
    ASSERT_TRUE(m) << error;
    EXPECT_FALSE(tools::mergeGroups(*m, error));
    EXPECT_NE(error.find("share their prefix"), std::string::npos) << error;

    m = manifest(dir, R"(return {
        { prefix = "app", base = "a", include = "**" },
        { prefix = "app", base = "b", include = "**" },
    })",
                 error);
    ASSERT_TRUE(m) << error;
    EXPECT_FALSE(tools::mergeGroups(*m, error));
    EXPECT_NE(error.find("app:/x.txt"), std::string::npos) << error;
}

// ------------------------------------------------------------------ end to end: generated modules match their manifest

namespace {

/// Checks generated `packages` against manifest `file`: one package per group, at its mount point. Embedded, each
/// holds exactly the group's files (and, with IMLUI_DEV_PATHS=ON, names the group's base folder); not embedded, it
/// has no files and names the base folder, its only copy.
void expectMatchesManifest(const std::vector<ResourcePackage>& packages, const fs::path& file, bool embedded,
                           bool packed = false) {
    std::string error;
    const auto m = tools::loadManifest(file, error);
    ASSERT_TRUE(m) << error;
    ASSERT_EQ(packages.size(), m->groups.size());
    for (std::size_t i = 0; i < packages.size(); ++i) {
        const auto& group = m->groups[i];
        EXPECT_EQ(packages[i].mountPoint, group.mountPoint);
        if (!embedded) {
            EXPECT_EQ(packages[i].files, nullptr) << group.mountPoint;
            if (packed) { // the mount point alone: the files are in an archive
                EXPECT_TRUE(packages[i].sourceDir.empty()) << group.mountPoint;
                continue;
            }
            ASSERT_FALSE(packages[i].sourceDir.empty()) << group.mountPoint;
            EXPECT_TRUE(fs::equivalent(fs::path{packages[i].sourceDir}, group.base)) << group.mountPoint;
            continue;
        }
        const auto* files = dynamic_cast<const PackedMount*>(packages[i].files.get());
        ASSERT_NE(files, nullptr) << group.mountPoint;
        std::vector<std::string> stored;
        for (const auto& e : files->entries())
            stored.push_back(e.path);
        std::ranges::sort(stored);
        EXPECT_EQ(stored, paths(group)) << group.mountPoint;
        if (!packages[i].sourceDir.empty()) // IMLUI_DEV_PATHS=ON: the group's base folder
            EXPECT_TRUE(fs::equivalent(fs::path{packages[i].sourceDir}, group.base));
    }
}

#ifdef IMLUI_TEST_EMBED_RESOURCES
constexpr bool libraryEmbedded = true;
#else
constexpr bool libraryEmbedded = false;
#endif
#ifdef IMLUI_TEST_PACKED_RESOURCES
constexpr bool libraryPacked = true;
#else
constexpr bool libraryPacked = false;
#endif

} // namespace

// imlui.embedded.imlui (target imlui) follows IMLUI_EMBED_RESOURCES: the embedded shape in ship builds, the source
// folders in dev builds (the forced copies below cover the other shape in every configuration; an install's embedded
// copy, imlui_files_install, is checked by the package tests).
TEST(ResourceManifest, EmbeddedLibraryMatchesItsManifest) {
    expectMatchesManifest(embedded::imlui::packages(), fs::path{IMLUI_RESOURCES_DIR} / "resources.lua", libraryEmbedded,
                          libraryPacked);
    // With a source folder, each package carries its group's selection; the manifest lies in the first group's
    // folder, where no pattern matches it (no imlui:/resources.lua in dev builds either). One group, the Lua side: no
    // fonts, which are the skins' (below).
    const auto packages = embedded::imlui::packages();
    ASSERT_EQ(packages.size(), 1u);
    EXPECT_EQ(packages[0].mountPoint, "imlui:/");
    if (!packages[0].sourceDir.empty()) {
        ASSERT_TRUE(packages[0].selection);
        EXPECT_EQ(packages[0].selection->include, std::vector<std::string>{"**"});
        EXPECT_EQ(packages[0].selection->unmatched, std::vector<std::string>{"resources.lua"});
        EXPECT_FALSE(packages[0].selection->contains("resources.lua"));
    } else {
        EXPECT_FALSE(packages[0].selection); // nothing to select from, and no source paths in a release binary
    }
    std::string error;
    const auto m = tools::loadManifest(fs::path{IMLUI_RESOURCES_DIR} / "resources.lua", error);
    ASSERT_TRUE(m) << error;
    EXPECT_FALSE(std::ranges::any_of(m->groups, [](const tools::ResourceGroup& g) {
        return std::ranges::any_of(g.files, [](const tools::SourceFile& f) { return f.path == "resources.lua"; });
    }));
}

// The Fluent skin's files (imlui.embedded.imlui_skin_fluent, in the target imlui_skin_fluent) come from its own
// manifest, at imlui:/fonts/ like the library's fonts, and follow IMLUI_EMBED_RESOURCES as the library's do: only a
// program that links the skin carries them.
TEST(ResourceManifest, FluentSkinMatchesItsManifest) {
    const auto packages = fluent::packages();
    expectMatchesManifest(packages, fs::path{IMLUI_SOURCE_DIR} / "imlui/skin/fluent/resources.lua", libraryEmbedded,
                          libraryPacked);
    ASSERT_EQ(packages.size(), 1u);
    EXPECT_EQ(packages[0].mountPoint, "imlui:/fonts/");
    Resources res;
    fluent::mount(res);
    EXPECT_TRUE(res.exists("imlui:/fonts/Selawik-Regular.ttf"));
    EXPECT_FALSE(res.exists("imlui:/fonts/FluentSystemIcons-Regular.ttf")); // its icon pack's (below)
    EXPECT_FALSE(res.exists("imlui:/fonts/Roboto-Regular.ttf"));            // the Material skin's
    Resources library;
    embedded::imlui::mount(library);
    EXPECT_FALSE(library.exists("imlui:/fonts/Roboto-Regular.ttf"));
    EXPECT_FALSE(library.exists("imlui:/fonts/Selawik-Regular.ttf"));
    EXPECT_FALSE(library.exists("imlui:/fonts/MaterialIconsRound-Regular.otf")); // the icon pack "material"'s
}

// The Material skin's files (imlui.embedded.imlui_skin_material, in the target imlui_skin_material), as Fluent's: its
// own manifest, at imlui:/fonts/, only in a program that links the skin.
TEST(ResourceManifest, MaterialSkinMatchesItsManifest) {
    const auto packages = material::packages();
    expectMatchesManifest(packages, fs::path{IMLUI_SOURCE_DIR} / "imlui/skin/material/resources.lua", libraryEmbedded,
                          libraryPacked);
    ASSERT_EQ(packages.size(), 1u);
    EXPECT_EQ(packages[0].mountPoint, "imlui:/fonts/");
    Resources res;
    material::mount(res);
    EXPECT_TRUE(res.exists("imlui:/fonts/Roboto-Regular.ttf"));
    EXPECT_TRUE(res.exists("imlui:/fonts/Roboto-Medium.ttf"));
    EXPECT_TRUE(res.exists("imlui:/fonts/LICENSE-Roboto.txt"));
    EXPECT_FALSE(res.exists("imlui:/fonts/MaterialIconsRound-Regular.otf")); // its icon pack's
    EXPECT_FALSE(res.exists("imlui:/fonts/Selawik-Regular.ttf"));
}

// Each icon pack's files (imlui.embedded.imlui_icons_<name>, in the target imlui_icons_<name>) come from its own
// manifest, at imlui:/fonts/, and follow IMLUI_EMBED_RESOURCES as the library's do: only a program that links the pack
// carries its font, its codepoints and its license.
TEST(ResourceManifest, IconPacksMatchTheirManifests) {
    struct Pack {
        std::vector<ResourcePackage> packages;
        void (*mount)(Resources&);
        const char* manifest;
        std::array<const char*, 3> files;
        const char* other; ///< the other pack's font, which it doesn't hold
    };
    const std::array<Pack, 2> packs{{
        {material_icons::packages(),
         &material_icons::mount,
         "imlui/icons/material/resources.lua",
         {"MaterialIconsRound-Regular.otf", "MaterialIconsRound-Regular.codepoints", "LICENSE-MaterialIcons.txt"},
         "FluentSystemIcons-Regular.ttf"},
        {fluent_icons::packages(),
         &fluent_icons::mount,
         "imlui/icons/fluent/resources.lua",
         {"FluentSystemIcons-Regular.ttf", "FluentSystemIcons-Regular.codepoints", "LICENSE-FluentSystemIcons.txt"},
         "MaterialIconsRound-Regular.otf"},
    }};
    for (const Pack& pack : packs) {
        expectMatchesManifest(pack.packages, fs::path{IMLUI_SOURCE_DIR} / pack.manifest, libraryEmbedded,
                              libraryPacked);
        ASSERT_EQ(pack.packages.size(), 1u) << pack.manifest;
        EXPECT_EQ(pack.packages[0].mountPoint, "imlui:/fonts/");
        Resources res;
        pack.mount(res);
        for (const char* file : pack.files)
            EXPECT_TRUE(res.exists(std::string{"imlui:/fonts/"} + file)) << file;
        EXPECT_FALSE(res.exists(std::string{"imlui:/fonts/"} + pack.other)) << pack.manifest;
        EXPECT_FALSE(res.exists("imlui:/fonts/Roboto-Regular.ttf")) << pack.manifest;
    }
}

// imlui_add_resources(... EMBED ON) embeds whatever IMLUI_EMBED_RESOURCES says.
TEST(ResourceManifest, ForcedEmbeddingMatchesItsManifest) {
    expectMatchesManifest(embedded::smoke_embedded::packages(), fs::path{IMLUI_SMOKE_APP_DIR} / "resources.lua", true);
}

#ifdef IMLUI_TEST_DEV_PATHS
// imlui_add_resources(... EMBED OFF): the same module, packages with a mount point and a source folder only, and
// mount() mounts those folders.
TEST(ResourceManifest, NotEmbeddedNamesTheSourceFolders) {
    const auto packages = embedded::smoke_sources::packages();
    expectMatchesManifest(packages, fs::path{IMLUI_SMOKE_APP_DIR} / "resources.lua", false);
    Resources res;
    embedded::smoke_sources::mount(res);
    EXPECT_TRUE(res.exists("app:/main.lua"));
    EXPECT_TRUE(res.exists("app:/images/rgba_4x2.png"));
    // The folders serve what the manifest selects, as embedded: no pattern matches the manifest (it's served because
    // its `files` list it), the excluded and unlisted files next to the selected ones aren't served, and the image
    // group's folder (tests/data) shows only its one listed file, not the rest of the folder.
    ASSERT_TRUE(packages[0].selection && packages[1].selection);
    EXPECT_EQ(packages[0].selection->unmatched, std::vector<std::string>{"resources.lua"});
    EXPECT_EQ(packages[1].selection->unmatched, std::vector<std::string>{"smoke_app/resources.lua"});
    EXPECT_EQ(packages[1].selection->files, std::vector<std::string>{"rgba_4x2.png"});
    EXPECT_TRUE(res.exists("app:/resources.lua"));
    EXPECT_TRUE(res.exists("app:/data/notes.txt"));
    EXPECT_FALSE(res.exists("app:/data/unlisted.txt"));
    EXPECT_FALSE(res.exists("app:/hidden.txt"));
    EXPECT_FALSE(res.exists("app:/scratch/draft.lua"));
    EXPECT_FALSE(res.read("app:/images/smoke_app/resources.lua"));
    EXPECT_FALSE(res.exists("app:/images/smoke_app/main.lua"));
    EXPECT_FALSE(res.exists("app:/images/orange_8x8.jpg"));
    EXPECT_EQ(res.list("app:/images/"), std::vector<std::string>{"rgba_4x2.png"});
    EXPECT_TRUE(res.modified("app:/main.lua")); // directories: hot reload sees changes
    EXPECT_TRUE(res.origin("app:/main.lua").starts_with("directory '"));
}
#endif

// imlui_rc --png-ico: the PNG stored whole after a 22-byte icon header (imlui_add_app's ICON on Windows).
TEST(PngIco, WrapsThePngAsItIs) {
    const auto png = imlui::tools::readFile(std::filesystem::path{IMLUI_RESOURCES_DIR} / "icon/icon.png");
    ASSERT_TRUE(png);
    std::string error;
    const auto ico = imlui::tools::pngIco(*png, error);
    ASSERT_TRUE(ico) << error;
    ASSERT_EQ(ico->size(), 22 + png->size());
    const auto at = [&](std::size_t i) { return std::to_integer<unsigned>((*ico)[i]); };
    const auto le16 = [&](std::size_t i) { return at(i) | at(i + 1) << 8; };
    const auto le32 = [&](std::size_t i) { return le16(i) | le16(i + 2) << 16; };
    EXPECT_EQ(le16(0), 0u); // reserved
    EXPECT_EQ(le16(2), 1u); // an icon
    EXPECT_EQ(le16(4), 1u); // one image
    EXPECT_EQ(at(6), 0u);   // 256 wide (icon.png is 256 x 256), written as 0
    EXPECT_EQ(at(7), 0u);
    EXPECT_EQ(le16(10), 1u);  // planes
    EXPECT_EQ(le16(12), 32u); // bits per pixel
    EXPECT_EQ(le32(14), png->size());
    EXPECT_EQ(le32(18), 22u);
    EXPECT_TRUE(std::ranges::equal(std::span{*ico}.subspan(22), *png));
}

TEST(PngIco, StatesASmallImagesSize) {
    // A PNG's signature and IHDR chunk (48 x 32), enough for the header.
    std::vector<std::byte> png;
    for (const unsigned b :
         {0x89u, 0x50u, 0x4eu, 0x47u, 0x0du, 0x0au, 0x1au, 0x0au, 0u, 0u, 0u, 13u, 0x49u, 0x48u, 0x44u, 0x52u, 0u,
          0u,    0u,    48u,   0u,    0u,    0u,    32u,   8u,    6u, 0u, 0u, 0u,  0u,    0u,    0u,    0u})
        png.push_back(static_cast<std::byte>(b));
    std::string error;
    const auto ico = imlui::tools::pngIco(png, error);
    ASSERT_TRUE(ico) << error;
    EXPECT_EQ(std::to_integer<unsigned>((*ico)[6]), 48u);
    EXPECT_EQ(std::to_integer<unsigned>((*ico)[7]), 32u);
}

TEST(PngIco, RefusesWhatIsntAPng) {
    std::string error;
    const std::string jpeg = "ÿØÿà not a PNG at all, but long enough for the header";
    EXPECT_FALSE(imlui::tools::pngIco(std::as_bytes(std::span{jpeg}), error));
    EXPECT_EQ(error, "not a PNG file");
    EXPECT_FALSE(imlui::tools::pngIco({}, error));
}
