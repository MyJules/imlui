// Tests for the hot reload's change rule (imlui.app.file_snapshot, resourcesChanged): what the Engine reloads for
// when it compares two scans of the watched resources.
#include <gtest/gtest.h>

import std;

import imlui.app.file_snapshot;
import imlui.resources;
import imlui.resources.directory_mount;
import imlui.resources.mount;
import imlui.test.file_lock;
import imlui.test.temp_dir;

using namespace imlui;

namespace {

using namespace std::chrono_literals;

/// A fixed point in time, and times around it.
const ResourceTime t0 = ResourceTime{} + 1000h;

} // namespace

TEST(FileSnapshot, AChangedTimeOrARemovedScriptIsAChange) {
    const FileSnapshot before{{"app:/main.lua", t0}, {"app:/data.txt", t0}};
    const std::set<std::string> loaded{"app:/main.lua", "app:/data.txt"};
    EXPECT_FALSE(resourcesChanged(before, before, loaded, t0 + 1s));
    EXPECT_TRUE(resourcesChanged(before, {{"app:/main.lua", t0 + 1s}, {"app:/data.txt", t0}}, loaded, t0 + 1s));
    EXPECT_TRUE(resourcesChanged(before, {{"app:/main.lua", t0}, {"app:/data.txt", std::nullopt}}, loaded, t0 + 1s));
    EXPECT_TRUE(resourcesChanged(before, {{"app:/data.txt", t0}}, loaded, t0 + 1s));
}

TEST(FileSnapshot, ANewScriptFileIsAChange) {
    const FileSnapshot before{{"app:/main.lua", t0}};
    EXPECT_TRUE(resourcesChanged(before, {{"app:/main.lua", t0}, {"app:/New.lua", t0}}, {"app:/main.lua"}, t0 + 1s));
}

// A name the script stopped reading (a reload rebuilt the watched names without it) is no longer watched: dropping
// it from the scan isn't a change, or every such reload would be followed by another.
TEST(FileSnapshot, ANameNoLongerReadIsNotAChange) {
    const FileSnapshot before{{"app:/main.lua", t0}, {"app:/old.txt", t0}};
    EXPECT_FALSE(resourcesChanged(before, {{"app:/main.lua", t0}}, {"app:/main.lua"}, t0 + 1s));
}

// A name read since the last scan, with nothing known about when: unchanged when its time is before that scan (the
// read got that version), a change when it's at or after it (an edit that may have come after the read). That is the
// file first read while the script reloads and edited before the next scan, which used to be missed.
TEST(FileSnapshot, ANameReadSinceTheLastScanCountsWhenItsTimeIsLater) {
    const FileSnapshot before{{"app:/main.lua", t0}};
    const std::set<std::string> loaded{"app:/main.lua", "app:/data.txt"};
    const ResourceTime lastScan = t0 + 10s;
    EXPECT_FALSE(resourcesChanged(before, {{"app:/main.lua", t0}, {"app:/data.txt", t0}}, loaded, lastScan));
    EXPECT_TRUE(resourcesChanged(before, {{"app:/main.lua", t0}, {"app:/data.txt", lastScan}}, loaded, lastScan));
    EXPECT_TRUE(resourcesChanged(before, {{"app:/main.lua", t0}, {"app:/data.txt", lastScan + 1s}}, loaded, lastScan));
    // Embedded (no time) or missing: nothing to compare.
    EXPECT_FALSE(resourcesChanged(before, {{"app:/main.lua", t0}, {"app:/data.txt", std::nullopt}}, loaded, lastScan));
}

// A reload while a scan runs: the scan timed what the old script had read (data.txt, first read since the last scan,
// unchanged), and the new script hasn't read data.txt yet. Against the names the scan was asked about (what the Engine
// compares with, the result's `watched`), nothing changed; against the new script's names, data.txt would look like a
// new file and reload the app a second time (a fresh reload's state carried into it).
TEST(FileSnapshot, AScanIsComparedWithTheNamesItWasAskedAbout) {
    const FileSnapshot before{{"app:/main.lua", t0}};
    const std::set<std::string> asked{"app:/main.lua", "app:/data.txt"}; // the old script's, when the scan began
    const std::set<std::string> reloaded{"app:/main.lua"};               // the new script's, when the result came
    const ResourceTime lastScan = t0 + 10s;
    const FileSnapshot after{{"app:/main.lua", t0}, {"app:/data.txt", t0}};
    EXPECT_FALSE(resourcesChanged(before, after, asked, lastScan));
    EXPECT_TRUE(resourcesChanged(before, after, reloaded, lastScan)); // what comparing with the new names did
}

// The Engine's polls over a directory mount, as it runs them: scan, compare with the last scan, reload (read) on a
// change. A script saved while an editor holds it locked is reloaded once it can be read, however many polls ran
// while it couldn't: a file never read (no previous bytes) and one with previous bytes alike. Both used to get stuck
// after two polls with equal times (none, or the previous version's) and were never reloaded again.
TEST(FileSnapshot, ALockedEditReloadsOnceTheFileCanBeRead) {
    for (const bool readBefore : {false, true}) {
        SCOPED_TRACE(readBefore ? "with previous bytes" : "never read");
        test::TempDir dir;
        dir.write("main.lua", "v1");
        Resources res;
        ASSERT_TRUE(res.mount("app:/", std::make_shared<DirectoryMount>(dir.path())));
        const std::set<std::string> loaded{"app:/main.lua"};
        std::string served;
        const auto reload = [&] {
            const auto text = res.readText("app:/main.lua");
            served = text.value_or("<missing>");
        };
        const auto scan = [&] { return FileSnapshot{{"app:/main.lua", res.modified("app:/main.lua")}}; };
        if (readBefore) reload();
        FileSnapshot last = scan();
        const auto poll = [&] {
            FileSnapshot now = scan();
            const bool changed = resourcesChanged(last, now, loaded, ResourceTime::clock::now());
            last = std::move(now);
            if (changed) reload();
            return changed;
        };
        dir.write("main.lua", "v2");
        dir.touch("main.lua", 10);
        {
            test::FileLock lock{dir.path() / "main.lua"};
            if (!lock.locked()) GTEST_SKIP() << "can't lock a file here";
            for (int i = 0; i < 4; ++i)
                poll();
            EXPECT_NE(served, "v2");
            EXPECT_FALSE(poll()) << "settled while locked";
        }
        EXPECT_TRUE(poll()) << "the file opens again";
        EXPECT_EQ(served, "v2");
        EXPECT_FALSE(poll());
    }
}

// scanResources lists every `.lua` file of the mounted prefixes, except in the unscanned ones (a script given on the
// command line: its folder may be a home folder or a repository), where only the watched names are timed.
TEST(FileSnapshot, ScanSkipsTheFoldersOfUnscannedPrefixes) {
    test::TempDir app;
    app.write("main.lua", "return {}");
    app.write("node_modules/pkg/deep.lua", "return {}");
    test::TempDir lib;
    lib.write("imlui.lua", "return {}");
    Resources res;
    res.mount("app:/", std::make_shared<DirectoryMount>(app.path()));
    res.mount("imlui:/", std::make_shared<DirectoryMount>(lib.path()));
    const std::set<std::string> watched{"app:/main.lua", "app:/Missing.lua"};

    const FileSnapshot all = scanResources(res, watched);
    EXPECT_TRUE(all.contains("app:/node_modules/pkg/deep.lua"));
    EXPECT_TRUE(all.contains("imlui:/imlui.lua"));

    const std::vector<std::string> unscanned{"app"};
    const FileSnapshot some = scanResources(res, watched, unscanned);
    EXPECT_FALSE(some.contains("app:/node_modules/pkg/deep.lua"));
    EXPECT_TRUE(some.contains("imlui:/imlui.lua")) << "other prefixes are still walked";
    ASSERT_TRUE(some.contains("app:/main.lua"));
    EXPECT_TRUE(some.at("app:/main.lua").has_value());
    ASSERT_TRUE(some.contains("app:/Missing.lua")) << "a watched name is timed, found or not";
    EXPECT_FALSE(some.at("app:/Missing.lua").has_value());

    // Creating the missing file is a change; one that nothing watches isn't seen.
    app.write("Missing.lua", "return {}");
    app.write("node_modules/pkg/other.lua", "return {}");
    const FileSnapshot after = scanResources(res, watched, unscanned);
    EXPECT_TRUE(resourcesChanged(some, after, watched, ResourceTime::clock::now()));
    EXPECT_FALSE(after.contains("app:/node_modules/pkg/other.lua"));
}

// In an unscanned prefix a `.lua` file is in the snapshot only while watched: a script that drops a `require` reloads
// once (main.lua changed), and the next scan, without the dropped file, isn't a second change. In a scanned prefix the
// file still listed is still there; one gone from the listing was removed.
TEST(FileSnapshot, AScriptNoLongerRequiredInAnUnscannedPrefixIsNotAChange) {
    test::TempDir app;
    app.write("main.lua", "return {}");
    app.write("Part.lua", "return {}");
    Resources res;
    res.mount("app:/", std::make_shared<DirectoryMount>(app.path()));
    const std::vector<std::string> unscanned{"app"};
    const FileSnapshot before = scanResources(res, {"app:/main.lua", "app:/Part.lua"}, unscanned);
    ASSERT_TRUE(before.contains("app:/Part.lua"));
    const std::set<std::string> loaded{"app:/main.lua"}; // the reload's new watched names
    const FileSnapshot after = scanResources(res, loaded, unscanned);
    EXPECT_FALSE(after.contains("app:/Part.lua"));
    EXPECT_FALSE(resourcesChanged(before, after, loaded, ResourceTime::clock::now(), unscanned));
    // A watched script deleted is still a change: it is timed, as missing.
    app.remove("main.lua");
    EXPECT_TRUE(resourcesChanged(after, scanResources(res, loaded, unscanned), loaded, ResourceTime::clock::now(),
                                 unscanned));
    // Without the prefix unscanned, the same snapshots say "removed".
    EXPECT_TRUE(resourcesChanged(before, after, loaded, ResourceTime::clock::now()));
}
