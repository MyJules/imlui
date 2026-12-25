// The Shortcut elements of a frame, and who of them takes a key press (imlui.ui.elements.shortcut).
//
// Each Shortcut that renders adds itself to the frame's list (add()): its chords and props (its Data, shared, made again
// only when a prop changes), the layer of keys it renders in (imlui.runtime.key_layers) and the elements around it. A Shortcut that doesn't render on a frame (a closed
// dialog, a hidden page, a culled row) is not on it. A key goes to what was on screen when it was pressed: at the start
// of the next frame (beginFrame(), from Renderer::beginFrame: after ImGui's NewFrame, where the onFrame callbacks run,
// before the tree renders) its presses are matched against the list of the frame before and the top layer at its end.
// So an action runs before the frame renders, and what it shows and focuses (a search field) is there for the keys of
// the frame after; ImGui closing a menu on Escape (its nav, in NewFrame) doesn't let the window under it take that
// Escape too; and a Dialog a script opened that hasn't rendered yet takes no keys yet. One press runs one Shortcut, the
// winner among those that would fire:
//
//  * enabled (a disabled one isn't on the list), with an onActivated (one without only describes a key: hint-only),
//  * in the top layer, or with `scope = "app"` (from any layer that rendered);
//  * a top-layer one beats an app-scope one; then the one inside more of the elements that held the keyboard focus
//    (the focused control's ancestors: the Renderer's focus path, of the frame before); then the first in tree order;
//  * but an app-scope Escape under an open menu, list or flyout is left to it, and Space and Enter to the control
//    whose focus ring shows: ImGui's nav closes the one and presses the other with them, and reads only a key nobody
//    owns, so their routes aren't asked for meanwhile (leftToNav()). The other keys a focused control uses it owns
//    itself (imlui.runtime.focus_keys).
//
// A key chord is pressed as ImGui::Shortcut() with a global route says (the modifiers exactly), so a focused route or
// an active item that claims the chord keeps it; and a plain key (without Ctrl, Alt or Super, F-keys aside) is never
// pressed for a Shortcut while a text field is typed in (Escape then ends the typing first). Once per press; a Shortcut
// that `repeats` goes on with ImGui's key repeat while it is the winner still, and the last one that took a press. The
// route of every chord that may fire on the next frame is asked for at the end of each frame (finishFrame()) and
// nowhere else, as ImGui grants a route from the frame after the one that asked: what the frame ended with decides. A
// wheel chord ("Ctrl+WheelUp") fires once per notch the wheel turned on the frame before, unless a zoomable view under
// the mouse took it (touch::wheelNotches). A Shortcut on AppBack that fires takes the press (back::take()), before
// imlui's own Back handling, which runs as the tree renders.
//
// The list of the last frame is what ui.shortcuts() reads (active(), ofLayerOf()). When it changes from the frame
// before (a dialog opened, a hint changed), another frame is asked for, so what shows the list is current.
// Main thread only.
export module imlui.ui.shortcuts;

import std;

import imgui;
import imlui.diag.cache_registry;
import imlui.input.key_chord;
import imlui.platform.leak_report;
import imlui.runtime.back_press;
import imlui.runtime.context_key;
import imlui.runtime.focus_keys;
import imlui.runtime.frame_request;
import imlui.runtime.key_layers;
import imlui.runtime.touch_scroll;
import imlui.types.script_object;

export namespace imlui::shortcuts {

/// Where a Shortcut fires: in its layer only while that is on top, or whatever layer is on top.
enum class Scope { Layer, App };

/// What a Shortcut element's props say. Never changed once made: the element makes a new one when a prop changes, and
/// the lists it is on keep the one they were given alive (an element may die between a frame and the next one's keys).
struct Data {
    std::uint64_t revision = 0;        ///< never another Data's: tells a change apart from the frame before
    std::vector<ShortcutInput> chords; ///< its keys, read; the first is the one hints show
    std::vector<std::string> keys;     ///< its keys as written
    std::string hint;                  ///< "": not listed in hints
    std::string keyLabel;              ///< "": the key's own name
    std::string description;
    double priority = 0.0;
    Scope scope = Scope::Layer;
    bool repeats = false; ///< fires again while its key is held
};

/// A Shortcut as it rendered on a frame: what changes from frame to frame, and its Data (`data`, which `chords` to
/// `scope` show: views into it, valid while the entry is, a copy's too).
struct Entry {
    std::uint64_t element = 0; ///< its objectId()
    std::shared_ptr<const Data> data;
    std::span<const ShortcutInput> chords;
    std::span<const std::string> keys;
    std::string_view hint;
    std::string_view keyLabel;
    std::string_view description;
    double priority = 0.0;
    Scope scope = Scope::Layer;
    bool hintOnly = false;           ///< without onActivated: it takes no key
    key_layers::Layer layer = 0;     ///< the layer of keys it rendered in
    std::uint32_t taken = 0;         ///< a bit per chord (the first 32): it goes to something else now (fires())
    std::vector<std::uint64_t> path; ///< the elements it renders inside, outermost first

    /// Whether its chord `i` would get to it: not one a focused control or an open menu keeps for itself.
    [[nodiscard]] bool fires(std::size_t i) const { return i >= 32 || (taken >> i & 1u) == 0; }
};

/// A Shortcut element was made: activate() can run it until died().
void born(ScriptObject& shortcut);
/// The Shortcut element `element` (its objectId()) is gone: off every list.
void died(std::uint64_t element);

/// While the tree renders: the Shortcut element `element` rendered, in the current window's layer, inside the elements
/// of `path` (outermost first), saying `data` (not null). A second add() of the same element on one frame (one element
/// in two places) is ignored: the first stays.
void add(std::uint64_t element, const std::shared_ptr<const Data>& data, bool hintOnly,
         std::span<const std::uint64_t> path);
/// At the start of a frame, after ImGui's NewFrame and before the tree: matches the frame's presses against the list
/// of the frame before and its top layer, and runs the winners (see the module comment). `focusPath`: the elements
/// the focused control rendered inside on the frame before, outermost first (empty: no focused control rendered).
void beginFrame(std::span<const std::uint64_t> focusPath);
/// After the tree and the overlays: the frame's list becomes the last one (what ui.shortcuts() reads and the next
/// frame's presses are matched against), and the routes of its chords that may fire are asked of ImGui.
void finishFrame();

/// The Shortcuts that would fire now, from the last frame rendered: enabled, in its top layer or with `scope = "app"`,
/// with a chord nothing else keeps (Entry::fires()), hint-only ones too, in tree order.
[[nodiscard]] std::vector<const Entry*> active();
/// The enabled Shortcuts of the layer `element` (its objectId()) rendered in, from the last frame rendered, in tree
/// order; while it is the top layer, less those whose chords something else keeps, as active(). nullopt while that
/// layer isn't known: the element hasn't rendered since it was first asked about (it is watched from now on, and a
/// frame is asked for).
[[nodiscard]] std::optional<std::vector<const Entry*>> ofLayerOf(std::uint64_t element);
/// Runs the onActivated of the Shortcut element `element`, rendered or not. False when it is gone.
bool activate(std::uint64_t element);
/// The Shortcut element `element` (its objectId()), or nullptr when it is gone.
[[nodiscard]] ScriptObject* find(std::uint64_t element);

/// How many elements are watched for their layer (ofLayerOf()): while none, the Renderer doesn't call noteRendered().
inline std::size_t watchedCount = 0;
/// The element `element` (its objectId()) is rendering, in the current window: if it is watched, its layer is noted.
void noteRendered(std::uint64_t element);

} // namespace imlui::shortcuts

module :private;

namespace imlui::shortcuts {

namespace {

/// The list of one frame of one ImGui context.
struct ShortcutFrame {
    std::uint64_t context = 0;
    int frame = -1;
    std::vector<Entry> entries;
    key_layers::Layer top = 0; ///< the top layer at its end
    bool topCloses = false;    ///< `top` is a menu, a list or a flyout, which ImGui's nav closes on Escape
};

/// The Shortcut that took the last key press, for its repeats.
struct HeldShortcut {
    std::uint64_t element = 0;
    ImGuiKeyChord chord = 0;
};

/// An element ofLayerOf() was asked about: the layer it rendered in.
struct LayerWatch {
    std::uint64_t element = 0;
    std::uint64_t context = 0;
    key_layers::Layer layer = 0;
    int seen = -1;  ///< the frame it last rendered on
    int asked = -1; ///< the frame it was last asked about
};

struct ShortcutState {
    ShortcutFrame now;  ///< being rendered
    ShortcutFrame last; ///< the last finished
    std::uint64_t nowStamp = 1; ///< `now`'s: a new one each time it is emptied
    /// The stamp of the list each element was last added to (its first add() of a frame wins): kept from frame to
    /// frame, so a frame's add() allocates nothing; an element's goes when it dies.
    std::unordered_map<std::uint64_t, std::uint64_t> addedTo;
    /// The paths of the entries of a frame that was emptied, for the next frame's (their memory kept): at most as many
    /// as that frame had entries.
    std::vector<std::vector<std::uint64_t>> sparePaths;
    HeldShortcut held;
    std::vector<ShortcutInput> asked; ///< beginFrame()'s, its memory kept
    std::unordered_map<std::uint64_t, ScriptObject*> live;
    std::vector<LayerWatch> watches;
    std::uint64_t signature = 0; ///< of the last frame's active list, to tell a change
    std::uint64_t signatureContext = 0; ///< the contextKey() of that frame
};

/// A watched element not asked about for this many frames is forgotten.
constexpr int watchFrames = 120;

/// Never deleted: a Shortcut dies during static destruction when a host keeps its Engine in static storage.
ShortcutState& shortcutState() {
    static auto* const s = platform::newUntilExit<ShortcutState>();
    return *s;
}

const bool shortcutsRegistered =
    diag::registerCache("shortcuts.live", diag::Bound::ownedByElement(),
                        [](const auto&) { return diag::CacheSize{.entries = shortcutState().live.size()}; }) &&
    diag::registerCache("shortcuts.added", diag::Bound::ownedByElement(),
                        [](const auto&) { return diag::CacheSize{.entries = shortcutState().addedTo.size()}; }) &&
    diag::registerCache("shortcuts.frame", diag::Bound::ownedByElement(),
                        [](const auto&) {
                            const ShortcutState& s = shortcutState();
                            return diag::CacheSize{.entries = s.now.entries.size() + s.last.entries.size() +
                                                              s.sparePaths.size()};
                        }) &&
    diag::registerCache("shortcuts.watches", diag::Bound::age(watchFrames),
                        [](const auto&) { return diag::CacheSize{.entries = shortcutState().watches.size()}; });

/// Empties `f`, the list being rendered: its entries' paths are kept for the next ones, as many as it had.
void emptyShortcutFrame(ShortcutState& s, ShortcutFrame& f) {
    const std::size_t n = f.entries.size();
    for (Entry& e : f.entries)
        if (e.path.capacity() != 0) s.sparePaths.push_back(std::move(e.path));
    if (s.sparePaths.size() > n) s.sparePaths.resize(n);
    f.entries.clear();
    ++s.nowStamp;
}

/// The frame being rendered's list: one of another frame or context is emptied first.
ShortcutFrame& frameNow() {
    ShortcutState& s = shortcutState();
    ShortcutFrame& f = s.now;
    const int frame = ImGui::GetFrameCount();
    if (f.context != contextKey() || f.frame != frame) {
        emptyShortcutFrame(s, f);
        f.context = contextKey();
        f.frame = frame;
    }
    return f;
}

/// How many of the outermost elements `path` and `focus` share: how close the Shortcut is to the focus.
std::size_t focusDepth(std::span<const std::uint64_t> path, std::span<const std::uint64_t> focus) {
    std::size_t n = 0;
    while (n < path.size() && n < focus.size() && path[n] == focus[n])
        ++n;
    return n;
}

bool sameInput(const ShortcutInput& a, const ShortcutInput& b) { return a.chord == b.chord && a.wheel == b.wheel; }

bool hasInput(const Entry& e, const ShortcutInput& input) {
    return std::ranges::any_of(e.chords, [&](const ShortcutInput& c) { return sameInput(c, input); });
}

/// Whether `e` may fire while `top` is the top layer.
bool mayFire(const Entry& e, key_layers::Layer top) { return !e.hintOnly && (e.layer == top || e.scope == Scope::App); }

/// Whether `input` is Escape, with any modifiers.
bool isEscape(const ShortcutInput& input) {
    return input.wheel == 0 && (input.chord & ~ImGuiMod_Mask_) == ImGuiKey_Escape;
}

/// Whether `input` of `e`, which may fire (mayFire()), is left to ImGui's nav as frame `f` ends: an Escape of an
/// app-scope Shortcut under a menu, a list or a flyout, which the nav closes with it, and what presses the focused
/// control. Its route isn't asked for (a route makes its holder the key's owner, and the nav reads a key nobody owns),
/// so it doesn't fire on the next frame.
bool leftToNav(const Entry& e, const ShortcutInput& input, const ShortcutFrame& f) {
    return (f.topCloses && e.layer != f.top && isEscape(input)) ||
           (input.wheel == 0 && focus_keys::activates(input.chord));
}

/// Whether every chord of `e` goes to something else now.
bool allTaken(const Entry& e) {
    if (e.taken == 0) return false;
    for (std::size_t i = 0; i < e.chords.size(); ++i)
        if (e.fires(i)) return false;
    return true;
}

/// The chords of `e` that something else gets on the next frame (Entry::taken), once the routes of `f` are asked for.
std::uint32_t takenChords(const Entry& e, const ShortcutFrame& f) {
    if (!mayFire(e, f.top)) return 0;
    std::uint32_t taken = 0;
    for (std::size_t i = 0; i < std::min<std::size_t>(e.chords.size(), 32); ++i) {
        const ShortcutInput& input = e.chords[i];
        if (input.wheel == 0 &&
            (leftToNav(e, input, f) || (ImGui::GetIO().WantTextInput && typesCharacter(input.chord)) ||
             focus_keys::takenFromShortcuts(input.chord)))
            taken |= 1u << i;
    }
    return taken;
}

/// Whether the top-most popup is open, begun on this frame and not modal (a menu, a list, a flyout): the top layer
/// key_layers::top() gives then is that popup's.
bool topPopupCloses() {
    const ImGuiContext& g = *ImGui::GetCurrentContext();
    for (int i = g.OpenPopupStack.Size - 1; i >= 0; --i)
        if (const ImGuiWindow* w = g.OpenPopupStack[i].Window; w != nullptr && w->Active)
            return (w->Flags & ImGuiWindowFlags_Modal) == 0;
    return false;
}

/// What `input` did on this frame for a Shortcut.
struct Presses {
    int times = 0;       ///< 0 or 1 for a key chord, the notches for the wheel
    bool repeat = false; ///< the key is held since an earlier frame: its repeat
};

Presses pressesOf(const ShortcutInput& input) {
    if (input.wheel != 0) return {.times = std::max(0, touch::wheelNotches(input.chord) * input.wheel)};
    const ImGuiID owner = focus_keys::shortcutOwner();
    // The route finishFrame() asked for. (ImGui::Shortcut() would ask for the next frame's too, before the frame says
    // whether the key is still a Shortcut's.)
    if (!ImGui::TestShortcutRouting(input.chord, owner)) return {};
    constexpr ImGuiInputFlags repeat =
        ImGuiInputFlags{ImGuiInputFlags_Repeat} | ImGuiInputFlags{ImGuiInputFlags_RepeatUntilKeyModsChange};
    if (!ImGui::IsKeyChordPressed(input.chord, repeat, owner)) return {};
    if (ImGui::GetIO().WantTextInput && typesCharacter(input.chord)) return {}; // typed into the text field
    ImGui::SetKeyOwnersForKeyChord(input.chord & ImGuiMod_Mask_, owner);        // as Shortcut(): an Alt opens no menu
    return {.times = 1, .repeat = !ImGui::IsKeyChordPressed(input.chord, ImGuiInputFlags_None, owner)};
}

std::uint64_t mix(std::uint64_t h, std::uint64_t v) { return (h ^ v) * 0x100000001b3ull; }

/// What the active list shows, for telling a change from the frame before: 0 for none (an app without Shortcuts asks
/// for no frame). An entry's props are its Data's revision, which a changed prop changes.
std::uint64_t signatureOf(const ShortcutFrame& f) {
    if (f.entries.empty()) return 0;
    std::uint64_t h = mix(0xcbf29ce484222325ull, f.top);
    for (const Entry& e : f.entries) {
        h = mix(h, e.element);
        h = mix(h, e.layer);
        h = mix(h, e.hintOnly ? 1u : 0u);
        h = mix(h, e.taken);
        h = mix(h, e.data->revision);
    }
    return h;
}

struct Fire {
    std::uint64_t element = 0;
    int times = 0;
};

} // namespace

void born(ScriptObject& shortcut) { shortcutState().live[shortcut.objectId()] = &shortcut; }

void died(std::uint64_t element) {
    ShortcutState& s = shortcutState();
    s.live.erase(element);
    const auto drop = [&](ShortcutFrame& f) { std::erase_if(f.entries, [&](const Entry& e) { return e.element == element; }); };
    drop(s.now);
    drop(s.last);
    s.addedTo.erase(element);
}

void add(std::uint64_t element, const std::shared_ptr<const Data>& data, bool hintOnly,
         std::span<const std::uint64_t> path) {
    ShortcutFrame& f = frameNow();
    ShortcutState& s = shortcutState();
    std::uint64_t& stamp = s.addedTo.try_emplace(element, 0).first->second;
    if (stamp == s.nowStamp) return; // one element in two places: the first stays
    stamp = s.nowStamp;
    Entry& e = f.entries.emplace_back();
    e.element = element;
    e.data = data;
    e.chords = data->chords;
    e.keys = data->keys;
    e.hint = data->hint;
    e.keyLabel = data->keyLabel;
    e.description = data->description;
    e.priority = data->priority;
    e.scope = data->scope;
    e.hintOnly = hintOnly;
    e.layer = key_layers::current();
    e.taken = 0;
    if (!s.sparePaths.empty()) {
        e.path = std::move(s.sparePaths.back());
        s.sparePaths.pop_back();
    }
    e.path.assign(path.begin(), path.end());
}

void beginFrame(std::span<const std::uint64_t> focusPath) {
    // The wheel's notches are counted from frame to frame, also while no Shortcut asks (touch::wheelNotches).
    static_cast<void>(touch::wheelNotches(0));
    ShortcutState& s = shortcutState();
    if (s.held.element != 0 && !ImGui::IsKeyDown(static_cast<ImGuiKey>(s.held.chord & ~ImGuiMod_Mask_))) s.held = {};
    const ShortcutFrame& last = s.last;
    // What was on screen when the keys went down: the frame before's list, of this context.
    if (last.entries.empty() || last.context != contextKey() || last.frame != ImGui::GetFrameCount() - 1) return;
    const key_layers::Layer top = last.top;

    std::vector<ShortcutInput>& asked = s.asked;
    asked.clear();
    std::vector<Fire> fires;
    for (const Entry& e : last.entries) {
        if (!mayFire(e, top)) continue;
        for (const ShortcutInput& input : e.chords) {
            if (std::ranges::any_of(asked, [&](const ShortcutInput& a) { return sameInput(a, input); })) continue;
            asked.push_back(input);
            const Presses presses = pressesOf(input);
            if (presses.times == 0) continue;
            // The winner: in the top layer before app scope, then nearer the focus, then first in tree order.
            const Entry* winner = nullptr;
            std::pair<int, std::size_t> best{-1, 0};
            for (const Entry& c : last.entries) {
                if (!mayFire(c, top) || !hasInput(c, input)) continue;
                const std::pair<int, std::size_t> rank{c.layer == top ? 1 : 0, focusDepth(c.path, focusPath)};
                if (rank > best) {
                    best = rank;
                    winner = &c;
                }
            }
            if (winner == nullptr) continue;
            // A held key goes on for the Shortcut that took its press, not for one that has the chord meanwhile.
            if (presses.repeat) {
                if (!winner->data->repeats || s.held.element != winner->element || s.held.chord != input.chord)
                    continue;
            } else if (input.wheel == 0) {
                s.held = {winner->element, input.chord};
            }
            if (input.wheel == 0 && input.chord == ImGuiKey_AppBack) static_cast<void>(back::take());
            fires.push_back({winner->element, presses.times});
        }
    }

    // Last: a handler may change anything, these lists included (an element it drops dies: died()).
    for (const Fire& f : fires) {
        for (int i = 0; i < f.times; ++i) {
            const auto it = s.live.find(f.element);
            if (it == s.live.end()) break;
            it->second->emit("onActivated");
        }
    }
}

void finishFrame() {
    ShortcutState& s = shortcutState();
    ShortcutFrame& now = frameNow();
    now.top = key_layers::top();
    now.topCloses = topPopupCloses();
    const int frame = ImGui::GetFrameCount();
    // Swapped, not moved: the next frame's list reuses the memory of the one before, which frameNow() empties then.
    std::swap(s.last, now);
    now.context = 0;
    now.frame = -1;

    // The routes of the chords that may fire on the next frame: ImGui grants one from the frame after it was asked
    // for, and a layer that showed on this frame (a dialog) asked for none yet.
    const key_layers::Layer top = s.last.top;
    for (const Entry& e : s.last.entries) {
        if (!mayFire(e, top)) continue;
        for (const ShortcutInput& input : e.chords)
            if (input.wheel == 0 && !leftToNav(e, input, s.last))
                ImGui::SetShortcutRouting(input.chord, ImGuiInputFlags_RouteGlobal, focus_keys::shortcutOwner());
    }

    // Which of them something else gets instead. While a mouse button is held, as before the press: it hides the focus
    // ring, and what shows the list must not move the hint pressed away from under the mouse.
    const bool held = ImGui::IsAnyMouseDown();
    for (Entry& e : s.last.entries) {
        const auto before = held ? std::ranges::find(now.entries, e.element, &Entry::element) : now.entries.end();
        e.taken = before != now.entries.end() ? before->taken : takenChords(e, s.last);
    }

    // The watches not asked about for a while.
    std::erase_if(s.watches, [&](const LayerWatch& w) {
        return w.context != s.last.context || w.asked < 0 || frame - w.asked > watchFrames || w.asked > frame;
    });
    watchedCount = s.watches.size();

    // Another context (the next window's, a test's next harness) starts from none: its first frame doesn't take the
    // list of the one before for its own, which changed.
    if (s.signatureContext != s.last.context) {
        s.signatureContext = s.last.context;
        s.signature = 0;
    }
    if (const std::uint64_t signature = signatureOf(s.last); signature != s.signature) {
        s.signature = signature;
        requestFrame(); // what shows the list (KeyHints) shows this one
    }
}

std::vector<const Entry*> active() {
    const ShortcutFrame& f = shortcutState().last;
    std::vector<const Entry*> out;
    if (f.context != contextKey()) return out;
    for (const Entry& e : f.entries)
        if ((e.layer == f.top || e.scope == Scope::App) && !allTaken(e)) out.push_back(&e);
    return out;
}

std::optional<std::vector<const Entry*>> ofLayerOf(std::uint64_t element) {
    ShortcutState& s = shortcutState();
    const int frame = ImGui::GetCurrentContext() != nullptr ? ImGui::GetFrameCount() : 0;
    auto it = std::ranges::find_if(s.watches, [&](const LayerWatch& w) { return w.element == element; });
    if (it == s.watches.end() || it->context != contextKey()) {
        if (it == s.watches.end()) it = s.watches.insert(s.watches.end(), LayerWatch{.element = element});
        *it = LayerWatch{.element = element, .context = contextKey(), .asked = frame};
        watchedCount = s.watches.size();
        requestFrame(); // where it renders
        return std::nullopt;
    }
    it->asked = frame;
    if (it->seen < 0) {
        requestFrame();
        return std::nullopt;
    }
    std::vector<const Entry*> out;
    if (s.last.context != contextKey()) return out;
    for (const Entry& e : s.last.entries)
        if (e.layer == it->layer && !allTaken(e)) out.push_back(&e);
    return out;
}

bool activate(std::uint64_t element) {
    ShortcutState& s = shortcutState();
    const auto it = s.live.find(element);
    if (it == s.live.end()) return false;
    it->second->emit("onActivated");
    return true;
}

ScriptObject* find(std::uint64_t element) {
    const ShortcutState& s = shortcutState();
    const auto it = s.live.find(element);
    return it == s.live.end() ? nullptr : it->second;
}

void noteRendered(std::uint64_t element) {
    for (LayerWatch& w : shortcutState().watches) {
        if (w.element != element || w.context != contextKey()) continue;
        w.layer = key_layers::current();
        w.seen = ImGui::GetFrameCount();
        return;
    }
}

} // namespace imlui::shortcuts
