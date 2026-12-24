// The table feature, alone (imlui_add_feature_tests: the core and this feature, under Material and Fluent): Table and
// TreeNode registered with the program's types and their Lua names, the looks found per skin (Material's and Fluent's
// own, a skin built on one of them inheriting it, a skin with neither drawing the neutral look), each look's chrome and
// the theme's tokens reaching it, a Table's rows taking the look's row height, and the neutral look drawing under both
// skins. That each skin's look draws its kit table balanced is the skin test kit's (imlui_feature_table_tests_skins).
#include <gtest/gtest.h>

import std;

import imgui;
import imlui.color;
import imlui.features.linked;
import imlui.features.looks;
import imlui.features.table.look;
import imlui.features.table.looks.fluent;
import imlui.features.table.looks.material;
import imlui.features.table.neutral;
import imlui.features.table.tree_node;
import imlui.lua.errors;
import imlui.skin;
import imlui.skin.fluent;
import imlui.theme.dpi;
import imlui.theme.scheme;
import imlui.theme.theme;
import imlui.types.element;
import imlui.types.frame;
import imlui.types.type_builder;
import imlui.widgets.common;
import imlui.test.headless_frame;

using namespace imlui;

namespace {

/// Records where it renders: a 1px item.
class Spot final : public Element {
public:
    static void declare(TypeBuilder<Spot>&) {}
    std::optional<ImVec2> intrinsicSize(const Frame&, float) override { return ImVec2{1.0f, 1.0f}; }
    void render(Frame&) override {
        m_pos = ImGui::GetCursorScreenPos();
        ImGui::Dummy({1.0f, 1.0f});
    }
    [[nodiscard]] ImVec2 pos() const { return m_pos; }

private:
    ImVec2 m_pos{};
};

/// Runs TableCall::body in its frame.
class TableCall final : public Element {
public:
    static void declare(TypeBuilder<TableCall>&) {}
    void render(Frame&) override {
        if (body) body();
        ImGui::Dummy({1.0f, 1.0f});
    }
    static inline std::function<void()> body;
};

class TableLooksTest : public ::testing::Test {
protected:
    TableLooksTest() {
        m_h.registerType<Spot>("Spot");
        m_h.registerType<TableCall>("TableCall");
    }
    ~TableLooksTest() override {
        TableCall::body = nullptr;
        setTheme(Theme{});
        applyPendingTheme();
    }
    void SetUp() override { luaui::clearErrors(); }
    void run(std::string_view code) { ASSERT_EQ(m_h.run(code), ""); }
    void applyTheme(std::string_view code) {
        run(code);
        ASSERT_TRUE(applyPendingTheme());
    }
    /// The colours of what drawing `body` in a frame added to the window's draw list.
    std::vector<ImU32> drawn(const std::function<void()>& body) {
        std::vector<ImU32> colors;
        TableCall::body = [&] {
            ImDrawList* dl = ImGui::GetWindowDrawList();
            const int before = dl->VtxBuffer.Size;
            body();
            for (int i = before; i < dl->VtxBuffer.Size; ++i)
                colors.push_back(dl->VtxBuffer[i].col & 0x00FFFFFFu);
        };
        EXPECT_EQ(m_h.run("call = TableCall {}"), "");
        m_h.renderFrame("call");
        TableCall::body = nullptr;
        return colors;
    }
    static bool has(const std::vector<ImU32>& colors, Color c) {
        return std::ranges::contains(colors, widgets::col(c) & 0x00FFFFFFu);
    }
    /// The height between Spots `from` and `to` (the element between them).
    float between(const char* from, const char* to) {
        return m_h.instance<Spot>(to)->pos().y - m_h.instance<Spot>(from)->pos().y - 1.0f;
    }

    test::HeadlessFrame m_h{test::HeadlessFrame::Options{.builtins = true}};
};

/// Every colour of a chrome is set and every size positive (rowHeight: 0 or positive).
void expectComplete(const table::TableChrome& c, std::string_view skin) {
    for (const Color& color : {c.border, c.header, c.selectedText, c.headerHovered, c.headerPressed}) {
        EXPECT_GT(color.a, 0.0f) << skin;
    }
    EXPECT_GT(c.cellPaddingX, 0.0f) << skin;
    EXPECT_GT(c.headerHeight, 0.0f) << skin;
    EXPECT_GE(c.rowHeight, 0.0f) << skin;
}

} // namespace

TEST_F(TableLooksTest, IsLinkedWithItsElementsAndLuaNames) {
    const LinkedFeature* table = linkedFeature("table");
    ASSERT_NE(table, nullptr);
    EXPECT_NE(table->registerTypes, nullptr);
    ASSERT_NE(table->controls, nullptr);
    EXPECT_FALSE(table->controls().empty());
    EXPECT_TRUE(table->sampleElements.contains("Table { id = \"k_Table\""));
    for (const char* type : {"Table", "TreeNode"}) {
        EXPECT_TRUE(std::ranges::contains(m_h.types().typeNames(), std::string{type})) << type;
    }
    run(R"(
        assert(ui.Table ~= nil and Table ~= nil and ui.TreeNode ~= nil and TreeNode ~= nil)
        local found = false
        for _, f in ipairs(features()) do found = found or f == "table" end
        assert(found, "features() lacks table")
        root = Column { Table { id = "t", columns = { "A" }, rows = { { 1 } } }, TreeNode { id = "n", "Node" } })");
    m_h.renderFrames("root", 2);
    EXPECT_NE(m_h.instance<TreeNode>("n"), nullptr);
    EXPECT_TRUE(luaui::errors().empty());
}

TEST_F(TableLooksTest, MaterialAndFluentHaveTheirOwnLooks) {
    for (const std::string_view skin : {"material", "fluent"}) {
        const LookResolution r = resolveLook("table", skin);
        EXPECT_EQ(r.source, LookSource::Own) << skin;
        EXPECT_EQ(r.from, skin);
        ASSERT_NE(r.look, nullptr);
    }
    EXPECT_NE(dynamic_cast<const table::MaterialTableLook*>(resolveLook("table", "material").look), nullptr);
    EXPECT_NE(dynamic_cast<const table::FluentTableLook*>(resolveLook("table", "fluent").look), nullptr);
    applyTheme(R"(theme { design = "fluent" })");
    EXPECT_NE(dynamic_cast<const table::FluentTableLook*>(&table::tableLook()), nullptr);
    applyTheme(R"(theme { design = "material" })");
    EXPECT_NE(dynamic_cast<const table::MaterialTableLook*>(&table::tableLook()), nullptr);
}

TEST_F(TableLooksTest, LooksFallBackAlongTheBaseChainThenToNeutral) {
    registerSkinBase("table_test_child", "fluent");
    const LookResolution child = resolveLook("table", "table_test_child");
    EXPECT_EQ(child.source, LookSource::Inherited);
    EXPECT_EQ(child.from, "fluent");
    EXPECT_NE(dynamic_cast<const table::FluentTableLook*>(&table::tableLookOf("table_test_child")), nullptr);
    EXPECT_EQ(resolveLook("table", "table_test_unrelated").source, LookSource::Neutral);
    EXPECT_EQ(&table::tableLookOf("table_test_unrelated"), &table::neutralTableLook());
}

TEST_F(TableLooksTest, MaterialsChrome) {
    applyTheme(R"(theme { design = "material" })");
    const Scheme& s = widgets::scheme();
    const table::TableChrome c = table::tableLook().chrome();
    EXPECT_EQ(c.border, s.outlineVariant);
    EXPECT_EQ(c.header, s.secondaryContainer);
    EXPECT_EQ(c.selectedText, s.onSecondaryContainer);
    EXPECT_FLOAT_EQ(c.cellPaddingX, dp(16));
    EXPECT_FLOAT_EQ(c.headerHeight, dp(56));
    expectComplete(c, "material");
    // A disabled header takes the disabled content colour, not its own.
    const std::vector<ImU32> header = drawn([] {
        ImGui::BeginDisabled();
        table::tableLook().headerCell("Name", dp(56), {});
        ImGui::EndDisabled();
    });
    EXPECT_TRUE(has(header, widgets::disabledContent()));
    EXPECT_FALSE(has(header, s.onSurfaceVariant));
}

TEST_F(TableLooksTest, FluentsChromeFollowsTheTokens) {
    applyTheme(R"(theme { design = "fluent" })");
    const fluent::Colors& colors = dynamic_cast<const FluentSkin&>(skin()).look().colors;
    const table::TableChrome c = table::tableLook().chrome();
    EXPECT_EQ(c.border, colors.neutralStroke2);
    EXPECT_EQ(c.header, colors.subtleBackgroundSelected);
    EXPECT_EQ(c.selectedText, colors.neutralForeground1);
    EXPECT_FLOAT_EQ(c.cellPaddingX, dp(8));  // v9's spacingHorizontalS
    EXPECT_FLOAT_EQ(c.headerHeight, dp(32)); // a header cell's minHeight
    EXPECT_FLOAT_EQ(c.rowHeight, dp(44));    // TableCell's medium height
    expectComplete(c, "fluent");

    // A Table without its own rowHeight takes the look's.
    run(R"(
        a, b, c, d = Spot {}, Spot {}, Spot {}, Spot {}
        root = Column { spacing = 0, a, Table { columns = { "A" }, rows = { { 1 }, { 2 } }, border = false }, b,
                        c, Table { columns = { "A" }, rows = { { 1 }, { 2 } }, border = false, rowHeight = 30 }, d })");
    m_h.renderFrames("root", 3);
    EXPECT_NEAR(between("a", "b"), dp(32) + 2.0f * dp(44), 2.0f);
    EXPECT_NEAR(between("c", "d"), dp(32) + 2.0f * dp(30), 2.0f);

    // The tokens reach the table: the header and row heights.
    applyTheme(R"(theme { design = "fluent", tokens = { controlHeight = 40, paddingX = 20, density = 1.5 } })");
    EXPECT_FLOAT_EQ(table::tableLook().chrome().cellPaddingX, dp(8));
    EXPECT_FLOAT_EQ(table::tableLook().chrome().headerHeight, dp(60));
    EXPECT_FLOAT_EQ(table::tableLook().chrome().rowHeight, dp(60 + 18));
    EXPECT_TRUE(luaui::errors().empty());
}

// The neutral look draws through the active skin (its list rows' height), its scheme and the shared tokens: complete
// chrome, header and cells under each skin, its heights following the tokens.
TEST_F(TableLooksTest, TheNeutralLookDrawsUnderEachSkin) {
    for (const std::string_view design : {"material", "fluent"}) {
        applyTheme(std::format(R"(theme {{ design = "{}" }})", design));
        const table::NeutralTableLook& look = table::neutralTableLook();
        table::TableChrome c;
        (void)drawn([&] { c = look.chrome(); }); // its rows measure the skin's list rows: in a frame
        expectComplete(c, design);
        EXPECT_GT(c.rowHeight, c.headerHeight) << design;
        const Scheme& s = widgets::scheme();
        const std::vector<ImU32> header = drawn([&] { look.headerCell("Name", c.headerHeight, {.descending = true}); });
        EXPECT_TRUE(has(header, s.onSurfaceVariant)) << design;
        const std::vector<ImU32> cell = drawn([&] { look.cell("x", c.rowHeight, c.selectedText, 1.0f); });
        EXPECT_TRUE(has(cell, c.selectedText)) << design;
    }
    applyTheme(R"(theme { design = "material", tokens = { controlHeight = 40, density = 1.5 } })");
    float header = 0.0f;
    (void)drawn([&] { header = table::neutralTableLook().chrome().headerHeight; });
    EXPECT_FLOAT_EQ(header, dp(60));
    EXPECT_TRUE(luaui::errors().empty());
}

// The neutral look's selected row and hovered and pressed header are the shared selection, hover and pressed tokens:
// the scheme's by default (secondaryContainer, onSecondaryContainer, onSurface at 8%; pressed under Material at
// pressedOpacity / hoverOpacity, 1.25x, its alpha), Fluent's subtle fills under Fluent, and a theme's `tokens` restyle
// them (a hover of the theme's without a pressed fill presses at 1.5 times its alpha).
TEST_F(TableLooksTest, TheNeutralLookTakesTheSelectionAndHoverTokens) {
    applyTheme(R"(theme { design = "material" })");
    const auto chrome = [&] {
        table::TableChrome c;
        (void)drawn([&] { c = table::neutralTableLook().chrome(); });
        return c;
    };
    const Scheme& s = widgets::scheme();
    table::TableChrome c = chrome();
    EXPECT_EQ(c.header, s.secondaryContainer);
    EXPECT_EQ(c.selectedText, s.onSecondaryContainer);
    EXPECT_EQ(c.headerHovered, s.onSurface.withAlpha(0.08f));
    EXPECT_NEAR(c.headerPressed.a, 25.0f / 255.0f, 1e-6f); // 1.25 x the 8% hover as drawn (20/255): Material's 10%

    applyTheme(R"(theme { design = "fluent" })");
    const fluent::Colors f = fluent::colorsFor(theme());
    c = chrome();
    EXPECT_EQ(c.header, f.subtleBackgroundSelected);
    EXPECT_EQ(c.selectedText, f.neutralForeground1);
    EXPECT_EQ(c.headerHovered, f.subtleBackgroundHover);
    EXPECT_EQ(c.headerPressed, f.subtleBackgroundPressed);
    EXPECT_NE(c.headerPressed, c.headerHovered);

    applyTheme(R"(theme { design = "material", tokens = {
        selectedFill = "#FF0000", selectedContent = "primary", hoverFill = "error/0.2" } })");
    c = chrome();
    EXPECT_EQ(c.header, *parseHex("#FF0000"));
    EXPECT_EQ(c.selectedText, widgets::scheme().primary);
    EXPECT_EQ(c.headerHovered, widgets::scheme().error.withAlpha(0.2f));
    EXPECT_NEAR(c.headerPressed.a, 0.3f, 1e-6f); // 1.5 x the theme's 51/255

    applyTheme(R"(theme { design = "material", tokens = { hoverFill = "error/0.2", pressedFill = "#00FF00" } })");
    EXPECT_EQ(chrome().headerPressed, *parseHex("#00FF00"));
    EXPECT_TRUE(luaui::errors().empty());
}
