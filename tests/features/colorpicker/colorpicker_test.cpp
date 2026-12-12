// The colorpicker feature, alone (imlui_add_feature_tests: the core and this feature, under Material and Fluent): the
// ColorPicker element registered with the program's types and its Lua name, the looks found per skin (Material's and
// Fluent's own, a skin built on one of them inheriting it, a skin with neither drawing the neutral look), and the
// neutral look drawing the field and its popup under both skins. That each skin's look draws the field footprint-exact
// and balanced is the skin test kit's (imlui_feature_colorpicker_tests_skins); the hex editing is imlui_tests'
// (widgets_test).
#include <gtest/gtest.h>

import std;

import imgui;
import imlui.color;
import imlui.controls;
import imlui.features.colorpicker.color_picker;
import imlui.features.colorpicker.look;
import imlui.features.colorpicker.looks.fluent;
import imlui.features.colorpicker.looks.material;
import imlui.features.colorpicker.neutral;
import imlui.features.linked;
import imlui.features.looks;
import imlui.lua.errors;
import imlui.skin;
import imlui.test.headless_frame;
import imlui.theme.theme;
import imlui.types.element;
import imlui.types.frame;
import imlui.types.type_builder;

using namespace imlui;

namespace {

/// Runs ColorCall::body in its frame.
class ColorCall final : public Element {
public:
    static void declare(TypeBuilder<ColorCall>&) {}
    void render(Frame&) override {
        if (body) body();
        ImGui::Dummy({1.0f, 1.0f});
    }
    static inline std::function<void()> body;
};

class ColorPickerTest : public ::testing::Test {
protected:
    ColorPickerTest() { m_h.registerType<ColorCall>("ColorCall"); }
    ~ColorPickerTest() override {
        ColorCall::body = nullptr;
        setTheme(Theme{});
        applyPendingTheme();
    }
    void SetUp() override { luaui::clearErrors(); }
    void run(std::string_view code) { ASSERT_EQ(m_h.run(code), ""); }
    void applyTheme(std::string_view code) {
        run(code);
        ASSERT_TRUE(applyPendingTheme());
    }
    /// What drawing `body` in each of `frames` frames added to the window's draw list (vertices, the last frame's).
    int drawn(const std::function<void()>& body, int frames = 1) {
        int vertices = 0;
        ColorCall::body = [&] {
            ImDrawList* dl = ImGui::GetWindowDrawList();
            const int before = dl->VtxBuffer.Size;
            body();
            vertices = dl->VtxBuffer.Size - before;
        };
        EXPECT_EQ(m_h.run("call = ColorCall {}"), "");
        m_h.renderFrames("call", frames);
        ColorCall::body = nullptr;
        return vertices;
    }

    test::HeadlessFrame m_h{test::HeadlessFrame::Options{.builtins = true}};
};

} // namespace

TEST_F(ColorPickerTest, IsLinkedWithItsElementAndLuaName) {
    const LinkedFeature* feature = linkedFeature("colorpicker");
    ASSERT_NE(feature, nullptr);
    EXPECT_NE(feature->registerTypes, nullptr);
    ASSERT_NE(feature->controls, nullptr);
    EXPECT_FALSE(feature->controls().empty());
    EXPECT_TRUE(feature->sampleElements.contains("ColorPicker { id = \"k_ColorPicker\""));
    EXPECT_TRUE(std::ranges::contains(m_h.types().typeNames(), std::string{"ColorPicker"}));
    run(R"(
        assert(ui.ColorPicker ~= nil and ColorPicker ~= nil)
        local found = false
        for _, f in ipairs(features()) do found = found or f == "colorpicker" end
        assert(found, "features() lacks colorpicker")
        root = Column { ColorPicker { id = "c", color = "#336699", label = "Accent" } })");
    m_h.renderFrames("root", 2);
    EXPECT_NE(m_h.instance<ColorPicker>("c"), nullptr);
    EXPECT_TRUE(luaui::errors().empty());
}

TEST_F(ColorPickerTest, MaterialAndFluentHaveTheirOwnLooks) {
    for (const std::string_view skin : {"material", "fluent"}) {
        const LookResolution r = resolveLook("colorpicker", skin);
        EXPECT_EQ(r.source, LookSource::Own) << skin;
        EXPECT_EQ(r.from, skin);
    }
    applyTheme(R"(theme { design = "fluent" })");
    EXPECT_NE(dynamic_cast<const colorpicker::FluentColorFieldLook*>(&colorpicker::colorFieldLook()), nullptr);
    applyTheme(R"(theme { design = "material" })");
    EXPECT_NE(dynamic_cast<const colorpicker::MaterialColorFieldLook*>(&colorpicker::colorFieldLook()), nullptr);
}

TEST_F(ColorPickerTest, LooksFallBackAlongTheBaseChainThenToNeutral) {
    registerSkinBase("colorpicker_test_child", "fluent");
    EXPECT_EQ(resolveLook("colorpicker", "colorpicker_test_child").source, LookSource::Inherited);
    EXPECT_NE(dynamic_cast<const colorpicker::FluentColorFieldLook*>(
                  &colorpicker::colorFieldLookOf("colorpicker_test_child")),
              nullptr);
    EXPECT_EQ(resolveLook("colorpicker", "colorpicker_test_unrelated").source, LookSource::Neutral);
    EXPECT_EQ(&colorpicker::colorFieldLookOf("colorpicker_test_unrelated"), &colorpicker::neutralColorFieldLook());
}

// The neutral look is the skin's text field (its item exactly the size it reports, with and without a label), and its
// popup the shared picker with the skin's text field as the hex box.
TEST_F(ColorPickerTest, TheNeutralLookDrawsUnderEachSkin) {
    const colorpicker::NeutralColorFieldLook& look = colorpicker::neutralColorFieldLook();
    for (const std::string_view design : {"material", "fluent"}) {
        applyTheme(std::format(R"(theme {{ design = "{}" }})", design));
        for (const std::string_view label : {"", "Accent"}) {
            Color c{0.2f, 0.4f, 0.6f, 1.0f};
            ImVec2 size, item;
            EXPECT_GT(drawn([&] {
                          size = look.colorFieldSize(c, label, 0.0f, {});
                          (void)look.colorField("##neutral", &c, label, false, 0.0f, {});
                          item = ImGui::GetItemRectSize();
                      }),
                      0)
                << design;
            EXPECT_GT(size.x, 0.0f);
            EXPECT_FLOAT_EQ(item.x, size.x) << design << " '" << label << "'";
            EXPECT_FLOAT_EQ(item.y, size.y) << design << " '" << label << "'";
        }
        Color c{0.2f, 0.4f, 0.6f, 1.0f};
        bool open = false;
        (void)drawn(
            [&] {
                ImGui::PushID("##popup");
                if (!ImGui::IsPopupOpen("##picker")) ImGui::OpenPopup("##picker");
                ImGui::PopID();
                (void)look.colorField("##popup", &c, "Accent", true, 0.0f, {});
                ImGui::PushID("##popup");
                open = ImGui::IsPopupOpen("##picker");
                ImGui::PopID();
            },
            2);
        EXPECT_TRUE(open) << design;
    }
    EXPECT_TRUE(luaui::errors().empty());
}
