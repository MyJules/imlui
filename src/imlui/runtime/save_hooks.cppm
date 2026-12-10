// Save hooks: what holds a change it means to save later (a DockSpace saves its arrangement once a drag ends or a
// loaded layout settled) registers a SaveHook, and saveNow() makes every one save what it holds now. The app calls it
// when it goes to the background or is told it is terminating (imlui.app.lifecycle): a phone's OS may then kill the
// process without another word, and what waited for a later frame would be lost.
//
// A hook belongs to its owner (a member: unregistered when it goes), so the list is bounded by what lives; it is
// registered with the cache registry as "saveHooks". Main thread only.
export module imlui.runtime.save_hooks;

import std;

import imlui.diag.cache_registry;
import imlui.log;
import imlui.platform.leak_report;

export namespace imlui {

/// A function saveNow() calls, registered for as long as this object lives. Movable, not copyable.
class SaveHook {
public:
    SaveHook() = default;
    /// Registers `save`: it must save synchronously what its owner holds unsaved (and do nothing when there is
    /// nothing), between frames, and may not register or unregister hooks.
    explicit SaveHook(std::function<void()> save);
    ~SaveHook();
    SaveHook(SaveHook&& other) noexcept;
    SaveHook& operator=(SaveHook&& other) noexcept;
    SaveHook(const SaveHook&) = delete;
    SaveHook& operator=(const SaveHook&) = delete;

    /// It holds a registration.
    [[nodiscard]] bool active() const { return m_id != 0; }

private:
    std::uint64_t m_id = 0;
};

/// Calls every registered save function, in the order they registered. One that throws is logged and the others
/// still run. Returns how many ran.
std::size_t saveNow();
/// The hooks registered now (tests).
[[nodiscard]] std::size_t saveHookCount();

} // namespace imlui

module :private;

namespace imlui {

namespace {

struct Hook {
    std::uint64_t id;
    std::function<void()> save;
};

/// Allocated once and never destroyed: a SaveHook may be destroyed during static destruction.
std::vector<Hook>& hooks() {
    static auto* const list = platform::newUntilExit<std::vector<Hook>>();
    return *list;
}
std::uint64_t nextId = 1;

void unregister(std::uint64_t id) {
    if (id != 0) std::erase_if(hooks(), [&](const Hook& h) { return h.id == id; });
}

const bool saveHooksRegistered =
    diag::registerCache("saveHooks", diag::Bound::ownedByElement(), [](const diag::CacheContext&) {
        return diag::CacheSize{.entries = hooks().size(), .bytes = hooks().capacity() * sizeof(Hook)};
    });

} // namespace

SaveHook::SaveHook(std::function<void()> save) : m_id{nextId++} { hooks().push_back({m_id, std::move(save)}); }

SaveHook::~SaveHook() { unregister(m_id); }

SaveHook::SaveHook(SaveHook&& other) noexcept : m_id{std::exchange(other.m_id, 0)} {}

SaveHook& SaveHook::operator=(SaveHook&& other) noexcept {
    if (this != &other) {
        unregister(m_id);
        m_id = std::exchange(other.m_id, 0);
    }
    return *this;
}

std::size_t saveNow() {
    std::size_t ran = 0;
    // By index: a hook may not register or unregister, but a copy of the list would cost more than it saves.
    for (std::size_t i = 0; i < hooks().size(); ++i) {
        try {
            hooks()[i].save();
        } catch (const std::exception& e) {
            log::error("saving before the app goes away failed: {}", e.what());
        }
        ++ran;
    }
    return ran;
}

std::size_t saveHookCount() { return hooks().size(); }

} // namespace imlui
