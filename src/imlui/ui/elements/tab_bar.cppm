// TabBar: Material 3 tabs over the content of the current Tab child, as a typed element.
export module imlui.ui.elements.tab_bar;

import std;

import imgui;
import imlui.controls;
import imlui.skin;
import imlui.types.element;
import imlui.types.frame;
import imlui.types.type_builder;
import imlui.types.ui_state;
import imlui.ui.enum_names;
import imlui.types.props;
import imlui.ui.elements.tab;
import imlui.theme.icons;

export namespace imlui {

/// Material tabs: the visible visual children are the tabs, and only the selected one renders (a Tab: its content).
/// Non-visual children (Timer, Dialog, ...) are not tabs: they render whichever tab is shown. The header's size is the
/// skin's (Skin::tabsSize).
///
/// Props:   currentIndex = 1 (1-based), variant = "primary" ("secondary")
/// Raw:     width; the `title` and `icon` of a child that isn't a Tab
/// Signals: onCurrentChanged(self, index)
/// Two-way: currentIndex
class TabBar final : public Element {
public:
    static void declare(TypeBuilder<TabBar>& type);

    void render(Frame& frame) override;
    /// The header (Skin::tabsSize, `width` or a fill of `maxWidth`), the 8dp gap and the current tab's content stacked
    /// below it. None while a visual child of that tab has no intrinsic size.
    [[nodiscard]] std::optional<ImVec2> intrinsicSize(const Frame& frame, float maxWidth) override;

    /// 1-based index of the shown tab among the visible ones.
    [[nodiscard]] int currentIndex() const;
    void setCurrentIndex(int index);
    [[nodiscard]] TabsVariant variant() const;
    void setVariant(TabsVariant variant);

    /// Its selected tab and the tabs' titles, once it laid them out (`keepUiState` over a hot reload).
    [[nodiscard]] std::optional<UiState> saveUiState() const override;
    /// Selects the tab it had, on its first render or measure, when its tabs have the same titles in the same order
    /// (else the state is dropped): `currentIndex` is written back, as a pick is (without onCurrentChanged).
    void restoreUiState(const UiState& state) override;

private:
    /// Applies what restoreUiState() gave, once: before the first render or measure.
    void applyRestore(const Frame& frame);

    /// Fills `tabs` with the headers of the visual children; returns the index of the current one among them.
    int collectTabs(const Frame& frame, std::vector<TabInfo>& tabs) const;

    int m_currentIndex = 1;
    TabsVariant m_variant = TabsVariant::Primary;
    /// The headers, kept from frame to frame: their strings are assigned in place, so a render allocates nothing
    /// while the titles fit. Taken while in use (moved out and back), like Row's plan.
    std::vector<TabInfo> m_tabs;
    std::unique_ptr<UiState> m_restore; ///< restoreUiState()'s, until applyRestore()
};

} // namespace imlui

module :private;

namespace imlui {

void TabBar::declare(TypeBuilder<TabBar>& type) {
    type.doc("Tabs: the visible children are the tabs (normally `Tab`s; another element gives its header through raw "
             "`title` and `icon`), and only the selected one renders: a `Tab` its content, with its own `enabled`, "
             "`tooltip` and `hovered`; another element as itself.\n"
             "Non-visual children (`Timer`, `Dialog`, ...) aren't tabs: they render whichever tab is shown. Natural "
             "size: fills the available width (raw `width`).");
    type.fillsWidth(); // an unset width fills
    type.property("currentIndex", &TabBar::currentIndex, &TabBar::setCurrentIndex)
        .doc("Two-way. The selected tab among the visible ones, 1-based (1). Out of range: the nearest tab.")
        .property("variant", &TabBar::variant, &TabBar::setVariant)
        .doc("`\"primary\"` (default) or `\"secondary\"`: Material's two kinds of tabs (primary: an icon stands over "
             "its label; secondary: the indicator is as wide as the tab).")
        .signal<int>("onCurrentChanged", {"index"})
        .doc("Called when the user picks a tab, with its 1-based index.");
}

int TabBar::collectTabs(const Frame& frame, std::vector<TabInfo>& tabs) const {
    // The tab headers: the visual children. Non-visual ones (Timer, Dialog, ...) are no tabs; they render in place
    // below, whichever tab is shown.
    std::size_t count = 0;
    frame.forEachChild([&](Frame::Child& c) {
        if (!c.isVisual()) return;
        if (count == tabs.size()) tabs.emplace_back();
        TabInfo& info = tabs[count++];
        if (const Tab* tab = c.as<Tab>()) {
            info.label = tab->title();
            info.icon = appIcon(tab->icon());
        } else { // another element used as a tab
            info.label = c.node().string("title", "Tab");
            info.icon = appIcon(c.node().string("icon", ""));
        }
    });
    tabs.resize(count);
    const int last = std::max(0, static_cast<int>(tabs.size()) - 1);
    return std::clamp(indexValue(m_currentIndex) - 1, 0, last); // indexValue: no overflow on INT_MIN
}

void TabBar::render(Frame& frame) {
    applyRestore(frame);
    std::vector<TabInfo> tabs = std::move(m_tabs);
    int cur = collectTabs(frame, tabs);
    if (skin().tabs("##tabs", tabs, &cur, m_variant == TabsVariant::Secondary, frame.size("width"))) {
        m_currentIndex = cur + 1;
        notify("currentIndex");
        emit("onCurrentChanged", m_currentIndex);
    }
    ImGui::Dummy({0, frame.dp(8)});
    int i = 0;
    frame.forEachChild([&](Frame::Child& c) {
        if (!c.isVisual()) {
            c.render();
            return;
        }
        // Through the renderer's wrapper, so the tab's own common props (`enabled`, `tooltip`, `hovered`) apply and
        // its size is recorded; a Tab renders its content stacked, another element renders as itself.
        if (i++ == cur) c.render();
    });
    m_tabs = std::move(tabs);
}

std::optional<ImVec2> TabBar::intrinsicSize(const Frame& frame, float maxWidth) {
    applyRestore(frame);
    std::vector<TabInfo> tabs = std::move(m_tabs);
    const int cur = collectTabs(frame, tabs);
    const ImVec2 header = skin().tabsSize(tabs, m_variant == TabsVariant::Secondary, frame.widthIn(maxWidth));
    m_tabs = std::move(tabs);
    // The current tab's size: none without a tab (no item below the gap), else its intrinsic size.
    std::optional<std::optional<ImVec2>> content;
    int i = 0;
    frame.forEachChild([&](Frame::Child& c) {
        if (c.isVisual() && i++ == cur) content = c.intrinsicSize(maxWidth);
    });
    // As render() lays it out: the header, the 8dp dummy and the tab, each on its own line (ImGui truncates the
    // cursor to a whole pixel after each, the item spacing below).
    const float spacing = ImGui::GetStyle().ItemSpacing.y;
    const float gapTop = std::trunc(header.y + spacing);
    if (!content) return ImVec2{header.x, gapTop + frame.dp(8)};
    if (!*content) return std::nullopt;
    const float top = std::trunc(gapTop + frame.dp(8) + spacing);
    return ImVec2{std::max(header.x, (*content)->x), top + (*content)->y};
}

int TabBar::currentIndex() const { return m_currentIndex; }
void TabBar::setCurrentIndex(int index) { m_currentIndex = index; }
TabsVariant TabBar::variant() const { return m_variant; }
void TabBar::setVariant(TabsVariant variant) { m_variant = variant; }

std::optional<UiState> TabBar::saveUiState() const {
    if (m_tabs.empty()) return std::nullopt; // never laid out, or no tabs
    UiState state;
    state.tab = m_currentIndex;
    for (const TabInfo& t : m_tabs)
        state.tabTitles.push_back(t.label);
    return state;
}

void TabBar::restoreUiState(const UiState& state) {
    if (state.tab) m_restore = std::make_unique<UiState>(state);
}

void TabBar::applyRestore(const Frame& frame) {
    if (!m_restore) return;
    const std::unique_ptr<UiState> restore = std::move(m_restore);
    std::vector<TabInfo> tabs = std::move(m_tabs);
    (void)collectTabs(frame, tabs);
    // Other tabs (added, removed, renamed, reordered): the index would select another page.
    const bool same = std::ranges::equal(tabs, restore->tabTitles,
                                         [](const TabInfo& t, const std::string& title) { return t.label == title; });
    m_tabs = std::move(tabs);
    if (!same || *restore->tab == m_currentIndex) return;
    m_currentIndex = *restore->tab;
    notify("currentIndex");
}

} // namespace imlui
