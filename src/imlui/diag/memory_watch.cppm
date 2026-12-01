// The dev builds' leak warnings: MemoryWatch looks at memory stats now and then (the Engine every few seconds, the
// overlay at each sample) and logs "possible leak: <counter> ..." once when a counter passes its threshold: thousands
// of ImGui windows, tens of thousands of state storage entries, a registered cache over twice its declared bound, live
// elements that kept growing for minutes. A counter warns again only when it doubled since its last warning, so a
// leaking app logs a handful of lines, not one per frame.
export module imlui.diag.memory_watch;

import std;

import imlui.diag.cache_registry;
import imlui.diag.memory_stats;
import imlui.log;

export namespace imlui {

/// When MemoryWatch warns.
struct MemoryThresholds {
    double imguiWindows = 5000;         ///< ImGui windows (an element's child window that is never deleted)
    double imguiStorageEntries = 50000; ///< every window's state storage entries together
    double imguiTables = 2000;          ///< ImGui tables alive
    double luaRegistryRefs = 200000;    ///< Lua registry references (C++ handles to Lua values)
    double cacheFactor = 2.0;           ///< a registered store over this many times its hard limit
    double growthSeconds = 300.0;       ///< live elements / ScriptObjects that grew at every sample for this long ...
    double growthSampleSeconds = 30.0;  ///< ... sampled this often
    double growthMinimum = 100.0;       ///< ... and by at least this many in all
};

class MemoryWatch {
public:
    explicit MemoryWatch(MemoryThresholds thresholds = {});

    /// Checks `stats`, taken at `now` (app clock seconds): logs each counter that passes its threshold (once, then
    /// again when it doubled). Returns the warnings this call logged.
    std::vector<std::string> check(const MemoryStats& stats, double now);
    /// Every warning logged so far.
    [[nodiscard]] const std::vector<std::string>& warnings() const { return m_warnings; }
    [[nodiscard]] const MemoryThresholds& thresholds() const { return m_thresholds; }

private:
    /// Warns about `name` at `value` unless it warned at more than half of it already.
    void warn(std::string_view name, double value, std::string message, std::vector<std::string>& out);
    /// The growth check of one counter: a sample every growthSampleSeconds, a warning when each one grew for
    /// growthSeconds.
    void trackGrowth(std::string_view name, double value, double now, std::vector<std::string>& out);

    struct Growth {
        std::deque<std::pair<double, double>> samples; ///< (time, value), oldest first, each one bigger than the last
        bool warned = false;                           ///< for this run of growth
    };
    MemoryThresholds m_thresholds;
    std::map<std::string, double, std::less<>> m_warnedAt; ///< counter -> its value at the last warning
    std::map<std::string, Growth, std::less<>> m_growth;
    std::vector<std::string> m_warnings;
};

} // namespace imlui

module :private;

namespace imlui {

MemoryWatch::MemoryWatch(MemoryThresholds thresholds) : m_thresholds{thresholds} {}

void MemoryWatch::warn(std::string_view name, double value, std::string message, std::vector<std::string>& out) {
    const auto it = m_warnedAt.find(name);
    if (it != m_warnedAt.end() && value < it->second * 2.0) return;
    m_warnedAt.insert_or_assign(std::string{name}, value);
    std::string line = "possible leak: " + message;
    log::warn("{}", line);
    out.push_back(line);
    m_warnings.push_back(std::move(line));
}

void MemoryWatch::trackGrowth(std::string_view name, double value, double now, std::vector<std::string>& out) {
    auto it = m_growth.find(name);
    if (it == m_growth.end()) it = m_growth.emplace(std::string{name}, Growth{}).first;
    Growth& g = it->second;
    if (!g.samples.empty() && now - g.samples.back().first < m_thresholds.growthSampleSeconds) return;
    if (!g.samples.empty() && value <= g.samples.back().second) {
        g.samples.clear(); // the run of growth broke: start over from here
        g.warned = false;
    }
    g.samples.emplace_back(now, value);
    const auto& [firstTime, firstValue] = g.samples.front();
    if (g.warned || now - firstTime < m_thresholds.growthSeconds || value - firstValue < m_thresholds.growthMinimum)
        return;
    g.warned = true;
    warn(std::string{name} + ".growth", value,
         std::format("{} grew at every sample for {:.0f} s ({:.0f} -> {:.0f})", name, now - firstTime, firstValue,
                     value),
         out);
}

std::vector<std::string> MemoryWatch::check(const MemoryStats& s, double now) {
    std::vector<std::string> out;
    const auto over = [&](std::string_view name, double value, double limit) {
        if (limit > 0.0 && value > limit)
            warn(name, value, std::format("{} = {:.0f} (threshold {:.0f})", name, value, limit), out);
    };
    over("imgui.windows", s.imguiWindows, m_thresholds.imguiWindows);
    over("imgui.storageEntries", s.imguiStorageEntries, m_thresholds.imguiStorageEntries);
    over("imgui.tables", s.imguiTables, m_thresholds.imguiTables);
    over("lua.registryRefs", static_cast<double>(s.luaRegistryRefs), m_thresholds.luaRegistryRefs);
    for (const diag::CacheInfo& c : s.caches) {
        if (!diag::overBound(c, m_thresholds.cacheFactor)) continue;
        const auto size = static_cast<double>(diag::boundedSize(c));
        const auto limit = static_cast<double>(diag::hardLimit(c).value_or(0));
        warn("cache." + c.name, size,
             std::format("cache {} holds {:.0f}, over {:.0f} x its {} bound of {:.0f}", c.name, size,
                         m_thresholds.cacheFactor, diag::boundName(c.bound.kind), limit),
             out);
    }
    trackGrowth("imlui.elements", static_cast<double>(s.elements), now, out);
    trackGrowth("imlui.scriptObjects", static_cast<double>(s.scriptObjects), now, out);
    return out;
}

} // namespace imlui
