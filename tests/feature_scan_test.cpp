// Tests for the build's check of an app's scripts (imlui.tools.feature_scan, run by imlui_rc --check-features): which
// tokens of a Lua script are a use of a feature's name (the bare name, a field of `ui`), which aren't (comments,
// strings, another table's field, a method, a name the script makes its own), the line of the first use and the count
// of the others.
#include <gtest/gtest.h>

import std;
import imlui.tools.feature_scan;

using imlui::tools::FeatureNameUse;
using imlui::tools::featureNameUses;

namespace {

const std::set<std::string, std::less<>> names{"DatePicker", "audio", "notify", "Table"};

/// "name:line+later" for each use, in order.
std::vector<std::string> uses(std::string_view source) {
    std::vector<std::string> out;
    for (const FeatureNameUse& use : featureNameUses(source, names))
        out.push_back(std::format("{}:{}+{}", use.name, use.line, use.laterUses));
    return out;
}

using Uses = std::vector<std::string>;

TEST(FeatureScanTest, TheFirstUseOfEachNameWithItsLineAndTheCountOfTheOthers) {
    EXPECT_EQ(uses("return Column {\n  DatePicker {},\n  notify('x'),\n  DatePicker {},\n}"),
              (Uses{"DatePicker:2+1", "notify:3+0"}));
    EXPECT_EQ(uses("audio:play()\naudio.volume = 1"), (Uses{"audio:1+1"}));
    EXPECT_EQ(uses("local a = ui.Table { }"), (Uses{"Table:1+0"}));
    EXPECT_EQ(uses(""), Uses{});
}

TEST(FeatureScanTest, CommentsAndStringsAreNoUse) {
    EXPECT_EQ(uses("-- DatePicker\n--[[ notify\n audio ]]\n--[==[ Table ]] still ]==] x = 1"), Uses{});
    EXPECT_EQ(uses("print('DatePicker', \"notify \\\" audio\", [[Table]], [=[ ]] DatePicker ]=])"), Uses{});
    // The lines inside a comment and a string count.
    EXPECT_EQ(uses("--[[\n\n]]\nlocal s = [[\n\n]]\nnotify()"), (Uses{"notify:7+0"}));
    EXPECT_EQ(uses("local s = 'a\\z\n\n   b'\nnotify()"), (Uses{"notify:4+0"}));
}

TEST(FeatureScanTest, AnotherTablesFieldOrMethodIsNoUse) {
    EXPECT_EQ(uses("print(settings.audio, self:notify(), app.ui.Table, t.DatePicker)"), Uses{});
    EXPECT_EQ(uses("ui.DatePicker = MyPicker"), Uses{});
}

TEST(FeatureScanTest, ANameTheScriptMakesItsOwnIsNoUseAnywhereInIt) {
    EXPECT_EQ(uses("notify()\nlocal notify = print"), Uses{});
    EXPECT_EQ(uses("local x <const>, audio = 1, 2\naudio:play()"), Uses{});
    EXPECT_EQ(uses("local function Table() end\nTable()"), Uses{});
    EXPECT_EQ(uses("function notify(s) end\nnotify('x')"), Uses{});
    EXPECT_EQ(uses("local f = function(a, audio) return audio end"), Uses{});
    EXPECT_EQ(uses("function m.f(self, DatePicker) return DatePicker end"), Uses{});
    EXPECT_EQ(uses("for i, audio in ipairs(t) do print(audio) end"), Uses{});
    EXPECT_EQ(uses("for Table = 1, 3 do end print(Table)"), Uses{});
    EXPECT_EQ(uses("audio = {}\naudio.x = 1"), Uses{});
    EXPECT_EQ(uses("a, notify = 1, print\nnotify()"), Uses{});
    EXPECT_EQ(uses("local t = { audio = true }\nprint(audio)"), Uses{}); // a key counts as its own: a miss, not a wrong warning
    // `function audio.f()` adds to the feature's table: a use.
    EXPECT_EQ(uses("function audio.f() end"), (Uses{"audio:1+0"}));
}

TEST(FeatureScanTest, LabelsKeywordsAndNumbersAreNoUse) {
    EXPECT_EQ(uses("goto notify\n::notify::"), Uses{});
    EXPECT_EQ(uses("local n = 1e+5 + 0x1p-3 + .5\nif n then notify() end"), (Uses{"notify:2+0"}));
    EXPECT_EQ(uses("local s = 'unfinished\nnotify()"), (Uses{"notify:2+0"}));
}

} // namespace
