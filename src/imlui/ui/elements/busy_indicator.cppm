// BusyIndicator: an indeterminate circular progress indicator that can be paused, as a typed element
//.
module;

export module imlui.ui.elements.busy_indicator;

import std;

import imgui;
import imlui.skin;
import imlui.types.element;
import imlui.types.frame;
import imlui.types.type_builder;

export namespace imlui {

/// An indeterminate circular indicator. While not running it keeps its space.
///
/// Props:   running = true, thickness = 4 (dp; unset: the design's, 3dp under Fluent)
/// Raw:     size (the diameter; default the design's, 48dp in Material, 32dp in Fluent)
class BusyIndicator final : public Element {
public:
    static void declare(TypeBuilder<BusyIndicator>& type);

    void render(Frame& frame) override;
    /// Its diameter (`size`, else the design's) squared, running or not.
    [[nodiscard]] std::optional<ImVec2> intrinsicSize(const Frame& frame, float maxWidth) override;

    [[nodiscard]] bool running() const;
    void setRunning(bool running);
    [[nodiscard]] double thickness() const; ///< dp
    void setThickness(double thickness);

private:
    bool m_running = true;
    double m_thickness = 4.0;
};

} // namespace imlui

module :private;

namespace imlui {

namespace {

/// The thickness the skin draws with: the prop when the script set it, else 0 (the design's default).
float thicknessFor(const Frame& frame, double thickness) {
    return frame.node().has("thickness") ? static_cast<float>(thickness) : 0.0f;
}

} // namespace

void BusyIndicator::declare(TypeBuilder<BusyIndicator>& type) {
    type.doc("An indeterminate circular indicator.\n"
             "Natural size: `size` across (unset: 48dp in Material, 32dp in Fluent, one character in a terminal), "
             "also while not running.")
        .property("running", &BusyIndicator::running, &BusyIndicator::setRunning)
        .doc("Spins while `true` (default); while `false` nothing is drawn but the space is kept.")
        .property("thickness", &BusyIndicator::thickness, &BusyIndicator::setThickness)
        .doc("The stroke width (dp). Unset (or not > 0): the design's, 4dp under Material and 3dp under Fluent (v9's "
             "medium Spinner); reads 4 while unset.");
    type.rawProperty<double>("size").doc("The diameter (dp); unset (or not > 0): the design's, 48dp in Material and "
                                         "32dp in Fluent.");
}

void BusyIndicator::render(Frame& frame) {
    const float size = frame.size("size");
    if (m_running)
        skin().circularProgress(-1.0f, size, thicknessFor(frame, m_thickness));
    else
        ImGui::Dummy(skin().circularProgressSize(size)); // the square it spins in, as intrinsicSize() measures it
}

bool BusyIndicator::running() const { return m_running; }
void BusyIndicator::setRunning(bool running) { m_running = running; }
double BusyIndicator::thickness() const { return m_thickness; }
void BusyIndicator::setThickness(double thickness) { m_thickness = thickness; }

std::optional<ImVec2> BusyIndicator::intrinsicSize(const Frame& frame, float) {
    // render() draws the indicator, or reserves its square while it isn't running.
    return skin().circularProgressSize(frame.size("size"));
}

} // namespace imlui
