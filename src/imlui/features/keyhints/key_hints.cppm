// KeyHints: the keys that work now and what they do, as a typed element, the keyhints feature's (FEATURES keyhints).
// It reads the Shortcut elements of the last frame (imlui.ui.shortcuts: those of the top layer of keys, or of the
// layer it renders in) or a list the script gives (`model`), puts them in order and merges neighbours
// (imlui.features.keyhints.hint_list), labels their keys as the user presses them where the app runs
// (imlui.input.key_label), and draws those that fit with the active skin's look (keyHintsLook()). Each hint is an item
// of its own: a click runs its Shortcut, or presses its key for one that only describes a key.
export module imlui.features.keyhints.key_hints;

import std;

import imgui;
import lua;
import lua.stack_guard;
import imlui.features.keyhints.hint_list;
import imlui.features.keyhints.look;
import imlui.features.keyhints.neutral;
import imlui.input.key_chord;
import imlui.input.key_label;
import imlui.lua.errors;
import imlui.lua.node;
import imlui.runtime.frame_request;
import imlui.types.element;
import imlui.types.frame;
import imlui.types.lua_convert;
import imlui.types.type_builder;
import imlui.ui.shortcuts;

export namespace imlui {

/// A line (or a list) of the keys that work now and what they do.
///
/// Props:   orientation = "horizontal" ("vertical"), layer = "top" ("own")
/// Raw:     model (a list, or a binding that returns one), width, height
class KeyHints final : public Element {
public:
    /// One hint per line, side by side, or one per row.
    enum class Orientation { Horizontal, Vertical };
    /// Whose Shortcuts: the top layer of keys (what works now), or the layer the KeyHints renders in.
    enum class Layer { Top, Own };

    /// A hint as the last frame showed it (for tests): its keys as one text (joinedKeys()), its text, its rect.
    struct Shown {
        std::string keys, text;
        ImVec2 min, size;
    };

    static void declare(TypeBuilder<KeyHints>& type);

    void render(Frame& frame) override;
    /// Horizontal: what it is given in width (a fill unless `width` is set), one hint high. Vertical: as wide as its
    /// widest row, a row per hint. None for a fill height.
    [[nodiscard]] std::optional<ImVec2> intrinsicSize(const Frame& frame, float maxWidth) override;

    [[nodiscard]] Orientation orientation() const;
    void setOrientation(Orientation orientation);
    [[nodiscard]] Layer layer() const;
    void setLayer(Layer layer);
    /// What the last frame showed, in order.
    [[nodiscard]] const std::vector<Shown>& shown() const;

private:
    /// Its hints now, ordered and merged; with a model, the model's table is left on the stack.
    std::vector<keyhints::HintEntry> entries(const Frame& frame) const;
    /// What a click on `e` does.
    void act(const keyhints::HintEntry& e, const Frame& frame, int model) const;

    Orientation m_orientation = Orientation::Horizontal;
    Layer m_layer = Layer::Top;
    std::vector<Shown> m_shown;
};

} // namespace imlui

template <>
struct imlui::EnumNames<imlui::KeyHints::Orientation> {
    static constexpr std::string_view name = "KeyHintsOrientation";
    static constexpr std::string_view doc = "How a KeyHints lays out its hints.";
    static constexpr std::pair<imlui::KeyHints::Orientation, std::string_view> values[] = {
        {imlui::KeyHints::Orientation::Horizontal, "horizontal"},
        {imlui::KeyHints::Orientation::Vertical, "vertical"},
    };
};

template <>
struct imlui::EnumNames<imlui::KeyHints::Layer> {
    static constexpr std::string_view name = "KeyHintsLayer";
    static constexpr std::string_view doc = "Whose Shortcuts a KeyHints shows.";
    static constexpr std::pair<imlui::KeyHints::Layer, std::string_view> values[] = {
        {imlui::KeyHints::Layer::Top, "top"},
        {imlui::KeyHints::Layer::Own, "own"},
    };
};

module :private;

namespace imlui {

namespace {

using keyhints::HintEntry;
using keyhints::HintKey;

/// `input` labelled as the user presses it here (a terminal, a window, a Mac).
HintKey labelOf(const ShortcutInput& input, const KeyLabelOptions& options) {
    return {.label = keyLabel(input, options), .parts = keyLabelParts(input, options)};
}

/// A label shown as written: one keycap.
HintKey writtenLabel(std::string text) {
    std::vector<std::string> parts{text};
    return {.label = std::move(text), .parts = std::move(parts)};
}

/// The model's entries, from the table on top of the stack: { key, hint, description, onActivated } each, those with a hint.
std::vector<HintEntry> modelEntries(lua::State* state, const KeyLabelOptions& options) {
    std::vector<HintEntry> out;
    const int t = lua::gettop(state);
    const lua::Integer n = lua::rawlen(state, t);
    for (lua::Integer i = 1; i <= n; ++i) {
        const lua::StackGuard guard{state};
        if (lua::rawgeti(state, t, i) != lua::Type::Table) {
            luaui::reportError(std::format("KeyHints.model[{}]: a table {{ key, hint, onActivated }} expected", i));
            continue;
        }
        const int e = lua::gettop(state);
        const auto text = [&](const char* field) {
            const lua::Type type = lua::rawgetfield(state, e, field);
            std::string s = type == lua::Type::String || type == lua::Type::Number
                                ? std::string{lua::tostring(state, -1)}
                                : std::string{};
            lua::pop(state, 1);
            return s;
        };
        HintEntry entry;
        entry.hint.text = text("hint");
        if (entry.hint.text.empty()) continue;
        entry.description = text("description");
        std::string key = text("key");
        // A chord ("Ctrl+S") is labelled as the user presses it; anything else ("↑↓") is a label already.
        const auto input = tryParseShortcut(key);
        entry.hint.keys.push_back(input ? labelOf(*input, options) : writtenLabel(std::move(key)));
        entry.modelIndex = static_cast<int>(i);
        if (input && input->wheel == 0) entry.press = *input;
        out.push_back(std::move(entry));
    }
    return out;
}

/// The Shortcuts' entries, those with a hint.
std::vector<HintEntry> shortcutEntries(const std::vector<const shortcuts::Entry*>& list,
                                       const KeyLabelOptions& options) {
    std::vector<HintEntry> out;
    for (const shortcuts::Entry* s : list) {
        if (s->hint.empty() || s->chords.empty()) continue;
        HintEntry entry;
        entry.hint.text = s->hint;
        entry.hint.keys.push_back(s->keyLabel.empty() ? labelOf(s->chords.front(), options)
                                                      : writtenLabel(s->keyLabel));
        entry.description = s->description;
        entry.priority = s->priority;
        if (!s->hintOnly)
            entry.shortcut = s->element;
        else if (s->chords.front().wheel == 0)
            entry.press = s->chords.front();
        out.push_back(std::move(entry));
    }
    return out;
}

/// Presses `chord` as the keyboard would: its modifiers, the key down and up, the modifiers up. ImGui sees each on a
/// frame of its own (its trickled input queue).
void pressKey(ImGuiKeyChord chord) {
    ImGuiIO& io = ImGui::GetIO();
    const auto key = static_cast<ImGuiKey>(chord & ~ImGuiMod_Mask_);
    constexpr std::array<ImGuiKey, 4> mods{ImGuiMod_Ctrl, ImGuiMod_Shift, ImGuiMod_Alt, ImGuiMod_Super};
    for (const ImGuiKey m : mods)
        if ((chord & m) != 0) io.AddKeyEvent(m, true);
    io.AddKeyEvent(key, true);
    io.AddKeyEvent(key, false);
    for (const ImGuiKey m : mods)
        if ((chord & m) != 0) io.AddKeyEvent(m, false);
    requestFramesFor(0.3); // as the keyboard does: let the UI react and settle
}

/// A layout of the hints: the ones shown (their index in the entries) and where, relative to the element's corner.
struct HintPlace {
    std::size_t entry = 0;
    ImVec2 min, size;
    float textX = 0;
};

struct HintLayout {
    std::vector<HintPlace> places;
    ImVec2 natural; ///< every hint shown: its natural size
};

/// Lays `entries` out for `look` in a box `width` wide (0: natural) and, vertical, `height` high (0: natural).
HintLayout layoutHints(const std::vector<HintEntry>& entries, const keyhints::KeyHintsLook& look, bool vertical,
                       float width, float height) {
    HintLayout out;
    const keyhints::KeyHintsMetrics m = look.metrics();
    std::vector<float> keys, texts;
    for (const HintEntry& e : entries) {
        keys.push_back(look.keysWidth(e.hint));
        const std::string& text = vertical && !e.description.empty() ? e.description : e.hint.text;
        texts.push_back(look.textWidth(text));
    }
    if (!vertical) {
        std::vector<float> sizes;
        for (std::size_t i = 0; i < entries.size(); ++i)
            sizes.push_back(m.padX + keys[i] + m.keyGap + texts[i] + m.padX);
        out.natural = {std::accumulate(sizes.begin(), sizes.end(), 0.0f), m.rowHeight};
        float x = 0;
        for (const std::size_t i : keyhints::fitInOrder(sizes, width > 0 ? width : out.natural.x)) {
            out.places.push_back(
                {.entry = i, .min = {x, 0}, .size = {sizes[i], m.rowHeight}, .textX = m.padX + keys[i] + m.keyGap});
            x += sizes[i];
        }
        return out;
    }
    // One per row: the keys in a column as wide as the widest, the texts after it; a row whose keys don't fit is
    // skipped, a text that doesn't is cut.
    const float column = keys.empty() ? 0.0f : std::ranges::max(keys);
    float widest = 0;
    for (const float t : texts)
        widest = std::max(widest, t);
    const float textX = m.padX + column + m.keyGap;
    out.natural = {textX + widest + m.padX, m.rowHeight * static_cast<float>(entries.size())};
    const float w = width > 0 ? width : out.natural.x, h = height > 0 ? height : out.natural.y;
    const auto rows = m.rowHeight > 0 ? static_cast<std::size_t>(std::floor((h + 0.01f) / m.rowHeight)) : 0;
    for (std::size_t i = 0; i < entries.size() && out.places.size() < rows; ++i) {
        if (m.padX + keys[i] + m.padX > w + 0.01f) continue;
        const float y = m.rowHeight * static_cast<float>(out.places.size());
        out.places.push_back({.entry = i, .min = {0, y}, .size = {w, m.rowHeight}, .textX = std::min(textX, w)});
    }
    return out;
}

} // namespace

void KeyHints::declare(TypeBuilder<KeyHints>& type) {
    type.doc("The keys that work now and what they do: the `hint`s of the Shortcut elements of the top layer of keys "
             "(or of its own layer, `layer = \"own\"`), or a `model`'s. Higher `priority` first; neighbours with the "
             "same hint join their keys (↑↓ move). It shows those that fit, in that order, skipping one too wide. A "
             "click on a hint runs its Shortcut, or presses its key for a hint-only one.\n"
             "Natural size: horizontal, the width it is given (raw `width`) and one line: 32dp in Material, 24dp in "
             "Fluent, one row in a terminal; vertical, its widest row and a row per hint.")
        .fillsWidthWhen([](const KeyHints& k) { return k.orientation() == Orientation::Horizontal; })
        .property("orientation", &KeyHints::orientation, &KeyHints::setOrientation)
        .doc("`\"horizontal\"` (default): one line, never wrapped. `\"vertical\"`: one hint per row, the keys in a "
             "column, then the Shortcut's `description` (else its `hint`).")
        .property("layer", &KeyHints::layer, &KeyHints::setLayer)
        .doc("`\"top\"` (default): the Shortcuts of the top layer of keys, wherever the KeyHints is (a status line "
             "shows an open dialog's), and those with `scope = \"app\"`. `\"own\"`: those of the layer it renders "
             "in (a dialog's footer shows the dialog's).")
        .rawProperty("model", "KeyHint[]")
        .doc("Instead of the Shortcuts: a list `{ { key = \"Ctrl+S\", hint = \"save\", onActivated = fn }, ... }`, or a "
             "function returning one (read every frame). `key` is a chord written as a Shortcut's (shown as the user "
             "presses it), or else a label shown as written (`\"↑↓\"`); `description` is the vertical text. A "
             "click calls `onActivated`, else presses `key`.");
}

KeyHints::Orientation KeyHints::orientation() const { return m_orientation; }
void KeyHints::setOrientation(Orientation orientation) { m_orientation = orientation; }
KeyHints::Layer KeyHints::layer() const { return m_layer; }
void KeyHints::setLayer(Layer layer) { m_layer = layer; }
const std::vector<KeyHints::Shown>& KeyHints::shown() const { return m_shown; }

std::vector<HintEntry> KeyHints::entries(const Frame& frame) const {
    const KeyLabelOptions options = currentKeyLabelOptions(frame.characters());
    const luaui::Node& node = frame.node();
    const lua::Type model = node.push("model");
    if (model == lua::Type::Table) return keyhints::orderAndMerge(modelEntries(node.state(), options));
    lua::pop(node.state(), 1);
    if (model != lua::Type::Nil) luaui::reportError("KeyHints.model: a list of { key, hint, onActivated } expected");
    if (m_layer == Layer::Own) {
        const auto list = shortcuts::ofLayerOf(objectId());
        return keyhints::orderAndMerge(list ? shortcutEntries(*list, options) : std::vector<HintEntry>{});
    }
    return keyhints::orderAndMerge(shortcutEntries(shortcuts::active(), options));
}

void KeyHints::act(const HintEntry& e, const Frame& frame, int model) const {
    lua::State* state = frame.node().state();
    if (e.modelIndex > 0 && model != 0) {
        const lua::StackGuard guard{state};
        if (lua::rawgeti(state, model, e.modelIndex) == lua::Type::Table &&
            lua::rawgetfield(state, -1, "onActivated") == lua::Type::Function) {
            (void)luaui::safeCall(state, 0, 0);
            requestFrame();
            return;
        }
    }
    if (e.shortcut != 0) {
        (void)shortcuts::activate(e.shortcut);
        requestFrame();
    } else if (e.press) {
        pressKey(e.press->chord);
    }
}

void KeyHints::render(Frame& frame) {
    lua::State* state = frame.node().state();
    const lua::StackGuard guard{state};
    const int top = lua::gettop(state);
    const std::vector<HintEntry> list = entries(frame);
    const int model = lua::gettop(state) > top ? lua::gettop(state) : 0; // the model's table, while it is read

    const keyhints::KeyHintsLook& look = keyhints::keyHintsLook();
    const bool vertical = m_orientation == Orientation::Vertical;
    const HintLayout natural = layoutHints(list, look, vertical, 0.0f, 0.0f);
    const float width = frame.resolvedWidth(natural.natural.x);
    const float row = look.metrics().rowHeight;
    const float height = frame.resolvedHeight(vertical ? natural.natural.y : row);
    const HintLayout layout = layoutHints(list, look, vertical, width, height);

    const ImVec2 origin = ImGui::GetCursorScreenPos();
    // A line taller than a hint has it in the middle.
    const float lineY = vertical ? 0.0f : std::max(0.0f, std::floor((height - row) * 0.5f));
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const bool disabled = (ImGui::GetCurrentContext()->CurrentItemFlags & ImGuiItemFlags_Disabled) != 0;
    m_shown.clear();
    const HintEntry* clicked = nullptr;
    for (std::size_t n = 0; n < layout.places.size(); ++n) {
        const HintPlace& p = layout.places[n];
        const HintEntry& e = list[p.entry];
        const ImVec2 a{origin.x + p.min.x, origin.y + lineY + p.min.y}, b{a.x + p.size.x, a.y + p.size.y};
        // Pressable with the mouse alone: the keys it shows are how the keyboard does the same, and a click doesn't
        // take the keyboard focus from where it is (a hint-only key goes there).
        const ImGuiID id = ImGui::GetID(static_cast<int>(n));
        const ImRect rect{a, b};
        const bool added = ImGui::ItemAdd(rect, id, nullptr, ImGuiItemFlags_NoNav);
        bool hovered = false, held = false;
        if (added && ImGui::ButtonBehavior(rect, id, &hovered, &held, ImGuiButtonFlags_NoNavFocus)) clicked = &e;
        if (added) {
            const std::string& text = vertical && !e.description.empty() ? e.description : e.hint.text;
            keyhints::KeyHint shown{.keys = e.hint.keys, .text = text};
            look.draw(dl, a, b, p.textX, shown, {.hovered = hovered, .pressed = held, .disabled = disabled});
        }
        frame.recordRect(a, p.size, e.hint.text);
        m_shown.push_back({.keys = keyhints::joinedKeys(e.hint), .text = e.hint.text, .min = a, .size = p.size});
    }
    ImGui::SetCursorScreenPos(origin);
    ImGui::Dummy({width, height});
    if (clicked != nullptr) act(*clicked, frame, model);
}

std::optional<ImVec2> KeyHints::intrinsicSize(const Frame& frame, float maxWidth) {
    const bool vertical = m_orientation == Orientation::Vertical;
    const float height = frame.size("height");
    if (height < 0) return std::nullopt; // fills a height known only where it renders
    const keyhints::KeyHintsLook& look = keyhints::keyHintsLook();
    if (!vertical) return ImVec2{frame.widthIn(maxWidth), height > 0 ? height : look.metrics().rowHeight};
    lua::State* state = frame.node().state();
    const lua::StackGuard guard{state};
    const ImVec2 natural = layoutHints(entries(frame), look, true, 0.0f, 0.0f).natural;
    return ImVec2{frame.widthIn(maxWidth, natural.x), height > 0 ? height : natural.y};
}

} // namespace imlui
