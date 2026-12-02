// WatchOverlay: what the UI tests' watch mode (`--watch`) draws over the app, the element type `UiTestOverlay`.
// Registered only by the watch mode (imlui.testing.ui_tests), placed in ui.__overlays by its driver
// (imlui:/uitest/watch.lua), which sets its props every frame. Part of imlui_testing: never in a shipped app.
//
// On ImGui's foreground draw list, above every window: the test's pointer (the OS pointer doesn't follow injected
// input everywhere) with a ripple when it presses, the action's target outlined, and a caption strip along the bottom
// with the test and the action. A failure adds a panel of its own (an ImGui window, for its Continue button).
export module imlui.testing.watch_overlay;

import std;

import imgui;
import imlui.theme.dpi;
import imlui.types.element;
import imlui.types.frame;
import imlui.types.type_builder;
import imlui.runtime.clock;

export namespace imlui::testing {

/// The watch mode's overlay. Non-visual; positions are window pixels (from the main viewport's corner).
///
/// Props:   testId, progress ("3/7"), caption (the action), status ("", "passed", "failed"), hint (the hotkeys),
///          failure (the message; "" none), pointerVisible, pointerX, pointerY, pressed, targetVisible, targetX,
///          targetY, targetWidth, targetHeight
/// Signals: onContinue (the failure panel's button)
class WatchOverlay final : public Element {
public:
    static void declare(TypeBuilder<WatchOverlay>& type);

    void render(Frame& frame) override;

    [[nodiscard]] const std::string& testId() const { return m_testId; }
    void setTestId(std::string v);
    [[nodiscard]] const std::string& progress() const { return m_progress; }
    void setProgress(std::string v);
    [[nodiscard]] const std::string& caption() const { return m_caption; }
    void setCaption(std::string v);
    [[nodiscard]] const std::string& status() const { return m_status; }
    void setStatus(std::string v);
    [[nodiscard]] const std::string& hint() const { return m_hint; }
    void setHint(std::string v);
    [[nodiscard]] const std::string& failure() const { return m_failure; }
    void setFailure(std::string v);
    [[nodiscard]] bool pointerVisible() const { return m_pointerVisible; }
    void setPointerVisible(bool v);
    [[nodiscard]] double pointerX() const { return m_pointerX; }
    void setPointerX(double v);
    [[nodiscard]] double pointerY() const { return m_pointerY; }
    void setPointerY(double v);
    [[nodiscard]] bool pressed() const { return m_pressed; }
    void setPressed(bool v);
    [[nodiscard]] bool targetVisible() const { return m_targetVisible; }
    void setTargetVisible(bool v);
    [[nodiscard]] double targetX() const { return m_targetX; }
    void setTargetX(double v);
    [[nodiscard]] double targetY() const { return m_targetY; }
    void setTargetY(double v);
    [[nodiscard]] double targetWidth() const { return m_targetWidth; }
    void setTargetWidth(double v);
    [[nodiscard]] double targetHeight() const { return m_targetHeight; }
    void setTargetHeight(double v);

private:
    void drawFailurePanel(float d);

    std::string m_testId;
    std::string m_progress;
    std::string m_caption;
    std::string m_status;
    std::string m_hint;
    std::string m_failure;
    bool m_pointerVisible = false;
    double m_pointerX = 0.0;
    double m_pointerY = 0.0;
    bool m_pressed = false;
    bool m_targetVisible = false;
    double m_targetX = 0.0;
    double m_targetY = 0.0;
    double m_targetWidth = 0.0;
    double m_targetHeight = 0.0;
    double m_pressedAt = -1.0;   ///< clockTime() of the last press (the ripple), < 0 none
    ImVec2 m_pressPoint{};       ///< where it was
    bool m_panelFocused = false; ///< the failure panel was brought to the front once
};

/// The texts of the caption strip's left side that fit in `width` pixels, `gap` apart, measured by `measure`: each
/// in order while it fits, the first one that doesn't cut short with "..." (when at least the dots fit), and none after
/// it. Empty texts are skipped. So a long action (a query) never runs into the hotkeys at the strip's right end.
[[nodiscard]] std::vector<std::string> fitStrip(const std::vector<std::string>& texts, float width, float gap,
                                                const std::function<float(std::string_view)>& measure);

} // namespace imlui::testing

module :private;

namespace imlui::testing {

namespace {

constexpr double rippleSeconds = 0.45;
constexpr ImU32 accent = imgui::col32(255, 128, 0);
constexpr ImU32 white = imgui::col32(255, 255, 255);
constexpr ImU32 stripBg = imgui::col32(24, 24, 28, 225);
constexpr ImU32 stripText = imgui::col32(235, 235, 240);
constexpr ImU32 hintText = imgui::col32(170, 170, 180);
constexpr ImU32 passed = imgui::col32(80, 200, 120);
constexpr ImU32 failed = imgui::col32(240, 80, 80);

ImU32 withAlpha(ImU32 color, float alpha) {
    const auto a = static_cast<unsigned>(std::clamp(alpha, 0.0f, 1.0f) * static_cast<float>(color >> imgui::colAlphaShift));
    return (color & ~(0xFFu << imgui::colAlphaShift)) | (a << imgui::colAlphaShift);
}

} // namespace

void WatchOverlay::declare(TypeBuilder<WatchOverlay>& type) {
    type.doc("What the UI tests' watch mode draws over the app: the pointer, the target, a caption. Only in a UI test "
             "executable run with `--watch`.")
        .property("testId", &WatchOverlay::testId, &WatchOverlay::setTestId)
        .property("progress", &WatchOverlay::progress, &WatchOverlay::setProgress)
        .property("caption", &WatchOverlay::caption, &WatchOverlay::setCaption)
        .property("status", &WatchOverlay::status, &WatchOverlay::setStatus)
        .property("hint", &WatchOverlay::hint, &WatchOverlay::setHint)
        .property("failure", &WatchOverlay::failure, &WatchOverlay::setFailure)
        .property("pointerVisible", &WatchOverlay::pointerVisible, &WatchOverlay::setPointerVisible)
        .property("pointerX", &WatchOverlay::pointerX, &WatchOverlay::setPointerX)
        .animatable(false)
        .property("pointerY", &WatchOverlay::pointerY, &WatchOverlay::setPointerY)
        .animatable(false)
        .property("pressed", &WatchOverlay::pressed, &WatchOverlay::setPressed)
        .property("targetVisible", &WatchOverlay::targetVisible, &WatchOverlay::setTargetVisible)
        .property("targetX", &WatchOverlay::targetX, &WatchOverlay::setTargetX)
        .animatable(false)
        .property("targetY", &WatchOverlay::targetY, &WatchOverlay::setTargetY)
        .animatable(false)
        .property("targetWidth", &WatchOverlay::targetWidth, &WatchOverlay::setTargetWidth)
        .animatable(false)
        .property("targetHeight", &WatchOverlay::targetHeight, &WatchOverlay::setTargetHeight)
        .animatable(false)
        .signal<>("onContinue")
        .doc("The failure panel's Continue button was clicked.")
        .nonVisual();
}

void WatchOverlay::render(Frame& frame) {
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    const ImVec2 o = vp->Pos;
    const float d = dpiScale();
    ImDrawList* dl = ImGui::GetForegroundDrawList();
    const double now = clockTime();

    if (m_targetVisible && m_targetWidth > 0.0 && m_targetHeight > 0.0) {
        const float pad = 3.0f * d;
        const ImVec2 a{o.x + static_cast<float>(m_targetX) - pad, o.y + static_cast<float>(m_targetY) - pad};
        const ImVec2 b{a.x + static_cast<float>(m_targetWidth) + 2 * pad, a.y + static_cast<float>(m_targetHeight) + 2 * pad};
        const float pulse = 0.65f + 0.35f * static_cast<float>(std::sin(now * 8.0));
        dl->AddRectFilled(a, b, withAlpha(accent, 0.12f), 4.0f * d);
        dl->AddRect(a, b, withAlpha(accent, pulse), 4.0f * d, 2.0f * d);
        frame.requestFrameAfter(1.0 / 30.0);
    }

    if (m_pointerVisible) {
        const ImVec2 p{o.x + static_cast<float>(m_pointerX), o.y + static_cast<float>(m_pointerY)};
        const double age = m_pressedAt < 0.0 ? rippleSeconds : now - m_pressedAt;
        if (age < rippleSeconds) {
            const auto t = static_cast<float>(age / rippleSeconds);
            const ImVec2 c{o.x + m_pressPoint.x, o.y + m_pressPoint.y};
            dl->AddCircle(c, (8.0f + 22.0f * t) * d, withAlpha(accent, 1.0f - t), 0, 3.0f * d);
            frame.requestFrame();
        }
        const float r = 7.0f * d;
        dl->AddCircleFilled(p, r, withAlpha(accent, m_pressed ? 0.95f : 0.45f));
        dl->AddCircle(p, r, white, 0, 1.5f * d);
    }

    // The caption strip along the bottom: [progress] test id, the action, the status; the hotkeys on the right.
    const float fontSize = ImGui::GetFontSize();
    const float padX = 12.0f * d;
    const float height = fontSize + 12.0f * d;
    const ImVec2 a{o.x, o.y + vp->Size.y - height};
    const ImVec2 b{o.x + vp->Size.x, o.y + vp->Size.y};
    dl->AddRectFilled(a, b, stripBg);
    const float textY = a.y + (height - fontSize) * 0.5f;
    const auto measure = [](std::string_view s) {
        return ImGui::CalcTextSize(s.data(), s.data() + s.size()).x;
    };
    // The hotkeys first, at the right end; the left side gets what is left before them (all of the strip when even
    // the hotkeys don't fit with a little of it: a very narrow window).
    float right = b.x - padX;
    const float hintW = m_hint.empty() ? 0.0f : measure(m_hint);
    const bool showHint = hintW > 0.0f && hintW + 3.0f * padX < b.x - a.x - 120.0f * d;
    if (showHint) {
        dl->AddText({right - hintW, textY}, hintText, m_hint.c_str());
        right -= hintW + 2.0f * padX;
    }
    const std::string progress = m_progress.empty() ? std::string{} : "[" + m_progress + "]";
    const std::string& action = m_status.empty() ? m_caption : m_status;
    const ImU32 actionColor = m_status.empty() ? accent : m_status == "passed" ? passed : failed;
    const std::vector<std::string> fitted =
        fitStrip({progress, m_testId, action}, right - (a.x + padX), padX, measure);
    // fitStrip skips the empty ones: pair the fitted texts with their colors in the same order.
    const std::array<std::pair<const std::string*, ImU32>, 3> parts{
        {{&progress, hintText}, {&m_testId, stripText}, {&action, actionColor}}};
    float x = a.x + padX;
    std::size_t next = 0;
    for (const auto& [source, color] : parts) {
        if (source->empty() || next >= fitted.size()) continue;
        const std::string& s = fitted[next++];
        dl->AddText({x, textY}, color, s.c_str());
        x += measure(s) + padX;
    }

    if (!m_failure.empty())
        drawFailurePanel(d);
    else
        m_panelFocused = false;
}

void WatchOverlay::drawFailurePanel(float d) {
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos({vp->Pos.x + vp->Size.x * 0.5f, vp->Pos.y + 16.0f * d}, ImGuiCond_Always, {0.5f, 0.0f});
    ImGui::SetNextWindowSizeConstraints({vp->Size.x * 0.5f, 0.0f}, {vp->Size.x * 0.9f, vp->Size.y * 0.7f});
    if (!m_panelFocused) ImGui::SetNextWindowFocus(); // in front once; the user may then work with the app
    m_panelFocused = true;
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4{0.16f, 0.06f, 0.06f, 0.96f});
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4{1.0f, 0.92f, 0.92f, 1.0f});
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4{0.94f, 0.31f, 0.31f, 1.0f});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {14.0f * d, 12.0f * d});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.0f * d);
    ImGui::Begin("##uitest_watch_failure", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings |
                     ImGuiWindowFlags_NoDocking);
    ImGui::TextUnformatted(("Test failed: " + m_testId).c_str());
    ImGui::Separator();
    ImGui::PushTextWrapPos(vp->Size.x * 0.85f);
    ImGui::TextUnformatted(m_failure.c_str());
    ImGui::PopTextWrapPos();
    ImGui::Spacing();
    const bool clicked = ImGui::Button("Continue (Enter)");
    ImGui::End();
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor(3);
    if (clicked) emit("onContinue");
}

void WatchOverlay::setTestId(std::string v) { m_testId = std::move(v); }
void WatchOverlay::setProgress(std::string v) { m_progress = std::move(v); }
void WatchOverlay::setCaption(std::string v) { m_caption = std::move(v); }
void WatchOverlay::setStatus(std::string v) { m_status = std::move(v); }
void WatchOverlay::setHint(std::string v) { m_hint = std::move(v); }
void WatchOverlay::setFailure(std::string v) { m_failure = std::move(v); }
void WatchOverlay::setPointerVisible(bool v) { m_pointerVisible = v; }
void WatchOverlay::setPointerX(double v) { m_pointerX = v; }
void WatchOverlay::setPointerY(double v) { m_pointerY = v; }
void WatchOverlay::setPressed(bool v) {
    if (v && !m_pressed) {
        m_pressedAt = clockTime();
        m_pressPoint = {static_cast<float>(m_pointerX), static_cast<float>(m_pointerY)};
    }
    m_pressed = v;
}
void WatchOverlay::setTargetVisible(bool v) { m_targetVisible = v; }
void WatchOverlay::setTargetX(double v) { m_targetX = v; }
void WatchOverlay::setTargetY(double v) { m_targetY = v; }
void WatchOverlay::setTargetWidth(double v) { m_targetWidth = v; }
void WatchOverlay::setTargetHeight(double v) { m_targetHeight = v; }

std::vector<std::string> fitStrip(const std::vector<std::string>& texts, float width, float gap,
                                  const std::function<float(std::string_view)>& measure) {
    std::vector<std::string> out;
    float x = 0.0f;
    for (const std::string& text : texts) {
        if (text.empty()) continue;
        const float room = width - x;
        if (measure(text) <= room) {
            out.push_back(text);
            x += measure(text) + gap;
            continue;
        }
        // The longest start of it (whole UTF-8 characters) that fits with the dots.
        constexpr std::string_view dots = "...";
        std::size_t keep = 0;
        for (std::size_t i = 1; i <= text.size(); ++i) {
            if (i < text.size() && (static_cast<unsigned char>(text[i]) & 0xC0u) == 0x80u) continue; // inside a char
            if (measure(std::string{text.substr(0, i)} + std::string{dots}) > room) break;
            keep = i;
        }
        if (keep > 0) out.push_back(text.substr(0, keep) + std::string{dots});
        break;
    }
    return out;
}

} // namespace imlui::testing
