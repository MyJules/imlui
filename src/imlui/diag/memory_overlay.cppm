// The dev overlay of the memory stats: a hotkey (Ctrl+Shift+M by default) toggles a plain ImGui window that graphs
// the key counters of imlui.diag.memory_stats over the last minute (sparklines with their current values) and lists
// every store of the cache registry with its bound, so any app is a leak detector while it is being developed. It is
// not part of the app's element tree: a top-level ImGui window drawn after the tree, which takes no layout space and
// asks for frames only while it is open (a sample every sampleSeconds). Closed, it costs a key check per frame, and,
// with warnings on, a stats check every few seconds on frames the app renders anyway (imlui.diag.memory_watch).
// The Engine runs one when EngineConfig::memoryDiagnostics is on (dev builds, see defaultConfig()).
export module imlui.diag.memory_overlay;

import std;

import lua;
import imgui;
import imlui.diag.cache_registry;
import imlui.diag.memory_stats;
import imlui.diag.memory_watch;
import imlui.log;
import imlui.runtime.frame_request;

export namespace imlui {

struct MemoryOverlayOptions {
    /// The key chord that opens and closes the overlay ("Ctrl+Shift+M": modifiers Ctrl, Shift, Alt, Super and an
    /// ImGui key name, any case); empty: no hotkey (setOpen() only).
    std::string hotkey = "Ctrl+Shift+M";
    bool open = false;            ///< open from the start
    bool warnings = true;         ///< "possible leak" warnings (MemoryWatch)
    double sampleSeconds = 0.25;  ///< while open: a sample this often (a frame is asked for each)
    double historySeconds = 60.0; ///< the span the graphs show
    /// While closed: how often the warnings look at the stats, on the frames the app renders anyway (none asked for).
    double warningSeconds = 5.0;
    MemoryThresholds thresholds{};
};

class MemoryOverlay {
public:
    explicit MemoryOverlay(MemoryOverlayOptions options = {});

    /// Once per rendered frame, inside it (after the app's tree): the hotkey, a sample when one is due, the window
    /// while open, the warnings. `state` is the app's Lua state (null: no Lua counts); `now` the app clock's time.
    void frame(lua::State* state, double now);

    [[nodiscard]] bool isOpen() const { return m_open; }
    void setOpen(bool open);
    /// The hotkey as parsed (0: none).
    [[nodiscard]] ImGuiKeyChord hotkey() const { return m_hotkey; }
    /// Samples taken since it was created (each a memoryStats() call).
    [[nodiscard]] std::size_t sampleCount() const { return m_samples; }
    /// The warnings and what they logged.
    [[nodiscard]] const MemoryWatch& watch() const { return m_watch; }

    /// "Ctrl+Shift+M" as an ImGui key chord; 0 for an empty text or one it can't read (logged).
    [[nodiscard]] static ImGuiKeyChord parseHotkey(std::string_view text);

private:
    void sample(lua::State* state, double now);
    void draw();

    /// One counter's recent values, oldest first (at most m_capacity).
    struct Series {
        std::string name;
        std::vector<float> values;
        double current = 0.0;
    };
    MemoryOverlayOptions m_options;
    ImGuiKeyChord m_hotkey = 0;
    bool m_open = false;
    MemoryWatch m_watch;
    std::vector<Series> m_series;
    std::vector<diag::CacheInfo> m_caches; ///< the last sample's stores
    std::size_t m_capacity = 240;
    std::size_t m_samples = 0;
    double m_lastSample = -std::numeric_limits<double>::infinity();
    double m_lastCheck = -std::numeric_limits<double>::infinity();
};

} // namespace imlui

module :private;

namespace imlui {

namespace {

/// The counters graphed at the top, with their labels.
constexpr std::array<std::pair<std::string_view, std::string_view>, 14> keyCounters{{
    {"process.privateBytes", "private bytes"},
    {"process.privateWorkingSet", "private working set"},
    {"process.heapBytes", "heap (allocated)"},
    {"lua.heapBytes", "Lua heap"},
    {"lua.registryRefs", "Lua registry refs"},
    {"imlui.elements", "live elements"},
    {"imlui.scriptObjects", "ScriptObjects"},
    {"imgui.windows", "ImGui windows"},
    {"imgui.storageEntries", "ImGui storage"},
    {"imgui.tables", "ImGui tables"},
    {"imgui.textures", "textures"},
    {"image.bytes", "image cache"},
    {"imgui.fontAtlasBytes", "font atlas"},
    {"cache.posted", "posted functions"},
}};

bool isBytes(std::string_view name) {
    return name.ends_with("Bytes") || name.ends_with(".bytes") || name.ends_with("WorkingSet");
}

std::string formatValue(std::string_view name, double v) {
    if (isBytes(name)) return std::format("{:.1f} MiB", v / (1024.0 * 1024.0));
    return std::format("{:.0f}", v);
}

bool equalsIgnoringCase(std::string_view a, std::string_view b) {
    return a.size() == b.size() && std::ranges::equal(a, b, [](char x, char y) {
               return std::tolower(static_cast<unsigned char>(x)) == std::tolower(static_cast<unsigned char>(y));
           });
}

std::string_view trim(std::string_view s) {
    while (!s.empty() && s.front() == ' ')
        s.remove_prefix(1);
    while (!s.empty() && s.back() == ' ')
        s.remove_suffix(1);
    return s;
}

} // namespace

MemoryOverlay::MemoryOverlay(MemoryOverlayOptions options)
    : m_options{std::move(options)}, m_hotkey{parseHotkey(m_options.hotkey)}, m_open{m_options.open},
      m_watch{m_options.thresholds} {
    const double span = std::max(m_options.historySeconds, 1.0);
    const double step = std::max(m_options.sampleSeconds, 0.01);
    m_capacity = static_cast<std::size_t>(std::clamp(span / step, 2.0, 4096.0));
}

ImGuiKeyChord MemoryOverlay::parseHotkey(std::string_view text) {
    text = trim(text);
    if (text.empty()) return 0;
    ImGuiKeyChord chord = 0;
    ImGuiKey key = ImGuiKey_None;
    std::size_t start = 0;
    while (start <= text.size()) {
        const std::size_t plus = text.find('+', start + 1); // "Ctrl++" : the last part may be "+"
        const std::string_view part = trim(text.substr(start, plus == std::string_view::npos ? plus : plus - start));
        start = plus == std::string_view::npos ? text.size() + 1 : plus + 1;
        if (equalsIgnoringCase(part, "ctrl") || equalsIgnoringCase(part, "control")) {
            chord |= ImGuiMod_Ctrl;
        } else if (equalsIgnoringCase(part, "shift")) {
            chord |= ImGuiMod_Shift;
        } else if (equalsIgnoringCase(part, "alt")) {
            chord |= ImGuiMod_Alt;
        } else if (equalsIgnoringCase(part, "super") || equalsIgnoringCase(part, "cmd") ||
                   equalsIgnoringCase(part, "win")) {
            chord |= ImGuiMod_Super;
        } else {
            key = ImGuiKey_None;
            for (int k = ImGuiKey_NamedKey_BEGIN; k < ImGuiKey_NamedKey_END; ++k) {
                const char* name = ImGui::GetKeyName(static_cast<ImGuiKey>(k));
                if (name && equalsIgnoringCase(part, name)) {
                    key = static_cast<ImGuiKey>(k);
                    break;
                }
            }
            if (key == ImGuiKey_None) {
                log::warn("memory overlay: unknown hotkey '{}' (no hotkey)", text);
                return 0;
            }
        }
    }
    if (key == ImGuiKey_None) {
        log::warn("memory overlay: hotkey '{}' names no key (no hotkey)", text);
        return 0;
    }
    return chord | key;
}

void MemoryOverlay::setOpen(bool open) {
    if (open && !m_open) m_lastSample = -std::numeric_limits<double>::infinity(); // a fresh sample at once
    m_open = open;
    if (open) requestFrame();
}

void MemoryOverlay::sample(lua::State* state, double now) {
    const MemoryStats stats = memoryStats(state);
    m_lastSample = now;
    m_lastCheck = now;
    ++m_samples;
    if (m_options.warnings) (void)m_watch.check(stats, now);
    const std::vector<MemoryCounter> counters = memoryCounters(stats);
    for (Series& s : m_series)
        s.current = 0.0;
    for (const MemoryCounter& c : counters) {
        auto it = std::ranges::find(m_series, c.name, &Series::name);
        if (it == m_series.end()) {
            m_series.push_back({c.name, {}, 0.0});
            it = m_series.end() - 1;
        }
        it->current = c.value;
    }
    for (Series& s : m_series) {
        if (s.values.size() >= m_capacity)
            s.values.erase(s.values.begin(),
                           s.values.begin() + static_cast<std::ptrdiff_t>(s.values.size() - m_capacity + 1));
        s.values.push_back(static_cast<float>(s.current));
    }
    m_caches = stats.caches;
}

void MemoryOverlay::frame(lua::State* state, double now) {
    if (!ImGui::GetCurrentContext()) return;
    if (m_hotkey != 0 && ImGui::IsKeyChordPressed(m_hotkey)) setOpen(!m_open);
    if (!m_open) {
        // Warnings only, on frames rendered anyway: no frame is asked for.
        if (m_options.warnings && now - m_lastCheck >= m_options.warningSeconds) {
            m_lastCheck = now;
            (void)m_watch.check(memoryStats(state), now);
        }
        return;
    }
    if (now - m_lastSample >= m_options.sampleSeconds) sample(state, now);
    draw();
    if (m_open) requestFrameAfter(std::max(0.0, m_lastSample + m_options.sampleSeconds - now));
}

void MemoryOverlay::draw() {
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos({vp->WorkPos.x + vp->WorkSize.x - 8.0f, vp->WorkPos.y + 8.0f}, ImGuiCond_Appearing,
                            {1.0f, 0.0f});
    ImGui::SetNextWindowSize({std::min(520.0f, vp->WorkSize.x - 16.0f), std::min(560.0f, vp->WorkSize.y - 16.0f)},
                             ImGuiCond_Appearing);
    ImGui::SetNextWindowBgAlpha(0.94f);
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoDocking;
    bool open = m_open;
    if (ImGui::Begin("imlui memory###imlui.memoryOverlay", &open, flags)) {
        ImGui::TextDisabled("%s toggles it; a sample every %.2f s, the last %.0f s", m_options.hotkey.c_str(),
                            m_options.sampleSeconds, m_options.historySeconds);
        const auto row = [&](std::string_view label, const Series& s) {
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(label.data(), label.data() + label.size());
            ImGui::TableNextColumn();
            ImGui::PushID(s.name.c_str());
            ImGui::PlotLines("##graph", s.values.data(), static_cast<int>(s.values.size()), 0, nullptr,
                             std::numeric_limits<float>::max(), std::numeric_limits<float>::max(),
                             {-1.0f, ImGui::GetTextLineHeight() * 1.4f});
            ImGui::PopID();
            ImGui::TableNextColumn();
            const std::string value = formatValue(s.name, s.current);
            ImGui::TextUnformatted(value.c_str());
        };
        const ImGuiTableFlags tableFlags = ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingFixedFit;
        if (ImGui::BeginTable("##counters", 3, tableFlags)) {
            ImGui::TableSetupColumn("counter", ImGuiTableColumnFlags_WidthFixed);
            ImGui::TableSetupColumn("graph", ImGuiTableColumnFlags_WidthStretch);
            ImGui::TableSetupColumn("value", ImGuiTableColumnFlags_WidthFixed);
            for (const auto& [name, label] : keyCounters) {
                const auto it = std::ranges::find(m_series, name, &Series::name);
                if (it != m_series.end()) row(label, *it);
            }
            ImGui::EndTable();
        }
        if (ImGui::CollapsingHeader("Registered caches", ImGuiTreeNodeFlags_DefaultOpen) &&
            ImGui::BeginTable("##caches", 4, tableFlags)) {
            ImGui::TableSetupColumn("cache", ImGuiTableColumnFlags_WidthFixed);
            ImGui::TableSetupColumn("graph", ImGuiTableColumnFlags_WidthStretch);
            ImGui::TableSetupColumn("entries", ImGuiTableColumnFlags_WidthFixed);
            ImGui::TableSetupColumn("bound", ImGuiTableColumnFlags_WidthFixed);
            std::vector<std::string> shown;
            for (const diag::CacheInfo& c : m_caches) {
                if (std::ranges::find(shown, c.name) != shown.end()) continue;
                shown.push_back(c.name);
                const auto it = std::ranges::find(m_series, "cache." + c.name, &Series::name);
                if (it == m_series.end()) continue;
                row(c.name, *it);
                ImGui::TableNextColumn();
                const std::optional<std::size_t> limit = diag::hardLimit(c);
                const std::string bound = limit ? std::format("{} {}", diag::boundName(c.bound.kind),
                                                              c.bound.kind == diag::BoundKind::Budget
                                                                  ? formatValue(".bytes", static_cast<double>(*limit))
                                                                  : std::to_string(*limit))
                                                : std::string{diag::boundName(c.bound.kind)};
                if (diag::overBound(c))
                    ImGui::TextColored({1.0f, 0.45f, 0.35f, 1.0f}, "%s", bound.c_str());
                else
                    ImGui::TextDisabled("%s", bound.c_str());
            }
            ImGui::EndTable();
        }
        const std::vector<std::string>& warnings = m_watch.warnings();
        if (!warnings.empty() && ImGui::CollapsingHeader("Warnings", ImGuiTreeNodeFlags_DefaultOpen))
            for (const std::string& w : warnings)
                ImGui::TextWrapped("%s", w.c_str());
    }
    ImGui::End();
    if (!open) m_open = false;
}

} // namespace imlui
