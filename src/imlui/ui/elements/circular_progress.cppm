// CircularProgress: the Material 3 circular progress indicator, as a typed element.
module;

export module imlui.ui.elements.circular_progress;

import std;

import imgui;
import imlui.skin;
import imlui.types.element;
import imlui.types.frame;
import imlui.types.type_builder;
import imlui.types.props;

export namespace imlui {

/// A Material 3 circular progress indicator.
///
/// Props:   value = 0 (0..1; clamped, NaN shows 0), indeterminate = false, thickness = 4 (dp; unset: the design's, 3dp
/// under Fluent) Raw:     size (the diameter, default 48dp)
class CircularProgress final : public Element {
public:
    static void declare(TypeBuilder<CircularProgress>& type);

    void render(Frame& frame) override;
    /// Its diameter (`size`, else 48dp) squared.
    [[nodiscard]] std::optional<ImVec2> intrinsicSize(const Frame& frame, float maxWidth) override;

    [[nodiscard]] double value() const;
    void setValue(double value);
    [[nodiscard]] bool indeterminate() const;
    void setIndeterminate(bool indeterminate);
    [[nodiscard]] double thickness() const; ///< dp
    void setThickness(double thickness);

private:
    double m_value = 0.0;
    bool m_indeterminate = false;
    double m_thickness = 4.0;
};

} // namespace imlui

module :private;

namespace imlui {

namespace {

/// The thickness the skin draws with: the prop when the script set it, else 0 (the design's default).
float ringThicknessFor(const Frame& frame, double thickness) {
    return frame.node().has("thickness") ? static_cast<float>(thickness) : 0.0f;
}

} // namespace

void CircularProgress::declare(TypeBuilder<CircularProgress>& type) {
    type.doc("A circular progress indicator.\n"
             "Natural size: `size` across (unset: 48dp in Material, 32dp in Fluent, one character in a terminal).")
        .property("value", &CircularProgress::value, &CircularProgress::setValue)
        .doc("The progress, 0..1 (0). Clamped; NaN shows 0.")
        .property("indeterminate", &CircularProgress::indeterminate, &CircularProgress::setIndeterminate)
        .doc("Spins instead of showing `value` (`false`).")
        .property("thickness", &CircularProgress::thickness, &CircularProgress::setThickness)
        .doc("The stroke width (dp). Unset (or not > 0): the design's, 4dp under Material and 3dp under Fluent (v9's "
             "medium Spinner); reads 4 while unset.");
    type.rawProperty<double>("size").doc("The diameter (dp); unset (or not > 0): the design's, 48dp in Material and "
                                         "32dp in Fluent.");
}

void CircularProgress::render(Frame& frame) {
    // A NaN or out-of-range value is clamped here: the widget reads any negative fraction as indeterminate.
    // `size` goes through the common size path (sizeProp); 0 lets the widget pick its default diameter.
    skin().circularProgress(m_indeterminate ? -1.0f : progressFraction(m_value), frame.size("size"),
                            ringThicknessFor(frame, m_thickness));
}

double CircularProgress::value() const { return m_value; }
void CircularProgress::setValue(double value) { m_value = value; }
bool CircularProgress::indeterminate() const { return m_indeterminate; }
void CircularProgress::setIndeterminate(bool indeterminate) { m_indeterminate = indeterminate; }
double CircularProgress::thickness() const { return m_thickness; }
void CircularProgress::setThickness(double thickness) { m_thickness = thickness; }

std::optional<ImVec2> CircularProgress::intrinsicSize(const Frame& frame, float) {
    return skin().circularProgressSize(frame.size("size"));
}

} // namespace imlui
