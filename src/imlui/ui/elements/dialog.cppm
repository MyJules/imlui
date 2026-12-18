// Dialog: the Material 3 basic dialog (a modal popup), as a typed element.
//
// Its `actions` (a list of elements, v9's DialogActions) are a row at its bottom, laid out here: the skin's gap below
// the content (Skin::dialogActionsChrome: Material 24dp, Fluent DIALOG_GAP), the skin's spacing between them, at the
// end of the dialog's width or at its start (`actionsPosition`). The content's width is known only once it rendered
// (the dialog fits its content), so the row is placed after it, in the same frame: it ends at the right edge of what
// the content reached, or of the shrink-to-fit box (the minimum width, the title, the widest claim), whichever is
// further. The row also claims its width (layout::claimWidth), so the dialog is at least as wide as its actions and
// a fill in the content is that wide from the next frame on. Children that fill (`Spacer { width = "fill" }`,
// `width = "fill"`) share what the others leave of that width, as in a Row: a fill splits a start group from an end
// group.
//
// Content taller than the dialog may be (widgets::modalMaxHeight(): 90% of the work area, the safe area above the
// on-screen keyboard) scrolls between the title and the actions, which stay where they are, as Material 3's and Fluent
// 2's dialogs do. While it fits, it renders in the dialog's own window as before, and the dialog fits it exactly. Once
// it doesn't (measured on a frame: the content, the title above it and the actions below it), it renders from the next
// frame on in a child window between them, as tall as the room they leave; it goes back once its content fits again.
// The child window spans the dialog's whole width (the content keeps its padding inside it), so the scrollbar or the
// overlay thumb is at the dialog's edge, and the dialog is still as wide as the content. A skin that draws a border at
// the edges keeps the region inside it (DialogActionsChrome::border: the terminal's box keeps its right side). Its
// items keep the IDs they had in the dialog's window (the child pushes the dialog window's ID scope), so a field being
// edited goes on when the content starts to scroll (the keyboard came up and took the room). It scrolls as a ScrollView
// does (imlui.ui.scroll_region: a touch drag, a fling, the overscroll the skin draws, the wheel), shows the app's
// `scrollbars` (the ApplicationWindow's: bars, or an overlay thumb on a phone), and the skin's dividers
// (Skin::DialogActionsChrome: Material's outlineVariant lines, none in Fluent) between the content and the title
// while it is scrolled down, and the actions while there is more below.
export module imlui.ui.elements.dialog;

import std;

import imgui;
import lua;
import imlui.lua.errors;
import imlui.lua.node;
import imlui.widgets;
import imlui.skin;
import imlui.controls;
import imlui.runtime.draw_transform;
import imlui.runtime.frame_request;
import imlui.runtime.layout_box;
import imlui.runtime.owned_windows;
import imlui.types.element;
import imlui.types.frame;
import imlui.types.lua_convert;
import imlui.types.type_builder;
import imlui.ui.elements.stack_props;
import imlui.ui.enum_names;
import imlui.ui.scroll_indicator;
import imlui.ui.scroll_region;
import imlui.theme.icons;

export namespace imlui {

/// The Material basic dialog: modal and centered over a scrim; it stacks its children. Non-visual.
///
/// Props:   open = false, title = "", icon = "", align = "start" ("center", "end"; the children's, StackAlign),
///          actionsPosition = "end" ("start")
/// Raw:     actions (a list of elements: the action buttons, a row at the bottom),
///          width (unset: 280-560dp, fitting the content; a fill inside is the minimum or the title's width),
///          spacing, cull
/// Two-way: open (as BottomSheet's: a plain value, a bind(...), or a function binding the dialog hides under until it
///          returned false and then true again; onOpenChanged(self, false) on a close, under a function binding too)
///
/// While it shows, rectOf finds it: its popup window (not laid out, so it has no rect while closed).
///
/// Content taller than the dialog may be (90% of the work area) scrolls between the title and the actions (see the
/// top of this file).
///
/// Escape or Back (or anything else that closes the popup) writes open = false (onOpenChanged). A skin may play
/// an exit after that (Fluent's fade and scale): the dialog is still drawn, inert, until it ends. A function binding
/// owns `open`: the close is remembered here instead, and the dialog stays closed until the function returns false.
///
/// ImGui shows one popup per level, so of sibling dialogs (at the same popup level) open at the same time, one is
/// shown: a dialog whose `open` turns true while another is up waits, and opens the frame after that one closes.
/// A dialog opened from inside another (one of its children) is a level up and shows over it.
///
/// Internal (the DSL's own dialogs among ui.__overlays, rendered after the tree): `__overApp = true` shows the dialog
/// over every popup the app has open, a Dialog too, as if it were opened from the top one.
class Dialog final : public Element, public StackAlign {
public:
    /// Where the actions sit when none of them fills (v9's DialogActions `position`).
    enum class ActionsPosition { Start, End };
    static void declare(TypeBuilder<Dialog>& type);

    void render(Frame& frame) override;

    [[nodiscard]] bool open() const;
    void setOpen(bool open);
    /// True while the dialog is open: `open`, and not closed under a function binding that still returns true.
    [[nodiscard]] bool shown() const;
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
    /// The content in its scrolling region, `height` tall, from the cursor (at screen x `left`). Returns how tall the
    /// content is.
    float renderScrolling(Frame& frame, float left, float height);
    void layoutActions(Frame& frame, const luaui::Node& actions, float left);

    bool m_open = false;
    /// Closed by the user while `open` is a function binding that returned true: closed until it returns false.
    bool m_closedUnderBinding = false;
    std::string m_title;
    std::string m_icon;
    ActionsPosition m_actionsPosition = ActionsPosition::End;
    /// The actions row's plan, kept from frame to frame so that a render allocates nothing. Taken while in use (moved
    /// out and back), like Row's.
    std::vector<ActionSlot> m_actionSlots;
    /// Open but waiting for a sibling dialog to close (see above).
    bool m_waiting = false;
    /// The content didn't fit on the last frame: it scrolls between the title and the actions (renderScrolling()).
    bool m_scrolls = false;
    /// It began to scroll on the last frame: its region starts at the top.
    bool m_scrollsFromTop = false;
    /// The scrolling region's child window's ImGuiWindow::ID and scroll on the last frame.
    ImGuiID m_contentWindow = 0;
    ImVec2 m_contentScroll{0.0f, 0.0f};
    int m_scrollFrame = -1; ///< the ImGui frame the region last tracked its scroll on
    /// The content's width on the last frame, and the actions row's height under it (from the content's bottom, the
    /// gap included), pixels.
    float m_contentWidth = 0.0f;
    float m_actionsHeight = 0.0f;
    /// The popup's window name (widgets::scopedWindowName: the title, and an ID from the element's scope), made again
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
    type.doc("A modal dialog, centered over a scrim, with a title; Escape or Back closes it. It stacks its children. "
             "Non-visual.\n"
             "Raw `width`: a fixed width; unset, 280-560dp fitting the content. A dialog opened from another's "
             "content shows above it; of sibling dialogs one shows at a time (the others wait, still `open`).")
        .property("open", &Dialog::open, &Dialog::setOpen)
        .doc("Two-way. Shows the dialog (`false` by default). Closing it (Escape, Back) writes `false` back to a plain "
             "value or a `bind(...)`. A function binding owns the value: closing hides the dialog until the function "
             "has returned `false` and then `true` again. Either way a close emits `onOpenChanged(self, false)`.")
        .property("title", &Dialog::title, &Dialog::setTitle)
        .doc("The headline; `\"\"` for none.")
        .property("icon", &Dialog::icon, &Dialog::setIcon)
        .doc("The name of an icon shown with the title (Material: above it, the title centered); `\"\"` for none.")
        .property("actionsPosition", &Dialog::actionsPosition, &Dialog::setActionsPosition)
        .doc("Where the `actions` sit when none of them fills: `\"end\"` (default) or `\"start\"`.")
        .nonVisual();
    type.rawProperty("actions", "Element[]")
        .doc("The action buttons, a list of elements: a row at the bottom, below the content (Material: 24dp below, "
             "8dp apart; Fluent: 8dp and 8dp), at the end of the dialog's width (`actionsPosition`). Children that "
             "fill (`Spacer { width = \"fill\" }`, `width = \"fill\"`) share the width the others leave.");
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

/// Inside the popups begun on this frame, the one on top innermost: a popup opened now is a level above them. Their
/// windows are begun once more, which adds nothing to them. The IDs stay the current scope's.
class OverOpenPopups {
public:
    OverOpenPopups() {
        const ImGuiContext& g = *ImGui::GetCurrentContext();
        const ImGuiID scope = imgui::currentIdSeed();
        for (int level = g.BeginPopupStack.Size; level < g.OpenPopupStack.Size; ++level) {
            const ImGuiWindow* window = g.OpenPopupStack[level].Window;
            if (!window || window->LastFrameActive != g.FrameCount) break;
            ImGui::Begin(window->Name, nullptr, window->Flags);
            ++m_entered;
        }
        ImGui::PushOverrideID(scope);
    }
    ~OverOpenPopups() {
        if (std::uncaught_exceptions() > m_exceptions) return; // the render pass's recovery ends every window
        ImGui::PopID();
        for (; m_entered > 0; --m_entered)
            ImGui::EndPopup();
    }
    OverOpenPopups(const OverOpenPopups&) = delete;
    OverOpenPopups& operator=(const OverOpenPopups&) = delete;
    OverOpenPopups(OverOpenPopups&&) = delete;
    OverOpenPopups& operator=(OverOpenPopups&&) = delete;

private:
    int m_entered = 0;
    int m_exceptions = std::uncaught_exceptions();
};

} // namespace

void Dialog::render(Frame& frame) {
    bool open = shown();
    // Before the popups are entered: the dialog's IDs are the same over any of them, and over none.
    std::optional<OverOpenPopups> over;
    if (frame.node().has("__overApp")) over.emplace();
    if (const ImGuiID scope = ImGui::GetID("dlg"); m_name.empty() || scope != m_nameScope || m_title != m_nameTitle) {
        m_name = widgets::scopedWindowName(m_title, "dlg"); // its ID part is this same GetID("dlg")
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
    if (skin().beginDialog(title.c_str(), &open, frame.size("width"), appIcon(m_icon))) {
        // Where it shows (its popup window), for rectOf: not laid out, but on screen.
        ImGuiWindow* window = ImGui::GetCurrentWindow();
        if (!window->Hidden) frame.recordRect(window->Pos, window->Size);
        const ImVec2 start = ImGui::GetCursorScreenPos(); // below the title
        const float left = start.x;
        // The room for the content: the dialog's tallest, less its padding, the title above and the actions below.
        const auto room = [&] {
            return window->DC.CursorStartPos.y + widgets::modalMaxHeight() - 2.0f * window->WindowPadding.y - start.y -
                   m_actionsHeight;
        };
        float contentHeight = 0.0f;
        if (m_scrolls) {
            contentHeight = renderScrolling(frame, left, std::max(std::floor(room()), frame.dp(48.0f)));
        } else {
            frame.renderStack(); // in the dialog's shrink-to-fit box (Skin::beginDialog)
            contentHeight = window->DC.CursorMaxPos.y - start.y;
            m_contentWidth = window->DC.CursorMaxPos.x - left;
        }
        const float contentBottom = window->DC.CursorMaxPos.y;
        renderActions(frame, left);
        m_actionsHeight = std::max(0.0f, window->DC.CursorMaxPos.y - contentBottom);
        // Scrolls from the next frame on while the content doesn't fit, renders in the dialog again once it does.
        if (const bool scrolls = contentHeight > room() + 0.5f; scrolls != m_scrolls) {
            m_scrolls = scrolls;
            m_scrollsFromTop = scrolls;
            frame.requestFrame();
        }
        skin().endDialog();
    } else {
        m_scrolls = false; // closed: it opens fitting its content, and scrolls again if it still doesn't fit
    }
    if (open || !shown()) return; // the widget only ever closes the dialog

    // A function binding owns `open` and returns its own value at every sync, so the close is remembered locally
    // instead: `open` keeps the binding's value, and setOpen(false) ends the hiding (as BottomSheet).
    const luaui::Node& node = frame.node();
    const bool function = node.pushRaw("open") == lua::Type::Function;
    lua::pop(node.state());
    if (function) {
        m_closedUnderBinding = true;
        emit("onOpenChanged", false); // nothing is written, but the close is told as a write's would be
    } else {
        m_open = false;
        notify("open"); // a plain value is replaced, a bind() writes through, onOpenChanged(false)
    }
}

float Dialog::renderScrolling(Frame& frame, float left, float height) {
    ImGuiWindow* dialog = ImGui::GetCurrentWindow();
    const float pad = dialog->WindowPadding.x;
    const Skin::DialogActionsChrome chrome = skin().dialogActionsChrome();
    // Inside a border the skin draws at the dialog's edges (the terminal's box), the rest of the padding inside it.
    const float border = std::clamp(chrome.border, 0.0f, pad);
    const ImVec2 top = ImGui::GetCursorScreenPos();
    const ImVec2 reachedBefore = dialog->DC.CursorMaxPos;
    // As wide as the content was (a gutter more for ImGui's scrollbar), at least the dialog's fill width (the minimum,
    // the title, the widest claim), at most its maximum: the dialog stays as wide as in its own window.
    const float fillRight = layout::boxRight(), wrapRight = layout::boxWrapRight();
    const bool bars = scrollbarFlags(std::nullopt) == ImGuiWindowFlags_None;
    const float gutter = bars ? ImGui::GetStyle().ScrollbarSize : 0.0f;
    const float width = std::max(fillRight - left, std::min(m_contentWidth + gutter, wrapRight - left));
    // Its items keep the IDs they had in the dialog's window.
    const ImGuiID scope = dialog->IDStack.back();

    const int frameNo = ImGui::GetFrameCount();
    const bool track = frameNo != m_scrollFrame;
    const ImGuiID view = ImGui::GetID("##content"); // its touch ID: what BeginChild names the window
    if (m_scrollsFromTop) {
        ImGui::SetNextWindowScroll({0.0f, 0.0f});
        m_scrollsFromTop = false;
    } else if (track) {
        scroll_region::applyTouch(view, m_contentWindow, m_contentScroll);
    }
    // Across the dialog's whole width (inside the skin's border), its padding inside: the scrollbar (or the overlay
    // thumb) is at its edge.
    const float inner = pad - border;
    ImGui::SetCursorScreenPos({left - inner, top.y});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {inner, 0.0f});
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4{0.0f, 0.0f, 0.0f, 0.0f});
    const bool visible = ImGui::BeginChild("##content", {width + 2.0f * inner, height},
                                           ImGuiChildFlags_AlwaysUseWindowPadding, scrollbarFlags(std::nullopt));
    windows::note();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar();
    ImGuiWindow* window = ImGui::GetCurrentWindow();
    ImVec2 pulled{0.0f, 0.0f}; // how far a touch pulls it past its ends
    if (track) {
        m_scrollFrame = frameNo;
        m_contentWindow = window->ID;
        m_contentScroll = {ImGui::GetScrollX(), ImGui::GetScrollY()};
        const bool hovered =
            ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows | ImGuiHoveredFlags_AllowWhenBlockedByActiveItem);
        pulled = scroll_region::track(view, hovered, false, ImGui::GetScrollMaxY() > 0.0f);
    }
    float contentHeight = window->ContentSize.y; // last frame's, when it isn't rendered
    if (visible) {
        // Pulled past an end: what the content draws is stretched from that end, or shifted (the skin's overscroll).
        const Overscroll effect = skin().overscroll();
        const bool overscrolled = effect != Overscroll::None && (pulled.x != 0.0f || pulled.y != 0.0f);
        const draw::DrawMark mark = overscrolled ? draw::mark(0, true, nullptr) : draw::DrawMark{};
        {
            // The dialog's shrink-to-fit box, in the region (narrower by ImGui's scrollbar when it shows). Pushed in
            // the region's own ID scope, before the dialog's: a shrink-to-fit box keeps its widest claim under an ID of
            // the scope it is pushed in, and in the dialog's it would share the key of the dialog's own box (Skin::
            // beginDialog), which records the actions' claim. Each would then assume the other's claim, and the
            // content's claim differed from it on every frame: a stale layout, asking for frames until the layout
            // cache gave up.
            const float region = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
            layout::Box box;
            box.right = std::min(fillRight, region);
            box.wrapRight = region;
            box.shrinkToFit = true;
            const layout::BoxScope boxScope{box};
            ImGui::PushOverrideID(scope);
            frame.renderStack();
            ImGui::PopID();
        }
        contentHeight = window->DC.CursorMaxPos.y - window->DC.CursorStartPos.y;
        m_contentWidth = window->DC.CursorMaxPos.x - window->DC.CursorStartPos.x;
        if (overscrolled) draw::transform(mark, scroll_region::overscrollTransform(effect, pulled, window->InnerRect));
    }
    if (track) drawScrollIndicator(std::nullopt);
    const float scrollY = ImGui::GetScrollY(), scrollMaxY = ImGui::GetScrollMaxY();
    ImGui::EndChild();
    // It reaches into the padding on both sides; the dialog is as wide as the content.
    dialog->DC.CursorMaxPos.x = std::max(reachedBefore.x, left + width);

    // The skin's dividers: under the title while scrolled down, over the actions while there is more below.
    if (chrome.dividerSize > 0.0f) {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const float x0 = left - inner, x1 = left + width + inner, t = chrome.dividerSize;
        const ImU32 color = widgets::col(chrome.divider);
        if (scrollY >= 1.0f) dl->AddRectFilled({x0, top.y}, {x1, top.y + t}, color);
        if (scrollY <= scrollMaxY - 1.0f) dl->AddRectFilled({x0, top.y + height - t}, {x1, top.y + height}, color);
    }
    return contentHeight;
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
void Dialog::setOpen(bool open) {
    if (!open) m_closedUnderBinding = false;
    m_open = open;
}
bool Dialog::shown() const { return m_open && !m_closedUnderBinding; }
const std::string& Dialog::title() const { return m_title; }
void Dialog::setTitle(std::string title) { m_title = std::move(title); }
const std::string& Dialog::icon() const { return m_icon; }
void Dialog::setIcon(std::string icon) { m_icon = std::move(icon); }
Dialog::ActionsPosition Dialog::actionsPosition() const { return m_actionsPosition; }
void Dialog::setActionsPosition(ActionsPosition position) { m_actionsPosition = position; }

} // namespace imlui
