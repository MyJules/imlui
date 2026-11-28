// Tests for the LuaLS plugin shipped with the Lua definitions (src/resources/definitions/plugin.lua): which element
// ids of a script it declares as globals for the editor (app-level ones; not those of a component or delegate scope,
// not ids it can't be sure of), where it puts the declarations (before the chunk's final `return`, else at the end,
// on one line), and that the text it hands the language server still compiles. The plugin runs here in a plain Lua
// state, the way lua-language-server loads it (an environment of its own, `OnSetText` read from it); the
// lua_check target runs it in the language server itself (tests/lua_check/ids).
#include <gtest/gtest.h>

import std;

import lua;

namespace {

const std::filesystem::path pluginPath = std::filesystem::path{IMLUI_RESOURCES_DIR} / "definitions" / "plugin.lua";

std::string readSource(const std::filesystem::path& file) {
    std::ifstream in{file, std::ios::binary};
    return std::string{std::istreambuf_iterator<char>{in}, std::istreambuf_iterator<char>{}};
}

// Loads the plugin as the language server does and applies what OnSetText returns for `text` (at `uri`): the text
// the server analyses, or `text` itself when the plugin changes nothing. "error: ..." when the plugin failed.
constexpr std::string_view driver = R"lua(
local source, path, uri, text = ...
local env = setmetatable({}, { __index = _G })
local chunk = assert(load(source, "@" .. path, "t", env))
chunk()
assert(rawget(_G, "OnSetText") == nil, "the plugin set a real global")
local diffs = env.OnSetText(uri, text)
if diffs == nil then return text end
assert(#diffs == 1, "one insertion")
local d = diffs[1]
assert(d.finish == d.start - 1, "an insertion replaces nothing")
return text:sub(1, d.start - 1) .. d.text .. text:sub(d.finish + 1)
)lua";

std::string analysed(std::string_view text, std::string_view uri = "file:///app/main.lua") {
    lua::State* state = lua::newstate();
    lua::openlibs(state);
    std::string result;
    if (lua::loadbuffer(state, driver, "=driver") != 0) {
        result = "error: " + std::string{lua::tostring(state, -1)};
    } else {
        const std::string source = readSource(pluginPath);
        const std::string path = pluginPath.generic_string();
        lua::pushstring(state, source);
        lua::pushstring(state, path);
        lua::pushstring(state, uri);
        lua::pushstring(state, text);
        result = lua::pcall(state, 4, 1, 0) == 0 ? std::string{lua::tostring(state, -1)}
                                                 : "error: " + std::string{lua::tostring(state, -1)};
    }
    lua::close(state);
    return result;
}

// The declarations line the plugin added: what follows its `disable-next-line`, or "" when it added none.
std::string declarations(std::string_view text) {
    const std::string out = analysed(text);
    const std::string marker = "---@diagnostic disable-next-line\n";
    const std::size_t at = out.find(marker);
    if (at == std::string::npos) return out.starts_with("error:") ? out : "";
    const std::size_t begin = at + marker.size();
    return out.substr(begin, out.find('\n', begin) - begin);
}

std::string compileError(std::string_view code) {
    lua::State* state = lua::newstate();
    const int status = lua::loadbuffer(state, code, "=analysed");
    std::string error = status == 0 ? "" : std::string{lua::tostring(state, -1)};
    lua::close(state);
    return error;
}

} // namespace

TEST(LuaIdPlugin, IsShippedAndCompiles) {
    const std::string source = readSource(pluginPath);
    ASSERT_FALSE(source.empty());
    EXPECT_EQ(compileError(source), "");
}

TEST(LuaIdPlugin, DeclaresAppLevelIdsTypedByTheirConstructor) {
    EXPECT_EQ(declarations(R"(Text { id = "title", text = "hi" }
local b = ui.Button { text = "x"; id = "ok" }
Column { Row { Slider { value = 1, id = 'volume' } } }
)"),
              "_G.title = Text {}; _G.ok = ui.Button {}; _G.volume = Slider {}");
    // A component instance's root, and an id inside a top-level `if`, `for` or `do`: still app level.
    EXPECT_EQ(declarations(R"(local Card = component(function(props) return Column {} end)
Card { id = "card" }
if wide then Text { id = "wideLabel" } end
for i = 1, 2 do end
do Text { id = "inBlock" } end
)"),
              "_G.card = Card {}; _G.wideLabel = Text {}; _G.inBlock = Text {}");
    // Each id once, the first constructor wins.
    EXPECT_EQ(declarations("Text { id = \"a\" }\nButton { id = \"a\" }\n"), "_G.a = Text {}");
}

TEST(LuaIdPlugin, SkipsScopedIds) {
    EXPECT_EQ(declarations(R"(local Card = component(function(props, ids)
    return Column { Text { id = "inner" } }
end)
local Other = ui.component(function(p) return Text { id = "inner2" } end)
local function build(props, ids) return Text { id = "inner3" } end
Repeater { model = rows, delegate = function(item) return Text { id = "row" } end }
Text { id = "kept" }
)"),
              "_G.kept = Text {}");
}

TEST(LuaIdPlugin, SkipsWhatIsntAnElementId) {
    EXPECT_EQ(declarations(R"(-- Text { id = "commented" }
--[[ Text { id = "longComment" } ]]
local s = "Text { id = 'inString' }"
local l = [==[Text { id = "inLongString" }]==]
local t = { id = "plainTable" }
local m = obj:make { id = "methodCall" }
Text { id = "dynamic" .. n }
Text { id = "with\"escape" }
Text { id = "not-a-name" }
Text { id = "end" }
Text { id = "print" }
Text { id = "state" }
Text { onClick = function() if id == "x" then id = "assigned" end end }
Text { style = { id = "nested" } }
Text { id = "real" }
)"),
              "_G.real = Text {}");
    EXPECT_EQ(analysed("print(1)\n"), "print(1)\n");                                        // no ids: unchanged
    EXPECT_EQ(analysed("Text { id = \"a\" }", "file:///notes.txt"), "Text { id = \"a\" }"); // not a Lua file
}

TEST(LuaIdPlugin, DeclaresBeforeTheChunksReturn) {
    const std::string text = R"(Text { id = "title" }
local function f() return 1 end
if x then return end
return Column { title, Button { onClick = function() return title.text end } }
)";
    const std::string out = analysed(text);
    const std::size_t decl = out.find("_G.title = Text {}");
    ASSERT_NE(decl, std::string::npos) << out;
    EXPECT_LT(decl, out.find("return Column")); // before the final return, after the others
    EXPECT_GT(decl, out.find("if x then return end"));
    EXPECT_EQ(compileError(out), "") << out;
    // Without a final return: at the end, after a last line without a newline.
    const std::string open = analysed("Text { id = \"a\" } -- note");
    EXPECT_EQ(open, "Text { id = \"a\" } -- note\n---@diagnostic disable-next-line\n_G.a = Text {}\n");
    EXPECT_EQ(compileError(open), "");
}
