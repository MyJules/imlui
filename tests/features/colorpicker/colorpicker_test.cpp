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
import imlui.skin.fluent.look;
import imlui.test.headless_frame;
import imlui.theme.dpi;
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

// A label wider than the field is cut before the field's end, not drawn under Material's palette icon and past the
// border: Material's with an ellipsis, Fluent's (above the box) at the field's width. Whatever the label, the field
// draws nothing further right than with a short one, and nothing past its item rect but what drawOutset() allows.
TEST_F(ColorPickerTest, ALongLabelStaysInsideTheField) {
    constexpr float width = 200.0f;
    for (const std::string_view design : {"material", "fluent"}) {
        applyTheme(std::format(R"(theme {{ design = "{}" }})", design));
        const colorpicker::ColorFieldLook& look = colorpicker::colorFieldLook();
        ImVec2 min, max;
        // The left and right ends of what it draws that shows: each triangle within its command's clip rect.
        const auto extent = [&](std::string_view label) {
            float left = 3.4e38f, right = -3.4e38f;
            Color c{0.2f, 0.4f, 0.6f, 1.0f};
            EXPECT_GT(drawn([&] {
                          ImDrawList* dl = ImGui::GetWindowDrawList();
                          // No clip around it but the ones it pushes: the element's own would hide what spills over.
                          dl->PushClipRect({-1e5f, -1e5f}, {1e5f, 1e5f}, false);
                          const auto from = static_cast<unsigned>(dl->IdxBuffer.Size);
                          (void)look.colorField("##long", &c, label, false, width, {});
                          min = ImGui::GetItemRectMin();
                          max = ImGui::GetItemRectMax();
                          dl->PopClipRect();
                          for (const ImDrawCmd& cmd : dl->CmdBuffer)
                              for (unsigned i = std::max(cmd.IdxOffset, from); i + 3 <= cmd.IdxOffset + cmd.ElemCount;
                                   i += 3) {
                                  float lo = 3.4e38f, hi = -3.4e38f;
                                  for (unsigned k = 0; k < 3; ++k) {
                                      const ImDrawVert& v = dl->VtxBuffer[static_cast<int>(
                                          cmd.VtxOffset + dl->IdxBuffer[static_cast<int>(i + k)])];
                                      if ((v.col >> 24) == 0) continue;
                                      lo = std::min(lo, v.pos.x);
                                      hi = std::max(hi, v.pos.x);
                                  }
                                  lo = std::max(lo, cmd.ClipRect.x);
                                  hi = std::min(hi, cmd.ClipRect.z);
                                  if (lo > hi) continue;
                                  left = std::min(left, lo);
                                  right = std::max(right, hi);
                              }
                      }),
                      0)
                << design;
            return std::pair{left, right};
        };
        const auto [shortLeft, shortRight] = extent("Accent");
        const auto [left, right] = extent("Its hex field types here too, and then some more words");
        EXPECT_FLOAT_EQ(max.x - min.x, width) << design;
        constexpr float fringe = 1.0f; // an anti-aliased edge's
        EXPECT_LE(right, shortRight + fringe) << design;
        const Outset o = look.drawOutset();
        EXPECT_LE(right, max.x + o.right + fringe) << design;
        EXPECT_GE(left, min.x - o.left - fringe) << design;
    }
}

// Fluent's field narrower than its swatch, hex value and chevron (an explicit width, a narrow column, a side label's
// column) cuts the hex before the chevron's slot instead of drawing it under the chevron and past the border, the
// 9-character "#RRGGBBAA" of a color with alpha too; narrower still, the swatch shrinks and nothing leaves the field.
TEST_F(ColorPickerTest, FluentNarrowFieldKeepsItsHexBeforeTheChevron) {
    applyTheme(R"(theme { design = "fluent" })");
    const colorpicker::ColorFieldLook& look = colorpicker::colorFieldLook();
    const imlui::fluent::Look fl{imlui::fluent::themeTokens(), imlui::fluent::themeColors()};
    const ImU32 textRgb = fl.colors.neutralForeground1.u32() & 0x00FFFFFFu;
    constexpr float fringe = 1.0f; // an anti-aliased edge's
    for (const float width : {40.0f, 100.0f, 110.0f}) {
        for (const float alpha : {1.0f, 0.5f}) {
            Color c{0.2f, 0.4f, 0.6f, alpha};
            ImVec2 min, max;
            // What shows of all it draws, and of the hex value (the field's only neutralForeground1: no label): each
            // vertex within its command's clip rect.
            float left = 3.4e38f, right = -3.4e38f, textRight = -3.4e38f;
            EXPECT_GT(drawn([&] {
                          ImDrawList* dl = ImGui::GetWindowDrawList();
                          // No clip around it but the ones it pushes: the element's own would hide what spills over.
                          dl->PushClipRect({-1e5f, -1e5f}, {1e5f, 1e5f}, false);
                          const auto from = static_cast<unsigned>(dl->IdxBuffer.Size);
                          (void)look.colorField("##narrow", &c, "", true, width, {});
                          min = ImGui::GetItemRectMin();
                          max = ImGui::GetItemRectMax();
                          dl->PopClipRect();
                          for (const ImDrawCmd& cmd : dl->CmdBuffer)
                              for (unsigned i = std::max(cmd.IdxOffset, from); i < cmd.IdxOffset + cmd.ElemCount;
                                   ++i) {
                                  const ImDrawVert& v = dl->VtxBuffer[static_cast<int>(
                                      cmd.VtxOffset + dl->IdxBuffer[static_cast<int>(i)])];
                                  if ((v.col >> 24) == 0) continue;
                                  if (v.pos.y < cmd.ClipRect.y || v.pos.y > cmd.ClipRect.w) continue;
                                  const float x = std::clamp(v.pos.x, cmd.ClipRect.x, cmd.ClipRect.z);
                                  left = std::min(left, x);
                                  right = std::max(right, x);
                                  if ((v.col & 0x00FFFFFFu) == textRgb) textRight = std::max(textRight, x);
                              }
                      }),
                      0)
                << width;
            const std::string what = std::format("width {} hex {}", width, toHex(c));
            EXPECT_FLOAT_EQ(max.x - min.x, width) << what;
            const Outset o = look.drawOutset();
            EXPECT_LE(right, max.x + o.right + fringe) << what;
            EXPECT_GE(left, min.x - o.left - fringe) << what;
            // The chevron's slot: an icon and the box's right padding (the chevron sits 2dp into it) from the right.
            const float chevronSlot = max.x - imlui::fluent::paddingX(fl) - dp(imlui::fluent::iconSize(fl)) + dp(2.0f);
            EXPECT_LE(textRight, chevronSlot + fringe) << what;
            if (width >= 110.0f) EXPECT_GT(textRight, min.x) << what << ": no part of the hex is drawn";
        }
    }
    EXPECT_TRUE(luaui::errors().empty());
}
