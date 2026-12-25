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
import imlui.theme.dpi;
import imlui.theme.theme;
import imlui.types.element;
import imlui.types.frame;
import imlui.types.lua_convert;
import imlui.types.props;
import imlui.types.type_builder;
import imlui.ui.enum_names;
import imlui.ui.shortcuts;

export namespace imlui {

/// A line (or a list) of the keys that work now and what they do.
///
/// Props:   orientation = "horizontal" ("vertical"), layer = "top" ("own")
/// Raw:     model (a list, or a binding that returns one), width, height
class KeyHints final : public Element {
public:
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

    /// Horizontal: the hints side by side on one line; vertical: one per row.
    [[nodiscard]] Orientation orientation() const;
    void setOrientation(Orientation orientation);
    [[nodiscard]] Layer layer() const;
    void setLayer(Layer layer);
    /// What the last frame showed, in order.
    [[nodiscard]] const std::vector<Shown>& shown() const;

private:
    /// Where a hint shows, relative to the element's corner.
    struct Place {
        std::size_t entry = 0; ///< the hint: its index in Hints::entries
        ImVec2 min, size;
        float textX = 0;
        std::uint64_t key = 0; ///< which hint it is, whatever its index: its item's ID (a press is released on it)
    };
    /// Its hints and where they go, kept from frame to frame: made again when the Shortcuts they come from change (a
    /// `model`'s every frame) and after a while (a keyboard layout's change relabels the keys); measured again for
    /// another look, theme, scale or orientation; laid out again for another size.
    struct Hints {
        std::uint64_t source = 0; ///< the Shortcuts' list `entries` were made from; 0: none (a model's: one frame)
        double madeAt = 0.0;      ///< ImGui::GetTime() when they were made
        std::vector<keyhints::HintEntry> entries;
        std::uint64_t measuredWith = 0; ///< the look, theme, scale and orientation measured with; 0: not measured
        keyhints::KeyHintsMetrics metrics;
        std::vector<float> keyWidths, textWidths;
        std::vector<float> sizes;             ///< horizontal: each hint's width
        std::vector<keyhints::KeyHint> drawn; ///< vertical: each hint as drawn (its description for its text)
        ImVec2 natural;                       ///< every hint shown: its natural size
        bool laidOut = false;
        ImVec2 laidIn; ///< the size `places` are for
        std::vector<Place> places;
        bool shownStale = true; ///< m_shown's texts are of other places
    };

    /// Brings m_hints' entries up to date: its hints now, ordered and merged; with a model, the model's table is left
    /// on the stack.
    void update(const Frame& frame);
    /// Brings m_hints' widths up to date for `look`.
    void measure(const keyhints::KeyHintsLook& look);
    /// Brings m_hints' places up to date for a box `width` wide and, vertical, `height` high.
    void layOut(float width, float height);
    /// What a click on `e` does.
    void act(const keyhints::HintEntry& e, const Frame& frame, int model) const;

    Orientation m_orientation = Orientation::Horizontal;
    Layer m_layer = Layer::Top;
    std::vector<Shown> m_shown;
    Hints m_hints;
};

} // namespace imlui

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
        // Its first key, less those a focused control keeps for itself now.
        std::size_t first = 0;
        while (first + 1 < s->chords.size() && !s->fires(first))
            ++first;
        const ShortcutInput& chord = s->chords[first];
        HintEntry entry;
        entry.hint.text = s->hint;
        entry.hint.keys.push_back(s->keyLabel.empty() ? labelOf(chord, options)
                                                      : writtenLabel(std::string{s->keyLabel}));
        entry.description = s->description;
        entry.priority = s->priority;
        if (!s->hintOnly)
            entry.shortcut = s->element;
        else if (chord.wheel == 0)
            entry.press = chord;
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
    requestInputFrames(InputKind::Other); // as the keyboard does: let the UI react and settle
}

std::uint64_t hintsMix(std::uint64_t h, std::uint64_t v) { return (h ^ v) * 0x100000001b3ull; }

std::uint64_t hintsMixText(std::uint64_t h, std::string_view s) { return hintsMix(h, std::hash<std::string_view>{}(s)); }

constexpr std::uint64_t hintsSeed = 0xcbf29ce484222325ull;

/// Seconds after which hints made from unchanged Shortcuts are made again: what a key is labelled with follows the
/// keyboard layout (key_label's characters), which changes without a Shortcut changing.
constexpr double hintsRelabelSeconds = 1.0;

/// Which Shortcuts `list` has, and what each says: equal for two lists the same hints are made from (an entry's
/// props are its Data's revision). Never 0.
std::uint64_t hintsSourceOf(const std::vector<const shortcuts::Entry*>& list, bool characters) {
    std::uint64_t h = hintsMix(hintsSeed, characters ? 1u : 2u);
    for (const shortcuts::Entry* e : list) {
        h = hintsMix(h, e->element);
        h = hintsMix(h, e->data->revision);
        h = hintsMix(h, e->hintOnly ? 1u : 0u);
        h = hintsMix(h, e->taken);
    }
    return h != 0 ? h : 1;
}

/// Which hint `e` is, whatever its place in the list: its Shortcut, else its model entry and text, else its key and
/// text.
std::uint64_t hintKeyOf(const HintEntry& e) {
    if (e.shortcut != 0) return hintsMix(hintsMix(hintsSeed, 1u), e.shortcut);
    std::uint64_t h = hintsMix(hintsSeed, e.modelIndex > 0 ? 2u : 3u);
    h = hintsMix(h, static_cast<std::uint64_t>(e.modelIndex));
    if (e.press) h = hintsMix(hintsMix(h, static_cast<std::uint64_t>(e.press->chord)), 1u);
    return hintsMixText(h, e.hint.text);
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

Orientation KeyHints::orientation() const { return m_orientation; }
void KeyHints::setOrientation(Orientation orientation) { m_orientation = orientation; }
KeyHints::Layer KeyHints::layer() const { return m_layer; }
void KeyHints::setLayer(Layer layer) { m_layer = layer; }
const std::vector<KeyHints::Shown>& KeyHints::shown() const { return m_shown; }

void KeyHints::update(const Frame& frame) {
    Hints& h = m_hints;
    const auto made = [&](std::vector<HintEntry> entries, std::uint64_t source) {
        h.entries = keyhints::orderAndMerge(std::move(entries));
        h.source = source;
        h.madeAt = ImGui::GetTime();
        h.measuredWith = 0;
    };
    const luaui::Node& node = frame.node();
    const lua::Type model = node.push("model");
    if (model == lua::Type::Table) {
        made(modelEntries(node.state(), currentKeyLabelOptions(frame.characters())), 0);
        return;
    }
    lua::pop(node.state(), 1);
    if (model != lua::Type::Nil) luaui::reportError("KeyHints.model: a list of { key, hint, onActivated } expected");
    std::vector<const shortcuts::Entry*> list;
    if (m_layer == Layer::Own) {
        if (auto own = shortcuts::ofLayerOf(objectId())) list = std::move(*own);
    } else {
        list = shortcuts::active();
    }
    const std::uint64_t source = hintsSourceOf(list, frame.characters());
    const double now = ImGui::GetTime();
    if (source == h.source && now >= h.madeAt && now - h.madeAt < hintsRelabelSeconds) return;
    made(shortcutEntries(list, currentKeyLabelOptions(frame.characters())), source);
}

void KeyHints::measure(const keyhints::KeyHintsLook& look) {
    Hints& h = m_hints;
    const bool vertical = m_orientation == Orientation::Vertical;
    std::uint64_t with = hintsMix(hintsSeed, static_cast<std::uint64_t>(std::bit_cast<std::uintptr_t>(&look)));
    with = hintsMix(with, themeGeneration());
    with = hintsMix(with, std::bit_cast<std::uint32_t>(dpiScale()));
    with = hintsMix(with, vertical ? 1u : 2u);
    if (with == 0) with = 1;
    if (with == h.measuredWith) return;
    h.measuredWith = with;
    h.laidOut = false;
    const keyhints::KeyHintsMetrics m = look.metrics();
    h.metrics = m;
    h.keyWidths.clear();
    h.textWidths.clear();
    h.sizes.clear();
    h.drawn.clear();
    for (const HintEntry& e : h.entries) {
        h.keyWidths.push_back(look.keysWidth(e.hint));
        const std::string& text = vertical && !e.description.empty() ? e.description : e.hint.text;
        h.textWidths.push_back(look.textWidth(text));
        if (vertical) h.drawn.push_back({.keys = e.hint.keys, .text = text});
    }
    if (!vertical) {
        for (std::size_t i = 0; i < h.entries.size(); ++i)
            h.sizes.push_back(m.padX + h.keyWidths[i] + m.keyGap + h.textWidths[i] + m.padX);
        h.natural = {std::accumulate(h.sizes.begin(), h.sizes.end(), 0.0f), m.rowHeight};
        return;
    }
    // One per row: the keys in a column as wide as the widest, the texts after it.
    const float column = h.keyWidths.empty() ? 0.0f : std::ranges::max(h.keyWidths);
    float widest = 0;
    for (const float t : h.textWidths)
        widest = std::max(widest, t);
    h.natural = {m.padX + column + m.keyGap + widest + m.padX, m.rowHeight * static_cast<float>(h.entries.size())};
}

void KeyHints::layOut(float width, float height) {
    Hints& h = m_hints;
    if (h.laidOut && h.laidIn.x == width && h.laidIn.y == height) return;
    h.laidOut = true;
    h.laidIn = {width, height};
    h.shownStale = true;
    h.places.clear();
    const keyhints::KeyHintsMetrics& m = h.metrics;
    if (m_orientation == Orientation::Horizontal) {
        float x = 0;
        for (const std::size_t i : keyhints::fitInOrder(h.sizes, width > 0 ? width : h.natural.x)) {
            h.places.push_back({.entry = i,
                                .min = {x, 0},
                                .size = {h.sizes[i], m.rowHeight},
                                .textX = m.padX + h.keyWidths[i] + m.keyGap,
                                .key = 0});
            x += h.sizes[i];
        }
    } else {
        // A row whose keys don't fit is skipped, a text that doesn't is cut.
        const float column = h.keyWidths.empty() ? 0.0f : std::ranges::max(h.keyWidths);
        const float textX = m.padX + column + m.keyGap;
        const float w = width > 0 ? width : h.natural.x, ht = height > 0 ? height : h.natural.y;
        const auto rows = m.rowHeight > 0 ? static_cast<std::size_t>(std::floor((ht + 0.01f) / m.rowHeight)) : 0;
        for (std::size_t i = 0; i < h.entries.size() && h.places.size() < rows; ++i) {
            if (m.padX + h.keyWidths[i] + m.padX > w + 0.01f) continue;
            const float y = m.rowHeight * static_cast<float>(h.places.size());
            h.places.push_back(
                {.entry = i, .min = {0, y}, .size = {w, m.rowHeight}, .textX = std::min(textX, w), .key = 0});
        }
    }
    // Each its own item ID, by which hint it is: two alike (one text and key, apart in the list) told apart by order.
    for (std::size_t n = 0; n < h.places.size(); ++n) {
        std::uint64_t key = hintKeyOf(h.entries[h.places[n].entry]);
        for (std::size_t seen = 0; seen < n; ++seen)
            if (h.places[seen].key == key) key = hintsMix(key, n);
        h.places[n].key = key;
    }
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
    update(frame);
    const int model = lua::gettop(state) > top ? lua::gettop(state) : 0; // the model's table, while it is read

    const keyhints::KeyHintsLook& look = keyhints::keyHintsLook();
    const bool vertical = m_orientation == Orientation::Vertical;
    measure(look);
    const Hints& h = m_hints;
    const float width = frame.resolvedWidth(h.natural.x);
    const float row = h.metrics.rowHeight;
    const float height = frame.resolvedHeight(vertical ? h.natural.y : row);
    layOut(width, height);

    const ImVec2 origin = ImGui::GetCursorScreenPos();
    // A line taller than a hint has it in the middle.
    const float lineY = vertical ? 0.0f : std::max(0.0f, std::floor((height - row) * 0.5f));
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const bool disabled = (ImGui::GetCurrentContext()->CurrentItemFlags & ImGuiItemFlags_Disabled) != 0;
    if (m_hints.shownStale || m_shown.size() != h.places.size()) {
        m_hints.shownStale = false;
        m_shown.clear();
        for (const Place& p : h.places) {
            const HintEntry& e = h.entries[p.entry];
            m_shown.push_back({.keys = keyhints::joinedKeys(e.hint), .text = e.hint.text, .min = {}, .size = p.size});
        }
    }
    std::optional<HintEntry> clicked;
    for (std::size_t n = 0; n < h.places.size(); ++n) {
        const Place& p = h.places[n];
        const HintEntry& e = h.entries[p.entry];
        const ImVec2 a{origin.x + p.min.x, origin.y + lineY + p.min.y}, b{a.x + p.size.x, a.y + p.size.y};
        // Pressable with the mouse alone: the keys it shows are how the keyboard does the same, and a click doesn't
        // take the keyboard focus from where it is (a hint-only key goes there). Its ID is which hint it is, not its
        // place: a press released after the list changed runs the hint pressed, or nothing, never another.
        const ImGuiID id = ImGui::GetID(std::bit_cast<const void*>(static_cast<std::uintptr_t>(p.key ^ (p.key >> 32))));
        const ImRect rect{a, b};
        const bool added = ImGui::ItemAdd(rect, id, nullptr, ImGuiItemFlags_NoNav);
        bool hovered = false, held = false;
        if (added && ImGui::ButtonBehavior(rect, id, &hovered, &held, ImGuiButtonFlags_NoNavFocus)) clicked = e;
        if (added) {
            look.draw(dl, a, b, p.textX, vertical ? h.drawn[p.entry] : e.hint,
                      {.hovered = hovered, .pressed = held, .disabled = disabled});
        }
        frame.recordRect(a, p.size, e.hint.text);
        m_shown[n].min = a;
    }
    ImGui::SetCursorScreenPos(origin);
    ImGui::Dummy({width, height});
    // A copy: what the click runs may change anything, the Shortcuts its hints are made from included.
    if (clicked) act(*clicked, frame, model);
}

std::optional<ImVec2> KeyHints::intrinsicSize(const Frame& frame, float maxWidth) {
    const bool vertical = m_orientation == Orientation::Vertical;
    const float height = frame.size("height");
    if (height < 0) return std::nullopt; // fills a height known only where it renders
    const keyhints::KeyHintsLook& look = keyhints::keyHintsLook();
    if (!vertical) return ImVec2{frame.widthIn(maxWidth), height > 0 ? height : look.metrics().rowHeight};
    lua::State* state = frame.node().state();
    const lua::StackGuard guard{state};
    update(frame);
    measure(look);
    const ImVec2 natural = m_hints.natural;
    return ImVec2{frame.widthIn(maxWidth, natural.x), height > 0 ? height : natural.y};
}

} // namespace imlui
