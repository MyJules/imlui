// Checkbox: the Material 3 checkbox with an optional label, as a typed element.
export module imlui.ui.elements.checkbox;

import std;

import imgui;
import lua;
import imlui.widgets;
import imlui.skin;
import imlui.types.element;
import imlui.types.frame;
import imlui.types.lua_convert;
import imlui.types.lua_types;
import imlui.types.type_builder;

export namespace imlui {

/// A checkbox's state: Lua's `false`, `true` or `"mixed"` (indeterminate: some of what it stands for is checked).
enum class CheckState { Unchecked, Checked, Mixed };

/// A Material checkbox with a label.
///
/// Props:   text = "" (positional), checked = false (true, false or "mixed")
/// Signals: onToggled(self, checked)
/// Two-way: checked
///
/// A click from `"mixed"` checks the box (`true`), as Fluent's and the web's do.
class Checkbox final : public Element {
public:
    static void declare(TypeBuilder<Checkbox>& type);

    void render(Frame& frame) override;
    /// The box and its label.
    [[nodiscard]] std::optional<ImVec2> intrinsicSize(const Frame& frame, float maxWidth) override;

    [[nodiscard]] const std::string& text() const;
    void setText(std::string text);
    [[nodiscard]] CheckState checked() const;
    void setChecked(CheckState checked);

private:
    std::string m_text;
    CheckState m_checked = CheckState::Unchecked;
};

/// `true` / `false` (any value by its truthiness, as a bool prop reads it) or the string `"mixed"`; any other string is
/// a mistake, reported with what it takes.
template <>
struct LuaConvert<CheckState> {
    static constexpr std::string_view name = "boolean|\"mixed\"";
    static std::string luaType() { return "boolean|\"mixed\""; }
    static void push(lua::State* s, CheckState v);
    static bool check(lua::State* s, int idx);
    static CheckState get(lua::State* s, int idx);
    static std::string mismatch(lua::State* s, int idx);
};

} // namespace imlui

module :private;

namespace imlui {

void LuaConvert<CheckState>::push(lua::State* s, CheckState v) {
    if (v == CheckState::Mixed)
        lua::pushstring(s, "mixed");
    else
        lua::pushboolean(s, v == CheckState::Checked);
}

bool LuaConvert<CheckState>::check(lua::State* s, int idx) {
    return lua::type(s, idx) != lua::Type::String || lua::tostring(s, idx) == "mixed";
}

CheckState LuaConvert<CheckState>::get(lua::State* s, int idx) {
    if (lua::type(s, idx) == lua::Type::String) return CheckState::Mixed; // check() let only "mixed" through
    return lua::toboolean(s, idx) ? CheckState::Checked : CheckState::Unchecked;
}

std::string LuaConvert<CheckState>::mismatch(lua::State* s, int idx) {
    std::string out{"true, false or \"mixed\" expected, got string \""};
    out += lua::tostring(s, idx);
    out += '"';
    return out;
}

void Checkbox::declare(TypeBuilder<Checkbox>& type) {
    type.doc("A checkbox with an optional label. A click toggles `checked` (two-way); from `\"mixed\"` it checks the "
             "box.\n"
             "`Checkbox { \"Remember me\" }` sets `text`.\n"
             "Natural size: the box and its label, 40dp high in Material, 32dp in Fluent, one row in a terminal.")
        .property("text", &Checkbox::text, &Checkbox::setText)
        .doc("The label. The positional value: `Checkbox { \"Remember me\" }`.")
        .property("checked", &Checkbox::checked, &Checkbox::setChecked)
        .doc("**Two-way.** `true`, `false` or `\"mixed\"` (indeterminate: a dash in the box under Material, a filled "
             "square under Fluent, `[-]` in a terminal). A click writes `true` from `\"mixed\"` and from `false`, "
             "`false` from `true`.")
        .defaultProperty("text")
        .signal<bool>("onToggled", {"checked"})
        .doc("Called when a click toggles the box, with the new `checked` (`true` after a click from `\"mixed\"`).");
}

void Checkbox::render(Frame&) {
    const std::string label = Frame::labelId(m_text, "cb");
    // Mixed is drawn with the box unchecked underneath, so the click's toggle checks it.
    bool v = m_checked == CheckState::Checked;
    if (skin().checkbox(label.c_str(), &v, m_checked == CheckState::Mixed)) {
        m_checked = v ? CheckState::Checked : CheckState::Unchecked;
        notify("checked");
        emit("onToggled", v);
    }
}

const std::string& Checkbox::text() const { return m_text; }
void Checkbox::setText(std::string text) { m_text = std::move(text); }
CheckState Checkbox::checked() const { return m_checked; }
void Checkbox::setChecked(CheckState checked) { m_checked = checked; }

std::optional<ImVec2> Checkbox::intrinsicSize(const Frame&, float) {
    return skin().checkboxSize(Frame::labelId(m_text, "cb").c_str());
}

} // namespace imlui
