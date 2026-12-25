// Shortcut: a non-visual element that binds a key chord while it renders, as a typed element.
// Unlike a Timer it doesn't tick: it is active only on the frames it renders (a closed dialog's, a hidden page's, a
// culled row's Shortcut is not), in the layer of keys it renders in (imlui.runtime.key_layers). Each render adds it to
// the frame's list (imlui.ui.shortcuts): the next frame's key presses are matched against it before that frame's tree
// renders, and ui.shortcuts() reads it.
export module imlui.ui.elements.shortcut;

import std;

import imgui;
import imlui.input.key_chord;
import imlui.lua.errors;
import imlui.lua.node;
import imlui.types.element;
import imlui.types.frame;
import imlui.types.lua_convert;
import imlui.types.type_builder;
import imlui.ui.culling;
import imlui.ui.renderer;
import imlui.ui.shortcuts;

export namespace imlui {

/// A keyboard shortcut, active while it renders. Non-visual.
///
/// Props:   keys = "" (positional), repeats = false, scope = "layer", hint = unset, priority = 0, keyLabel = "",
///          description = ""
/// Signals: onActivated(self)
///
/// `keys` is a chord ("Ctrl+S", "F5", "Shift+Slash", "Ctrl+WheelUp", "AppBack") or a list of them, the first the one
/// hints show, given positionally either way (`Shortcut { { "UpArrow", "K" } }`); one it can't read is reported (naming
/// it) and left out. Without an onActivated it is hint-only: it
/// describes a key imlui or a control handles and takes no key. `enabled = false` (its own or a container's) makes it
/// inactive: it doesn't fire, take its key or show in ui.shortcuts(). `hint` is a string (nil, false or "": not listed
/// in hints, it still works).
class Shortcut final : public Element {
public:
    /// `keys`: one chord, or a list of them.
    using Keys = std::variant<std::string, std::vector<std::string>>;
    /// `hint`: a text, or false for none.
    using Hint = std::optional<std::variant<std::string, bool>>;

    static void declare(TypeBuilder<Shortcut>& type);

    Shortcut();
    ~Shortcut() override;
    Shortcut(const Shortcut&) = delete;
    Shortcut& operator=(const Shortcut&) = delete;
    Shortcut(Shortcut&&) = delete;
    Shortcut& operator=(Shortcut&&) = delete;

    void render(Frame& frame) override;

    [[nodiscard]] const Keys& keys() const;
    /// Reads the chords; one it can't read is reported and left out.
    void setKeys(Keys keys);
    /// Whether it fires again while its key is held.
    [[nodiscard]] bool repeats() const;
    void setRepeats(bool repeats);
    [[nodiscard]] shortcuts::Scope scope() const;
    void setScope(shortcuts::Scope scope);
    [[nodiscard]] const Hint& hint() const;
    void setHint(Hint hint);
    [[nodiscard]] double priority() const;
    void setPriority(double priority);
    [[nodiscard]] const std::string& keyLabel() const;
    void setKeyLabel(std::string label);
    [[nodiscard]] const std::string& description() const;
    void setDescription(std::string text);

private:
    Keys m_keys;
    std::vector<std::string> m_keyTexts;       ///< the chords read, as written
    std::vector<ShortcutInput> m_chords;       ///< and read
    bool m_repeats = false;
    shortcuts::Scope m_scope = shortcuts::Scope::Layer;
    Hint m_hint;
    double m_priority = 0.0;
    std::string m_keyLabel;
    std::string m_description;
    /// What it adds to the frame's list: made on the first render after a prop changed (nullptr: to be made), shared
    /// with the lists it is on.
    std::shared_ptr<const shortcuts::Data> m_data;
};

} // namespace imlui

template <>
struct imlui::EnumNames<imlui::shortcuts::Scope> {
    static constexpr std::string_view name = "ShortcutScope";
    static constexpr std::string_view doc = "Where a Shortcut fires.";
    static constexpr std::pair<imlui::shortcuts::Scope, std::string_view> values[] = {
        {imlui::shortcuts::Scope::Layer, "layer"},
        {imlui::shortcuts::Scope::App, "app"},
    };
};

module :private;

namespace imlui {

namespace {

/// The revision of the last shortcuts::Data made: each new one's is the next.
std::uint64_t shortcutDataRevision = 0;

} // namespace

void Shortcut::declare(TypeBuilder<Shortcut>& type) {
    type.doc("A keyboard shortcut: calls `onActivated` when its key chord is pressed. Non-visual. Active only while it "
             "renders (not on a closed dialog, a hidden page or a culled row), in the layer of keys it renders in: the "
             "window's content, or an open Dialog, BottomSheet, ModalNavigationDrawer or menu over it. Only the top "
             "layer's Shortcuts fire, and those with `scope = \"app\"`. One press runs one Shortcut: the top layer's "
             "before an app-wide one, then the one nearer the keyboard focus, then the first in tree order. A control "
             "whose focus ring shows keeps the keys it uses itself: Space and Enter press it, a Slider has its "
             "arrows.")
        .property("keys", &Shortcut::keys, &Shortcut::setKeys)
        .doc("The key chord (`\"Ctrl+S\"`, `\"F5\"`, `\"Shift+Slash\"`, `\"Ctrl+WheelUp\"`, `\"AppBack\"`), or a list "
             "of them; the first is the one hints show. The positional value, either one: `Shortcut { { \"UpArrow\", "
             "\"K\" } }`. A chord it can't read is reported.")
        .property("repeats", &Shortcut::repeats, &Shortcut::setRepeats)
        .doc("Also fires again and again while its key is held, as a text field's arrows do (a seek, a volume). "
             "Default `false`: once per press.")
        .property("scope", &Shortcut::scope, &Shortcut::setScope)
        .doc("`\"layer\"` (default): fires while its layer is on top. `\"app\"`: whatever layer is on top, while it "
             "renders.")
        .property("hint", &Shortcut::hint, &Shortcut::setHint)
        .doc("A short text for a hint line (KeyHints). `nil`, `false` or `\"\"`: not listed in hints; it still works.")
        .property("priority", &Shortcut::priority, &Shortcut::setPriority)
        .doc("Hints show higher ones first and keep them longest (0).")
        .property("keyLabel", &Shortcut::keyLabel, &Shortcut::setKeyLabel)
        .doc("How hints show the key, instead of the chord's own name (`\"\"`).")
        .property("description", &Shortcut::description, &Shortcut::setDescription)
        .doc("A longer text, for help screens (`\"\"`).")
        .signal<>("onActivated")
        .doc("Called when its key is pressed and it wins the press. Without it the Shortcut is hint-only: it describes "
             "a key imlui or a control handles, and takes no key.")
        .defaultProperty("keys")
        .nonVisual();
}

Shortcut::Shortcut() { shortcuts::born(*this); }

Shortcut::~Shortcut() { shortcuts::died(objectId()); }

void Shortcut::render(Frame& frame) {
    // Its row may be culled: it is active only while it renders, so it pins nothing (cull::noteNonVisual).
    cull::forgoNonVisual();
    // `enabled = false`, its own or a container's, or inside an element that exits.
    if ((ImGui::GetCurrentContext()->CurrentItemFlags & ImGuiItemFlags_Disabled) != 0 || m_chords.empty()) return;
    if (!m_data) {
        shortcuts::Data d;
        d.revision = ++shortcutDataRevision;
        d.chords = m_chords;
        d.keys = m_keyTexts;
        if (m_hint && std::holds_alternative<std::string>(*m_hint)) d.hint = std::get<std::string>(*m_hint);
        d.keyLabel = m_keyLabel;
        d.description = m_description;
        d.priority = m_priority;
        d.scope = m_scope;
        d.repeats = m_repeats;
        m_data = std::make_shared<const shortcuts::Data>(std::move(d));
    }
    // The elements around it: the path ends with this one.
    std::span<const std::uint64_t> path = Renderer::of(frame.renderer()).elementPath();
    if (!path.empty()) path = path.first(path.size() - 1);
    shortcuts::add(objectId(), m_data, !frame.node().has("onActivated"), path);
}

const Shortcut::Keys& Shortcut::keys() const { return m_keys; }

void Shortcut::setKeys(Keys keys) {
    m_keys = std::move(keys);
    m_data.reset();
    m_keyTexts.clear();
    m_chords.clear();
    const auto read = [&](const std::string& text) {
        const auto input = tryParseShortcut(text);
        if (!input) {
            luaui::reportError(std::format("Shortcut.keys: '{}': {}", text, input.error()));
            return;
        }
        m_keyTexts.push_back(text);
        m_chords.push_back(*input);
    };
    if (const auto* one = std::get_if<std::string>(&m_keys)) {
        if (!one->empty()) read(*one); // unset: no key, nothing to report
    } else {
        for (const std::string& text : std::get<std::vector<std::string>>(m_keys))
            read(text);
    }
}

bool Shortcut::repeats() const { return m_repeats; }
void Shortcut::setRepeats(bool repeats) {
    m_repeats = repeats;
    m_data.reset();
}

shortcuts::Scope Shortcut::scope() const { return m_scope; }
void Shortcut::setScope(shortcuts::Scope scope) {
    m_scope = scope;
    m_data.reset();
}

const Shortcut::Hint& Shortcut::hint() const { return m_hint; }

void Shortcut::setHint(Hint hint) {
    if (hint && std::holds_alternative<bool>(*hint) && std::get<bool>(*hint))
        luaui::reportError("Shortcut.hint: true is not a text (a string, or false or nil for none)");
    m_hint = std::move(hint);
    m_data.reset();
}

double Shortcut::priority() const { return m_priority; }

void Shortcut::setPriority(double priority) {
    m_priority = priority;
    m_data.reset();
}

const std::string& Shortcut::keyLabel() const { return m_keyLabel; }

void Shortcut::setKeyLabel(std::string label) {
    m_keyLabel = std::move(label);
    m_data.reset();
}

const std::string& Shortcut::description() const { return m_description; }

void Shortcut::setDescription(std::string text) {
    m_description = std::move(text);
    m_data.reset();
}

} // namespace imlui
