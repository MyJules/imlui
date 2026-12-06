// Dialog: the Material 3 basic dialog (a modal popup), as a typed element.
//
// Its `actions` (a list of elements, v9's DialogActions) are a row at its bottom, laid out here: the skin's gap below
// the content (Skin::dialogActionsChrome: Material 24dp, Fluent DIALOG_GAP), the skin's spacing between them, at the
// end of the dialog's width or at its start (`actionsPosition`). The content's width is known only once it rendered
// (the dialog fits its content), so the row is placed after it, in the same frame: it ends at the right edge of what
// the content reached, or of the shrink-to-fit box (the minimum width, the title, the widest claim), whichever is
// further. The row also claims its width (layout::claimWidth), so the dialog is at least as wide as its actions and
// a fill in the content is that wide from the next frame on. Children that fill (`Spacer { fill = true }`,
// `fillWidth = true`) share what the others leave of that width, as in a Row: a fill splits a start group from an end
// group.
export module imlui.ui.elements.dialog;

import std;

import imgui;
import lua;
import imlui.lua.errors;
import imlui.lua.node;
import imlui.widgets;
import imlui.skin;
import imlui.runtime.frame_request;
import imlui.runtime.layout_box;
import imlui.types.element;
import imlui.types.frame;
import imlui.types.lua_convert;
import imlui.types.type_builder;
import imlui.ui.elements.stack_props;
import imlui.ui.enum_names;

export namespace imlui {

/// The Material basic dialog: modal and centered over a scrim; it stacks its children. Non-visual.
///
/// Props:   open = false, title = "", icon = "", align = "start" ("center", "end"; the children's, StackAlign),
///          actionsPosition = "end" ("start")
/// Raw:     actions (a list of elements: the action buttons, a row at the bottom),
///          width (unset: 280-560dp, fitting the content; a fill inside is the minimum or the title's width),
///          spacing, cull
/// Signals: onClosed(self)
/// Two-way: open
///
/// While it shows, rectOf finds it: its popup window (not laid out, so it has no rect while closed).
///
/// Escape or Back (or anything else that closes the popup) writes open = false, then emits onClosed. A skin may play
/// an exit after that (Fluent's fade and scale): the dialog is still drawn, inert, until it ends.
///
/// ImGui shows one popup per level, so of sibling dialogs (at the same popup level) open at the same time, one is
/// shown: a dialog whose `open` turns true while another is up waits, and opens the frame after that one closes.
/// A dialog opened from inside another (one of its children) is a level up and shows over it.
class Dialog final : public Element, public StackAlign {
public:
    /// Where the actions sit when none of them fills (v9's DialogActions `position`).
    enum class ActionsPosition { Start, End };
    static void declare(TypeBuilder<Dialog>& type);

    void render(Frame& frame) override;

    [[nodiscard]] bool open() const;
    void setOpen(bool open);
    [[nodiscard]] const std::string& title() const;
    void setTitle(std::string title);
    /// Hero icon above the title ("" for none).
    [[nodiscard]] const std::string& icon() const;
    void setIcon(std::string icon);
    [[nodiscard]] ActionsPosition actionsPosition() const;
    void setActionsPosition(ActionsPosition position);

    /// An action as the row's plan sees it before rendering.
    struct ActionSlot {
        bool fills; ///< takes a share of the free width
        bool known; ///< its size is known (intrinsic or last frame's)
        float w;    ///< its expected width (0 for a fill)
        float h;    ///< its expected height
    };

private:
    /// The `actions` row under the content, which began at screen x `left`.
    void renderActions(Frame& frame, float left);
    void layoutActions(Frame& frame, const luaui::Node& actions, float left);

    bool m_open = false;
    std::string m_title;
    std::string m_icon;
    ActionsPosition m_actionsPosition = ActionsPosition::End;
    /// The actions row's plan, kept from frame to frame so that a render allocates nothing. Taken while in use (moved
    /// out and back), like Row's.
    std::vector<ActionSlot> m_actionSlots;
    /// Open but waiting for a sibling dialog to close (see above).
    bool m_waiting = false;
    /// The popup's window name (md::scopedWindowName: the title, and an ID from the element's scope), made again
    /// only when the title or the scope (m_nameScope, the ID it hashes) changed: a dialog renders, closed too, on
    /// every frame, and formatting the name allocates.
    std::string m_name;
    std::string m_nameTitle;
    ImGuiID m_nameScope = 0;
};

} // namespace imlui

template <>
struct imlui::EnumNames<imlui::Dialog::ActionsPosition> {
    static constexpr std::string_view name = "DialogActionsPosition";
    static constexpr std::string_view doc = "Where a Dialog's actions sit when none of them fills.";
    static constexpr std::pair<imlui::Dialog::ActionsPosition, std::string_view> values[] = {
        {imlui::Dialog::ActionsPosition::Start, "start"},
        {imlui::Dialog::ActionsPosition::End, "end"},
    };
};

module :private;

namespace imlui {

void Dialog::declare(TypeBuilder<Dialog>& type) {
    type.doc("A Material basic dialog: modal, centered over a scrim, with `extraLarge` corners and a `headlineSmall` "
             "title; Escape or Back closes it. It stacks its children. Non-visual.\n"
             "Raw `width`: a fixed width; unset, 280-560dp fitting the content. A dialog opened from another's content "
             "shows above it; of sibling dialogs one shows at a time (the others wait, still `open`).")
        .property("open", &Dialog::open, &Dialog::setOpen)
        .doc("Two-way. Shows the dialog (`false` by default). Closing it (Escape, Back) writes `false`.")
        .property("title", &Dialog::title, &Dialog::setTitle)
        .doc("The headline; `\"\"` for none.")
        .property("icon", &Dialog::icon, &Dialog::setIcon)
        .doc("A Material icon name shown above the title, which is then centered; `\"\"` for none.")
        .property("actionsPosition", &Dialog::actionsPosition, &Dialog::setActionsPosition)
        .doc("Where the `actions` sit when none of them fills: `\"end\"` (default) or `\"start\"`.")
        .signal<>("onClosed")
        .doc("Called when the dialog closes (after `open = false` is written back).")
        .nonVisual();
    type.rawProperty("actions", "Element[]")
        .doc("The action buttons, a list of elements: a row at the bottom, below the content (Material: 24dp below, "
             "8dp apart; Fluent: 8dp and 8dp), at the end of the dialog's width (`actionsPosition`). Children that "
             "fill (`Spacer { fill = true }`, `fillWidth = true`) share the width the others leave.");
    stackProps(type);
}

namespace {

/// Whether a modal popup other than `id` (another Dialog) is shown at the popup level a popup begun now would
/// open at. ImGui keeps one popup per level: OpenPopup() there would close it, and its next OpenPopup() ours.
/// A popup that wasn't shown last frame nor this one (its Dialog left the tree while open) doesn't count.
bool otherModalAtThisLevel(ImGuiID id) {
    const ImGuiContext& g = *ImGui::GetCurrentContext();
    const int level = g.BeginPopupStack.Size;
    if (level >= g.OpenPopupStack.Size) return false;
    const ImGuiPopupData& open = g.OpenPopupStack[level];
    const ImGuiWindow* w = open.Window;
    return open.PopupId != id && w && (w->Flags & ImGuiWindowFlags_Modal) != 0 && (w->Active || w->WasActive);
}

} // namespace

void Dialog::render(Frame& frame) {
    bool open = m_open;
    if (const ImGuiID scope = ImGui::GetID("dlg"); m_name.empty() || scope != m_nameScope || m_title != m_nameTitle) {
        m_name = md::scopedWindowName(m_title, "dlg"); // its ID part is this same GetID("dlg")
        m_nameScope = scope;
        m_nameTitle = m_title;
    }
    const std::string& title = m_name;
    if (!open) {
        m_waiting = false;
    } else if (!ImGui::IsPopupOpen(title.c_str())) {
        if (otherModalAtThisLevel(ImGui::GetID(title.c_str()))) {
            m_waiting = true;
            return;
        }
        if (m_waiting) {
            // The other dialog closed this frame, maybe on an Escape press this one would see too: open on the next.
            m_waiting = false;
            requestFrame();
            return;
        }
    }
    if (skin().beginDialog(title.c_str(), &open, frame.size("width"), m_icon)) {
        // Where it shows (its popup window), for rectOf: not laid out, but on screen.
        if (const ImGuiWindow* window = ImGui::GetCurrentWindow(); !window->Hidden)
            frame.recordRect(window->Pos, window->Size);
        const float left = ImGui::GetCursorScreenPos().x;
        frame.renderStack(); // in the dialog's shrink-to-fit box (Skin::beginDialog)
        renderActions(frame, left);
        skin().endDialog();
    }
    if (open != m_open) {
        m_open = open;
        notify("open");
        if (!open) emit("onClosed");
    }
}

void Dialog::renderActions(Frame& frame, float left) {
    const luaui::Node& node = frame.node();
    lua::State* state = node.state();
    const int top = lua::gettop(state);
    if (node.push("actions") == lua::Type::Table) {
        const luaui::Node actions{state, -1};
        if (const std::string type = actions.type(); !type.empty())
            luaui::reportError("Dialog.actions: a list of elements expected (`actions = { Button { ... } }`), got a " +
                               type);
        else
            layoutActions(frame, actions, left);
    }
    lua::settop(state, top);
}

void Dialog::layoutActions(Frame& frame, const luaui::Node& actions, float left) {
    const Skin::DialogActionsChrome chrome = skin().dialogActionsChrome();
    const ImGuiWindow& window = *ImGui::GetCurrentWindow();
    // The content's right edge: what it reached, or the shrink-to-fit box's (the minimum width, the title, the widest
    // claim), whichever is further. The row ends there unless it is wider.
    const float contentRight = std::max(layout::boxRight(), window.DC.CursorMaxPos.x);
    const float avail = std::max(0.0f, contentRight - left);
    // Below the content, the skin's gap apart; at the top of an empty dialog.
    const bool content = window.DC.CursorMaxPos.y > window.DC.CursorStartPos.y;
    const float y = content ? window.DC.CursorMaxPos.y + chrome.gap : ImGui::GetCursorScreenPos().y;

    // Pass 1: which actions fill, how wide and tall the others are (their intrinsic sizes, else last frame's).
    std::vector<ActionSlot> slots = std::move(m_actionSlots);
    slots.clear();
    int fills = 0;
    float fixedW = 0.0f, rowH = 0.0f;
    bool unknown = false; // a child's first frame
    frame.forEachChild(actions, [&](Frame::Child& c) {
        if (!c.isVisual()) return;
        ActionSlot slot{c.fillsWidth(), false, 0.0f, 0.0f};
        if (slot.fills) {
            ++fills;
        } else {
            slot.known = c.expectedSize(avail).has_value();
            slot.w = c.expectedWidth(avail);
            if (slot.known) slot.h = c.expectedHeight(avail);
            fixedW += slot.w;
            rowH = std::max(rowH, slot.h);
            unknown = unknown || !slot.known;
        }
        slots.push_back(slot);
    });
    if (slots.empty()) {
        frame.forEachChild(actions, [](Frame::Child& c) { c.render(); }); // non-visual only: rendered in place
        m_actionSlots = std::move(slots);
        return;
    }
    const float spacing = chrome.spacing;
    const float rowW = fixedW + spacing * static_cast<float>(slots.size() - 1);
    // The dialog is at least as wide as its actions: a fill in the content is that wide from the next frame on (a
    // claim counts from the cursor).
    ImGui::SetCursorScreenPos({left, y});
    layout::claimWidth(rowW);
    const float right = std::max(contentRight, left + rowW);
    const float share = fills > 0 ? std::max(0.0f, right - left - rowW) / static_cast<float>(fills) : 0.0f;
    const bool atEnd = fills == 0 && m_actionsPosition == ActionsPosition::End;
    // A width the placement depends on is unknown (a child's first frame): render unseen, placed on the next frame.
    // An unknown height only offsets the centering for a frame.
    const bool unseen = unknown && (fills > 0 || atEnd);
    if (unknown && !unseen) frame.requestFrame();

    // Pass 2: place and render, each centered against the tallest on a whole pixel. A fill renders in a box of its
    // share; any other action is placed by its width, in a box that ends at the row's end.
    float x = atEnd ? right - rowW : left;
    float maxH = 0.0f;
    std::size_t i = 0;
    frame.forEachChild(actions, [&](Frame::Child& c) {
        if (!c.isVisual()) {
            c.render();
            return;
        }
        if (i >= slots.size()) return; // the actions changed between the passes (a binding with side effects)
        const ActionSlot& slot = slots[i];
        if (i > 0) x += spacing;
        const float top = slot.known ? y + std::floor(std::max(0.0f, (rowH - slot.h) * 0.5f)) : y;
        ImGui::SetCursorScreenPos({x, top});
        layout::Box box = layout::boxTo(slot.fills ? x + share : std::max(x, right));
        box.placedBySize = !slot.fills;
        bool rendered = false;
        {
            const layout::BoxScope scope{box};
            rendered = unseen ? c.renderUnseen() : c.render();
        }
        // Not rendered (an unknown type, past maxDepth): no item was submitted, and an empty one ends the cursor move.
        if (!rendered) ImGui::Dummy({0.0f, 0.0f});
        const ImVec2 size = rendered ? ImGui::GetItemRectSize() : ImVec2{0.0f, 0.0f};
        maxH = std::max(maxH, size.y);
        x += slot.fills ? std::max(share, size.x) : size.x;
        ++i;
    });
    // The row's extent, from the content's left edge.
    ImGui::SetCursorScreenPos({left, y});
    ImGui::Dummy({std::max(1.0f, x - left), std::max(1.0f, maxH)});
    m_actionSlots = std::move(slots);
}

bool Dialog::open() const { return m_open; }
void Dialog::setOpen(bool open) { m_open = open; }
const std::string& Dialog::title() const { return m_title; }
void Dialog::setTitle(std::string title) { m_title = std::move(title); }
const std::string& Dialog::icon() const { return m_icon; }
void Dialog::setIcon(std::string icon) { m_icon = std::move(icon); }
Dialog::ActionsPosition Dialog::actionsPosition() const { return m_actionsPosition; }
void Dialog::setActionsPosition(ActionsPosition position) { m_actionsPosition = position; }

} // namespace imlui
