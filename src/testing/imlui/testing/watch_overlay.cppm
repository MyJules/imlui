// WatchOverlay: what the UI tests' watch mode (`--watch`) draws over the app, the element type `UiTestOverlay`.
// Registered only by the watch mode (imlui.testing.ui_tests), placed in ui.__overlays by its driver
// (imlui:/uitest/watch.lua), which sets its props every frame. Part of imlui_testing: never in a shipped app.
//
// On ImGui's foreground draw list, above every window: the test's pointer (the OS pointer doesn't follow injected
// input everywhere) with a ripple when it presses, the action's target outlined, and a caption strip along the bottom
// with the test and the action. A failure adds a panel of its own (an ImGui window, for its Continue button).
//
// In a terminal (cellWidth and cellHeight) the same in whole character cells, as thin lines, circles and half cells
// don't show there (docs/terminal.md, "Cells"): the target's cells tinted, the pointer one cell, the caption the last
// row, the panel a box of characters. Drawn with nothing of the terminal's backend or skin, which a test program may
// not link.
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
///          targetY, targetWidth, targetHeight, cellWidth, cellHeight (a character's size; 0: the window has pixels),
///          shownWidth, shownHeight (in a terminal: how much of the app it shows, from the top left; 0: all)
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
    [[nodiscard]] double cellWidth() const { return m_cellWidth; }
    void setCellWidth(double v);
    [[nodiscard]] double cellHeight() const { return m_cellHeight; }
    void setCellHeight(double v);
    [[nodiscard]] double shownWidth() const { return m_shownWidth; }
    void setShownWidth(double v);
    [[nodiscard]] double shownHeight() const { return m_shownHeight; }
    void setShownHeight(double v);

private:
    class Cells; ///< the display as whole character cells

    void drawFailurePanel(float d);

    void renderCells(Frame& frame);
    void drawTargetCells(const Cells& cells) const;
    void drawPointerCell(const Cells& cells, Frame& frame) const;
    void drawCaptionRow(const Cells& cells) const;
    void drawFailureBox(const Cells& cells);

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
    double m_cellWidth = 0.0;
    double m_cellHeight = 0.0;
    double m_shownWidth = 0.0;
    double m_shownHeight = 0.0;
    double m_pressedAt = -1.0;   ///< clockTime() of the last press (the ripple), < 0 none
    ImVec2 m_pressPoint{};       ///< where it was
    bool m_panelFocused = false; ///< the failure panel was brought to the front once
};

/// The part of the foreground draw list's IdxBuffer, first and past its last, that the overlay drew in a terminal in
/// this ImGui frame; an empty one when it drew nothing.
[[nodiscard]] std::pair<unsigned, unsigned> overlayIndices();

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

// In cells.
/// How long a press shows: the frames it lasts are too short to see, and a terminal's pace leaves some out.
constexpr double pressSeconds = 0.3;
/// The target's tint: enough to find it, little enough that its text keeps its contrast.
constexpr float targetTint = 0.25f;
constexpr ImU32 pointerInk = imgui::col32(0, 0, 0);
constexpr ImU32 pressedBg = imgui::col32(200, 0, 60);
constexpr ImU32 rowBg = imgui::col32(52, 52, 60); // lighter than a dark theme's background, to stand out of it
constexpr ImU32 panelBg = imgui::col32(48, 16, 16);
constexpr ImU32 panelText = imgui::col32(255, 235, 235);
constexpr ImU32 panelQuiet = imgui::col32(215, 165, 165);
constexpr ImU32 buttonText = imgui::col32(30, 0, 0);
constexpr ImU32 buttonHovered = imgui::col32(255, 150, 150);

/// overlayIndices(), and the ImGui frame they are of.
std::pair<unsigned, unsigned> drawnIndices{0, 0};
int drawnFrame = -1;

ImU32 withAlpha(ImU32 color, float alpha) {
    const auto a = static_cast<unsigned>(std::clamp(alpha, 0.0f, 1.0f) * static_cast<float>(color >> imgui::colAlphaShift));
    return (color & ~(0xFFu << imgui::colAlphaShift)) | (a << imgui::colAlphaShift);
}

std::string repeated(std::string_view s, int n) {
    std::string out;
    for (int i = 0; i < n; ++i)
        out += s;
    return out;
}

/// `s` on one line: a line break or a tab would put what follows it off its cells.
std::string oneLine(std::string s) {
    std::ranges::replace_if(s, [](char c) { return static_cast<unsigned char>(c) < 0x20; }, ' ');
    return s;
}

} // namespace

class WatchOverlay::Cells {
public:
    /// Cells of `width` x `height`, as many as the display has, in `shown` of it alone where that isn't 0.
    Cells(double width, double height, ImVec2 shown)
        : m_dl{ImGui::GetForegroundDrawList()}, m_origin{ImGui::GetMainViewport()->Pos},
          m_size{static_cast<float>(width), static_cast<float>(height)} {
        ImVec2 display = ImGui::GetMainViewport()->Size;
        if (shown.x > 0.0f) display.x = std::min(display.x, shown.x);
        if (shown.y > 0.0f) display.y = std::min(display.y, shown.y);
        columns = static_cast<int>(display.x / m_size.x);
        rows = static_cast<int>(display.y / m_size.y);
    }

    [[nodiscard]] ImVec2 corner(int x, int y) const {
        return {m_origin.x + static_cast<float>(x) * m_size.x, m_origin.y + static_cast<float>(y) * m_size.y};
    }
    void fill(int x, int y, int w, int h, ImU32 color) const {
        if (w > 0 && h > 0) m_dl->AddRectFilled(corner(x, y), corner(x + w, y + h), color);
    }
    void text(int x, int y, ImU32 color, std::string_view s) const {
        if (!s.empty()) m_dl->AddText(corner(x, y), color, s.data(), s.data() + s.size());
    }
    /// The columns `s` takes.
    [[nodiscard]] int width(std::string_view s) const { return static_cast<int>(std::lround(measure(s))); }
    /// `s` cut with "..." to `w` columns; empty when not even a character of it fits with them.
    [[nodiscard]] std::string cut(const std::string& s, int w) const {
        const std::vector<std::string> fitted = fit({s}, w);
        return fitted.empty() ? std::string{} : fitted.front();
    }
    /// fitStrip() in columns, one between the texts.
    [[nodiscard]] std::vector<std::string> fit(const std::vector<std::string>& texts, int w) const {
        return fitStrip(texts, static_cast<float>(w), 1.0f, [this](std::string_view s) { return measure(s); });
    }
    /// `s` in lines of `w` columns at most, broken between words where they allow it.
    [[nodiscard]] std::vector<std::string> wrapped(std::string_view s, int w) const;

    /// The column or row at `pixels`; where `pixels` is its middle or before, as the cells show shapes.
    [[nodiscard]] static int at(double pixels, double size) { return whole(std::floor(pixels / size)); }
    [[nodiscard]] static int from(double pixels, double size) { return whole(std::ceil(pixels / size - 0.5)); }

    int columns = 0, rows = 0;

private:
    /// Positions come from a test: far outside isn't an int.
    static int whole(double cell) { return static_cast<int>(std::clamp(cell, -1.0e6, 1.0e6)); }
    [[nodiscard]] float measure(std::string_view s) const {
        return ImGui::CalcTextSize(s.data(), s.data() + s.size()).x / m_size.x;
    }

    ImDrawList* m_dl;
    ImVec2 m_origin, m_size;
};

std::vector<std::string> WatchOverlay::Cells::wrapped(std::string_view s, int w) const {
    std::vector<std::string> out;
    for (const auto part : std::views::split(s, '\n')) {
        std::string line{std::string_view{part}};
        if (line.ends_with('\r')) line.pop_back();
        line = oneLine(std::move(line));
        const char* from = line.data();
        const char* const end = from + line.size();
        do {
            const char* to = ImGui::GetFont()->CalcWordWrapPosition(ImGui::GetFontSize(), from, end,
                                                                    static_cast<float>(w) * m_size.x);
            out.emplace_back(from, to);
            while (to < end && *to == ' ')
                ++to;
            from = to;
        } while (from < end);
    }
    return out;
}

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
        .property("cellWidth", &WatchOverlay::cellWidth, &WatchOverlay::setCellWidth)
        .animatable(false)
        .property("cellHeight", &WatchOverlay::cellHeight, &WatchOverlay::setCellHeight)
        .animatable(false)
        .property("shownWidth", &WatchOverlay::shownWidth, &WatchOverlay::setShownWidth)
        .animatable(false)
        .property("shownHeight", &WatchOverlay::shownHeight, &WatchOverlay::setShownHeight)
        .animatable(false)
        .signal<>("onContinue")
        .doc("The failure panel's Continue button was clicked.")
        .nonVisual();
}

void WatchOverlay::render(Frame& frame) {
    if (m_cellWidth > 0.0 && m_cellHeight > 0.0) return renderCells(frame);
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

void WatchOverlay::renderCells(Frame& frame) {
    const Cells cells{m_cellWidth, m_cellHeight, {static_cast<float>(m_shownWidth), static_cast<float>(m_shownHeight)}};
    if (cells.columns < 1 || cells.rows < 1) return;
    const auto drawnSoFar = [] { return static_cast<unsigned>(ImGui::GetForegroundDrawList()->IdxBuffer.Size); };
    const unsigned first = drawnSoFar();
    if (m_targetVisible && m_targetWidth > 0.0 && m_targetHeight > 0.0) drawTargetCells(cells);
    if (m_pointerVisible) drawPointerCell(cells, frame);
    if (!m_failure.empty())
        drawFailureBox(cells);
    else
        m_panelFocused = false;
    drawCaptionRow(cells);
    drawnIndices = {first, drawnSoFar()};
    drawnFrame = ImGui::GetFrameCount();
}

void WatchOverlay::drawTargetCells(const Cells& cells) const {
    // No pulse and no frame asked for: the tint is clear enough, and each step of a pulse would send all its cells.
    int x0 = Cells::from(m_targetX, m_cellWidth), x1 = Cells::from(m_targetX + m_targetWidth, m_cellWidth);
    int y0 = Cells::from(m_targetY, m_cellHeight), y1 = Cells::from(m_targetY + m_targetHeight, m_cellHeight);
    if (x1 <= x0) x1 = (x0 = Cells::at(m_targetX + m_targetWidth * 0.5, m_cellWidth)) + 1; // thinner than a cell
    if (y1 <= y0) y1 = (y0 = Cells::at(m_targetY + m_targetHeight * 0.5, m_cellHeight)) + 1;
    x0 = std::max(x0, 0);
    y0 = std::max(y0, 0);
    cells.fill(x0, y0, std::min(x1, cells.columns) - x0, std::min(y1, cells.rows) - y0, withAlpha(accent, targetTint));
}

void WatchOverlay::drawPointerCell(const Cells& cells, Frame& frame) const {
    const int x = Cells::at(m_pointerX, m_cellWidth), y = Cells::at(m_pointerY, m_cellHeight);
    if (x < 0 || y < 0 || x >= cells.columns || y >= cells.rows) return;
    bool down = m_pressed;
    const double left = m_pressedAt < 0.0 ? 0.0 : m_pressedAt + pressSeconds - clockTime();
    if (!down && left > 0.0 && x == Cells::at(static_cast<double>(m_pressPoint.x), m_cellWidth) &&
        y == Cells::at(static_cast<double>(m_pressPoint.y), m_cellHeight)) {
        down = true;
        frame.requestFrameAfter(left);
    }
    cells.fill(x, y, 1, 1, down ? pressedBg : accent);
    cells.text(x, y, down ? white : pointerInk, down ? "●" : "○");
}

void WatchOverlay::drawCaptionRow(const Cells& cells) const {
    const int y = cells.rows - 1;
    cells.fill(0, y, cells.columns, 1, rowBg);
    const int pad = cells.columns >= 20 ? 1 : 0;
    int x = pad, room = cells.columns - 2 * pad;
    if (const int hint = cells.width(m_hint); hint > 0 && cells.columns - hint >= 44) { // what happens comes first
        cells.text(x + room - hint, y, hintText, m_hint);
        room -= hint + 2;
    }
    const std::string progress = m_progress.empty() ? std::string{} : "[" + m_progress + "]";
    const std::string action = oneLine(m_status.empty() ? m_caption : m_status);
    const ImU32 actionColor = m_status.empty() ? accent : m_status == "passed" ? passed : failed;
    const int progressW = progress.empty() ? 0 : cells.width(progress) + 1;
    const int actionW = action.empty() ? 0 : cells.width(action) + 2;
    // A row is short for an id: without its file when all of it doesn't fit, and then cut to leave the action half.
    std::string name = oneLine(m_testId);
    if (const auto file = name.find("::"); file != std::string::npos && progressW + cells.width(name) + actionW > room)
        name.erase(0, file + 2);
    const std::vector<std::string> fitted =
        cells.fit({progress, name}, room - std::min(actionW, std::max(0, room - progressW) / 2));
    for (std::size_t i = 0; i < fitted.size(); ++i) {
        cells.text(x, y, i == 0 && !progress.empty() ? hintText : stripText, fitted[i]);
        const int w = cells.width(fitted[i]) + 1;
        x += w;
        room -= w;
    }
    if (!fitted.empty()) { // a second blank column
        ++x;
        --room;
    }
    if (actionW > 0) cells.text(x, y, actionColor, cells.cut(action, room));
}

void WatchOverlay::drawFailureBox(const Cells& cells) {
    const int below = cells.rows - 1; // the rows above the caption
    if (below < 1) return;
    const bool border = cells.columns >= 16 && below >= 4;
    const int edge = border ? 2 : 0; // the border and a blank column
    const int margin = cells.columns >= 60 ? 4 : 0;
    const int most = cells.columns - 2 * margin - 2 * edge;

    // What it says, the least important first to go when the rows are few: the blank rows, then the test's id (the
    // caption has it).
    std::vector<std::string> message = cells.wrapped(m_failure, most);
    const int tallest = std::max(std::min(below, 12), below * 7 / 10);
    int free = tallest - (border ? 2 : 0) - 1; // the button
    const int lines = static_cast<int>(message.size());
    const bool id = free > lines || free >= 4;
    free -= id ? 1 : 0;
    const int blanks = std::clamp(free - lines, 0, 2);
    const int shown = std::clamp(free - blanks, 0, lines);
    if (shown < lines) {
        message.resize(static_cast<std::size_t>(shown));
        if (shown > 0) { // dots at its end say that there is more (in the report)
            std::string& last = message.back();
            last = cells.width(last) + 3 <= most ? last + "..." : cells.cut(last + "   ", most);
        }
    }
    const std::string test = id ? cells.cut(oneLine(m_testId), most) : std::string{};
    std::string button = " Continue (Enter) ";
    if (cells.width(button) > most) button = cells.cut(" Continue ", most);

    int inner = std::max({cells.columns / 2 - 2 * edge, cells.width(test), cells.width(button)});
    for (const std::string& line : message)
        inner = std::max(inner, cells.width(line));
    inner = border ? std::min(inner, most) : most;
    const int w = inner + 2 * edge;
    const int h = (border ? 2 : 0) + (id ? 1 : 0) + blanks + shown + 1;
    const int x = (cells.columns - w) / 2;
    // At the top, or at the bottom when that leaves the target visible.
    int y = below > h + 1 ? 1 : 0;
    const int targetTop = Cells::from(m_targetY, m_cellHeight);
    if (m_targetVisible && targetTop < y + h && Cells::from(m_targetY + m_targetHeight, m_cellHeight) <= below - h)
        y = below - h;

    cells.fill(x, y, w, h, panelBg);
    if (border) {
        const std::string line = repeated("─", w - 2);
        cells.text(x, y, failed, "┌" + line + "┐");
        cells.text(x, y + h - 1, failed, "└" + line + "┘");
        for (int row = y + 1; row < y + h - 1; ++row) {
            cells.text(x, row, failed, "│");
            cells.text(x + w - 1, row, failed, "│");
        }
        constexpr std::string_view title = " Test failed ";
        if (const int titleW = cells.width(title); titleW + 4 <= w) {
            cells.fill(x + 2, y, titleW, 1, panelBg); // takes the line's characters there: a blank draws nothing
            cells.text(x + 2, y, failed, title);
        }
    }
    int row = y + (border ? 1 : 0);
    if (id) cells.text(x + edge, row++, panelQuiet, test);
    if (id && blanks > 1) ++row;
    for (const std::string& line : message)
        cells.text(x + edge, row++, panelText, line);
    if (blanks > 0) row += id ? 1 : blanks;

    // The button by the mouse alone: an ImGui button wouldn't get it while a dialog of the app is open, and many a
    // test fails with one open. The window, which shows nothing, keeps the mouse from the app under the panel.
    const ImVec2 corner = cells.corner(x, y), past = cells.corner(x + w, y + h);
    ImGui::SetNextWindowPos(corner, ImGuiCond_Always);
    ImGui::SetNextWindowSize({past.x - corner.x, past.y - corner.y}, ImGuiCond_Always);
    if (!m_panelFocused) ImGui::SetNextWindowFocus();
    m_panelFocused = true;
    ImGui::Begin("##uitest_watch_failure", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoMove |
                     ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoDocking);
    ImGui::End();
    const ImVec2 a = cells.corner(x + edge, row), b = cells.corner(x + edge + cells.width(button), row + 1);
    const auto onButton = [&](ImVec2 p) { return p.x >= a.x && p.y >= a.y && p.x < b.x && p.y < b.y; };
    const ImGuiIO& io = ImGui::GetIO();
    const bool hovered = onButton(io.MousePos);
    cells.fill(x + edge, row, cells.width(button), 1, hovered ? buttonHovered : failed);
    cells.text(x + edge, row, buttonText, button);
    if (hovered && ImGui::IsMouseReleased(ImGuiMouseButton_Left) && onButton(io.MouseClickedPos[0])) emit("onContinue");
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
void WatchOverlay::setCellWidth(double v) { m_cellWidth = v; }
void WatchOverlay::setCellHeight(double v) { m_cellHeight = v; }
void WatchOverlay::setShownWidth(double v) { m_shownWidth = v; }
void WatchOverlay::setShownHeight(double v) { m_shownHeight = v; }

std::pair<unsigned, unsigned> overlayIndices() {
    return drawnFrame == ImGui::GetFrameCount() ? drawnIndices : std::pair{0U, 0U};
}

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
