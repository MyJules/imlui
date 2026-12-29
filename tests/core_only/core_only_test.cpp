// A program with the core alone: no FEATURES (tests/CMakeLists.txt, imlui_core_only_tests). Its generated
// linkedFeatures() is empty, none of a feature's files or Lua functions is there, and a script that calls a feature's
// function gets an error naming the feature and the FEATURES line, at its own line. (That none of a feature's code is
// in it is the link-map checks', feature_isolation.link_map.<feature>.)
#include <gtest/gtest.h>

import std;

import imgui;
import imlui;
import imlui.text.edit_layout;
import imlui.text.shaping;
import imlui.text.text_layout;
import imlui.types.lua_definitions;
import imlui.ui.window_docking;
import imlui.testing;

using namespace imlui;

TEST(CoreOnlyTest, LinksNoFeature) {
    EXPECT_TRUE(linkedFeatures().empty());
    EXPECT_EQ(linkedFeature("notifications"), nullptr);
    EXPECT_EQ(linkedFeature("audio"), nullptr);
    EXPECT_TRUE(linkedFeaturePackages().empty());
    EXPECT_FALSE(featuresBlockPermission("notifications"));
    EXPECT_EQ(linkedFeature("charts"), nullptr);
    EXPECT_EQ(linkedFeature("calendar"), nullptr);
    EXPECT_EQ(linkedFeature("colorpicker"), nullptr);
    // No feature's look either: a skin's look of a feature is linked only with the feature.
    EXPECT_TRUE(linkedLooks().empty());
    EXPECT_TRUE(linkedBackendParts().empty()); // nor a part for the program's backend
    EXPECT_EQ(resolveLook("charts", "material").source, LookSource::Neutral);
    EXPECT_EQ(linkedFeature("table"), nullptr);
    EXPECT_EQ(resolveLook("table", "fluent").source, LookSource::Neutral);
    EXPECT_EQ(linkedFeature("keyhints"), nullptr);
    EXPECT_EQ(resolveLook("keyhints", "material").source, LookSource::Neutral);
    // No Twemoji: the system's emoji font alone, and none of the font's files.
    EXPECT_EQ(linkedFeature("twemoji"), nullptr);
    EXPECT_EQ(emojiFonts(), std::vector<std::string>{"system:/fonts/seguiemj.ttf"});
    imlui::testing::HeadlessFrame h;
    EXPECT_FALSE(h.resources().exists("imlui:/fonts/Twemoji.Mozilla.ttf"));
    EXPECT_FALSE(h.resources().exists("imlui:/fonts/LICENSE-Twemoji.txt"));
}

// Nor the text shaping: no shaper, and text is measured as ImGui measures it.
TEST(CoreOnlyTest, TextShapingIsNotLinked) {
    imlui::testing::HeadlessFrame h{{.builtins = true}};
    EXPECT_EQ(linkedFeature("textshaping"), nullptr);
    EXPECT_EQ(text::shaper(), nullptr);
    ImFont* font = ImGui::GetIO().Fonts->Fonts[0];
    constexpr std::string_view s = "abc \u05D0\u05D1\u05D2 \u0633\u0644\u0627\u0645";
    EXPECT_EQ(text::textExtent(font, 20.0f, s).x,
              font->CalcTextSizeA(20.0f, std::numeric_limits<float>::max(), 0.0f, s.data(), s.data() + s.size()).x);
    EXPECT_EQ(text::clusterStart("e\xCC\x81", 1), 1u); // no clusters: every byte is a place to cut
}

// Without the shaper an editor's layout measures every paragraph by ImGui's advances, Hebrew too, and the caret
// queries are ImGui's (text::caretX, offsetAtX, selectionSpans).
TEST(CoreOnlyTest, AnEditorsLayoutIsImGuis) {
    imlui::testing::HeadlessFrame h{{.builtins = true}};
    ASSERT_EQ(text::shaper(), nullptr);
    ImFont* font = ImGui::GetIO().Fonts->Fonts[0];
    constexpr float size = 20.0f;
    constexpr std::string_view s = "abc \u05D0\u05D1\u05D2 def";
    text::EditLayout l;
    l.update(s, 1, {.font = font, .size = size, .lineAdvance = 24.0f});
    EXPECT_EQ(l.lineRange(0).shaping, text::Shaping::Auto);
    const float imgui = font->CalcTextSizeA(size, std::numeric_limits<float>::max(), 0.0f, s.data(), s.data() + 6).x;
    EXPECT_FLOAT_EQ(l.caretPos({.offset = 6}).x, imgui);
    EXPECT_FLOAT_EQ(text::caretX(font, size, s, 6), imgui);
    EXPECT_EQ(text::offsetAtX(font, size, s, imgui + 0.1f), 6u);
    EXPECT_EQ(l.offsetAt(imgui + 0.1f, 1.0f).offset, 6u);
    std::vector<text::XRange> spans;
    text::selectionSpans(font, size, s, 2, 8, spans);
    ASSERT_EQ(spans.size(), 1u);
    EXPECT_FLOAT_EQ(spans[0].max, text::caretX(font, size, s, 8));
}

// And rich text's layout is ImGui's: no run is shaped, a family emoji is its code points (each a place for a hit), as
// wide as ImGui measures it, and its clusters are code points.
TEST(CoreOnlyTest, RichTextIsLaidOutByCharacters) {
    imlui::testing::HeadlessFrame h{{.builtins = true}};
    ASSERT_EQ(text::shaper(), nullptr);
    ImFont* font = ImGui::GetIO().Fonts->Fonts[0];
    constexpr float size = 20.0f;
    constexpr std::string_view s = "a\U0001F468\u200D\U0001F469b";
    text::TextRun run{.end = static_cast<std::uint32_t>(s.size()), .font = font, .size = size, .advance = 24.0f};
    text::TextLayout l;
    l.build(s, {run}, run, 0.0f);
    EXPECT_FALSE(l.shaped(0));
    const auto imgui = [&](std::size_t n) {
        return font->CalcTextSizeA(size, std::numeric_limits<float>::max(), 0.0f, s.data(), s.data() + n).x;
    };
    EXPECT_FLOAT_EQ(l.lines()[0].width, imgui(s.size()));
    EXPECT_FLOAT_EQ(l.xAt(s, 0, 5), imgui(5)); // after the man, before the joiner
    std::vector<text::ClusterWidth> clusters;
    text::clusterWidths(font, size, s, clusters);
    EXPECT_EQ(clusters.size(), 5u); // a, the man, the joiner, the woman, b
}

// Nor the docking: DockSpace is an error naming the feature, and a Window with a `dock` renders floating (warned about,
// not an error), with no docking of its own even while ImGui's docking is on.
TEST(CoreOnlyTest, DockingIsNotLinked) {
    imlui::testing::HeadlessFrame h{{.builtins = true}};
    luaui::clearErrors();
    EXPECT_EQ(linkedFeature("docking"), nullptr);
    EXPECT_EQ(resolveLook("docking", "material").source, LookSource::Neutral);
    EXPECT_FALSE(std::ranges::contains(h.types().typeNames(), std::string{"DockSpace"}));
    EXPECT_EQ(window_docking::make(&h), nullptr);
    ImGui::GetIO().ConfigFlags |= ImGuiConfigFlags_DockingEnable;
    EXPECT_EQ(h.run(R"(
        local ok, err = pcall(function() return DockSpace { name = "editor" } end)
        assert(not ok, "DockSpace didn't raise")
        assert(err:find("DockSpace: the docking feature isn't linked in this program", 1, true), err)
        assert(err:find("FEATURES docking", 1, true), err)
        root = Column { Window { id = "w", title = "W", dock = "editor", Text { "x" } } }
    )"),
              "");
    h.renderFrames("root", 3);
    ImGui::GetIO().ConfigFlags &= ~ImGuiConfigFlags_DockingEnable;
    EXPECT_TRUE(luaui::errors().empty());
}

// Nor the table's Table and TreeNode: each name in a script is an error naming the feature.
TEST(CoreOnlyTest, TheTableIsNotLinked) {
    imlui::testing::HeadlessFrame h{{.builtins = true}};
    luaui::clearErrors();
    for (const char* type : {"Table", "TreeNode"}) {
        EXPECT_FALSE(std::ranges::contains(h.types().typeNames(), std::string{type})) << type;
    }
    EXPECT_EQ(h.run(R"(
        for _, name in ipairs({ "Table", "TreeNode" }) do
            local ok, err = pcall(function() return ui[name] { } end)
            assert(not ok, name .. " didn't raise")
            assert(err:find(name .. ": the table feature isn't linked in this program", 1, true), err)
            assert(err:find("FEATURES table", 1, true), err)
        end
    )"),
              "");
    EXPECT_FALSE(h.resources().exists("imlui:/imlui/_features/table.lua"));
    EXPECT_TRUE(luaui::errors().empty());
}

// The charts' Plot isn't a type, and `Plot` in a script is an error naming the feature; a theme that sets one of its
// tokens (a design written for a program that has the charts) is still applied, the token ignored with a warning.
TEST(CoreOnlyTest, ChartsAreNotLinked) {
    imlui::testing::HeadlessFrame h{{.builtins = true}};
    luaui::clearErrors();
    EXPECT_FALSE(std::ranges::contains(h.types().typeNames(), std::string{"Plot"}));
    EXPECT_EQ(h.run(R"(
        local ok, err = pcall(function() return Plot { values = { 1, 2 } } end)
        assert(not ok, "Plot didn't raise")
        assert(err:find("Plot: the charts feature isn't linked in this program", 1, true), err)
        assert(err:find("FEATURES charts", 1, true), err)
        theme { design = "material", tokens = { ["charts.lineWidth"] = 5, controlRadius = 3 } }
    )"),
              "");
    EXPECT_TRUE(applyPendingTheme());
    const auto named = [](std::string_view name) {
        return std::ranges::any_of(theme().tokens, [&](const TokenOverride& t) { return t.name == name; });
    };
    EXPECT_TRUE(named("controlRadius"));
    EXPECT_FALSE(named("charts.lineWidth"));
    EXPECT_TRUE(luaui::errors().empty());
}

// The pickers and KeyHints aren't types, and each name is an error naming its feature; dateLocale() and the date model
// it sets are the core's, so a script that sets the app's date format works without them.
TEST(CoreOnlyTest, PickersAreNotLinked) {
    imlui::testing::HeadlessFrame h{{.builtins = true}};
    luaui::clearErrors();
    for (const char* type : {"DatePicker", "Calendar", "TimePicker", "ColorPicker", "KeyHints"})
        EXPECT_FALSE(std::ranges::contains(h.types().typeNames(), std::string{type})) << type;
    EXPECT_EQ(h.run(R"(
        for name, feature in pairs { DatePicker = "calendar", Calendar = "calendar", TimePicker = "calendar",
                                     ColorPicker = "colorpicker", KeyHints = "keyhints" } do
            local ok, err = pcall(function() return _ENV[name] {} end)
            assert(not ok, name .. " didn't raise")
            assert(err:find(name .. ": the " .. feature .. " feature isn't linked in this program", 1, true), err)
            assert(err:find("FEATURES " .. feature, 1, true), err)
        end
        dateLocale { firstDayOfWeek = "monday" }
    )"),
              "");
    EXPECT_TRUE(luaui::errors().empty());
}

TEST(CoreOnlyTest, ScriptsSeeNoFeature) {
    imlui::testing::HeadlessFrame h{{.builtins = true}};
    luaui::clearErrors();
    EXPECT_EQ(h.run(R"(
        assert(type(features()) == "table" and #features() == 0, "features() isn't empty")
        assert(ui.features ~= nil and #ui.features() == 0)
        assert(ui.native.notify == nil and ui.native.shownNotifications == nil,
               "a feature's native functions are there")
        assert(ui.native.audioPlay == nil and ui.native.audioLoad == nil, "the audio feature's functions are there")
        assert(ui.native.features ~= nil)
    )"),
              "");
    EXPECT_FALSE(h.resources().exists("imlui:/imlui/_features/notifications.lua"));
    EXPECT_FALSE(h.resources().exists("imlui:/definitions/features/notifications.lua"));
    EXPECT_FALSE(h.resources().exists("imlui:/imlui/_features/audio.lua"));
    EXPECT_FALSE(h.resources().exists("imlui:/definitions/features/audio.lua"));
    EXPECT_TRUE(luaui::errors().empty());
}

// Each of the notifications and audio features' names raises, at the caller's line, an error that says the
// feature isn't linked and how to link it.
TEST(CoreOnlyTest, AnUnlinkedFeatureIsAClearError) {
    imlui::testing::HeadlessFrame h{{.builtins = true}};
    luaui::clearErrors();
    EXPECT_EQ(h.run(R"(
        local function check(name, call, feature)
            feature = feature or "notifications"
            local ok, err = pcall(call)
            assert(not ok, name .. " didn't raise")
            assert(err:find(name .. ": the " .. feature .. " feature isn't linked in this program", 1, true), err)
            assert(err:find("FEATURES " .. feature, 1, true), err)
            -- At the caller's line: the chunk's position, not the DSL's.
            assert(err:match("^[^:]+:%d+: " .. name), err)
            assert(not err:find("imlui.lua", 1, true), err)
        end
        check("notify", function() notify { title = "t" } end)
        check("cancelNotification", function() cancelNotification("id") end)
        check("onNotification", function() onNotification(function() end) end)
        check("notify", function() ui.notify { title = "t" } end)
        check("playSound", function() playSound("click.wav") end, "audio")
        check("preloadSound", function() preloadSound("click.wav") end, "audio")
        check("AudioPlayer", function() local p = AudioPlayer { "music/track.ogg" }; return p end, "audio")
        check("Video", function() local v = Video { "intro.mp4" }; return v end, "video")
        check("Camera", function() local c = Camera { "front" }; return c end, "camera")
        check("cameras", function() cameras() end, "camera")
        check("onCamerasChanged", function() onCamerasChanged(function() end) end, "camera")
        check("Microphone", function() local m = Microphone { "default" }; return m end, "microphone")
        check("microphones", function() microphones() end, "microphone")
        check("onMicrophonesChanged", function() onMicrophonesChanged(function() end) end, "microphone")
        check("onAudioDevicesChanged", function() onAudioDevicesChanged(function() end) end, "audio")
        check("audio.volume", function() return audio.volume end, "audio")
        check("audio.outputs", function() audio.outputs() end, "audio")
        check("audio.output", function() audio.output = nil end, "audio")
    )"),
              "");
    EXPECT_TRUE(luaui::errors().empty());
}

// A feature an app declares (tests/CMakeLists.txt: app_style, NAMES appStyleGreet) gets the same error in a program
// that doesn't link it: the build's declared names, not a list kept by hand.
TEST(CoreOnlyTest, AnAppsUnlinkedFeatureIsAClearErrorToo) {
    imlui::testing::HeadlessFrame h{{.builtins = true}};
    luaui::clearErrors();
    EXPECT_EQ(h.run(R"(
        local ok, err = pcall(function() appStyleGreet("you") end)
        assert(not ok, "appStyleGreet didn't raise")
        assert(err:find("appStyleGreet: the app_style feature isn't linked in this program", 1, true), err)
        assert(err:find("FEATURES app_style", 1, true), err)
    )"),
              "");
    EXPECT_TRUE(luaui::errors().empty());
}

// The notifications' permission is the feature's: without it the name is unknown, and its error names the feature.
TEST(CoreOnlyTest, AnUnlinkedFeaturesPermissionNamesTheFeature) {
    imlui::testing::HeadlessFrame h{{.builtins = true}};
    luaui::clearErrors();
    EXPECT_EQ(h.run(R"(
        local ok, err = pcall(permission, "notifications")
        assert(not ok, "permission('notifications') didn't raise")
        assert(err:find("permission 'notifications' is the notifications feature's, which isn't linked", 1, true), err)
        assert(err:find("FEATURES notifications", 1, true), err)
        -- The core's own names stay.
        assert(permission("internet") == "granted")
    )"),
              "");
    EXPECT_TRUE(luaui::errors().empty());
}

// The file dialogs' and the user files' functions are the filedialogs feature's: calling one is the error naming it.
TEST(CoreOnlyTest, FileDialogsAreNotLinked) {
    imlui::testing::HeadlessFrame h{{.builtins = true}};
    EXPECT_EQ(linkedFeature("filedialogs"), nullptr);
    EXPECT_EQ(h.run(R"(
        for _, name in ipairs { "pickFile", "pickFiles", "pickSaveFile", "pickFolder", "readFile", "writeFile" } do
            local ok, err = pcall(function() return ui[name]("x") end)
            assert(not ok, name .. " didn't raise")
            assert(err:find(name .. ": the filedialogs feature isn't linked in this program", 1, true), err)
            assert(err:find("FEATURES filedialogs", 1, true), err)
        end
        assert(ui.native.injectFileDialogs == nil)
    )"),
              "");
}

TEST(CoreOnlyTest, TheGalleryIsNotLinked) {
    imlui::testing::HeadlessFrame h{{.builtins = true}};
    EXPECT_EQ(linkedFeature("gallery"), nullptr);
    EXPECT_EQ(h.run(R"(
        local ok, err = pcall(function() return saveToGallery("/a.png") end)
        assert(not ok and err:find("saveToGallery: the gallery feature isn't linked in this program", 1, true), err)
        assert(err:find("FEATURES gallery", 1, true), err)
        assert(ui.native.injectGallery == nil)
    )"),
              "");
}

// Without the markdown feature a Text's `format = "markdown"` is reported once, naming the feature, and the text is
// drawn as typed.
TEST(CoreOnlyTest, MarkdownIsNotLinked) {
    imlui::testing::HeadlessFrame h{{.builtins = true}};
    luaui::clearErrors();
    EXPECT_EQ(linkedFeature("markdown"), nullptr);
    ASSERT_EQ(h.run(R"(root = Column { Text { id = "t", "**a**", format = "markdown", selectable = true } })"), "");
    h.renderFrame("root");
    h.renderFrame("root");
    ASSERT_EQ(h.run(R"(ids.t:selectAll(); assert(ids.t:selectedText() == "**a**", ids.t:selectedText()))"), "");
    ASSERT_EQ(luaui::errors().size(), 1u);
    EXPECT_NE(luaui::errors().front().find("the markdown feature isn't linked in this program"), std::string::npos)
        << luaui::errors().front();
    EXPECT_NE(luaui::errors().front().find("FEATURES markdown"), std::string::npos);
    luaui::clearErrors();
}

// An app's own global keeps a name an unlinked feature declares: an app registers a C++ singleton `audio`, and the
// audio feature's stub must not stand in front of it.
TEST(CoreOnlyTest, AnAppsOwnGlobalKeepsAFeaturesName) {
    class Mixer final : public ScriptObject {
    public:
        static void declare(TypeBuilder<Mixer>& type) { type.method("level", &Mixer::level); }
        [[nodiscard]] int level() const { return 7; }
    } mixer;
    imlui::testing::HeadlessFrame h{{.builtins = true}};
    luaui::clearErrors();
    h.types().registerSingleton("audio", mixer);
    EXPECT_EQ(h.run(R"(
        assert(audio:level() == 7, "the app's audio isn't reached")
        local ok, err = pcall(function() return playSound("click") end)
        assert(not ok and err:find("the audio feature isn't linked", 1, true), err)
        ok, err = pcall(function() return ui.audio.volume end) -- ui is imlui's: there, the feature's stub
        assert(not ok and err:find("audio.volume: the audio feature isn't linked", 1, true), err)
    )"),
              "");
    EXPECT_TRUE(luaui::errors().empty());
}

// An app's name before imlui's (docs/lua-api.md, "Names"): a singleton named like a core member is the bare name, also
// in a resource script and after a hot reload, `ui.<name>` stays imlui's, and a dev build says so once. A name of an
// unlinked feature hides only its stub: nothing to say.
TEST(CoreOnlyTest, AnAppsNameHidesImluisOnlyForTheBareName) {
    class Theme final : public ScriptObject {
    public:
        static void declare(TypeBuilder<Theme>& type) { type.method("level", &Theme::level); }
        [[nodiscard]] int level() const { return 3; }
    } theme, notifier;
    imlui::testing::HeadlessFrame h{{.builtins = true, .fullDebug = true}};
    luaui::clearErrors();
    h.types().registerSingleton("theme", theme);
    h.types().registerSingleton("notify", notifier); // one object takes one name
    const std::string_view check = R"(
        local native = require("imlui").native
        local logged, log = {}, native.log
        native.log = function(level, msg) logged[#logged + 1] = level .. ": " .. msg end
        local seen = theme:level() + theme:level() + notify:level()
        native.log = log
        assert(seen == 9, "the bare names aren't the app's")
        assert(type(ui.theme) == "function", "ui.theme isn't imlui's")
        assert(#logged == 1, "warned " .. #logged .. " times: " .. tostring(logged[2]))
        assert(logged[1] == "warn: theme (the app's) hides imlui's ui.theme: scripts reach imlui's as ui.theme",
            logged[1])
    )";
    EXPECT_EQ(h.run(check), "");
    EXPECT_EQ(h.reload(), "");
    EXPECT_EQ(h.run(check), "") << "a new state says it again, once";
    EXPECT_TRUE(luaui::errors().empty());
}

// An app's own element type keeps a name an unlinked feature declares: its scripts build the app's DatePicker, not the
// calendar feature's "isn't linked" stub.
TEST(CoreOnlyTest, AnAppsOwnTypeKeepsAFeaturesName) {
    class AppPicker final : public Element {
    public:
        static void declare(TypeBuilder<AppPicker>&) {}
        void render(Frame&) override {}
    };
    imlui::testing::HeadlessFrame h{{.builtins = true}};
    luaui::clearErrors();
    h.registerType<AppPicker>("DatePicker");
    EXPECT_EQ(h.run(R"(
        local d = DatePicker { }
        assert(d.__type == "DatePicker", "the app's DatePicker isn't reached")
        local ok, err = pcall(function() return Calendar { } end)
        assert(not ok and err:find("the calendar feature isn't linked", 1, true), err)
        ok, err = pcall(function() return ui.DatePicker { } end) -- ui is imlui's: there, the feature's stub
        assert(not ok and err:find("DatePicker: the calendar feature isn't linked", 1, true), err)
    )"),
              "");
    EXPECT_TRUE(luaui::errors().empty());
}

// The editor definitions show what the program could add: every declared feature with its description, and each of
// its Lua names declared, deprecated, with the FEATURES line (unlinked_features.lua). A name the app registers itself
// (an `audio` singleton) is the app's, declared by types.lua, not here.
TEST(CoreOnlyTest, TheEditorDefinitionsListTheFeaturesToAdd) {
    const std::array<std::string_view, 10> own{"notifications", "charts", "audio",       "filedialogs", "markdown",
                                               "calendar",      "table",  "colorpicker", "docking",     "keyhints"};
    for (const std::string_view name : own) {
        const auto f = std::ranges::find(declaredFeatures(), name, &DeclaredFeature::name);
        ASSERT_NE(f, declaredFeatures().end()) << name;
        EXPECT_FALSE(f->description.empty()) << name << ": imlui's own features each have a DESCRIPTION";
    }
    TypeRegistry registry;
    const std::string text = luaUnlinkedFeatureDefinitions(registry);
    for (const DeclaredFeature& f : declaredFeatures())
        EXPECT_NE(text.find(f.description.empty() ? std::format("--   {}\n", f.name)
                                                  : std::format("--   {}: {}\n", f.name, f.description)),
                  std::string::npos)
            << f.name << "\n"
            << text;
    EXPECT_NE(text.find("---**Needs `FEATURES charts`**, which this program doesn't link"), std::string::npos) << text;
    EXPECT_NE(text.find("---@deprecated\n---@type any\nPlot = nil\n"), std::string::npos) << text;
    EXPECT_NE(text.find("---@deprecated\n---@type any\nui.Plot = nil\n"), std::string::npos) << text;
    EXPECT_NE(text.find("(`imlui_add_app(<target> ... FEATURES audio)`)"), std::string::npos) << text;
    EXPECT_NE(text.find("\naudio = nil\n"), std::string::npos) << text;

    class Mixer final : public ScriptObject {
    public:
        static void declare(TypeBuilder<Mixer>&) {}
    } mixer;
    registry.registerSingleton("audio", mixer);
    const std::string withApps = luaUnlinkedFeatureDefinitions(registry);
    EXPECT_EQ(withApps.find("\naudio = nil\n"), std::string::npos) << withApps;
    EXPECT_NE(withApps.find("\nplaySound = nil\n"), std::string::npos) << withApps;
}

// What the program tells the build's check of its scripts (own_names.txt, written with its Lua definitions): the names
// of features it doesn't link that it registered itself, a singleton or an element type, and nothing else, so the
// check takes a use of the app's own `audio` for the app's, and still reports `playSound`.
TEST(CoreOnlyTest, TheProgramNamesTheFeatureNamesItMadeItsOwn) {
    class Mixer final : public ScriptObject {
    public:
        static void declare(TypeBuilder<Mixer>&) {}
    } mixer, gauge;
    class AppPicker final : public Element {
    public:
        static void declare(TypeBuilder<AppPicker>&) {}
        void render(Frame&) override {}
    };
    TypeRegistry registry;
    EXPECT_EQ(luaOwnFeatureNames(registry), "");
    registry.registerSingleton("audio", mixer);
    registry.registerSingleton("gauge", gauge); // the app's, but no feature's name: not the check's business
    registry.registerType<AppPicker>("DatePicker");
    EXPECT_EQ(luaOwnFeatureNames(registry), "DatePicker\naudio\n");

    const std::filesystem::path dir = std::filesystem::temp_directory_path() / "imlui_core_only_own_names";
    ASSERT_EQ(writeLuaDefinitions(registry, dir, "---@meta imlui\n"), "");
    std::string text;
    if (std::ifstream in{dir / "own_names.txt", std::ios::binary}; in)
        text.assign(std::istreambuf_iterator<char>{in}, {});
    std::error_code ignored;
    std::filesystem::remove_all(dir, ignored);
    EXPECT_EQ(text, "DatePicker\naudio\n");
}
